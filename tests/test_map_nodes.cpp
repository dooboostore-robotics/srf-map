#include <sys/resource.h>
#include <unistd.h>

#include <atomic>
#include <csignal>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <chrono>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "srf_engine/cloud_io.hpp"
#include "srf_engine/time/simulated_time_source.hpp"
#include "srf_engine/context.hpp"
#include "srf_map/map_srv.hpp"
#include "srf_engine/node.hpp"
#include "srf_map/nodes/map_catalog_node.hpp"
#include "srf_map/nodes/map_marker_node.hpp"
#include "srf_map/map_io.hpp"
#include "srf_map/splats_ply.hpp"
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
  const fs::path path = fs::temp_directory_path() / ("srf_map_nodes_" + std::to_string(getpid()) + "_" + tag);
  fs::remove_all(path);
  fs::create_directories(path);
  return path;
}

}  // namespace

namespace {
// 만든 스플랫 (차수 1): 칸 값 = 스플랫 번호 × 100 + 칸 번호
void write_test_splats(const fs::path& path, std::size_t count) {
  std::vector<std::string> names{"x", "y", "z", "nx", "ny", "nz", "f_dc_0", "f_dc_1", "f_dc_2"};
  for (int i = 0; i < 9; ++i) names.push_back("f_rest_" + std::to_string(i));
  for (const char* name : {"opacity", "scale_0", "scale_1", "scale_2", "rot_0", "rot_1", "rot_2", "rot_3"}) names.emplace_back(name);
  std::ofstream out(path, std::ios::binary);
  out << "ply\nformat binary_little_endian 1.0\nelement vertex " << count << "\n";
  for (const auto& name : names) out << "property float " << name << "\n";
  out << "end_header\n";
  std::vector<float> row(names.size());
  for (std::size_t i = 0; i < count; ++i) {
    for (std::size_t k = 0; k < row.size(); ++k) row[k] = static_cast<float>(i * 100 + k);
    out.write(reinterpret_cast<const char*>(row.data()), static_cast<std::streamsize>(row.size() * 4));
  }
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
  CHECK_EQ(std::int64_t{0}, again->as_array()[0]["splats"].as_int(-1));
  write_test_splats(directory / "a" / "splats.ply", 3);
  for (int i = 0; i < 20; ++i) time->advance(0.6), std::this_thread::sleep_for(std::chrono::milliseconds(5));
  CHECK_EQ(std::int64_t{3}, srf_engine::Json::parse(latest)->as_array()[0]["splats"].as_int(-1));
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
  using srf_engine::msgs::srf_msgs::Mesh;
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
    std::this_thread::sleep_for(std::chrono::milliseconds(400));  // 앱의 시계는 멈춰 있다 (녹화 재생이 끝난 앱): 그래도 온다
    std::lock_guard<std::mutex> lock(mutex);
    return got.size();
  };
  CHECK_EQ(srf_map::LoadMapResponse::RESULT_SUCCESS, server.load("faces/map.yaml").result);
  srf_engine::Node monitor(context, "monitor");
  monitor.subscribe<Mesh>(srf_engine::MAP_MESH_LOADED_TOPIC_NAME, [&](const Mesh& m) { std::lock_guard<std::mutex> lock(mutex); got.push_back(m); }, srf_engine::QOS_LATCHED);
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
    for (const auto& c : block.colors) seen += c.a > 0.85F && c.a < 0.95F, filled += c.a > 0.35F && c.a < 0.45F;
  }
  CHECK(got.back().clear && triangles == 2 && seen == 3 && filled == 3);
  CHECK_EQ(srf_map::LoadMapResponse::RESULT_SUCCESS, server.load("points/map.yaml").result);
  CHECK_EQ(std::size_t{3}, wait());
  CHECK(got.back().clear && got.back().blocks.empty());
  // 한 프레임의 상한 (32 MiB) 을 넘는 면도 메시지 하나. 나중에 붙은 화면은 저만 한 번 받는다 (앞의 화면에는 더 안 간다)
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
  CHECK(srf_engine::write_ply((directory / "big.ply").string(), srf_engine::make_cloud(points, std::vector<std::array<std::uint8_t, 3>>(points.size(), {7, 8, 9}), "map", 0.0), {triangles_big, 0}, points.size()));
  fs::rename(directory / "big.ply", directory / "points" / "surface.ply");  // 쓰는 중인 파일을 읽지 않게 (cartographer 도 이름을 바꿔 넣는다)
  const auto count = [](const Mesh& mesh) {
    std::size_t sum = 0;
    for (const auto& block : mesh.blocks) sum += block.triangles.size() / 3;
    return sum;
  };
  for (int i = 0; i < 25 && wait() < 4; ++i) {}
  CHECK_EQ(std::size_t{4}, wait());
  CHECK(got.back().clear && count(got.back()) == triangles_big.size());
  std::vector<std::size_t> late;
  srf_engine::Node second(context, "late_monitor");
  second.subscribe<Mesh>(srf_engine::MAP_MESH_LOADED_TOPIC_NAME, [&](const Mesh& m) { std::lock_guard<std::mutex> lock(mutex); late.push_back(count(m)); }, srf_engine::QOS_LATCHED);
  const auto late_count = [&] { std::lock_guard<std::mutex> lock(mutex); return late.size(); };
  for (int i = 0; i < 25 && late_count() < 1; ++i) wait();
  CHECK_EQ(std::size_t{4}, wait());
  CHECK(late == std::vector<std::size_t>{triangles_big.size()});
  server.unload();
  CHECK_EQ(std::size_t{5}, wait());
  CHECK(got.back().clear && got.back().blocks.empty() && late.size() == 2 && late[1] == 0);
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
  srf_engine::Context context;  // inline: 받는 쪽 콜백이 내는 타이머 안에서 돈다
  auto server = std::make_unique<srf_map::MapServerNode>(context, "map_server");
  srf_engine::Node monitor(context, "monitor");
  std::atomic<bool> sending{false};
  monitor.subscribe<srf_engine::msgs::srf_msgs::Mesh>(srf_engine::MAP_MESH_LOADED_TOPIC_NAME, [&](const srf_engine::msgs::srf_msgs::Mesh&) {
    sending = true;
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }, srf_engine::QOS_LATCHED);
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

// splats.ply: 받는 쪽이 없으면 안 읽고, 붙으면 메시지 하나로 한 비트도 안 바뀌게. 늦게 온 쪽은 저만 · 파일이 바뀜 · 아무도 없을 때 바꾼 지도 · 스플랫이 없는 지도 · 끄기
SRF_TEST(map_server_publishes_the_splats_of_the_loaded_map) {
  using srf_engine::msgs::PointCloud2;
  const fs::path directory = temp_dir("splats");
  for (const char* name : {"with", "without"}) srf_map::save_map(make_grid(20, 10), (directory / name / "map").string());
  constexpr std::size_t kCount = 50000;
  write_test_splats(directory / "with" / "splats.ply", kCount);
  const auto header = srf_map::read_splats_header((directory / "with" / "splats.ply").string());
  CHECK(header && header->count == kCount && header->step == 104 && header->fields[17].name == "f_rest_8");
  fs::copy_file(directory / "with" / "splats.ply", directory / "cut.ply");
  fs::resize_file(directory / "cut.ply", fs::file_size(directory / "cut.ply") - 1);
  CHECK(!srf_map::read_splats_header((directory / "cut.ply").string()));
  CHECK(!srf_map::read_splats_header((directory / "none.ply").string()));
  CHECK(srf_engine::write_ply((directory / "cloud.ply").string(), srf_engine::make_cloud({{1, 2, 3}}, {}, "map", 0.0)));
  CHECK(!srf_map::read_splats_header((directory / "cloud.ply").string()));
  auto time = std::make_shared<srf_engine::SimulatedTimeSource>(1.0);
  srf_engine::Context::Options options;
  options.time_source = time;
  srf_engine::Context context(options);
  srf_map::MapServerNode server(context, "map_server", {{"maps_directory", directory.string()}});
  std::mutex mutex;
  std::vector<PointCloud2> got;
  const auto wait = [&] {
    std::this_thread::sleep_for(std::chrono::milliseconds(350));  // 앱의 시계는 멈춰 있다 (녹화 재생이 끝난 앱): 그래도 온다
    std::lock_guard<std::mutex> lock(mutex);
    return std::exchange(got, {});
  };
  const auto whole = [&](const std::vector<PointCloud2>& parts, std::size_t count) {
    std::size_t row = 0;
    for (const auto& part : parts) {
      if (part.header.stamp != parts[0].header.stamp || part.header.frame_id != "map" || part.point_step != 104) return false;
      std::vector<float> values(part.data.size() / 4);
      std::memcpy(values.data(), part.data.data(), part.data.size());
      for (std::size_t i = 0; i < part.width; ++i, ++row)
        for (std::size_t k = 0; k < 26; ++k)
          if (values[i * 26 + k] != static_cast<float>(row * 100 + k)) return false;
    }
    return row == count;
  };
  CHECK_EQ(srf_map::LoadMapResponse::RESULT_SUCCESS, server.load("with/map.yaml").result);
  CHECK(wait().empty());
  srf_engine::Node monitor(context, "monitor");
  const auto take = [&](const PointCloud2& m) { std::lock_guard<std::mutex> lock(mutex); got.push_back(m); };
  auto subscription = monitor.subscribe<PointCloud2>(srf_engine::MAP_SPLATS_LOADED_TOPIC_NAME, take, srf_engine::QOS_LATCHED);
  const auto first = wait();
  CHECK(first.size() == 1 && whole(first, kCount));
  CHECK(wait().empty());
  srf_engine::Node second(context, "second");
  auto late = second.subscribe<PointCloud2>(srf_engine::MAP_SPLATS_LOADED_TOPIC_NAME, take, srf_engine::QOS_LATCHED);
  CHECK(whole(wait(), kCount));  // 한 번 = 늦게 온 쪽에만
  // 아무도 안 볼 때 지도를 바꾸면 앞의 것을 놓고, 다음에 온 쪽이 새 것을 받는다
  late.cancel(), subscription.cancel();
  CHECK_EQ(srf_map::LoadMapResponse::RESULT_SUCCESS, server.load("with/map.yaml").result);
  CHECK(wait().empty());
  subscription = monitor.subscribe<PointCloud2>(srf_engine::MAP_SPLATS_LOADED_TOPIC_NAME, take, srf_engine::QOS_LATCHED);
  const auto back = wait();
  CHECK(back.size() == 2 && back[0].width == 0 && whole({back[1]}, kCount));
  const auto written = fs::last_write_time(directory / "with" / "splats.ply");
  write_test_splats(directory / "with" / "splats.ply", 7);
  fs::last_write_time(directory / "with" / "splats.ply", written + std::chrono::seconds(2));
  CHECK(whole(wait(), 7));
  CHECK_EQ(srf_map::LoadMapResponse::RESULT_SUCCESS, server.load("without/map.yaml").result);
  const auto none = wait();
  CHECK(none.size() == 1 && none[0].width == 0);
  server.set_parameter("enable_map_splats_loaded", false);
  CHECK_EQ(srf_map::LoadMapResponse::RESULT_SUCCESS, server.load("with/map.yaml").result);
  CHECK(wait().empty());
  server.set_parameter("enable_map_splats_loaded", true);
  CHECK(whole(wait(), 7));
  fs::remove_all(directory);
}

// 다른 App 의 첫 구독자 둘이 거의 동시에 와도 (읽고 싸는 중에 하나가 더 온다) 저마다 정확히 한 번
SRF_TEST(map_server_first_two_viewers_at_once_get_the_splats_once_each) {
  const fs::path directory = temp_dir("splats_two");
  srf_map::save_map(make_grid(4, 3), (directory / "map").string());
  constexpr std::size_t kCount = 60000;  // 6 MB
  write_test_splats(directory / "splats.ply", kCount);
  const std::string secret = srf_engine::net::new_secret_key(), open = srf_engine::net::public_key_of(secret);
  for (const bool keyed : {false, true}) {
    for (int delay = 0; delay < 100; delay += 9) {
      srf_engine::Context::Options options;
      options.network.name = "robot", options.network.host = "127.0.0.1", options.network.port = 0, options.network.announce = false, options.network.secret_key = secret;
      options.network.security = keyed;
      if (keyed) options.network.add_client("/viewer.*/", open);
      srf_engine::Context robot(options);
      srf_map::MapServerNode server(robot, "map_server", {{"maps_directory", directory.string()}, {"yaml_filename", std::string("map.yaml")}});
      std::atomic<int> got[2] = {0, 0}, bad{0};
      std::vector<std::unique_ptr<srf_engine::Context>> viewers;
      for (int i = 0; i < 2; ++i) {
        srf_engine::Context::Options viewer;
        viewer.network.name = "viewer" + std::to_string(i), viewer.network.security = keyed, viewer.network.trust_known_apps = true, viewer.network.secret_key = secret;
        viewer.network.add_server("127.0.0.1", robot.peer_network()->port(), keyed ? open : "");
        viewers.push_back(std::make_unique<srf_engine::Context>(viewer));
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(100));  // 둘 다 붙은 뒤
      for (int i = 0; i < 2; ++i) {
        viewers[static_cast<std::size_t>(i)]->topics().subscribe<srf_engine::msgs::PointCloud2>(srf_engine::MAP_SPLATS_LOADED_TOPIC_NAME, [&got, &bad, i](const srf_engine::msgs::PointCloud2& m) { ++got[i], bad += m.width != kCount; }, srf_engine::QOS_LATCHED);
        if (i == 0) std::this_thread::sleep_for(std::chrono::milliseconds(delay));
      }
      for (int i = 0; i < 1000 && (got[0] == 0 || got[1] == 0); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(5));
      std::this_thread::sleep_for(std::chrono::milliseconds(150));
      CHECK_EQ(1, got[0].load());
      CHECK_EQ(1, got[1].load());
      CHECK_EQ(0, bad.load());
      viewers.clear();
    }
  }
  fs::remove_all(directory);
}

// 두 노드가 map 을 낸다 (map_server 와 cartographer): 마지막에 낸 것을 적는다. 다른 노드들의 콜백이 실행기를 채우고 있어도
SRF_TEST(map_saver_saves_the_newest_map_of_two_nodes) {
  const fs::path directory = temp_dir("saver_newest");
  srf_map::save_map(make_grid(30, 20), (directory / "stored").string());
  srf_engine::Context::Options options;
  options.executor_threads = 2;
  srf_engine::Context context(options);
  std::vector<std::unique_ptr<srf_engine::Node>> busy;
  for (int i = 0; i < 6; ++i) {
    busy.push_back(std::make_unique<srf_engine::Node>(context, "busy" + std::to_string(i)));
    busy.back()->subscribe<srf_engine::msgs::String>("work", [](const srf_engine::msgs::String&) { std::this_thread::sleep_for(std::chrono::milliseconds(2)); });
  }
  srf_map::MapServerNode server(context, "map_server", {{"maps_directory", directory.string()}});
  srf_map::MapSaverNode saver(context, "map_saver", {{"maps_directory", directory.string()}});
  srf_engine::Node slam(context, "cartographer_node");
  const auto saved = [&] {
    for (int i = 0; i < 20; ++i) slam.publish("work", srf_engine::msgs::String{"x"});
    srf_map::SaveMapRequest request;
    request.map_url = "saved";
    if (!saver.save(request).result) return 0U;
    return srf_map::load_map((directory / "saved.yaml").string()).info.width;
  };
  for (int i = 0; i < 10; ++i) {
    (void)slam.call_service<srf_engine::msgs::Empty, srf_engine::msgs::Empty>("map_server/unload_map", srf_engine::msgs::Empty{});  // 빈 지도, 그 뒤 새로 만든 지도
    slam.publish("map", make_grid(16, 12), srf_engine::QOS_LATCHED);
    CHECK_EQ(16u, saved());
    CHECK_EQ(srf_map::LoadMapResponse::RESULT_SUCCESS, server.load("stored.yaml").result);  // 만들던 지도 뒤에 저장된 지도를 불러왔다
    CHECK_EQ(30u, saved());
  }
  fs::remove_all(directory);
}

// 디스크가 찼다 (파일 크기를 막는다): 같은 이름의 앞 지도와 마커가 바이트까지 남고, 저장은 실패라고 답한다
SRF_TEST(a_full_disk_keeps_the_map_saved_before) {
  const fs::path directory = temp_dir("saver_full_disk");
  const std::string markers_file = (directory / "room" / "markers.yaml").string();
  srf_engine::Context context;
  srf_map::MapSaverNode saver(context, "map_saver", {{"maps_directory", directory.string()}});
  srf_engine::Node slam(context, "cartographer_node");
  const auto save = [&](int width, int height) {
    slam.publish("map", make_grid(width, height), srf_engine::QOS_LATCHED);
    srf_map::SaveMapRequest request;
    request.map_url = "room/map";
    return saver.save(request).result;
  };
  const auto files = [&] {
    std::map<std::string, std::string> all;
    for (const auto& entry : fs::directory_iterator(directory / "room")) {
      std::ifstream in(entry.path(), std::ios::binary);
      all[entry.path().filename().string()] = std::string(std::istreambuf_iterator<char>(in), {});
    }
    return all;
  };
  const auto full_disk = [](const std::function<bool()>& run) {
    std::fflush(nullptr);  // 시험의 출력도 파일이면 막힌다
    struct rlimit before{};
    ::getrlimit(RLIMIT_FSIZE, &before);
    const auto handler = std::signal(SIGXFSZ, SIG_IGN);
    const struct rlimit limit{100, before.rlim_max};
    ::setrlimit(RLIMIT_FSIZE, &limit);
    const bool done = run();
    ::setrlimit(RLIMIT_FSIZE, &before);
    std::signal(SIGXFSZ, handler);
    return done;
  };
  srf_engine::msgs::MapMarkers markers;
  markers.markers.push_back({});
  markers.markers.back().name = "dock";
  CHECK(save(30, 20));
  srf_map::save_markers(markers, markers_file);
  const auto before = files();
  CHECK_EQ(static_cast<std::size_t>(3), before.size());

  CHECK(!full_disk([&] { return save(40, 30); }));  // map.pgm 부터 못 쓴다
  CHECK(files() == before);
  CHECK(!full_disk([&] { return save(3, 2); }));  // map.pgm 은 다 썼고 map.yaml 을 못 쓴다
  CHECK(files() == before);
  markers.markers.back().name = std::string(200, 'x');
  CHECK(!full_disk([&] {
    try {
      srf_map::save_markers(markers, markers_file);
      return true;
    } catch (const std::exception&) {
      return false;
    }
  }));
  CHECK(files() == before);

  CHECK(save(40, 30));  // 자리가 나면 그대로 저장된다
  CHECK_EQ(40u, srf_map::load_map((directory / "room" / "map.yaml").string()).info.width);
  CHECK_EQ(static_cast<std::size_t>(3), files().size());
  fs::remove_all(directory);
}

// cartographer 를 PC 의 App 에서 돌리는 로봇 (SRF_RECYCLING_WS_SLAM_REMOTE=1): map_server · map_saver 만 로봇에 있다. 다른 App 이 냈어도 가장 새것을 적는다
SRF_TEST(map_saver_saves_the_map_that_another_app_makes) {
  const fs::path directory = temp_dir("saver_remote_slam");
  srf_map::save_map(make_grid(30, 20), (directory / "stored").string());
  srf_engine::Context::Options options;
  options.network.name = "robot", options.network.host = "127.0.0.1", options.network.port = 0, options.network.announce = false, options.network.security = false;
  srf_engine::Context robot(options);
  srf_map::MapServerNode server(robot, "map_server", {{"maps_directory", directory.string()}});
  srf_map::MapSaverNode saver(robot, "map_saver", {{"maps_directory", directory.string()}});
  srf_engine::Context::Options client;
  client.network.name = "pc", client.network.security = false;
  client.network.add_server("127.0.0.1", robot.peer_network()->port());
  srf_engine::Context pc(client);
  srf_engine::Node slam(pc, "cartographer_node");
  std::atomic<std::uint32_t> width{0};
  robot.topics().subscribe<srf_engine::msgs::OccupancyGrid>("map", [&](const srf_engine::msgs::OccupancyGrid& m) { width = m.info.width; }, srf_engine::QOS_LATCHED);
  const auto saved_when = [&](std::uint32_t arrived) {
    for (int i = 0; i < 1000 && width != arrived; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    srf_map::SaveMapRequest request;
    request.map_url = "saved";
    return saver.save(request).result ? srf_map::load_map((directory / "saved.yaml").string()).info.width : 0U;
  };
  CHECK_EQ(srf_map::LoadMapResponse::RESULT_SUCCESS, server.load("stored.yaml").result);
  slam.publish("map", make_grid(16, 12), srf_engine::QOS_LATCHED);  // 로봇이 지난 지도를 되살린 뒤 PC 가 새로 만든다
  CHECK_EQ(16u, saved_when(16));
  CHECK_EQ(srf_map::LoadMapResponse::RESULT_SUCCESS, server.load("stored.yaml").result);
  CHECK_EQ(30u, saved_when(30));
  fs::remove_all(directory);
}

// 스플랫 저장: 이 저장의 면이 들어온 뒤에 부르고, 답은 기다리지 않는다. 안 되면 까닭이 진단에. 앞 지도의 스플랫은 옆에 남지 않는다
SRF_TEST(map_saver_asks_for_the_splats) {
  const fs::path directory = temp_dir("save_splats"), room = directory / "room", splats = room / "splats.ply";
  srf_engine::Context context;
  srf_engine::Node world(context, "world");
  world.publish("map", make_grid(20, 10), srf_engine::QOS_LATCHED);
  std::atomic<int> count{5}, delay_ms{0}, calls{0};
  std::atomic<bool> faces{false};
  auto service = world.create_service<srf_engine::msgs::String, srf_engine::msgs::Bool>("gaussian_splatting/save", [&](const srf_engine::msgs::String& path) {
    ++calls, faces = srf_engine::ply_has_faces((fs::path(path.data).parent_path() / "surface.ply").string());
    const int n = count;
    std::this_thread::sleep_for(std::chrono::milliseconds(delay_ms));
    if (n == 0) return srf_engine::msgs::Bool{false};
    write_test_splats(path.data, static_cast<std::size_t>(n));
    return srf_engine::msgs::Bool{true};
  });
  std::mutex mutex;
  srf_engine::msgs::DiagnosticStatus status;
  world.subscribe<srf_engine::msgs::DiagnosticArray>(srf_engine::DIAGNOSTICS_TOPIC_NAME, [&](const srf_engine::msgs::DiagnosticArray& m) {
    std::lock_guard<std::mutex> lock(mutex);
    for (const auto& s : m.status) if (s.name == "map_saver: save splats") status = s;
  });
  const auto told = [&](std::uint8_t level, const std::string& text) {
    for (int i = 0; i < 300; ++i) {
      {
        std::lock_guard<std::mutex> lock(mutex);
        if (status.level == level && status.message.find(text) != std::string::npos) return true;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
  };
  const auto becomes = [&](std::size_t want) {
    for (int i = 0; i < 400; ++i, std::this_thread::sleep_for(std::chrono::milliseconds(10)))
      if (const auto header = srf_map::read_splats_header(splats.string()); header && header->count == want) return true;
    return false;
  };
  const auto add_faces = [&] { CHECK(srf_engine::write_ply((room / "surface.ply").string(), srf_engine::make_cloud({{0, 0, 0}, {1, 0, 0}, {0, 1, 0}}, {}, "map", 0.0), {{{0, 1, 2}}, 1, "full"})); };
  const auto leftover = [&] {
    for (const auto& entry : fs::directory_iterator(room)) if (entry.path().filename().string().starts_with("splats.saving")) return true;
    return false;
  };
  srf_map::SaveMapRequest request;
  request.map_url = "room/map";
  {
    srf_map::MapSaverNode saver(context, "map_saver", {{"maps_directory", directory.string()}, {"splats_save_service", "gaussian_splatting/save"}});
    fs::create_directories(room);
    add_faces();  // 앞 지도의 면: 이것을 보고 부르면 안 된다
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    const auto first = saver.save(request);
    CHECK(first.result && first.message.find("in the background") != std::string::npos);
    std::this_thread::sleep_for(std::chrono::milliseconds(700));
    CHECK(calls == 0 && told(1, "being written"));
    add_faces();
    CHECK(becomes(5) && faces && told(0, "saved"));
    // 기다리는 사이 같은 이름으로 다시 저장하면 앞의 것은 부르지 않는다. 앞 지도의 스플랫은 치운다
    CHECK(saver.save(request).result && !fs::exists(splats) && fs::exists(room / "splats.ply.bak"));
    count = 6;
    CHECK(saver.save(request).result);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    add_faces();
    CHECK(becomes(6) && calls == 2 && !fs::exists(room / "splats.ply.bak"));
    // 적는 사이 다시 저장하면 늦게 온 앞의 것은 버린다. 면을 안 만드는 앱 (splats_save_wait 안에 재료가 없다) 이면 그냥 부른다
    saver.set_parameter("splats_save_wait", 0.2);
    count = 7, delay_ms = 1500;
    CHECK(saver.save(request).result);
    std::this_thread::sleep_for(std::chrono::milliseconds(1000));
    CHECK(calls == 3);
    count = 0, delay_ms = 0;
    CHECK(saver.save(request).result);
    CHECK(told(1, "gaussian_splatting/save") && calls == 4 && !fs::exists(splats) && !leftover());
    count = 8;
    CHECK(saver.save(request).result && becomes(8));
    saver.set_parameter("splats_save_wait", 30.0);
    CHECK(saver.save(request).result);  // 기다리는 중에 노드를 지운다: 바로 끝난다
  }
  srf_map::MapSaverNode plain(context, "plain_saver", {{"maps_directory", directory.string()}});
  write_test_splats(splats, 3);
  const auto quiet = plain.save(request);
  CHECK(quiet.result && quiet.message.empty() && !fs::exists(splats) && fs::exists(room / "splats.ply.bak"));
  srf_map::MapSaverNode nobody(context, "lonely_saver", {{"maps_directory", directory.string()}, {"splats_save_service", "nobody/save"}});
  const auto lonely = nobody.save(request);
  CHECK(lonely.result && lonely.message.find("nobody/save") != std::string::npos);
  {  // 스플랫 노드가 다른 앱에 있고 rpc_timeout_sec 보다 오래 걸린다: 답은 놓쳐도 다 적힌 파일은 받는다
    count = 9, delay_ms = 1500;
    srf_engine::Context::Options robot, other;
    robot.network.security = other.network.security = false;
    robot.network.host = "127.0.0.1", robot.network.port = 0, robot.network.announce = false;
    srf_engine::Context far(robot);
    auto slow = far.services().create_service<srf_engine::msgs::String, srf_engine::msgs::Bool>("far/save", [&](const srf_engine::msgs::String& path) {
      std::this_thread::sleep_for(std::chrono::milliseconds(delay_ms));
      write_test_splats(path.data, static_cast<std::size_t>(count));
      return srf_engine::msgs::Bool{true};
    });
    other.network.servers = {"127.0.0.1:" + std::to_string(far.peer_network()->port())}, other.network.announce = false, other.network.rpc_timeout_sec = 0.3;
    other.time_source = std::make_shared<srf_engine::SimulatedTimeSource>(5.0);  // 녹화 재생이 끝난 앱처럼 시계가 멈춰 있다: 타이머가 안 돌아도 결과는 진단에 나온다
    srf_engine::Context here(other);
    srf_engine::Node map(here, "world");
    std::atomic<bool> saved{false};
    map.subscribe<srf_engine::msgs::DiagnosticArray>(srf_engine::DIAGNOSTICS_TOPIC_NAME, [&](const srf_engine::msgs::DiagnosticArray& m) {
      for (const auto& s : m.status) if (s.name == "map_saver: save splats" && s.message == "saved") saved = true;
    });
    map.publish("map", make_grid(20, 10), srf_engine::QOS_LATCHED);
    srf_map::MapSaverNode saver(here, "map_saver", {{"maps_directory", directory.string()}, {"splats_save_service", "far/save"}, {"splats_save_wait", 0.0}});
    std::this_thread::sleep_for(std::chrono::milliseconds(500));  // 이어질 때까지
    CHECK(saver.save(request).result && becomes(9) && !leftover());
    for (int i = 0; i < 200 && !saved; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    CHECK(saved);
    // 답을 놓치고 기다리는 사이 같은 이름으로 다시 저장: 앞의 것을 기다리지 않고, 앞의 것이 뒤늦게 적은 파일은 이 지도의 것이 아니다
    CHECK(saver.save(request).result);
    std::this_thread::sleep_for(std::chrono::milliseconds(700));
    count = 11, delay_ms = 100;
    const auto again = std::chrono::steady_clock::now();
    CHECK(saver.save(request).result && becomes(11) && std::chrono::steady_clock::now() - again < std::chrono::seconds(3));
    std::this_thread::sleep_for(std::chrono::milliseconds(1500));
    CHECK(becomes(11));
  }
  fs::remove_all(directory);
}
