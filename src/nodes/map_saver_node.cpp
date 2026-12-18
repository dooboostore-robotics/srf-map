#include "srf_map/nodes/map_saver_node.hpp"

#include "srf_map/codecs.hpp"

#include <chrono>
#include <filesystem>
#include <thread>
#include <utility>

#include "srf_engine/cloud_io.hpp"
#include "srf_map/map_io.hpp"

namespace srf_map {

MapSaverNode::MapSaverNode(srf_engine::Context& context, std::string name, std::map<std::string, srf_engine::ParamValue> parameters)
    : Node(context, std::move(name), std::move(parameters)),
      save_map_timeout_(declare_parameter<double>("save_map_timeout", 2.0,
                                                  [](double value) { return value > 0.0; })),
      free_thresh_default_(declare_parameter<double>("free_thresh_default", 0.196,
                                                     [](double value) { return value > 0.0 && value < 1.0; })),
      occupied_thresh_default_(declare_parameter<double>("occupied_thresh_default", 0.65,
                                                         [](double value) { return value > 0.0 && value < 1.0; })),
      maps_directory_(declare_parameter<std::string>("maps_directory", "")) {
  register_codecs();  // so remote peers can send these goals / calls
  save_service_ = create_service<srf_map::SaveMapRequest, srf_map::SaveMapResponse>(
      this->name() + "/save_map",
      [this](const srf_map::SaveMapRequest& request) {
        srf_map::SaveMapResponse response;
        response.result = save(request);
        return response;
      });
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

bool MapSaverNode::save(const srf_map::SaveMapRequest& request) {
  if (request.image_format != "pgm" || request.map_mode != "trinary") {
    logger().error("pgm/trinary만 저장한다: %s/%s", request.image_format.c_str(),
                   request.map_mode.c_str());
    return false;
  }
  // cancel 은 돌고 있는 콜백을 기다리지 않는다: 콜백이 쓰는 것은 이 함수의 스택이 아니라 함께 쥔 상자에 둔다
  struct Waiting {
    std::mutex mutex;
    std::condition_variable arrived;
    std::shared_ptr<const srf_engine::msgs::OccupancyGrid> map;
  };
  const auto waiting = std::make_shared<Waiting>();
  srf_engine::Subscription<srf_engine::msgs::OccupancyGrid> subscription = subscribe<srf_engine::msgs::OccupancyGrid>(
      request.map_topic.empty() ? "map" : request.map_topic,
      [waiting](const srf_engine::msgs::OccupancyGrid& grid) {
        {
          std::lock_guard<std::mutex> lock(waiting->mutex);
          waiting->map = std::make_shared<const srf_engine::msgs::OccupancyGrid>(grid);
        }
        waiting->arrived.notify_all();
      },
      srf_engine::QOS_LATCHED);
  std::shared_ptr<const srf_engine::msgs::OccupancyGrid> map;
  {
    std::unique_lock<std::mutex> lock(waiting->mutex);
    if (!waiting->arrived.wait_for(lock, std::chrono::duration<double>(save_map_timeout_.value()),
                                   [&] { return waiting->map != nullptr; })) {
      logger().error("map 토픽을 %0.1f초 안에 받지 못했다", save_map_timeout_.value());
      subscription.cancel();
      return false;
    }
    map = waiting->map;
  }
  subscription.cancel();
  const double free = request.free_thresh > 0.0 ? request.free_thresh : free_thresh_default_.value();
  const double occupied = request.occupied_thresh > 0.0 ? request.occupied_thresh
                                                        : occupied_thresh_default_.value();
  try {
    const std::string path = srf_map::save_map(*map, resolve(request.map_url), free, occupied);
    logger().info("지도 저장: %s", path.c_str());
    std::shared_ptr<const srf_engine::msgs::PointCloud2> surface;
    {
      std::lock_guard<std::mutex> lock(surface_mutex_);
      surface = surface_;
    }
    // 3D 지도: 2D 지도와 같은 좌표계 · 같은 때의 것을 옆에 둔다 (없으면 2D 만). 못 적어도 2D 저장은 성공이다
    if (surface && surface->width > 0 && !srf_engine::write_ply((std::filesystem::path(path).parent_path() / "surface.ply").string(), *surface)) {
      logger().warn("surface.ply 를 못 적었다: %s", path.c_str());
    }
    return true;
  } catch (const std::exception& error) {
    logger().error("지도 저장 실패: %s", error.what());
    return false;
  }
}

}  // namespace srf_map
