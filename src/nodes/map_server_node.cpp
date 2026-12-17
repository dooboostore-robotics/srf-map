#include "srf_map/nodes/map_server_node.hpp"

#include "srf_map/codecs.hpp"

#include <filesystem>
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
                                                           srf_engine::msgs::rcl_interfaces::ParameterDescriptor{.read_only = true})) {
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
    publish_surface((std::filesystem::path(path).parent_path() / "surface.ply").string());  // 없으면 빈 것 (앞 지도의 3D 가 남지 않게)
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
  logger().info("map_server: unloaded");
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
  publish(loaded_surface_topic_.value(), srf_engine::make_cloud(points, colors, frame_id_.value(), now()), srf_engine::QOS_LATCHED);
}

void MapServerNode::publish_grid(srf_engine::msgs::OccupancyGrid grid) {
  publish(topic_name_.value(), std::move(grid), srf_engine::QOS_LATCHED);
}

}  // namespace srf_map
