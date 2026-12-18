#include <filesystem>
#include <memory>
#include <string>

#include "srf_engine/context.hpp"
#include "srf_map/map_srv.hpp"
#include "srf_engine/node.hpp"
#include "srf_map/nodes/map_catalog_node.hpp"
#include "srf_map/map_io.hpp"
#include "srf_map/nodes/map_saver_node.hpp"
#include "srf_map/nodes/map_server_node.hpp"
#include "srf_engine/qos.hpp"

#include "test_framework.hpp"

namespace {

namespace fs = std::filesystem;

srf_engine::msgs::OccupancyGrid make_grid(int width, int height) {
  srf_engine::msgs::OccupancyGrid grid;
  grid.header = srf_engine::msgs::Header{0.0, "map"};
  grid.info.resolution = 0.05;
  grid.info.width = static_cast<std::uint32_t>(width);
  grid.info.height = static_cast<std::uint32_t>(height);
  grid.info.origin.position = {0.0, 0.0, 0.0};
  grid.info.origin.orientation.w = 1.0;
  grid.data.assign(static_cast<std::size_t>(width) * height, 0);
  for (int y = 0; y < height; ++y) {
    grid.data[static_cast<std::size_t>(y) * width + width / 2] = 100;
  }
  return grid;
}

fs::path temp_dir(const std::string& tag) {
  const fs::path path = fs::temp_directory_path() / ("srf_map_nodes_" + tag);
  fs::remove_all(path);
  fs::create_directories(path);
  return path;
}

}  // namespace

SRF_TEST(map_server_thins_a_cloud_too_big_to_send) {
  std::vector<std::array<float, 3>> points;
  std::vector<std::array<std::uint8_t, 3>> colors;
  for (int i = 0; i < 1000; ++i) {
    points.push_back({0.001F * static_cast<float>(i), 0.0F, 0.0F});
    colors.push_back({1, 2, 3});
  }
  srf_map::thin_cloud(points, colors, 1000);
  CHECK_EQ(1000U, points.size());  // 상한 안이면 그대로
  srf_map::thin_cloud(points, colors, 100);
  CHECK(points.size() <= 100U && points.size() > 40U);
  CHECK_EQ(points.size(), colors.size());
}

SRF_TEST(map_server_loads_and_unloads) {
  const fs::path directory = temp_dir("server");
  const srf_engine::msgs::OccupancyGrid grid = make_grid(20, 10);
  srf_map::save_map(grid, (directory / "src" / "map").string());

  srf_engine::Context context;
  srf_map::MapServerNode server(context, "map_server",
                                 {{"maps_directory", directory.string()},
                                  {"topic_name", std::string("map")},
                                  {"frame_id", std::string("map")}});
  srf_engine::Node monitor(context, "monitor");
  srf_engine::msgs::OccupancyGrid latest;
  monitor.subscribe<srf_engine::msgs::OccupancyGrid>(
      "map", [&](const srf_engine::msgs::OccupancyGrid& message) { latest = message; },
      srf_engine::QOS_LATCHED);

  srf_map::LoadMapRequest request;
  request.map_url = "src/map.yaml";
  const auto response =
      monitor.call_service<srf_map::LoadMapRequest, srf_map::LoadMapResponse>(
          "map_server/load_map", request);
  CHECK_EQ(srf_map::LoadMapResponse::RESULT_SUCCESS, response.result);
  CHECK_EQ(20u, latest.info.width);
  CHECK_EQ(10u, latest.info.height);

  monitor.call_service<srf_engine::msgs::Empty, srf_engine::msgs::Empty>("map_server/unload_map",
                                                              srf_engine::msgs::Empty{});
  CHECK_EQ(0u, latest.info.width);
  fs::remove_all(directory);
}

SRF_TEST(map_catalog_loads_map_by_name) {
  const fs::path directory = temp_dir("catalog");
  const srf_engine::msgs::OccupancyGrid grid = make_grid(20, 10);
  srf_map::save_map(grid, (directory / "src" / "map").string());

  srf_engine::Context context;
  srf_map::MapServerNode server(context, "map_server",
                                 {{"maps_directory", directory.string()},
                                  {"topic_name", std::string("map")},
                                  {"frame_id", std::string("map")}});
  srf_map::MapCatalogNode catalog(context, "map_catalog",
                                   {{"maps_directory", directory.string()},
                                    {"map_frame", std::string("map")},
                                    {"map_server", std::string("map_server")},
                                    {"map_saver", std::string("map_saver")},
                                    {"list_period", 10.0}});
  srf_engine::Node monitor(context, "monitor");
  srf_engine::msgs::OccupancyGrid latest;
  monitor.subscribe<srf_engine::msgs::OccupancyGrid>(
      "map", [&](const srf_engine::msgs::OccupancyGrid& message) { latest = message; },
      srf_engine::QOS_LATCHED);

  // MapCatalogNode는 서비스로 이름을 받고, map_server에는 <이름>/map.yaml로 넘겨야 한다.
  const auto loaded = monitor.call_service<srf_map::LoadMapRequest,
                                           srf_map::LoadMapResponse>(
      "map_catalog/load_map", srf_map::LoadMapRequest{"src"});
  CHECK_EQ(srf_map::LoadMapResponse::RESULT_SUCCESS, loaded.result);
  CHECK_EQ(20u, latest.info.width);
  CHECK_EQ(10u, latest.info.height);
  fs::remove_all(directory);
}

SRF_TEST(map_catalog_clears_map_name_on_unload) {
  const fs::path directory = temp_dir("catalog_unload");
  const srf_engine::msgs::OccupancyGrid grid = make_grid(20, 10);
  srf_map::save_map(grid, (directory / "src" / "map").string());

  srf_engine::Context context;
  srf_map::MapServerNode server(context, "map_server",
                                 {{"maps_directory", directory.string()},
                                  {"topic_name", std::string("map")},
                                  {"frame_id", std::string("map")}});
  srf_map::MapCatalogNode catalog(context, "map_catalog",
                                   {{"maps_directory", directory.string()},
                                    {"map_frame", std::string("map")},
                                    {"map_server", std::string("map_server")},
                                    {"map_saver", std::string("map_saver")},
                                    {"list_period", 10.0}});
  srf_engine::Node monitor(context, "monitor");
  srf_engine::msgs::String latest;
  monitor.subscribe<srf_engine::msgs::String>(
      "map_name", [&](const srf_engine::msgs::String& message) { latest = message; },
      srf_engine::QOS_LATCHED);

  const auto loaded = monitor.call_service<srf_map::LoadMapRequest,
                                           srf_map::LoadMapResponse>(
      "map_catalog/load_map", srf_map::LoadMapRequest{"src"});
  CHECK_EQ(srf_map::LoadMapResponse::RESULT_SUCCESS, loaded.result);
  CHECK_EQ(std::string("src"), latest.data);
  // unload 뒤에는 웹/Qt가 옛 지도 이름을 계속 보여주지 않도록 map_name을 비워 발행해야 한다.
  monitor.call_service<srf_engine::msgs::Empty, srf_engine::msgs::Empty>(
      "map_catalog/unload_map", srf_engine::msgs::Empty{});
  CHECK(latest.data.empty());
  fs::remove_all(directory);
}

SRF_TEST(map_saver_saves_latched_map) {
  const fs::path directory = temp_dir("saver");
  srf_engine::Context context;
  srf_map::MapSaverNode saver(context, "map_saver", {{"maps_directory", directory.string()}});
  srf_engine::Node source(context, "source");
  source.publish("map", make_grid(16, 12), srf_engine::QOS_LATCHED);

  srf_map::SaveMapRequest request;
  request.map_url = "saved/map";
  request.map_topic = "map";
  const auto response =
      source.call_service<srf_map::SaveMapRequest, srf_map::SaveMapResponse>(
          "map_saver/save_map", request);
  CHECK(response.result);
  CHECK(fs::exists(directory / "saved" / "map.yaml"));
  CHECK(fs::exists(directory / "saved" / "map.pgm"));
  const auto loaded = srf_map::load_map((directory / "saved" / "map.yaml").string());
  CHECK_EQ(16u, loaded.info.width);
  CHECK_EQ(12u, loaded.info.height);
  fs::remove_all(directory);
}

SRF_TEST(map_catalog_mapping_clears_loaded_map) {
  const fs::path directory = temp_dir("catalog_mapping");
  const srf_engine::msgs::OccupancyGrid grid = make_grid(20, 10);
  srf_map::save_map(grid, (directory / "src" / "map").string());

  srf_engine::Context context;
  srf_engine::Node cartographer(context, "cartographer_node");
  (void)cartographer.declare_parameter<std::string>("mode", std::string("idle"));
  srf_map::MapServerNode server(context, "map_server",
                                 {{"maps_directory", directory.string()},
                                  {"topic_name", std::string("map")},
                                  {"frame_id", std::string("map")}});
  srf_map::MapCatalogNode catalog(context, "map_catalog",
                                   {{"maps_directory", directory.string()},
                                    {"map_frame", std::string("map")},
                                    {"map_server", std::string("map_server")},
                                    {"map_saver", std::string("map_saver")},
                                    {"list_period", 10.0}});
  srf_engine::Node monitor(context, "monitor");
  srf_engine::msgs::OccupancyGrid latest;
  srf_engine::msgs::String latest_name;
  monitor.subscribe<srf_engine::msgs::OccupancyGrid>(
      "map", [&](const srf_engine::msgs::OccupancyGrid& message) { latest = message; },
      srf_engine::QOS_LATCHED);
  monitor.subscribe<srf_engine::msgs::String>(
      "map_name", [&](const srf_engine::msgs::String& message) { latest_name = message; },
      srf_engine::QOS_LATCHED);

  const auto loaded = monitor.call_service<srf_map::LoadMapRequest,
                                           srf_map::LoadMapResponse>(
      "map_catalog/load_map", srf_map::LoadMapRequest{"src"});
  CHECK_EQ(srf_map::LoadMapResponse::RESULT_SUCCESS, loaded.result);
  CHECK_EQ(20u, latest.info.width);
  CHECK_EQ(std::string("src"), latest_name.data);

  // localization에서 mapping으로 새로 시작하면 옛 지도/이름이 남으면 안 된다.
  const auto switched = monitor.call_service<srf_engine::msgs::String, srf_engine::msgs::Bool>(
      "map_catalog/set_slam_mode", srf_engine::msgs::String{"mapping"});
  CHECK(switched.data);
  CHECK(catalog.loaded_name().empty());
  CHECK(latest_name.data.empty());
  CHECK_EQ(0u, latest.info.width);
  fs::remove_all(directory);
}

SRF_TEST(map_catalog_switches_cartographer_mode_parameter) {
  const fs::path directory = temp_dir("mode");
  srf_engine::Context context;
  srf_engine::Node cartographer(context, "cartographer_node");
  auto mode = cartographer.declare_parameter<std::string>(
      "mode", std::string("idle"),
      [](const std::string& value) {
        return value == "idle" || value == "mapping" || value == "localization";
      });
  srf_engine::Node monitor(context, "monitor");
  srf_map::MapCatalogNode catalog(context, "map_catalog",
                                   {{"maps_directory", directory.string()}});
  const auto response =
      monitor.call_service<srf_engine::msgs::String, srf_engine::msgs::Bool>(
          "map_catalog/set_slam_mode", srf_engine::msgs::String{"mapping"});
  CHECK(response.data);
  CHECK_EQ(std::string("mapping"), mode.value());
  fs::remove_all(directory);
}
