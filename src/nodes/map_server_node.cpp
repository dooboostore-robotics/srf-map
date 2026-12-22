#include "srf_map/nodes/map_server_node.hpp"

#include "srf_map/codecs.hpp"

#include <cmath>
#include <filesystem>
#include <iterator>
#include <unordered_set>
#include <utility>

#include "srf_engine/cloud_io.hpp"
#include "srf_map/map_io.hpp"
#include "srf_engine/qos.hpp"

namespace srf_map {

MapServerNode::MapServerNode(srf_engine::Context& context, std::string name, std::map<std::string, srf_engine::ParamValue> parameters)
    : Node(context, std::move(name), std::move(parameters)),
      yaml_filename_(declare_parameter<std::string>("yaml_filename", "", srf_engine::msgs::rcl_interfaces::ParameterDescriptor{.read_only = true})),
      topic_name_(declare_parameter<std::string>("topic_name", "map")),
      frame_id_(declare_parameter<std::string>("frame_id", "map")),
      maps_directory_(declare_parameter<std::string>("maps_directory", "")),
      loaded_surface_topic_(declare_parameter<std::string>("loaded_surface_topic", srf_engine::MAP_SURFACE_LOADED_TOPIC_NAME,
                                                           srf_engine::msgs::rcl_interfaces::ParameterDescriptor{.read_only = true})),
      loaded_mesh_topic_(declare_parameter<std::string>("loaded_mesh_topic", srf_engine::MAP_MESH_LOADED_TOPIC_NAME,
                                                        srf_engine::msgs::rcl_interfaces::ParameterDescriptor{.read_only = true})) {
  switch_topic(topic_name_.value(), {.parameter = "enable_map", .warning = "그 뒤에 불러온 지도가 주행 · 위치 추정에 가지 않는다"});
  if (!loaded_surface_topic_.value().empty()) switch_topic(loaded_surface_topic_.value(), {.parameter = "enable_map_surface_loaded"});  // 끌 때 빈 것을 내지 않는다: 재구성 노드가 쌓던 3D 지도를 비운다
  if (!loaded_mesh_topic_.value().empty()) {
    switch_topic(loaded_mesh_topic_.value(), {.parameter = "enable_map_mesh_loaded"});
    mesh_publisher_ = create_publisher<srf_engine::msgs::nvblox_msgs::Mesh>(loaded_mesh_topic_.value(), srf_engine::QOS_KEEP_ALL);  // 여러 장으로 나뉜다: latch 는 마지막 한 장뿐이라 못 쓴다
    create_service<srf_engine::msgs::TriggerRequest, srf_engine::msgs::TriggerResponse>(this->name() + "/resend_mesh", [this](const srf_engine::msgs::TriggerRequest&) {
      std::lock_guard<std::mutex> lock(mesh_mutex_);
      mesh_resend_ = true;
      return srf_engine::msgs::TriggerResponse{true, "불러온 지도의 면을 처음부터 다시 낸다"};
    });
    create_timer(0.1, [this] { publish_mesh(); });
  }
  register_codecs();  // so remote peers can send these goals / calls
  load_service_ = create_service<srf_map::LoadMapRequest, srf_map::LoadMapResponse>(
      this->name() + "/load_map",
      [this](const srf_map::LoadMapRequest& request) { return load(request.map_url); });
  unload_service_ = create_service<srf_engine::msgs::Empty, srf_engine::msgs::Empty>(
      this->name() + "/unload_map", [this](const srf_engine::msgs::Empty&) {
        unload();
        return srf_engine::msgs::Empty{};
      });
  if (!yaml_filename_.value().empty()) {
    const auto response = load(yaml_filename_.value());
    if (response.result != srf_map::LoadMapResponse::RESULT_SUCCESS) {
      logger().error("시작 지도를 띄우지 못했다: %s", yaml_filename_.value().c_str());
    }
  }
  logger().info("map_server: topic=%s frame=%s maps=%s", topic_name_.value().c_str(),
                frame_id_.value().c_str(), maps_directory_.value().c_str());
}

std::string MapServerNode::resolve(const std::string& url) const {
  const std::filesystem::path path(url);
  if (path.is_absolute()) {
    return path.string();
  }
  return (std::filesystem::path(maps_directory_.value()) / path).string();
}

srf_map::LoadMapResponse MapServerNode::load(const std::string& url) {
  srf_map::LoadMapResponse response;
  const std::string path = resolve(url);
  std::error_code exists_error;
  if (!std::filesystem::exists(path, exists_error)) {
    response.result = srf_map::LoadMapResponse::RESULT_MAP_DOES_NOT_EXIST;
    return response;
  }
  try {
    srf_engine::msgs::OccupancyGrid grid = srf_map::load_map(path, frame_id_.value(), now());
    publish_grid(std::move(grid));
    const auto ply = (std::filesystem::path(path).parent_path() / "surface.ply").string();
    publish_surface(ply);  // 없으면 빈 것 (앞 지도의 3D 가 남지 않게)
    set_mesh_file(ply);
    response.result = srf_map::LoadMapResponse::RESULT_SUCCESS;
  } catch (const std::filesystem::filesystem_error&) {
    response.result = srf_map::LoadMapResponse::RESULT_MAP_DOES_NOT_EXIST;
  } catch (const srf_map::MapIoError& error) {
    logger().error("지도를 읽지 못했다: %s", error.what());
    response.result = srf_map::LoadMapResponse::RESULT_INVALID_MAP_DATA;
  } catch (const std::exception& error) {
    logger().error("지도를 읽지 못했다: %s", error.what());
    response.result = srf_map::LoadMapResponse::RESULT_UNDEFINED_FAILURE;
  }
  return response;
}

void MapServerNode::unload() {
  srf_engine::msgs::OccupancyGrid empty;
  empty.header.stamp = now();
  empty.header.frame_id = frame_id_.value();
  empty.info.resolution = 0.05;
  empty.info.origin.orientation.w = 1.0;
  publish_grid(std::move(empty));
  publish_surface("");
  set_mesh_file("");
  logger().info("map_server: unloaded");
}

void thin_cloud(std::vector<std::array<float, 3>>& points, std::vector<std::array<std::uint8_t, 3>>& colors, std::size_t max) {
  for (double cell = 0.01; points.size() > max; cell *= 1.5) {
    std::unordered_set<std::uint64_t> seen;
    seen.reserve(points.size());
    const bool colored = colors.size() == points.size();
    std::size_t kept = 0;
    for (std::size_t i = 0; i < points.size(); ++i) {
      std::uint64_t key = 0;
      for (const float v : points[i]) key = (key << 21) | (static_cast<std::uint64_t>(std::llround(v / cell)) & 0x1fffff);
      if (!seen.insert(key).second) continue;
      points[kept] = points[i];
      if (colored) colors[kept] = colors[i];
      ++kept;
    }
    points.resize(kept);
    if (colored) colors.resize(kept);
  }
}

void MapServerNode::publish_surface(const std::string& ply) {
  if (loaded_surface_topic_.value().empty()) return;
  std::vector<std::array<float, 3>> points;
  std::vector<std::array<std::uint8_t, 3>> colors;
  std::error_code error;
  if (!ply.empty() && std::filesystem::exists(ply, error)) {
    if (srf_engine::read_ply(ply, points, colors)) {
      logger().info("map_server: 3D 지도 %zu 점 (%s)", points.size(), ply.c_str());
    } else {
      logger().warn("map_server: 3D 지도를 읽지 못했다: %s", ply.c_str());
    }
  }
  // shortcut: 한 프레임 상한 (32 MiB ≈ 200 만 점) 때문에 보내는 것만 솎는다 (파일은 그대로). 원본 밀도로 봐야 하면 나눠 보낸다
  constexpr std::size_t kMaxSentPoints = 1'500'000;
  if (points.size() > kMaxSentPoints) {
    thin_cloud(points, colors, kMaxSentPoints);
    logger().info("map_server: 3D 지도를 %zu 점으로 솎아 보낸다", points.size());
  }
  publish(loaded_surface_topic_.value(), srf_engine::make_cloud(points, colors, frame_id_.value(), now()), srf_engine::QOS_LATCHED);
}

void MapServerNode::set_mesh_file(const std::string& ply) {
  std::lock_guard<std::mutex> lock(mesh_mutex_);
  mesh_file_ = ply, mesh_resend_ = true;
}

srf_engine::msgs::nvblox_msgs::Mesh MapServerNode::read_mesh(const std::string& ply) {
  constexpr float kBlock = 1.0F;  // m
  std::vector<std::array<float, 3>> points;
  std::vector<std::array<std::uint8_t, 3>> colors;
  srf_engine::PlyMesh mesh;
  if (!ply.empty() && srf_engine::read_ply(ply, points, colors, &mesh) && !mesh.triangles.empty()) {
    logger().info("map_server: 3D 지도의 면 %zu 개 (채운 것 %zu) (%s)", mesh.triangles.size(), mesh.filled, ply.c_str());
    return srf_engine::msgs::nvblox_msgs::make_mesh(points, {}, colors, mesh.triangles, mesh.filled, kBlock, frame_id_.value(), now(), true);
  }
  srf_engine::msgs::nvblox_msgs::Mesh none;
  none.header = {now(), frame_id_.value()}, none.clear = true;
  return none;
}

void MapServerNode::publish_mesh() {
  constexpr std::size_t kMaxMessage = 2 * 1024 * 1024;  // 재구성 노드의 메시와 같게
  const std::size_t receivers = publishes(mesh_publisher_.topic()) ? mesh_publisher_.get_subscription_count() : 0;
  std::lock_guard<std::mutex> lock(mesh_mutex_);
  const bool joined = receivers > mesh_receivers_;
  mesh_receivers_ = receivers;
  if (receivers == 0) {
    mesh_parts_.clear();  // 다시 붙으면 처음부터
    return;
  }
  std::error_code none;
  const auto time = mesh_file_.empty() ? std::filesystem::file_time_type{} : std::filesystem::last_write_time(mesh_file_, none);
  if (joined || mesh_resend_ || time != mesh_time_) {
    mesh_resend_ = false, mesh_time_ = time;
    auto parts = srf_engine::msgs::nvblox_msgs::split_mesh(read_mesh(mesh_file_), kMaxMessage);
    mesh_parts_.assign(std::make_move_iterator(parts.begin()), std::make_move_iterator(parts.end()));
  }
  if (mesh_parts_.empty()) return;
  mesh_parts_.front().seq = ++mesh_seq_;
  mesh_publisher_.publish(std::move(mesh_parts_.front()));
  mesh_parts_.pop_front();
}

void MapServerNode::publish_grid(srf_engine::msgs::OccupancyGrid grid) {
  publish(topic_name_.value(), std::move(grid), srf_engine::QOS_LATCHED);
}

}  // namespace srf_map
