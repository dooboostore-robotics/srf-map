#include <atomic>
#include <filesystem>
#include <fstream>
#include <chrono>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "srf_engine/cloud_io.hpp"
#include "srf_engine/time/time.hpp"
#include "srf_engine/context.hpp"
#include "srf_map/map_srv.hpp"
#include "srf_engine/node.hpp"
#include "srf_map/nodes/map_catalog_node.hpp"
#include "srf_map/nodes/map_marker_node.hpp"
#include "srf_map/map_io.hpp"
#include "srf_map/nodes/map_saver_node.hpp"
#include "srf_map/nodes/map_server_node.hpp"
#include "srf_engine/qos.hpp"
#include "srf_engine/util/json.hpp"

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

SRF_TEST(map_catalog_lists_maps_with_ids_as_json) {
  const fs::path directory = temp_dir("catalog_list");
  srf_map::save_map(make_grid(8, 8), (directory / "b" / "map").string());
  srf_map::save_map(make_grid(8, 8), (directory / "a" / "map").string());
  { std::ofstream(directory / "b" / "map.id") << "00000000000000aa\n00000000000000bb\n"; }

  auto time = std::make_shared<srf_engine::SimulatedTimeSource>(1.0);
  srf_engine::Context::Options options;
  options.time_source = time;
  srf_engine::Context context(options);
  srf_map::MapCatalogNode catalog(context, "map_catalog", {{"maps_directory", directory.string()}, {"list_period", 10.0}});
  srf_engine::Node monitor(context, "monitor");
  std::string latest;
  monitor.subscribe<srf_engine::msgs::String>(
      "map_list", [&](const srf_engine::msgs::String& message) { latest = message.data; }, srf_engine::QOS_LATCHED);

  // [{name, origin, id}, ...] 이름순. id 없던 지도 (a) 는 처음 볼 때 정한다 (origin = id)
  const auto list = srf_engine::Json::parse(latest);
  CHECK(list && list->is_array() && list->as_array().size() == 2u);
  if (!list || list->as_array().size() != 2u) return;
  const auto& a = list->as_array()[0];
  const auto& b = list->as_array()[1];
  CHECK_EQ(std::string("a"), a["name"].as_string());
  CHECK(a["id"].as_string().size() == 16u && a["origin"].as_string() == a["id"].as_string());
  CHECK_EQ(std::string("b"), b["name"].as_string());
  CHECK_EQ(std::string("00000000000000aa"), b["origin"].as_string());
  CHECK_EQ(std::string("00000000000000bb"), b["id"].as_string());
  // mesh: surface.ply 에 면이 있나. 저장한 뒤에 면이 더해지면 목록을 다시 낸다
  CHECK(!a["mesh"].as_bool(true) && !b["mesh"].as_bool(true));
  CHECK(srf_engine::write_ply((directory / "a" / "surface.ply").string(), srf_engine::make_cloud({{0, 0, 0}, {1, 0, 0}, {0, 1, 0}}, {}, "map", 0.0), {{{0, 1, 2}}, 1, "0.3"}));
  for (int i = 0; i < 20; ++i) time->advance(0.6), std::this_thread::sleep_for(std::chrono::milliseconds(5));
  const auto again = srf_engine::Json::parse(latest);
  CHECK(again && again->as_array()[0]["mesh"].as_bool(false) && !again->as_array()[1]["mesh"].as_bool(true));
  CHECK(again && again->as_array()[0]["filled"].as_bool(false) && again->as_array()[0]["fill_holes"].as_string() == "0.3" && !again->as_array()[1]["filled"].is_bool());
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

// surface.ply 의 면: 받는 쪽이 있으면 전체 한 장, 불러온 뒤에 파일이 바뀌면 (cartographer 가 뒤에서 면을 더한다) 다시, 면이 없는 지도 · unload 면 비운다
SRF_TEST(map_server_publishes_the_faces_of_the_loaded_map) {
  using srf_engine::msgs::nvblox_msgs::Mesh;
  const fs::path directory = temp_dir("mesh");
  for (const char* name : {"faces", "points"}) srf_map::save_map(make_grid(20, 10), (directory / name / "map").string());
  const auto cloud = srf_engine::make_cloud({{5, 5, 5}, {0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 1, 0}}, {{9, 9, 9}, {1, 2, 3}, {1, 2, 3}, {1, 2, 3}, {1, 2, 3}}, "map", 0.0);
  const auto ply = (directory / "faces" / "surface.ply").string();
  CHECK(srf_engine::write_ply(ply, cloud, {}, 4));
  auto time = std::make_shared<srf_engine::SimulatedTimeSource>(1.0);
  srf_engine::Context::Options options;
  options.time_source = time;
  srf_engine::Context context(options);
  srf_map::MapServerNode server(context, "map_server", {{"maps_directory", directory.string()}});
  std::mutex mutex;
  std::vector<Mesh> got;
  std::size_t cloud_points = 0;
  const auto wait = [&] {
    for (int i = 0; i < 40; ++i) time->advance(0.1), std::this_thread::sleep_for(std::chrono::milliseconds(2));
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    std::lock_guard<std::mutex> lock(mutex);
    return got.size();
  };
  CHECK_EQ(srf_map::LoadMapResponse::RESULT_SUCCESS, server.load("faces/map.yaml").result);
  srf_engine::Node monitor(context, "monitor");
  monitor.subscribe<Mesh>(srf_engine::MAP_MESH_LOADED_TOPIC_NAME, [&](const Mesh& m) { std::lock_guard<std::mutex> lock(mutex); got.push_back(m); }, srf_engine::QOS_KEEP_ALL);
  monitor.subscribe<srf_engine::msgs::PointCloud2>("map_surface_loaded", [&](const srf_engine::msgs::PointCloud2& m) { std::lock_guard<std::mutex> lock(mutex); cloud_points = m.width; }, srf_engine::QOS_LATCHED);
  CHECK_EQ(std::size_t{1}, wait());  // 늦게 붙어도 "면 없음" 을 안다
  CHECK(got.back().clear && got.back().blocks.empty());
  CHECK_EQ(std::size_t{1}, cloud_points);  // 면의 꼭짓점은 점으로 안 나간다
  CHECK(srf_engine::write_ply(ply, cloud, {{{1, 2, 3}, {2, 4, 3}}, 1}, 4));
  fs::last_write_time(ply, fs::last_write_time(ply) + std::chrono::seconds(2));
  CHECK_EQ(std::size_t{2}, wait());
  CHECK_EQ(std::size_t{2}, wait());  // 바뀌지 않으면 다시 읽지 않는다
  std::size_t triangles = 0;
  int seen = 0, filled = 0;
  for (const auto& block : got.back().blocks) {
    triangles += block.triangles.size() / 3;
    for (const auto& c : block.colors) seen += c.a > 0.85F && c.a < 0.95F, filled += c.a > 0.0F && c.a < 0.35F;
  }
  CHECK(got.back().clear && triangles == 2 && seen == 3 && filled == 3);  // 채운 면의 a 에는 구멍의 지름이 실린다 (1.4 m → 0.29)
  CHECK_EQ(srf_map::LoadMapResponse::RESULT_SUCCESS, server.load("points/map.yaml").result);
  CHECK_EQ(std::size_t{3}, wait());
  CHECK(got.back().clear && got.back().blocks.empty());
  // 한 프레임의 상한 (32 MiB) 을 넘는 면: 여러 장으로 다 오고, 나중에 붙은 화면 · resend_mesh 에는 처음부터 다시
  std::vector<std::array<float, 3>> points;
  std::vector<std::array<std::uint32_t, 3>> triangles_big;
  constexpr std::uint32_t kSide = 1300;
  for (std::uint32_t y = 0; y < kSide; ++y)
    for (std::uint32_t x = 0; x < kSide; ++x) {
      points.push_back({0.02F * static_cast<float>(x), 0.02F * static_cast<float>(y), 0.0F});
      const std::uint32_t at = y * kSide + x;
      if (x + 1 < kSide && y + 1 < kSide) triangles_big.push_back({at, at + 1, at + kSide}), triangles_big.push_back({at + 1, at + kSide + 1, at + kSide});
    }
  CHECK(13 * points.size() + 6 * triangles_big.size() > 32U * 1024 * 1024);
  CHECK(srf_engine::write_ply((directory / "points" / "surface.ply").string(), srf_engine::make_cloud(points, std::vector<std::array<std::uint8_t, 3>>(points.size(), {7, 8, 9}), "map", 0.0), {triangles_big, 0}, points.size()));
  const auto whole = [&] {  // 마지막 clear 부터의 삼각형
    (void)wait();
    std::lock_guard<std::mutex> lock(mutex);
    std::size_t sum = 0;
    for (std::size_t i = 0; i < got.size(); ++i) {
      if (got[i].clear) sum = 0;
      std::size_t bytes = 0;
      for (const auto& block : got[i].blocks) sum += block.triangles.size() / 3, bytes += 13 * block.vertices.size() + 2 * block.triangles.size();
      CHECK(bytes < 3U * 1024 * 1024);
      CHECK(i == 0 || got[i].seq == got[i - 1].seq + 1);
    }
    return sum;
  };
  CHECK_EQ(triangles_big.size(), whole());
  const auto count = got.size();
  CHECK((monitor.call_service<srf_engine::msgs::TriggerRequest, srf_engine::msgs::TriggerResponse>("map_server/resend_mesh", {}).success));
  CHECK_EQ(triangles_big.size(), whole());
  CHECK(got.size() > count + 10);
  std::size_t late = 0;
  srf_engine::Node second(context, "late_monitor");
  second.subscribe<Mesh>(srf_engine::MAP_MESH_LOADED_TOPIC_NAME, [&](const Mesh& m) {
    std::lock_guard<std::mutex> lock(mutex);
    for (const auto& block : m.blocks) late += block.triangles.size() / 3;
  }, srf_engine::QOS_KEEP_ALL);
  CHECK_EQ(triangles_big.size(), whole());
  CHECK_EQ(triangles_big.size(), late);
  fs::remove_all(directory);
}

// 끈 동안 불러온 지도는 켜면 바로 나가고, 끌 때 빈 지도 · 빈 3D 를 내지 않는다 (받는 쪽은 그것을 "지도를 내려라" 로 읽는다)
SRF_TEST(map_server_topics_can_be_switched_off) {
  const fs::path directory = temp_dir("switch");
  srf_map::save_map(make_grid(20, 10), (directory / "a" / "map").string());
  srf_map::save_map(make_grid(30, 10), (directory / "b" / "map").string());
  srf_engine::Context context;
  srf_map::MapServerNode server(context, "map_server", {{"maps_directory", directory.string()}});
  srf_engine::Node monitor(context, "monitor");
  std::vector<std::uint32_t> widths;
  int surfaces = 0;
  monitor.subscribe<srf_engine::msgs::OccupancyGrid>("map", [&](const srf_engine::msgs::OccupancyGrid& m) { widths.push_back(m.info.width); }, srf_engine::QOS_LATCHED);
  monitor.subscribe<srf_engine::msgs::PointCloud2>("map_surface_loaded", [&](const srf_engine::msgs::PointCloud2&) { ++surfaces; }, srf_engine::QOS_LATCHED);
  const auto load = [&](const std::string& url) {
    srf_map::LoadMapRequest request;
    request.map_url = url;
    return monitor.call_service<srf_map::LoadMapRequest, srf_map::LoadMapResponse>("map_server/load_map", request).result;
  };
  CHECK_EQ(srf_map::LoadMapResponse::RESULT_SUCCESS, load("a/map.yaml"));
  CHECK(widths == (std::vector<std::uint32_t>{20}) && surfaces == 1);
  for (const char* name : {"enable_map", "enable_map_surface_loaded"}) server.set_parameter(name, false);
  CHECK_EQ(srf_map::LoadMapResponse::RESULT_SUCCESS, load("b/map.yaml"));
  CHECK(widths == (std::vector<std::uint32_t>{20}) && surfaces == 1);
  for (const char* name : {"enable_map", "enable_map_surface_loaded"}) server.set_parameter(name, true);
  CHECK(widths == (std::vector<std::uint32_t>{20, 30}) && surfaces == 2);
  srf_map::MapCatalogNode catalog(context, "map_catalog", {{"maps_directory", directory.string()}});
  srf_map::MapMarkerNode marker(context, "map_marker");
  const auto of_catalog = context.parameters().declared("map_catalog");
  for (const char* name : {"enable_map_list", "enable_map_name", "enable_map_status", "enable_initialpose"}) CHECK(of_catalog.count(name) == 1);
  CHECK(context.parameters().declared("map_marker").count("enable_map_markers") == 1);
  fs::remove_all(directory);
}

// 면을 내는 타이머가 도는 동안 노드를 지운다 (App 이 아니라 도는 Context 안에서): 노드는 멤버를 지우기 전에 콜백을 기다려야 한다. 어기면 ASan 이 잡는다
SRF_TEST(map_server_can_be_destroyed_while_it_sends_a_mesh) {
  srf_engine::Context context;  // inline: 받는 쪽 콜백이 publish_mesh 안에서 돈다
  auto server = std::make_unique<srf_map::MapServerNode>(context, "map_server");
  srf_engine::Node monitor(context, "monitor");
  std::atomic<bool> sending{false};
  monitor.subscribe<srf_engine::msgs::nvblox_msgs::Mesh>(srf_engine::MAP_MESH_LOADED_TOPIC_NAME, [&](const srf_engine::msgs::nvblox_msgs::Mesh&) {
    sending = true;
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }, srf_engine::QOS_KEEP_ALL);
  for (int i = 0; i < 500 && !sending; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
  CHECK(sending);
  server.reset();
}

// 3D 지도를 받는 콜백 (큰 구름을 베낀다) 이 도는 동안 노드를 지운다: 받은 구름을 두 번 지워 앱의 힙이 깨졌다 (2026-12-23). 어기면 ASan 이 잡는다
SRF_TEST(map_saver_can_be_destroyed_while_it_takes_a_surface) {
  srf_engine::Context::Options options;
  options.executor_threads = 1;
  srf_engine::Context context(options);
  auto saver = std::make_unique<srf_map::MapSaverNode>(context, "map_saver");
  context.topics().publish(srf_engine::MAP_SURFACE_TOPIC_NAME, srf_engine::msgs::PointCloud2{}, srf_engine::QOS_SENSOR_DATA);  // 노드가 쥐고 있을 앞의 구름
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  srf_engine::msgs::PointCloud2 cloud;
  cloud.data.assign(std::size_t{64} << 20, 1);
  context.topics().publish(srf_engine::MAP_SURFACE_TOPIC_NAME, std::move(cloud), srf_engine::QOS_SENSOR_DATA);
  std::this_thread::sleep_for(std::chrono::milliseconds(5));  // 콜백이 베끼기 시작할 때까지
  saver.reset();
}
