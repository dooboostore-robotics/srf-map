#include "srf_map/nodes/map_saver_node.hpp"

#include "srf_map/codecs.hpp"

#include <chrono>
#include <filesystem>
#include <thread>
#include <utility>

#include "srf_engine/cloud_io.hpp"
#include "srf_engine/keyframe_cloud_io.hpp"
#include "srf_engine/util/i18n/text.hpp"
#include "srf_map/map_io.hpp"
#include "srf_map/splats_ply.hpp"

namespace srf_map {

namespace {
constexpr std::chrono::seconds kFacesWait{600};  // 만들고 있는 면을 기다리는 끝
constexpr std::chrono::seconds kSplatsWait{600};  // 다른 앱이 적고 있는 스플랫을 기다리는 끝
constexpr std::chrono::seconds kSplatsWaitBusy{60};  // 그 뒤에 다른 지도의 저장이 기다리고 있을 때
}

MapSaverNode::MapSaverNode(srf_engine::Context& context, std::string name, std::map<std::string, srf_engine::ParamValue> parameters)
    : Node(context, std::move(name), std::move(parameters)),
      save_map_timeout_(declare_parameter<double>("save_map_timeout", 2.0,
                                                  [](double value) { return value > 0.0; })),
      free_thresh_default_(declare_parameter<double>("free_thresh_default", 0.196,
                                                     [](double value) { return value > 0.0 && value < 1.0; })),
      occupied_thresh_default_(declare_parameter<double>("occupied_thresh_default", 0.65,
                                                         [](double value) { return value > 0.0 && value < 1.0; })),
      maps_directory_(declare_parameter<std::string>("maps_directory", "")),
      splats_save_service_(declare_parameter<std::string>("splats_save_service", "", srf_engine::msgs::rcl_interfaces::ParameterDescriptor{.read_only = true})),
      splats_save_wait_(declare_parameter<double>("splats_save_wait", 30.0, [](double value) { return value >= 0.0; })) {
  register_codecs();  // so remote peers can send these goals / calls
  save_service_ = create_service<srf_map::SaveMapRequest, srf_map::SaveMapResponse>(
      this->name() + "/save_map",
      [this](const srf_map::SaveMapRequest& request) {
        return save(request);
      });
  // 다른 App 의 지도 (cartographer 를 PC 에서 돌린다) 는 구독하는 동안에만 온다: 저장할 때 이미 와 있게 늘 구독한다 (쓰는 것은 save() 가 남은 값에서)
  subscribe<srf_engine::msgs::OccupancyGrid>("map", [](const srf_engine::msgs::OccupancyGrid&) {}, srf_engine::QOS_LATCHED);
  if (!splats_save_service_.value().empty()) create_wall_timer(1.0, [this] { publish_diagnostics(); });  // 녹화 재생이 끝나 시계가 멈춰도
  if (const std::string topic = declare_parameter<std::string>("map_surface_topic", std::string(srf_engine::MAP_SURFACE_TOPIC_NAME), srf_engine::msgs::rcl_interfaces::ParameterDescriptor{.read_only = true}).value(); !topic.empty()) {
    surface_subscription_ = subscribe<srf_engine::msgs::PointCloud2>(
        topic, [this](const srf_engine::msgs::PointCloud2& surface) {
          auto latest = std::make_shared<const srf_engine::msgs::PointCloud2>(surface);
          std::lock_guard<std::mutex> lock(surface_mutex_);
          surface_ = std::move(latest);
        }, srf_engine::QOS_SENSOR_DATA);
  }
  logger().info("map_saver: maps=%s", maps_directory_.value().c_str());
}

std::string MapSaverNode::resolve(const std::string& url) const {
  std::filesystem::path path(url.empty() ? "map" : url);
  if (path.extension() == ".yaml") {
    path.replace_extension();
  }
  if (path.is_absolute()) {
    return path.string();
  }
  return (std::filesystem::path(maps_directory_.value()) / path).string();
}

// 스플랫을 뒤에서 적는다. 돌려주는 글 = 답에 적을 말 ("" = 없다). 지도 저장은 이것과 상관없이 성공이다
std::string MapSaverNode::save_splats(const std::filesystem::path& directory, std::filesystem::file_time_type before) {
  const auto file = directory / SPLATS_FILE_NAME, old = directory / (std::string(SPLATS_FILE_NAME) + ".bak");
  const std::string service = splats_save_service_.value();
  std::error_code none;
  std::uint64_t turn = 0;
  {
    std::lock_guard<std::mutex> lock(splats_mutex_);
    turn = ++splats_turn_, splats_turns_[directory.string()] = turn;
    // 앞 지도의 스플랫은 새 지도와 자리가 다를 수 있다: 옆에 두면 섞인다. 다시 배우려면 오래 걸리니 지우지 않고 치운다
    if (std::filesystem::exists(file, none)) std::filesystem::rename(file, old, none);
    if (std::filesystem::exists(file, none)) std::filesystem::remove(file, none);
    if (service.empty()) return "";
    splats_of_ = directory.filename().string(), splats_why_ = "being written";
  }
  splats_changed_.notify_all();  // 기다리던 앞의 것
  splats_job_ = std::async(std::launch::async, [this, service, directory, file, old, turn, before, previous = std::move(splats_job_)]() mutable {
    if (previous.valid()) previous.wait();
    const auto mine = [&] { return !closing_ && splats_turns_[directory.string()] == turn; };  // 같은 이름으로 다시 저장했으면 이것은 앞 지도의 것이다 (splats_mutex_)
    if (std::unique_lock<std::mutex> lock(splats_mutex_); true) {
      // 이 저장의 면이 surface.ply 에 들어온 뒤에 부른다: 스플랫 노드가 그 채운 면으로 구멍을 메운다. 면은 cartographer 가 뒤에서 더한다 (수십 초 ~ 몇 분).
      //   3D 재료 (keyframe_clouds.bin) 가 새로 안 생기면 면을 만들지 않는 앱이다. 새 저장이 오면 앞 지도의 면은 그만 만드니 더 안 기다린다
      const auto fresh = [&](const char* name) { std::error_code no; const auto time = std::filesystem::last_write_time(directory / name, no); return !no && time > before; };
      const auto start = std::chrono::steady_clock::now();
      while (mine() && splats_turn_ == turn && !(fresh("surface.ply") && srf_engine::ply_has_faces((directory / "surface.ply").string()))) {
        const auto waited = std::chrono::steady_clock::now() - start;
        if (waited > kFacesWait || (waited > std::chrono::duration<double>(splats_save_wait_.value()) && !fresh(srf_engine::KEYFRAME_CLOUDS_FILE_NAME))) break;
        splats_changed_.wait_for(lock, std::chrono::milliseconds(500));
      }
      if (!mine()) return;
    }
    // 이름에 차례를 넣는다: 기다리다 만 앞의 부름이 뒤늦게 적은 것을 이 지도의 것으로 알지 않게
    const std::string saving = "splats.saving.";
    const auto written = std::filesystem::absolute(directory / (saving + std::to_string(turn) + ".ply"));
    std::string why;
    bool late = false;
    std::error_code stale;
    for (const auto& entry : std::filesystem::directory_iterator(directory, stale))
      if (entry.path().filename().string().starts_with(saving)) std::filesystem::remove(entry.path(), stale);
    try {
      if (!call_service<srf_engine::msgs::String, srf_engine::msgs::Bool>(service, {written.string()}).data) why = service + " did not write them (perhaps no splats are learned yet)";
      else if (!read_splats_header(written.string())) why = service + " wrote a file that cannot be read";
    } catch (const srf_engine::ServiceNotFoundError& error) {
      why = error.what();
    } catch (const std::exception& error) {
      why = error.what(), late = why.ends_with(" timeout");  // 엔진이 답을 기다리다 만 것 (서비스가 던진 까닭 · 끊김은 바로 끝)
    }
    std::error_code failed;
    std::unique_lock<std::mutex> lock(splats_mutex_);
    if (late) {  // 다른 앱의 답은 rpc_timeout_sec (기본 5 s) 까지만 기다린다. 구멍까지 채우면 그보다 오래 걸린다: 파일이 다 적히기를 본다
      const auto start = std::chrono::steady_clock::now();
      const auto done = [&] { return read_splats_header(written.string()).has_value(); };
      while (mine() && !done() && std::chrono::steady_clock::now() - start < (splats_turn_ == turn ? kSplatsWait : kSplatsWaitBusy)) splats_changed_.wait_for(lock, std::chrono::milliseconds(500));
      if (done()) why.clear();
    }
    const bool kept = why.empty() && splats_turns_[directory.string()] == turn;
    if (kept) std::filesystem::rename(written, file, failed);
    if (failed) why = failed.message();
    std::error_code gone;
    std::filesystem::remove(kept && why.empty() ? old : written, gone);
    if (!why.empty()) logger().warn("map_saver: saved without the splats (%s): %s", directory.c_str(), why.c_str());
    else if (kept) logger().info("map_saver: splats saved (%s)", file.c_str());
    if (splats_turn_ == turn) splats_why_ = why;
    const bool tell = !closing_;
    lock.unlock();
    if (tell) publish_diagnostics();
  });
  if (!context().services().has_service(service)) return srf_engine::i18n::english("srf-map.saver.no_splat_service") + (": " + service);
  return srf_engine::i18n::english("srf-map.saver.splats_later");
}

void MapSaverNode::publish_diagnostics() {
  if (!publishes(srf_engine::DIAGNOSTICS_TOPIC_NAME)) return;
  srf_engine::msgs::DiagnosticStatus status;
  status.name = name() + ": save splats", status.hardware_id = context().name();
  {
    std::lock_guard<std::mutex> lock(splats_mutex_);
    status.level = splats_why_.empty() ? 0 : 1;
    status.message = !splats_why_.empty() ? splats_why_ : splats_of_.empty() ? "no map saved yet" : "saved";
    status.values = {{"map", splats_of_}, {"service", splats_save_service_.value()}};
  }
  srf_engine::msgs::DiagnosticArray array;
  array.header.stamp = now();
  array.status.push_back(std::move(status));
  publish(srf_engine::DIAGNOSTICS_TOPIC_NAME, std::move(array));
}

srf_map::SaveMapResponse MapSaverNode::save(const srf_map::SaveMapRequest& request) {
  std::lock_guard<std::mutex> saving(save_mutex_);
  if (request.image_format != "pgm" || request.map_mode != "trinary") {
    logger().error("only pgm/trinary can be saved: %s/%s", request.image_format.c_str(),
                   request.map_mode.c_str());
    return {};
  }
  // 마지막에 낸 지도: map_server 의 옛 지도와 cartographer 의 새 지도가 함께 남아 있을 수 있다. 콜백이 아니라 거르는 곳 (where) 에서 받는다 —
  //   남은 값은 subscribe() 가 돌아오기 전에 모두, 낸 차례로 지나간다. 콜백은 실행기가 바쁘면 옛것만 먼저 올 수 있다
  // cancel 은 돌고 있는 것을 기다리지 않는다: 쓰는 것은 이 함수의 스택이 아니라 함께 쥔 상자에 둔다
  struct Waiting {
    std::mutex mutex;
    std::condition_variable arrived;
    std::shared_ptr<const srf_engine::msgs::OccupancyGrid> map;
  };
  const auto waiting = std::make_shared<Waiting>();
  srf_engine::Subscription<srf_engine::msgs::OccupancyGrid> subscription = subscribe<srf_engine::msgs::OccupancyGrid>(
      request.map_topic.empty() ? "map" : request.map_topic, [](const srf_engine::msgs::OccupancyGrid&) {}, srf_engine::QOS_LATCHED,
      [waiting](const srf_engine::msgs::OccupancyGrid& grid) {
        {
          std::lock_guard<std::mutex> lock(waiting->mutex);
          waiting->map = std::make_shared<const srf_engine::msgs::OccupancyGrid>(grid);
        }
        waiting->arrived.notify_all();
        return false;
      });
  std::shared_ptr<const srf_engine::msgs::OccupancyGrid> map;
  {
    std::unique_lock<std::mutex> lock(waiting->mutex);
    if (!waiting->arrived.wait_for(lock, std::chrono::duration<double>(save_map_timeout_.value()),
                                   [&] { return waiting->map != nullptr; })) {
      logger().error("no map topic within %0.1f s", save_map_timeout_.value());
      subscription.cancel();
      return {};
    }
    map = waiting->map;
  }
  subscription.cancel();
  const double free = request.free_thresh > 0.0 ? request.free_thresh : free_thresh_default_.value();
  const double occupied = request.occupied_thresh > 0.0 ? request.occupied_thresh
                                                        : occupied_thresh_default_.value();
  try {
    const auto before = std::filesystem::file_time_type::clock::now();
    const std::string path = srf_map::save_map(*map, resolve(request.map_url), free, occupied);
    logger().info("map saved: %s", path.c_str());
    std::shared_ptr<const srf_engine::msgs::PointCloud2> surface;
    {
      std::lock_guard<std::mutex> lock(surface_mutex_);
      surface = surface_;
    }
    // 3D 지도: 2D 지도와 같은 좌표계 · 같은 때의 것을 옆에 둔다 (없으면 2D 만). 못 적어도 2D 저장은 성공이다
    if (surface && surface->width > 0 && !srf_engine::write_ply((std::filesystem::path(path).parent_path() / "surface.ply").string(), *surface)) {
      logger().warn("cannot write surface.ply: %s", path.c_str());
    }
    return {true, save_splats(std::filesystem::path(path).parent_path(), before)};
  } catch (const std::exception& error) {
    logger().error("map not saved: %s", error.what());
    return {};
  }
}

}  // namespace srf_map
