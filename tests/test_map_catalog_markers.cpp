// MapCatalogNode with the map_marker node: markers follow the loaded map, and the start marker / tracked pose seed the
// initial pose. Moved from srf-engine's test_map_marker.cpp along with the map nodes.
#include <unistd.h>

#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <utility>
#include <vector>
#include <string>
#include <thread>

#include "srf_engine/cloud_io.hpp"
#include "srf_engine/context.hpp"
#include "srf_engine/util/json.hpp"
#include "srf_map/map_srv.hpp"
#include "srf_engine/net/topic_codec.hpp"
#include "srf_engine/node.hpp"
#include "srf_map/nodes/map_catalog_node.hpp"
#include "srf_map/map_io.hpp"
#include "srf_map/nodes/map_marker_node.hpp"
#include "srf_map/nodes/map_saver_node.hpp"
#include "srf_map/nodes/map_server_node.hpp"
#include "srf_engine/qos.hpp"
#include "srf_engine/math.hpp"

#include "test_framework.hpp"

namespace {

namespace fs = std::filesystem;
using srf_engine::msgs::MapMarker;
using srf_engine::msgs::MapMarkers;
using srf_engine::msgs::MapZone;

MapZone square(const std::string& name, const std::string& kind, double x0, double y0, double x1, double y1) {
  MapZone zone;
  zone.name = name;
  zone.kind = kind;
  zone.polygon = {{x0, y0, 0}, {x1, y0, 0}, {x1, y1, 0}, {x0, y1, 0}};
  return zone;
}

MapMarkers sample() {
  MapMarkers m;
  MapMarker bin;
  bin.name = "bin_can";
  bin.kind = "drop";
  bin.pose.position = {7.6, 2.9, 0.1};
  bin.pose.orientation = srf_engine::math::from_yaw(1.2);
  bin.scale = {0.24, 0.24, 0.1};
  bin.properties = {{"category", "can"}, {"capacity", "5"}, {"note", "빨간 바구니, 안쪽"}};
  m.markers.push_back(bin);
  MapMarker detected = bin;  // 일시 마커 (저장 안 함)
  detected.name = "detected_1";
  detected.persistent = false;
  m.markers.push_back(detected);
  MapZone walkway = square("walkway", "keepout", 0, 7.2, 24, 8.2);
  m.zones.push_back(walkway);
  MapZone slow = square("near_mat", "speed", 3.0, 3.0, 5.0, 5.0);
  slow.properties = {{"speed_limit", "0.1"}};
  m.zones.push_back(slow);
  MapZone shelf;  // 기운 3D 상자
  shelf.name = "shelf_slot";
  shelf.kind = "info";
  shelf.shape = "box";
  shelf.pose.position = {10, 5, 1.0};
  shelf.pose.orientation = srf_engine::math::from_yaw(0.785398);
  shelf.size = {1.0, 0.5, 0.4};
  m.zones.push_back(shelf);
  MapZone reach;
  reach.name = "arm_reach";
  reach.kind = "info";
  reach.shape = "sphere";
  reach.pose.position = {2, 2, 0.2};
  reach.size = {0.35, 0, 0};
  m.zones.push_back(reach);
  return m;
}

fs::path temp_dir(const std::string& tag) {
  const fs::path path = fs::temp_directory_path() / ("srf_map_marker_" + std::to_string(getpid()) + "_" + tag);
  fs::remove_all(path);
  fs::create_directories(path);
  return path;
}

template <class F>
bool wait_until(F f, double seconds = 3.0) {
  const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
  while (std::chrono::steady_clock::now() < end) {
    if (f()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
  return f();
}

}  // namespace

// 다른 로봇에서 지도를 가져올 때 쓰는 파일 주고받기 (viz 의 지도 복사): 다른 App 사이에서 통째로 한 번에, 반쪽 파일은 남지 않고, 허용 안 된 이름은 막힌다
SRF_TEST(map_catalog_copies_a_map_file_in_one_call) {
  using namespace srf_map;
  const fs::path directory = temp_dir("catalog_files");
  srf_engine::Context::Options robot_options, pc_options;
  robot_options.network.security = pc_options.network.security = false;
  robot_options.network.name = "map_files_robot", robot_options.network.host = "127.0.0.1", robot_options.network.port = 0;
  srf_engine::Context context(robot_options);
  srf_engine::Node cartographer(context, "cartographer_node");
  (void)cartographer.declare_parameter<std::string>("mode", std::string("idle"));
  MapCatalogNode catalog(context, "map_catalog", {{"maps_directory", directory.string()}, {"list_period", 10.0}});
  pc_options.network.name = "map_files_pc", pc_options.network.host = "127.0.0.1", pc_options.network.port = 0;
  pc_options.network.add_server("127.0.0.1", context.peer_network()->port());
  srf_engine::Context pc(pc_options);
  srf_engine::Node client(pc, "client");
  const auto put = [&](const std::string& name, const std::string& file, std::vector<std::uint8_t> data) { return client.call_service<PutMapFileRequest, PutMapFileResponse>("map_catalog/put_map_file", {name, file, std::move(data)}); };
  const auto get = [&](const std::string& name, const std::string& file) { return client.call_service<GetMapFileRequest, GetMapFileResponse>("map_catalog/get_map_file", {name, file}); };
  bool there = false;
  for (int i = 0; i < 250 && !there; ++i) {  // 서비스 광고가 올 때까지
    try {
      there = !get("none", "map.yaml").result;
    } catch (const std::exception&) {
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
  }
  CHECK(there);
  std::vector<std::uint8_t> big(9'000'001);
  for (std::size_t i = 0; i < big.size(); ++i) big[i] = static_cast<std::uint8_t>(i * 2654435761U >> 24);
  CHECK(put("robot1-room", "surface.ply", big).result);
  CHECK(!fs::exists(directory / "robot1-room" / "surface.ply.tmp"));
  const auto back = get("robot1-room", "surface.ply");
  CHECK(back.result && back.data == big);
  CHECK(put("robot1-room", "keyframe_clouds.bin", {1, 2, 3}).result);  // 3D 재료: 이 이름 그대로만
  CHECK_EQ(std::size_t{3}, get("robot1-room", "keyframe_clouds.bin").data.size());
  CHECK(put("robot1-room", "keyframe_clouds.bin", {}).result);  // 덮어쓴다 · 빈 파일
  CHECK(get("robot1-room", "keyframe_clouds.bin").result && get("robot1-room", "keyframe_clouds.bin").data.empty());
  for (const char* file : {"keyframe_clouds.bin.tmp", "../robot1-room/keyframe_clouds.bin", "sub/keyframe_clouds.bin"}) CHECK(!get("robot1-room", file).result);
  CHECK(!put("robot1-room", "../evil", {1}).result);
  CHECK(!put("../evil", "map.pgm", {1}).result);
  CHECK(!get("../robot1-room", "surface.ply").result);
  fs::create_directories(directory / "full" / "map.pgm.tmp");  // 쓸 수 없는 자리
  CHECK(!put("full", "map.pgm", {1}).result && !fs::exists(directory / "full" / "map.pgm"));
  // map.yaml 만 다시 넣는 것 (multi-control-ws 의 dispatcher: 로봇이 붙을 때마다) 은 로봇이 그 지도에 저장한 것을 건드리지 않는다
  const std::vector<std::string> made{"map.id", "markers.yaml", "surface.ply", "splats.ply", "slam_state.bin", "keyframe_clouds.bin"};
  for (const auto& file : made) std::ofstream(directory / "robot1-room" / file) << "mine\nmine\n";
  CHECK(put("robot1-room", "map.yaml", {1}).result);
  for (const auto& file : made) CHECK(get("robot1-room", file).data.size() == 10 && !fs::exists(directory / "robot1-room" / (file + ".bak")));
}

// 지도 이름이 폴더 밖이나 폴더 전체를 가리키지 못한다: NUL 하나는 지도 폴더 전체, ".." + NUL 은 그 위 폴더가 된다
SRF_TEST(map_catalog_refuses_names_that_leave_the_maps_folder) {
  using namespace srf_map;
  const fs::path root = temp_dir("names"), maps = root / "maps";
  fs::create_directories(maps / "a");
  std::ofstream(maps / "a" / "map.yaml") << "x";
  std::ofstream(maps / "a" / "map.pgm") << "x";
  std::ofstream(root / "keep.txt") << "k";
  srf_engine::Context context;
  srf_engine::Node cartographer(context, "cartographer_node");
  (void)cartographer.declare_parameter<std::string>("mode", std::string("idle"));
  MapCatalogNode catalog(context, "map_catalog", {{"maps_directory", maps.string()}, {"list_period", 10.0}});
  srf_engine::Node client(context, "client");
  const auto replace = [&](const std::string& from, const std::string& to) {
    srf_engine::Json request = srf_engine::Json::object();
    request["from"] = from, request["to"] = to;
    request["files"] = srf_engine::Json::array();
    for (const char* file : {"map.yaml", "map.pgm"}) request["files"].push(srf_engine::Json(file));
    return srf_engine::Json::parse(client.call_service<srf_engine::msgs::String, srf_engine::msgs::String>("map_catalog/replace_map", srf_engine::msgs::String{request.dump()}).data).value_or(srf_engine::Json::object())["ok"].as_bool();
  };
  const std::string zero(1, '\0');
  for (const std::string& name : {std::string(), std::string("."), std::string(".."), std::string("../x"), std::string("a\\b"), zero, "." + zero, ".." + zero, "a" + zero, std::string("a\nb"), std::string("a\x1f")}) {
    CHECK((!client.call_service<DeleteMapRequest, DeleteMapResponse>("map_catalog/delete_map", DeleteMapRequest{name}).result));
    CHECK((!client.call_service<PutMapFileRequest, PutMapFileResponse>("map_catalog/put_map_file", {name, "map.yaml", {1}}).result));
    CHECK((!client.call_service<GetMapFileRequest, GetMapFileResponse>("map_catalog/get_map_file", {name, "map.yaml"}).result));
    CHECK(!replace(name, "b") && !replace(name + ".0123abcd.copying", name) && !replace("b.0123abcd.copying/" + name, "b"));
    CHECK(fs::exists(maps / "a" / "map.pgm") && fs::exists(root / "keep.txt") && !fs::exists(maps / "map.yaml") && !fs::exists(root / "map.yaml"));
  }
  // 사람이 ".copying" 으로 끝나는 이름을 지었어도 그 지도를 가져가거나 치우지 않는다
  for (const char* mine : {"a", "b.copying", "b.0123abc.copying"}) {
    for (const char* file : {"map.yaml", "map.pgm"}) CHECK((client.call_service<PutMapFileRequest, PutMapFileResponse>("map_catalog/put_map_file", {mine, file, {1}}).result));
    CHECK(!replace(mine, "b") && fs::exists(maps / mine / "map.yaml") && !fs::exists(maps / "b"));
  }
  for (const char* file : {"map.yaml", "map.pgm"}) CHECK((client.call_service<PutMapFileRequest, PutMapFileResponse>("map_catalog/put_map_file", {"b.copying.0123abcd.copying", file, {2}}).result));
  CHECK(replace("b.copying.0123abcd.copying", "b.copying"));  // 그런 이름의 지도도 덮을 수 있다
  CHECK(fs::exists(maps / "b.copying" / "map.yaml.bak") && fs::exists(maps / "b.0123abc.copying" / "map.yaml") && !fs::exists(maps / "b.copying.0123abcd.copying"));
  CHECK((client.call_service<PutMapFileRequest, PutMapFileResponse>("map_catalog/put_map_file", {"한글 방@robot", "map.yaml", {1}}).result));  // 0x80 위의 글자는 된다
  CHECK((client.call_service<DeleteMapRequest, DeleteMapResponse>("map_catalog/delete_map", DeleteMapRequest{"a"}).result && !fs::exists(maps / "a")));
}

// 지도마다 id 두 개 (map.id: origin · id): 처음 보면 정해 두고 (옛 지도도, origin = id), 고치면 id 만 바뀌고 origin 은 그대로,
// 복사하면 둘 다 따라가고, 이름을 바꿔 갈라져 나온 지도는 원본의 origin 을 잇는다
SRF_TEST(map_catalog_gives_every_map_an_origin_and_an_id) {
  const fs::path directory = temp_dir("catalog_ids");
  srf_engine::msgs::OccupancyGrid grid;
  grid.header = srf_engine::msgs::Header{0.0, "map"};
  grid.info.resolution = 0.05;
  grid.info.width = 4;
  grid.info.height = 4;
  grid.info.origin.orientation.w = 1.0;
  grid.data.assign(16, 0);
  srf_map::save_map(grid, (directory / "a" / "map").string());
  srf_map::save_map(grid, (directory / "b" / "map").string());
  srf_engine::Context context;
  srf_engine::Node cartographer(context, "cartographer_node");
  (void)cartographer.declare_parameter<std::string>("mode", std::string("idle"));
  srf_map::MapCatalogNode catalog(context, "map_catalog", {{"maps_directory", directory.string()}, {"list_period", 10.0}});
  srf_engine::Node client(context, "client");
  const auto ids_of = [&](const char* name) {
    std::ifstream in(directory / name / "map.id");
    std::pair<std::string, std::string> ids;
    in >> ids.first >> ids.second;
    return ids;
  };
  const auto a = ids_of("a"), b = ids_of("b");
  CHECK_EQ(16u, a.first.size());
  CHECK_EQ(a.first, a.second);  // 만들어진 그대로: origin = id
  CHECK(a.first != b.first);    // 지도마다 다르다
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  CHECK(ids_of("a") == a);  // 다시 봐도 그대로
  const auto call = [&](const char* service, const srf_engine::Json& params) {
    return srf_engine::Json::parse(client.call_service<srf_engine::msgs::String, srf_engine::msgs::String>(
        service, srf_engine::msgs::String{params.dump()}).data).value_or(srf_engine::Json::object());
  };
  // 고치면 (지도 편집기의 yaml 저장) id 만 새로
  std::ifstream yaml_in(directory / "a" / "map.yaml");
  const std::string yaml((std::istreambuf_iterator<char>(yaml_in)), std::istreambuf_iterator<char>());
  srf_engine::Json edit = srf_engine::Json::object();
  edit["name"] = "a";
  edit["pgm"] = "";
  edit["total"] = 0;
  edit["yaml"] = yaml;
  call("map_catalog/put_map_image", edit);
  const auto edited = ids_of("a");
  CHECK_EQ(a.first, edited.first);   // origin 그대로
  CHECK(a.second != edited.second);  // id 는 새로
  // 이름을 바꿔 갈라져 나온 지도: origin 은 원본 것, id 는 새로
  srf_engine::Json fork = srf_engine::Json::object();
  fork["name"] = "a2";
  fork["from"] = "a";
  fork["pgm"] = "";
  fork["total"] = 0;
  fork["yaml"] = yaml;
  std::ofstream(directory / "a" / "keyframe_clouds.bin") << "clouds";
  call("map_catalog/put_map_image", fork);
  CHECK(fs::exists(directory / "a2" / "keyframe_clouds.bin") && fs::file_size(directory / "a2" / "keyframe_clouds.bin") == 6);  // 3D 재료도 따라간다 (하드 링크)
  const auto forked = ids_of("a2");
  CHECK_EQ(a.first, forked.first);
  CHECK(forked.second != edited.second);
  // 복사 (map.id 도 파일로 옮긴다) 하면 둘 다 그대로
  auto id_file = client.call_service<srf_map::GetMapFileRequest, srf_map::GetMapFileResponse>("map_catalog/get_map_file", {"b", "map.id"});
  CHECK(id_file.result);
  CHECK((client.call_service<srf_map::PutMapFileRequest, srf_map::PutMapFileResponse>("map_catalog/put_map_file", {"b-copy", "map.id", std::move(id_file.data)}).result));
  CHECK(ids_of("b-copy") == b);
}

SRF_TEST(map_marker_follows_map_catalog) {
  const fs::path directory = temp_dir("catalog");
  srf_engine::msgs::OccupancyGrid grid;
  grid.header = srf_engine::msgs::Header{0.0, "map"};
  grid.info.resolution = 0.05;
  grid.info.width = 20;
  grid.info.height = 10;
  grid.info.origin.orientation.w = 1.0;
  grid.data.assign(200, 0);
  srf_map::save_map(grid, (directory / "first" / "map").string());

  srf_engine::Context context;
  srf_map::MapServerNode server(context, "map_server", {{"maps_directory", directory.string()}});
  srf_map::MapSaverNode saver(context, "map_saver", {{"maps_directory", directory.string()}});
  srf_map::MapMarkerNode markers(context, "map_marker");
  // stands in for srf-cartographer: map_catalog only switches its "mode" parameter by name
  srf_engine::Node cartographer(context, "cartographer_node");
  (void)cartographer.declare_parameter<std::string>("mode", std::string("idle"));
  srf_map::MapCatalogNode catalog(context, "map_catalog",
                                 {{"maps_directory", directory.string()}, {"list_period", 10.0}});
  srf_engine::Node client(context, "client");
  // 1) 지도를 불러온 뒤 마커를 찍고 그 지도로 저장하면 지도 폴더에 markers.yaml이 생긴다
  client.call_service<srf_map::LoadMapRequest, srf_map::LoadMapResponse>(
      "map_catalog/load_map", srf_map::LoadMapRequest{"first"});
  markers.upsert(sample());
  srf_map::SaveMapRequest save;
  save.map_url = "first";
  save.map_topic = "map";
  CHECK((client.call_service<srf_map::SaveMapRequest, srf_map::SaveMapResponse>(
            "map_catalog/save_map", save).result));
  CHECK(fs::exists(directory / "first" / "markers.yaml"));
  // 2) 내리면 비워지고, 다시 불러오면 그 지도의 마커가 돌아온다 (저장 안 하는 일시 마커는 빠진다)
  client.call_service<srf_engine::msgs::Empty, srf_engine::msgs::Empty>("map_catalog/unload_map", srf_engine::msgs::Empty{});
  CHECK_EQ(0u, markers.markers().markers.size());
  client.call_service<srf_map::LoadMapRequest, srf_map::LoadMapResponse>(
      "map_catalog/load_map", srf_map::LoadMapRequest{"first"});
  CHECK_EQ(1u, markers.markers().markers.size());
  CHECK_EQ(4u, markers.markers().zones.size());
  // 3) SLAM(mapping)으로 바꾸면 옛 지도 마커가 비워지고, SLAM 중 찍은 마커는 옛 파일을 건드리지 않는다
  const auto before = fs::last_write_time(directory / "first" / "markers.yaml");
  const auto before_size = fs::file_size(directory / "first" / "markers.yaml");
  client.call_service<srf_engine::msgs::String, srf_engine::msgs::Bool>("map_catalog/set_slam_mode", srf_engine::msgs::String{"mapping"});
  CHECK_EQ(0u, markers.markers().markers.size());
  MapMarkers seen;
  MapMarker found;
  found.name = "can_1";
  found.kind = "observed";
  found.pose.orientation.w = 1.0;
  seen.markers.push_back(found);
  markers.upsert(seen);
  CHECK_EQ(1u, markers.markers().markers.size());
  CHECK((fs::last_write_time(directory / "first" / "markers.yaml") == before));
  CHECK_EQ(before_size, fs::file_size(directory / "first" / "markers.yaml"));
  // 4) 새 지도를 저장하면 그때 그 폴더에 SLAM 중 마커가 저장된다
  srf_engine::msgs::OccupancyGrid built = grid;
  client.publish("map", built, srf_engine::QOS_LATCHED);
  srf_map::SaveMapRequest save_new;
  save_new.map_url = "explored";
  save_new.map_topic = "map";
  CHECK((client.call_service<srf_map::SaveMapRequest, srf_map::SaveMapResponse>(
            "map_catalog/save_map", save_new).result));
  CHECK(fs::exists(directory / "explored" / "markers.yaml"));
  CHECK_EQ(1u, srf_map::load_markers((directory / "explored" / "markers.yaml").string()).markers.size());
  fs::remove_all(directory);
}

// SLAM 이 지도를 만들다가 (켠 직후) 지도를 불러오면, 만들던 지도의 마지막 한 장이 불러온 지도를 덮지 않는다
SRF_TEST(map_catalog_loaded_map_is_not_covered_by_the_map_being_made) {
  const fs::path directory = temp_dir("covered");
  srf_engine::msgs::OccupancyGrid grid;
  grid.header = srf_engine::msgs::Header{0.0, "map"};
  grid.info.resolution = 0.05;
  grid.info.width = 20;
  grid.info.height = 10;
  grid.info.origin.orientation.w = 1.0;
  grid.data.assign(200, 0);
  srf_map::save_map(grid, (directory / "room" / "map").string());

  std::mutex mutex;
  std::uint32_t last = 0;
  srf_engine::Context context;
  srf_map::MapServerNode server(context, "map_server", {{"maps_directory", directory.string()}});
  srf_engine::Node slam(context, "cartographer_node");
  std::string was = "mapping";
  auto mode = slam.declare_parameter<std::string>("mode", was, {}, [&](const std::string& value) {
    if (std::exchange(was, value) != "mapping") return;  // 그만 만들기 직전에 만들던 지도를 한 장 낸다
    auto made = grid;
    made.info.width = 5, made.info.height = 5;
    made.data.assign(25, 0);
    slam.publish("map", made, srf_engine::QOS_LATCHED);
  });
  srf_map::MapCatalogNode catalog(context, "map_catalog", {{"maps_directory", directory.string()}, {"list_period", 10.0}});
  srf_engine::Node client(context, "client");
  auto sub = client.subscribe<srf_engine::msgs::OccupancyGrid>("map", [&](const auto& m) {
    std::lock_guard<std::mutex> lock(mutex);
    last = m.info.width;
  }, srf_engine::QOS_LATCHED);
  client.call_service<srf_map::LoadMapRequest, srf_map::LoadMapResponse>("map_catalog/load_map", srf_map::LoadMapRequest{"room"});
  std::this_thread::sleep_for(std::chrono::milliseconds(300));
  CHECK_EQ(std::string("localization"), mode.value());
  std::lock_guard<std::mutex> lock(mutex);
  CHECK_EQ(20u, last);
  fs::remove_all(directory);
}

SRF_TEST(map_catalog_announces_start_marker_as_initialpose) {
  const fs::path directory = temp_dir("start");
  srf_engine::msgs::OccupancyGrid grid;
  grid.header = srf_engine::msgs::Header{0.0, "map"};
  grid.info.resolution = 0.05;
  grid.info.width = 20;
  grid.info.height = 10;
  grid.info.origin.orientation.w = 1.0;
  grid.data.assign(200, 0);
  srf_map::save_map(grid, (directory / "room" / "map").string());
  MapMarkers saved;
  MapMarker start;
  start.name = "start";
  start.kind = "home";
  start.pose.position = {1.25, -0.5, 0.0};
  start.pose.orientation.w = 1.0;
  start.properties = {{"role", "start"}};
  saved.markers.push_back(start);
  srf_map::save_markers(saved, (directory / "room" / "markers.yaml").string());

  srf_engine::Context context;
  srf_map::MapServerNode server(context, "map_server", {{"maps_directory", directory.string()}});
  srf_map::MapMarkerNode markers(context, "map_marker");
  srf_map::MapCatalogNode catalog(context, "map_catalog", {{"maps_directory", directory.string()}, {"list_period", 10.0}});
  srf_engine::Node client(context, "client");
  std::mutex mutex;
  std::vector<srf_engine::msgs::PoseWithCovarianceStamped> poses;
  auto sub = client.subscribe<srf_engine::msgs::PoseWithCovarianceStamped>("initialpose", [&](const auto& m) {
    std::lock_guard<std::mutex> lock(mutex);
    poses.push_back(m);
  });
  client.call_service<srf_map::LoadMapRequest, srf_map::LoadMapResponse>(
      "map_catalog/load_map", srf_map::LoadMapRequest{"room"});
  std::this_thread::sleep_for(std::chrono::milliseconds(1300));
  std::lock_guard<std::mutex> lock(mutex);
  CHECK(poses.size() >= 2);  // 몇 번 다시 보낸다
  if (!poses.empty()) {
    CHECK_NEAR(1.25, poses.back().pose.pose.position.x, 1e-9);
    CHECK_NEAR(-0.5, poses.back().pose.pose.position.y, 1e-9);
    CHECK_EQ(std::string("map"), poses.back().header.frame_id);
  }
  fs::remove_all(directory);
}

// 지금 불러와 있는 지도를 다시 불러오면 (탐사로 만들어 저장한 지도를 바로 localization 으로) 지도에 적힌 출발 마커가 아니라
// 추적해 둔 로봇의 마지막 자세로 시작한다 — 같은 좌표계라서 그 자세가 맞고, 출발 마커는 옛 지도에서 복사된 좌표일 수 있다
SRF_TEST(map_catalog_reloading_the_current_map_starts_from_the_tracked_pose) {
  const fs::path directory = temp_dir("reload");
  srf_engine::msgs::OccupancyGrid grid;
  grid.header = srf_engine::msgs::Header{0.0, "map"};
  grid.info.resolution = 0.05;
  grid.info.width = 20;
  grid.info.height = 10;
  grid.info.origin.orientation.w = 1.0;
  grid.data.assign(200, 0);
  srf_map::save_map(grid, (directory / "room" / "map").string());
  MapMarkers saved;
  MapMarker start;
  start.name = "start";
  start.kind = "home";
  start.pose.position = {1.25, -0.5, 0.0};  // 옛 지도에서 복사된 좌표라고 하자
  start.pose.orientation.w = 1.0;
  start.properties = {{"role", "start"}};
  saved.markers.push_back(start);
  srf_map::save_markers(saved, (directory / "room" / "markers.yaml").string());
  srf_engine::Context context;
  srf_map::MapServerNode server(context, "map_server", {{"maps_directory", directory.string()}});
  srf_map::MapMarkerNode markers(context, "map_marker");
  srf_map::MapCatalogNode catalog(context, "map_catalog",
                                 {{"maps_directory", directory.string()}, {"list_period", 10.0}, {"state_file", (directory / "map.json").string()},  // 상태 파일이 있어야 로봇 자세(TF)를 추적한다
                                  {"pose_settle", 0.0}, {"pose_save_period", 0.1}});
  srf_engine::Node client(context, "client");
  std::mutex mutex;
  std::vector<srf_engine::msgs::PoseWithCovarianceStamped> poses;
  auto sub = client.subscribe<srf_engine::msgs::PoseWithCovarianceStamped>("initialpose", [&](const auto& m) {
    std::lock_guard<std::mutex> lock(mutex);
    poses.push_back(m);
  });
  client.call_service<srf_map::LoadMapRequest, srf_map::LoadMapResponse>(
      "map_catalog/load_map", srf_map::LoadMapRequest{"room"});
  CHECK_EQ(std::string("room"), catalog.loaded_name());
  std::this_thread::sleep_for(std::chrono::milliseconds(3200));  // 출발 마커 알림(0.5 s 마다 6번)이 끝나도록
  {
    std::lock_guard<std::mutex> lock(mutex);
    CHECK(!poses.empty());
    if (!poses.empty()) CHECK_NEAR(1.25, poses.back().pose.pose.position.x, 1e-9);  // 처음 불러올 때는 출발 마커
    poses.clear();
  }
  srf_engine::msgs::TFMessage tf;  // 로봇이 움직였다 (map → base_footprint)
  srf_engine::msgs::TransformStamped t;
  t.header = srf_engine::msgs::Header{0.0, "map"};
  t.child_frame_id = "base_footprint";
  t.transform.translation = {0.7, 0.3, 0.0};
  t.transform.rotation.w = 1.0;
  tf.transforms.push_back(t);
  client.publish("tf_static", tf, srf_engine::QOS_LATCHED);
  std::this_thread::sleep_for(std::chrono::milliseconds(600));
  client.call_service<srf_map::LoadMapRequest, srf_map::LoadMapResponse>(
      "map_catalog/load_map", srf_map::LoadMapRequest{"room"});  // 같은 지도를 다시
  std::this_thread::sleep_for(std::chrono::milliseconds(1200));
  std::lock_guard<std::mutex> lock(mutex);
  CHECK(!poses.empty());
  if (!poses.empty()) {
    CHECK_NEAR(0.7, poses.back().pose.pose.position.x, 1e-9);  // 추적한 마지막 자세 (출발 마커 1.25 가 아니다)
    CHECK_NEAR(0.3, poses.back().pose.pose.position.y, 1e-9);
    CHECK_NEAR(0.01, poses.back().pose.covariance[0], 1e-9);   // 복원 자세는 σ 10 cm
  }
}

// 탐사(mapping) 중에는 지도 이름이 없어 자세가 추적되지 않는다: 저장하는 순간의 자세를 적고, 그 지도를 바로 불러오면 그 자세로 시작한다
SRF_TEST(map_catalog_saved_map_reloads_from_the_pose_at_save_time) {
  const fs::path directory = temp_dir("savedpose");
  fs::create_directories(directory);
  srf_engine::msgs::OccupancyGrid grid;
  grid.header = srf_engine::msgs::Header{0.0, "map"};
  grid.info.resolution = 0.05;
  grid.info.width = 20;
  grid.info.height = 10;
  grid.info.origin.orientation.w = 1.0;
  grid.data.assign(200, 0);
  srf_engine::Context context;
  srf_map::MapServerNode server(context, "map_server", {{"maps_directory", directory.string()}});
  srf_map::MapSaverNode saver(context, "map_saver", {{"maps_directory", directory.string()}});
  srf_map::MapMarkerNode markers(context, "map_marker");
  srf_map::MapCatalogNode catalog(context, "map_catalog",
                                 {{"maps_directory", directory.string()}, {"list_period", 10.0}, {"state_file", (directory / "map.json").string()},
                                  {"pose_settle", 0.0}, {"pose_save_period", 0.1}});
  srf_engine::Node client(context, "client");
  client.publish("map", grid, srf_engine::QOS_LATCHED);
  srf_engine::msgs::TFMessage tf;  // 탐사 끝: 로봇이 (1.1, 1.2) 에 있다. 이 지도는 아직 이름이 없다
  srf_engine::msgs::TransformStamped t;
  t.header = srf_engine::msgs::Header{0.0, "map"};
  t.child_frame_id = "base_footprint";
  t.transform.translation = {1.1, 1.2, 0.0};
  t.transform.rotation.w = 1.0;
  tf.transforms.push_back(t);
  client.publish("tf_static", tf, srf_engine::QOS_LATCHED);
  // 3D 지도가 오고 있으면 저장할 때 같은 폴더에 surface.ply 로 같이 남는다
  client.publish(srf_engine::MAP_SURFACE_TOPIC_NAME, srf_engine::make_cloud({{1.0F, 2.0F, 0.3F}}, {}, "map", 0.0), srf_engine::QOS_SENSOR_DATA);
  std::this_thread::sleep_for(std::chrono::milliseconds(400));
  srf_map::SaveMapRequest save;
  save.map_url = "explored";
  save.map_topic = "map";
  CHECK((client.call_service<srf_map::SaveMapRequest, srf_map::SaveMapResponse>("map_catalog/save_map", save).result));
  CHECK(fs::exists(directory / "explored" / "surface.ply"));
  std::mutex mutex;
  std::vector<srf_engine::msgs::PoseWithCovarianceStamped> poses;
  auto sub = client.subscribe<srf_engine::msgs::PoseWithCovarianceStamped>("initialpose", [&](const auto& m) {
    std::lock_guard<std::mutex> lock(mutex);
    poses.push_back(m);
  });
  client.call_service<srf_map::LoadMapRequest, srf_map::LoadMapResponse>(
      "map_catalog/load_map", srf_map::LoadMapRequest{"explored"});
  std::this_thread::sleep_for(std::chrono::milliseconds(1200));
  std::lock_guard<std::mutex> lock(mutex);
  CHECK(!poses.empty());
  if (!poses.empty()) {
    CHECK_NEAR(1.1, poses.back().pose.pose.position.x, 1e-9);  // 저장 때의 자세 (출발 마커도 아니고 0,0 도 아니다)
    CHECK_NEAR(1.2, poses.back().pose.pose.position.y, 1e-9);
  }
}

// 영속: 지도·위치를 map.json 에 바로 적고, 다시 켜면 그 지도·위치로 시작한다
SRF_TEST(map_catalog_persists_last_map_and_pose) {
  const fs::path directory = temp_dir("state");
  srf_engine::msgs::OccupancyGrid grid;
  grid.header = srf_engine::msgs::Header{0.0, "map"};
  grid.info.resolution = 0.05;
  grid.info.width = 20;
  grid.info.height = 10;
  grid.info.origin.orientation.w = 1.0;
  grid.data.assign(200, 0);
  srf_map::save_map(grid, (directory / "room" / "map").string());
  MapMarkers saved;
  MapMarker start;
  start.name = "start";
  start.kind = "home";
  start.pose.position = {1.25, -0.5, 0.0};
  start.pose.orientation.w = 1.0;
  start.properties = {{"role", "start"}};
  saved.markers.push_back(start);
  srf_map::save_markers(saved, (directory / "room" / "markers.yaml").string());
  const std::string state = (directory / "map.json").string();
  const auto read_state = [&] {
    std::ifstream file(state);
    std::stringstream text;
    text << file.rdbuf();
    return srf_engine::Json::parse(text.str()).value_or(srf_engine::Json());
  };
  const auto initialpose = [](double x, double y) {
    srf_engine::msgs::PoseWithCovarianceStamped p;
    p.header = srf_engine::msgs::Header{0.0, "map"};
    p.pose.pose.position = {x, y, 0.0};
    p.pose.pose.orientation.w = 1.0;
    return p;
  };
  {
    srf_engine::Context context;
    srf_map::MapServerNode server(context, "map_server", {{"maps_directory", directory.string()}});
    srf_map::MapMarkerNode markers(context, "map_marker");
    srf_map::MapCatalogNode catalog(context, "map_catalog",
                                   {{"maps_directory", directory.string()}, {"list_period", 10.0}, {"state_file", state},
                                    {"pose_settle", 0.0}, {"pose_save_period", 0.1}});
    srf_engine::Node client(context, "client");
    std::this_thread::sleep_for(std::chrono::milliseconds(1200));  // 지도 상태가 없다 → 아무것도 안 불러온다
    CHECK(catalog.loaded_name().empty());
    client.call_service<srf_map::LoadMapRequest, srf_map::LoadMapResponse>(
        "map_catalog/load_map", srf_map::LoadMapRequest{"room"});
    CHECK_EQ(std::string("room"), read_state()["map"].as_string());  // 불러오자마자 저장
    std::this_thread::sleep_for(std::chrono::milliseconds(3200));  // 출발 마커 알림이 끝나도록
    client.publish("initialpose", initialpose(2.0, 0.4));  // 사람이 위치를 고쳐 줌 → 바로 저장
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    auto s1 = read_state();
    CHECK_NEAR(2.0, s1["pose"]["x"].as_double(), 1e-9);
    CHECK_EQ(std::string("initialpose"), s1["pose_source"].as_string());
    // 움직이면 (TF map→base_footprint) 따라 저장
    srf_engine::msgs::TFMessage tf;
    srf_engine::msgs::TransformStamped t;
    t.header = srf_engine::msgs::Header{0.0, "map"};
    t.child_frame_id = "base_footprint";
    t.transform.translation = {2.6, 0.1, 0.0};
    t.transform.rotation.w = 1.0;
    tf.transforms.push_back(t);
    client.publish("tf_static", tf, srf_engine::QOS_LATCHED);
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    auto s2 = read_state();
    CHECK_NEAR(2.6, s2["pose"]["x"].as_double(), 1e-9);
    CHECK_EQ(std::string("tracked"), s2["pose_source"].as_string());
  }
  // 다시 켬: 마지막 지도 + 마지막 위치 (σ 10 cm)
  {
    srf_engine::Context context;
    srf_map::MapServerNode server(context, "map_server", {{"maps_directory", directory.string()}});
    srf_map::MapMarkerNode markers(context, "map_marker");
    srf_engine::Node client(context, "client");
    std::mutex mutex;
    std::vector<srf_engine::msgs::PoseWithCovarianceStamped> poses;
    auto sub = client.subscribe<srf_engine::msgs::PoseWithCovarianceStamped>("initialpose", [&](const auto& m) {
      std::lock_guard<std::mutex> lock(mutex);
      poses.push_back(m);
    });
    srf_map::MapCatalogNode catalog(context, "map_catalog",
                                   {{"maps_directory", directory.string()}, {"list_period", 10.0}, {"state_file", state}});
    std::this_thread::sleep_for(std::chrono::milliseconds(2200));
    CHECK_EQ(std::string("room"), catalog.loaded_name());
    std::lock_guard<std::mutex> lock(mutex);
    CHECK(!poses.empty());
    if (!poses.empty()) {
      CHECK_NEAR(2.6, poses.back().pose.pose.position.x, 1e-9);
      CHECK_NEAR(0.01, poses.back().pose.covariance[0], 1e-9);
    }
  }
  // restore=map: 지도만 이어 받고 위치는 출발 마커 (시뮬레이터처럼 켤 때마다 출발점에 놓이는 로봇)
  {
    srf_engine::Context context;
    srf_map::MapServerNode server(context, "map_server", {{"maps_directory", directory.string()}});
    srf_map::MapMarkerNode markers(context, "map_marker");
    srf_engine::Node client(context, "client");
    std::mutex mutex;
    std::vector<srf_engine::msgs::PoseWithCovarianceStamped> poses;
    auto sub = client.subscribe<srf_engine::msgs::PoseWithCovarianceStamped>("initialpose", [&](const auto& m) {
      std::lock_guard<std::mutex> lock(mutex);
      poses.push_back(m);
    });
    srf_map::MapCatalogNode catalog(context, "map_catalog",
                                   {{"maps_directory", directory.string()}, {"list_period", 10.0}, {"state_file", state},
                                    {"restore", std::string("map")}});
    std::this_thread::sleep_for(std::chrono::milliseconds(2200));
    CHECK_EQ(std::string("room"), catalog.loaded_name());
    {
      std::lock_guard<std::mutex> lock(mutex);
      CHECK(!poses.empty() && std::abs(poses.back().pose.pose.position.x - 1.25) < 1e-9);
    }
    client.call_service<srf_engine::msgs::Empty, srf_engine::msgs::Empty>("map_catalog/unload_map", srf_engine::msgs::Empty{});
    CHECK(read_state()["map"].as_string().empty());  // 내리면 지도 없음으로
  }
  fs::remove_all(directory);
}
