#include "srf_map/nodes/map_server_node.hpp"

#include "srf_map/codecs.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <unordered_set>
#include <utility>

#include "srf_engine/cloud_io.hpp"
#include "srf_map/map_io.hpp"
#include "srf_map/splats_ply.hpp"
#include "srf_engine/qos.hpp"

#ifdef __GLIBC__
#include <malloc.h>
#endif

namespace srf_map {
namespace {
// 큰 지도를 읽고 싼 임시는 놓아도 glibc 가 쥐고 있다 (사무실 면에서 약 200 MB): 운영체제에 돌려준다
void give_back_memory() {
#ifdef __GLIBC__
  (void)::malloc_trim(0);
#endif
}
}  // namespace


MapServerNode::MapServerNode(srf_engine::Context& context, std::string name, std::map<std::string, srf_engine::ParamValue> parameters)
    : Node(context, std::move(name), std::move(parameters)),
      yaml_filename_(declare_parameter<std::string>("yaml_filename", "", srf_engine::msgs::rcl_interfaces::ParameterDescriptor{.read_only = true})),
      topic_name_(declare_parameter<std::string>("topic_name", "map")),
      frame_id_(declare_parameter<std::string>("frame_id", "map")),
      maps_directory_(declare_parameter<std::string>("maps_directory", "")),
      loaded_surface_topic_(declare_parameter<std::string>("loaded_surface_topic", srf_engine::MAP_SURFACE_LOADED_TOPIC_NAME,
                                                           srf_engine::msgs::rcl_interfaces::ParameterDescriptor{.read_only = true})),
      loaded_mesh_topic_(declare_parameter<std::string>("loaded_mesh_topic", srf_engine::MAP_MESH_LOADED_TOPIC_NAME,
                                                        srf_engine::msgs::rcl_interfaces::ParameterDescriptor{.read_only = true})),
      loaded_splats_topic_(declare_parameter<std::string>("loaded_splats_topic", srf_engine::MAP_SPLATS_LOADED_TOPIC_NAME,
                                                          srf_engine::msgs::rcl_interfaces::ParameterDescriptor{.read_only = true})) {
  switch_topic(topic_name_.value(), {.parameter = "enable_map", .warning = "maps loaded from then on do not reach the navigation and the localization"});
  if (!loaded_surface_topic_.value().empty()) switch_topic(loaded_surface_topic_.value(), {.parameter = "enable_map_surface_loaded"});  // 끌 때 빈 것을 내지 않는다: 재구성 노드가 쌓던 3D 지도를 비운다
  const auto send_file = [this](SavedFile& saved, const std::string& topic, const char* parameter, auto read) {
    if (topic.empty()) return;
    using Message = decltype(read(std::string()));
    switch_topic(topic, {.parameter = parameter});
    // 벽시계로: 녹화 재생이 끝나 시계가 멈춘 앱에서도 나중에 고른 화면이 받게
    create_wall_timer(0.1, [this, &saved, read, publisher = create_publisher<Message>(topic, srf_engine::QOS_LATCHED)]() mutable { send_when_wanted(saved, publisher, read); });
  };
  send_file(mesh_file_, loaded_mesh_topic_.value(), "enable_map_mesh_loaded", [this](const std::string& ply) { return read_mesh(ply); });
  send_file(splats_file_, loaded_splats_topic_.value(), "enable_map_splats_loaded", [this](const std::string& ply) { return read_splats(ply); });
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
      logger().error("cannot show the first map: %s", yaml_filename_.value().c_str());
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
    set_file(mesh_file_, ply);
    set_file(splats_file_, (std::filesystem::path(path).parent_path() / SPLATS_FILE_NAME).string());
    response.result = srf_map::LoadMapResponse::RESULT_SUCCESS;
  } catch (const std::filesystem::filesystem_error&) {
    response.result = srf_map::LoadMapResponse::RESULT_MAP_DOES_NOT_EXIST;
  } catch (const srf_map::MapIoError& error) {
    logger().error("cannot read the map: %s", error.what());
    response.result = srf_map::LoadMapResponse::RESULT_INVALID_MAP_DATA;
  } catch (const std::exception& error) {
    logger().error("cannot read the map: %s", error.what());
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
  set_file(mesh_file_, "");
  set_file(splats_file_, "");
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
      logger().info("map_server: 3D map, points: %zu (%s)", points.size(), ply.c_str());
    } else {
      logger().warn("map_server: cannot read the 3D map: %s", ply.c_str());
    }
  }
  // shortcut: 화면 · 재구성이 받는 양을 묶으려 보내는 것만 솎는다 (파일은 그대로). 한 메시지의 상한 (max_message_size) 은 이보다 훨씬 크다
  constexpr std::size_t kMaxSentPoints = 1'500'000;
  if (points.size() > kMaxSentPoints) {
    thin_cloud(points, colors, kMaxSentPoints);
    logger().info("map_server: 3D map thinned out before it is sent, points: %zu", points.size());
  }
  publish(loaded_surface_topic_.value(), srf_engine::make_cloud(points, colors, frame_id_.value(), now()), srf_engine::QOS_LATCHED);
}

void MapServerNode::set_file(SavedFile& saved, const std::string& ply) {
  std::lock_guard<std::mutex> lock(saved.mutex);
  saved.path = ply, saved.changed = true;
}

template <class Message, class Read>
void MapServerNode::send_when_wanted(SavedFile& saved, srf_engine::Publisher<Message>& publisher, const Read& read) {
  if (!publishes(publisher.topic())) return;
  const bool wanted = publisher.get_subscription_count() > 0;
  std::lock_guard<std::mutex> lock(saved.mutex);
  std::error_code none;
  const bool exists = !saved.path.empty() && std::filesystem::exists(saved.path, none);
  const auto time = exists ? std::filesystem::last_write_time(saved.path, none) : std::filesystem::file_time_type{};
  if (time != saved.time) saved.time = time, saved.changed = true;
  if (!saved.changed) return;
  if (exists && !wanted) {  // 볼 사람이 올 때 읽는다. 앞 지도의 것은 놓는다 (나중에 온 쪽이 그것을 받지 않게, 메모리도)
    if (std::exchange(saved.held, false)) publisher.publish(read(std::string())), give_back_memory();
    return;
  }
  saved.changed = false, saved.held = exists;
  publisher.publish(read(exists ? saved.path : std::string()));
  give_back_memory();
}

srf_engine::msgs::srf_msgs::Mesh MapServerNode::read_mesh(const std::string& ply) {
  constexpr float kBlock = 1.0F;  // m
  std::vector<std::array<float, 3>> points;
  std::vector<std::array<std::uint8_t, 3>> colors;
  srf_engine::PlyMesh mesh;
  if (!ply.empty() && srf_engine::read_ply(ply, points, colors, &mesh) && !mesh.triangles.empty()) {
    logger().info("map_server: 3D map, faces: %zu (filled: %zu) (%s)", mesh.triangles.size(), mesh.filled, ply.c_str());
    return srf_engine::msgs::srf_msgs::make_mesh(points, {}, colors, mesh.triangles, mesh.filled, kBlock, frame_id_.value(), now(), true);
  }
  srf_engine::msgs::srf_msgs::Mesh none;
  none.header = {now(), frame_id_.value()}, none.clear = true;
  return none;
}

srf_engine::msgs::PointCloud2 MapServerNode::read_splats(const std::string& ply) {
  srf_engine::msgs::PointCloud2 cloud;
  cloud.header = {now(), frame_id_.value()};
  if (ply.empty()) return cloud;
  const auto header = read_splats_header(ply);
  if (header && header->count * header->step <= std::numeric_limits<std::uint32_t>::max()) {
    cloud.data.resize(header->count * header->step);
    std::ifstream in(ply, std::ios::binary);
    in.seekg(static_cast<std::streamoff>(header->begin));
    if (in.read(reinterpret_cast<char*>(cloud.data.data()), static_cast<std::streamsize>(cloud.data.size()))) {
      cloud.fields = header->fields, cloud.point_step = header->step;
      cloud.width = static_cast<std::uint32_t>(header->count), cloud.row_step = static_cast<std::uint32_t>(cloud.data.size());
      logger().info("map_server: splats: %zu (%s)", header->count, ply.c_str());
      return cloud;
    }
    cloud.data = {};
  }
  logger().warn("map_server: cannot read the splats: %s", ply.c_str());
  return cloud;
}

void MapServerNode::publish_grid(srf_engine::msgs::OccupancyGrid grid) {
  publish(topic_name_.value(), std::move(grid), srf_engine::QOS_LATCHED);
}

}  // namespace srf_map
