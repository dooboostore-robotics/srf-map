// Map 화면 시험 (srf-nav 없이): 목록 · 불러오기 · 내려놓기 · 저장 이름 · 지우기 확인 · 채우기가 정말 서비스로 나가는지, 로봇에서 로봇으로 복사
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/slam_config.hpp"
#include "core/map_copy.hpp"
#include "core/map_merge.hpp"
#include "srf_engine/action/action_server.hpp"
#include "srf_engine/util/json.hpp"
#include "tui/maps_plugin.hpp"
#include "srf_engine/context.hpp"
#include "srf_engine/msgs.hpp"
#include "srf_engine/net/net_peer.hpp"
#include "srf_engine/node.hpp"
#include "srf_map/codecs.hpp"
#include "srf_map/map_srv.hpp"
#include "srf_map/nodes/map_catalog_node.hpp"
#include "srf_viz/tui/app.hpp"
#include "srf_viz/tui/testing/tui_driver.hpp"
#include "test_framework.hpp"

using namespace std::chrono_literals;
namespace msgs = srf_engine::msgs;

namespace {
template <class Pred>
bool until(srf_viz::tui::TuiDriver& drive, Pred pred) {
  for (int i = 0; i < 300; ++i) {
    drive.draw();
    if (pred()) return true;
    std::this_thread::sleep_for(10ms);
  }
  return false;
}
}  // namespace

SRF_TEST(map_page_lists_loads_saves_unloads_and_confirms_delete) {
  srf_engine::Context context;
  srf_engine::Node robot(context, "robot", {{"node_diagnostics_period", 0.0}});
  std::mutex mutex;
  std::string saved, deleted, loaded;
  bool unloaded = false;
  auto s1 = robot.create_service<msgs::Empty, msgs::Empty>("map_catalog/unload_map", [&](const msgs::Empty&) {
    std::lock_guard<std::mutex> lock(mutex);
    unloaded = true;
    return msgs::Empty{};
  });
  auto s2 = robot.create_service<srf_map::SaveMapRequest, srf_map::SaveMapResponse>("map_catalog/save_map", [&](const srf_map::SaveMapRequest& r) {
    std::lock_guard<std::mutex> lock(mutex);
    saved = r.map_url;
    return srf_map::SaveMapResponse{true, ""};
  });
  auto s3 = robot.create_service<srf_map::DeleteMapRequest, srf_map::DeleteMapResponse>("map_catalog/delete_map", [&](const srf_map::DeleteMapRequest& r) {
    std::lock_guard<std::mutex> lock(mutex);
    deleted = r.map_url;
    return srf_map::DeleteMapResponse{true, ""};
  });
  auto s4 = robot.create_service<srf_map::LoadMapRequest, srf_map::LoadMapResponse>("map_catalog/load_map", [&](const srf_map::LoadMapRequest& r) {
    std::lock_guard<std::mutex> lock(mutex);
    loaded = r.map_url;
    srf_map::LoadMapResponse ok;
    ok.result = srf_map::LoadMapResponse::RESULT_SUCCESS;
    return ok;
  });
  const auto get = [&](std::string& s) { std::lock_guard<std::mutex> lock(mutex); return s; };

  srf_viz::tui::App app(context, {.title = "t"});
  app.install(std::make_unique<srf_map::viz::MapsTuiPlugin>());
  srf_viz::tui::TuiDriver drive(app, 160, 36);
  robot.publish("map_list", msgs::String{R"([{"name":"office","origin":"","id":""},{"name":"lab","origin":"abcdef0123456789","id":"0123456789abcdef"}])"}, srf_engine::QOS_LATCHED);

  robot.publish("map_name", msgs::String{"lab"}, srf_engine::QOS_LATCHED);
  robot.publish("map_status", msgs::String{"loaded lab (localization)"}, srf_engine::QOS_LATCHED);

  drive.open_tab("b");
  CHECK(drive.shows("Main › Map"));
  CHECK(until(drive, [&] { return drive.shows("Loaded map") && drive.shows("loaded lab (localization)") && drive.shows("2 maps."); }));
  CHECK(until(drive, [&] { return drive.shows("2) lab · abcdef/012345"); }));
  CHECK(drive.shows("No saved maps") == false);
  CHECK(!drive.press("esc").press("b").shows("Main › Map"));  // 뒤로
  CHECK(drive.open_tab("b").shows("Main › Map"));

  drive.press("u");  // 항목 키 = 바로 실행
  CHECK(until(drive, [&] { std::lock_guard<std::mutex> lock(mutex); return unloaded && drive.shows("The map is unloaded"); }));

  drive.press("s").press("ctrl+u").type("first").press("enter");  // 저장 이름
  CHECK(until(drive, [&] { return get(saved) == "first" && drive.shows("Saved: first"); }));

  drive.press("s").press("ctrl+u").type("office ").press("enter");  // 있는 이름 (빈칸은 뗀다) → 묻는다
  CHECK(until(drive, [&] { return drive.shows("\"office\" is already there. Overwrite it?"); }));
  drive.press("n");
  std::this_thread::sleep_for(50ms);
  CHECK(get(saved) == "first");
  drive.press("s").press("ctrl+u").type("office ").press("enter").press("y");
  CHECK(until(drive, [&] { return get(saved) == "office" && drive.shows("Saved: office"); }));  // 답이 오기 전에는 "처리 중" 창이 키를 먹는다

  drive.press("1").press("enter");
  drive.press("enter");  // office → 불러오기
  CHECK(until(drive, [&] { return get(loaded) == "office" && drive.shows("loading office"); }));

  drive.press("2").press("enter").press("down").press("enter");  // lab → 지우기 → 확인 창
  CHECK(drive.shows("Delete it?"));
  drive.press("n");  // 아니오 → 안 지운다
  std::this_thread::sleep_for(50ms);
  CHECK(get(deleted).empty());
  drive.press("2").press("enter").press("down").press("enter").press("y");
  CHECK(until(drive, [&] { return get(deleted) == "lab"; }));
}

// 적용된 구성: 이름을 모르는 노드들에서도 내는 토픽으로 SLAM 을 찾고, 플러그인 · 켜진 기능 · Hz · 진단의 말 · 채우기 값을 읽고 바꾼다
SRF_TEST(slam_config_reads_the_nodes_of_the_running_app) {
  srf_engine::Context::Options robot_options, viz_options;
  robot_options.network.security = false, robot_options.network.name = "robot", robot_options.network.host = "127.0.0.1", robot_options.network.port = 0;
  srf_engine::Context robot(robot_options);
  viz_options.network.security = false, viz_options.network.name = "viz", viz_options.network.add_server("127.0.0.1", robot.peer_network()->port());
  srf_engine::Context viz(viz_options);

  srf_engine::Node slam(robot, "my_slam"), other(robot, "camera");
  slam.declare_parameter<bool>("level", true);
  slam.declare_parameter<bool>("off", false);
  slam.declare_parameter<double>("map_mesh_memory_mb", 100.0);
  slam.declare_parameter<std::string>("fill_holes_3d", "full", [](const std::string& value) { return value != "bad"; });
  slam.declare_parameter<std::string>("fill_holes_3d_initial", "full");
  slam.declare_parameter<std::string>("fill_holes_2d", "0.2");
  slam.declare_parameter<std::string>("fill_holes_2d_initial", "none");
  auto plugins = slam.create_service<msgs::String, msgs::String>("my_slam/list_plugins", [](const msgs::String&) {
    return msgs::String{R"({"loop":{"current":"a::Closer","available":[{"name":"a::Closer","description":"d"}]}})"};
  });
  auto scans = slam.subscribe<msgs::LaserScan>("scan", [](const msgs::LaserScan&) {});
  std::atomic<bool> stop{false};
  std::thread driver([&] {
    while (!stop) {
      other.publish("scan", msgs::LaserScan{});
      msgs::DiagnosticArray said;
      said.status.resize(1);
      said.status[0].level = 1, said.status[0].name = "my_slam: scan", said.status[0].message = "아직 안 쓴다";
      other.publish(srf_engine::DIAGNOSTICS_TOPIC_NAME, said);
      std::this_thread::sleep_for(50ms);
    }
  });

  srf_map::viz::SlamConfigReader reader(viz);
  CHECK(reader.read("").nodes.empty());  // slam_status 를 내는 노드가 없다
  slam.publish("slam_status", msgs::String{"idle"}, srf_engine::QOS_LATCHED);
  srf_map::viz::SlamConfig config;
  for (int i = 0; i < 100 && (config.nodes.empty() || !config.nodes[0].inputs[0].hz || config.nodes[0].inputs[0].note.empty()); ++i) std::this_thread::sleep_for(100ms), config = reader.read("robot");
  CHECK(config.started);
  CHECK_EQ(std::size_t{1}, config.nodes.size());
  const auto& node = config.nodes[0];
  CHECK_EQ(std::string("my_slam"), node.name);
  CHECK_EQ(std::string("a::Closer"), node.plugins.at(0).name);
  CHECK(node.features == std::vector<std::string>{"level"});
  CHECK_EQ(std::string("scan"), node.inputs[0].name);
  CHECK(node.inputs[0].hz.value_or(0.0) > 5.0 && node.inputs[0].hz.value_or(0.0) < 25.0);
  CHECK(node.inputs[0].note == "아직 안 쓴다" && node.inputs[0].attention);
  CHECK(config.save && config.save->faces && config.save->fill_3d == "full");
  CHECK_EQ(std::size_t{3}, srf_map::viz::fill_2d_choices(*config.save).size());  // 지금 값이 지름이면 그것도 고를 것에 있다

  const std::vector<srf_engine::net::AppFilter> to{srf_engine::net::app_named("robot")};
  CHECK(srf_map::viz::set_text_parameter(viz, to, "my_slam", "fill_holes_3d", "0.3").empty());
  CHECK_EQ(std::string("0.3"), reader.read("robot", true).save->fill_3d);  // 막 바꾼 것은 바로
  CHECK(!srf_map::viz::set_text_parameter(viz, to, "my_slam", "fill_holes_3d", "bad").empty());
  CHECK(!srf_map::viz::set_text_parameter(viz, to, "none", "fill_holes_3d", "0.3").empty());

  // 터미널 화면: 저장할 때 채우기 (구성은 srf-nav 의 SLAM 화면)
  srf_viz::tui::App app(viz, {.title = "t"});
  app.install(std::make_unique<srf_map::viz::MapsTuiPlugin>());
  srf_viz::tui::TuiDriver drive(app, 140, 50);
  slam.publish("map_list", msgs::String{"[]"}, srf_engine::QOS_LATCHED);  // 화면은 제가 받는 토픽을 내는 앱을 고른다
  drive.open_tab("b");
  CHECK(until(drive, [&] { return drive.shows("Fill 3D on save: up to 0.3 m") && drive.shows("2D on save: small gaps"); }));
  drive.press("f").press("down").press("enter");  // 작은 구멍만 → 전부
  CHECK(until(drive, [&] { return drive.shows("Fill 3D on save: All of it"); }));
  CHECK_EQ(std::string("full"), slam.get_parameter_as<std::string>("fill_holes_3d"));
  stop = true;
  driver.join();
}

// 지도 복사: 있는 파일은 모두 (SLAM 을 잇는 keyframe_clouds.bin 까지), 없는 것은 건너뛰고, 꼭 있어야 하는 것이 없으면 까닭을 던진다.
//   덮어쓰면 옛 지도의 3D · 금지 구역이 섞이지 않고 (.bak 으로 남는다), 도중에 끊기면 옛 지도가 그대로다
SRF_TEST(map_copy_takes_every_file_of_the_map) {
  namespace fs = std::filesystem;
  const fs::path root = fs::temp_directory_path() / ("srf_map_viz_copy_" + std::to_string(getpid())), there = root / "office-2";
  fs::remove_all(root);
  fs::create_directories(there);
  srf_engine::Context::Options options[3];
  options[0].network.name = "from", options[1].network.name = "to", options[2].network.name = "viz";
  for (auto& one : options) one.network.security = false;
  for (int i = 0; i < 2; ++i) options[i].network.host = "127.0.0.1", options[i].network.port = 0;
  srf_map::register_codecs();
  srf_engine::Context from(options[0]), to(options[1]);
  for (auto* app : {&from, &to}) options[2].network.add_server("127.0.0.1", app->peer_network()->port());
  srf_engine::Context viz(options[2]);
  srf_engine::Node reader(from, "from");
  const std::map<std::string, std::string> files{{"map.yaml", "y"}, {"map.pgm", "p"}, {"map.id", "i\ni\n"}, {"slam_state.bin", "s"}, {"keyframe_clouds.bin", std::string(200000, 'k')}};
  auto get = reader.create_service<srf_map::GetMapFileRequest, srf_map::GetMapFileResponse>("map_catalog/get_map_file", [&](const srf_map::GetMapFileRequest& r) {
    srf_map::GetMapFileResponse out;
    if (r.name == "other") {
      if (r.file == "map.yaml" || r.file == "map.pgm" || r.file == "surface.ply") out.result = true, out.data = {'o', 't', 'h', 'e', 'r'};
      return out;
    }
    if (r.name == "cut" && r.file == "map.yaml") return out;  // 다른 파일은 다 갔는데 마지막이 안 온다
    if (const auto found = files.find(r.file); r.name != "none" && found != files.end()) out.result = true, out.data.assign(found->second.begin(), found->second.end());
    else out.message = "none";
    return out;
  });
  const auto text = [](const fs::path& path) { std::ifstream in(path); return std::string{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()}; };
  const std::vector<std::string> before{"map.yaml", "map.pgm", "map.id", "markers.yaml", "surface.ply", "splats.ply", "slam_state.bin", "keyframe_clouds.bin"};
  for (const auto& file : before) std::ofstream(there / file) << "old\nold\n";
  srf_map::MapCatalogNode catalog(to, "map_catalog", {{"maps_directory", root.string()}, {"list_period", 10.0}});
  const auto a = srf_engine::net::app_named("from"), b = srf_engine::net::app_named("to");
  const auto unfinished = [&] { return static_cast<int>(std::count_if(fs::directory_iterator(root), fs::directory_iterator(), [](const auto& entry) { return entry.path().string().ends_with(".copying"); })); };
  const auto copy = [&](const std::string& name, const std::string& as) {
    try {
      srf_map::viz::copy_map_files(viz, a, b, name, as);
      return std::string();
    } catch (const std::exception& e) {
      return std::string(e.what());
    }
  };
  std::string error = "-";
  for (int i = 0; i < 100 && !error.empty(); ++i) {  // 이어질 때까지
    error = copy("office", "first");
    if (!error.empty()) std::this_thread::sleep_for(50ms);
  }
  CHECK_EQ(std::string(), error);
  for (const auto& [name, bytes] : files) CHECK(text(root / "first" / name) == bytes);
  for (const char* name : {"none", "cut"}) CHECK(!copy(name, "office-2").empty());
  for (const auto& file : before) CHECK(text(there / file) == "old\nold\n" && !fs::exists(there / (file + ".bak")));
  CHECK_EQ(0, unfinished());
  fs::create_directories(root / "office-2.0123abcd.copying");
  std::ofstream(root / "office-2.0123abcd.copying" / "surface.ply") << "left by a broken copy";
  CHECK_EQ(std::string(), copy("office", "office-2"));
  for (const auto& file : before) {
    const auto sent = files.find(file);
    CHECK(sent == files.end() ? !fs::exists(there / file) : text(there / file) == sent->second);
    CHECK_EQ(std::string("old\nold\n"), text(there / (file + ".bak")));
  }
  CHECK_EQ(0, unfinished());
  // 로봇이 아닌 곳의 파일로도 (웹에서 고른 파일): 고르지 않은 것은 건너뛰고, 꼭 있어야 하는 것이 없으면 까닭을 던진다
  const auto put = [&](std::map<std::string, std::string> picked) {
    try {
      srf_map::viz::copy_map_files(viz, [&](const std::string& file, std::vector<std::uint8_t>& data, std::string&) { data.assign(picked[file].begin(), picked[file].end()); return !data.empty(); }, b, "picked");
      return true;
    } catch (const std::exception&) {
      return false;
    }
  };
  CHECK(!put({{"map.yaml", "y"}}) && !fs::exists(root / "picked"));
  CHECK(put({{"map.yaml", "y"}, {"map.pgm", "p"}, {"surface.ply", "s"}}));
  CHECK(text(root / "picked" / "map.yaml") == "y" && text(root / "picked" / "surface.ply") == "s" && !fs::exists(root / "picked" / "slam_state.bin"));
  // 같은 이름으로 두 복사가 겹친다: 늦은 쪽이 통째로 바꾸거나 거절된다. 두 지도의 파일이 섞이지 않는다
  for (int i = 0; i < 10; ++i) {
    std::string one, two;
    std::thread first([&] { one = copy("office", "office-2"); }), second([&] { two = copy("other", "office-2"); });
    first.join();
    second.join();
    CHECK(one.empty() || two.empty());
    const bool other = fs::exists(there / "surface.ply");
    CHECK_EQ(other ? std::string("other") : std::string("y"), text(there / "map.yaml"));
    CHECK_EQ(other ? std::string("other") : std::string("p"), text(there / "map.pgm"));
    CHECK(fs::exists(there / "slam_state.bin") == !other && fs::exists(there / "keyframe_clouds.bin") == !other);
    CHECK_EQ(0, unfinished());
  }
  fs::remove_all(root);
}

// 지도 합치기: 다른 앱의 지도는 "이름@App" 으로 복사해 쓰고, 되든 안 되든 그 복사본만 지운다. 까닭은 그대로 오고, 취소가 간다
SRF_TEST(map_merge_borrows_maps_of_other_apps_and_returns_the_reason) {
  using srf_engine::Json;
  using String = msgs::String;
  srf_engine::Context::Options options[3];
  options[0].network.name = "from", options[1].network.name = "to", options[2].network.name = "viz";
  for (auto& one : options) one.network.security = false;
  for (int i = 0; i < 2; ++i) options[i].network.host = "127.0.0.1", options[i].network.port = 0;
  srf_map::register_codecs();
  srf_engine::Context from(options[0]), to(options[1]);
  for (auto* app : {&from, &to}) options[2].network.add_server("127.0.0.1", app->peer_network()->port());
  srf_engine::Context viz(options[2]);
  srf_engine::Node reader(from, "from"), writer(to, "to");
  auto get = reader.create_service<srf_map::GetMapFileRequest, srf_map::GetMapFileResponse>("map_catalog/get_map_file", [](const srf_map::GetMapFileRequest&) { return srf_map::GetMapFileResponse{true, "", {1}}; });
  auto put = writer.create_service<srf_map::PutMapFileRequest, srf_map::PutMapFileResponse>("map_catalog/put_map_file", [](const srf_map::PutMapFileRequest&) { return srf_map::PutMapFileResponse{true, ""}; });
  std::mutex mutex;
  std::vector<std::string> deleted, asked;
  auto replace = writer.create_service<String, String>("map_catalog/replace_map", [](const String&) { return String{R"({"ok":true})"}; });
  auto remove = writer.create_service<srf_map::DeleteMapRequest, srf_map::DeleteMapResponse>("map_catalog/delete_map", [&](const srf_map::DeleteMapRequest& r) {
    std::lock_guard<std::mutex> lock(mutex);
    deleted.push_back(r.map_url);
    return srf_map::DeleteMapResponse{true, ""};
  });
  const auto b = srf_engine::net::app_named("to");
  srf_engine::ActionServer<String, String, String> server(writer, srf_map::MAP_MERGE_ACTION, [&](auto& handle) {
    const Json goal = Json::parse(handle.goal().data).value_or(Json::object());
    {
      std::lock_guard<std::mutex> lock(mutex);
      asked.clear();
      for (const auto& map : goal["maps"].as_array()) asked.push_back(map.as_string());
    }
    if (goal["name"].as_string() == "slow") {
      for (int i = 0; i < 500 && !handle.is_cancel_requested(); ++i) handle.publish_feedback(String{R"({"progress":0.5,"stage":"x"})"}), std::this_thread::sleep_for(10ms);
      return String{R"({"ok":false,"reason":"cancelled"})"};
    }
    if (goal["name"].as_string() == "bad") return String{R"({"ok":false,"reason":"cannot place 'hall': too few walls in common"})"};
    return String{R"({"ok":true,"maps":[{"name":"office"},{"name":"hall","matched_m":9.0,"overlap_m2":30.0,"agreement":0.95,"wall_offset_cm":1.2}]})"};
  });
  for (int i = 0; i < 200 && (!srf_map::viz::can_merge_maps(viz, b) || viz.services().owners("map_catalog/get_map_file").empty()); ++i) std::this_thread::sleep_for(20ms);
  CHECK(srf_map::viz::can_merge_maps(viz, b));
  CHECK(!srf_map::viz::can_merge_maps(viz, srf_engine::net::app_named("from")));

  const std::vector<srf_map::viz::MergeMap> maps{{"", "office"}, {"from", "hall"}};
  const auto merge = [&](const std::string& name, const std::function<bool(double, const std::string&)>& proceed) -> std::string {
    try {
      return srf_map::viz::merge_maps(viz, b, maps, {"office", "hall@from"}, name, proceed);
    } catch (const std::exception& error) {
      return std::string("! ") + error.what();
    }
  };
  const auto go = [](double, const std::string&) { return true; };
  CHECK(merge("both", go).find("30 m²") != std::string::npos);
  CHECK(asked == (std::vector<std::string>{"office", "hall@from-2"}));  // 있던 hall@from 은 안 덮는다
  CHECK(deleted == std::vector<std::string>{"hall@from-2"});
  CHECK_EQ(std::string("! cannot place hall: too few walls in common"), merge("bad", go));
  CHECK_EQ(std::size_t{2}, deleted.size());
  CHECK_EQ(std::string("! cancelled"), merge("slow", [](double progress, const std::string&) { return progress < 0.4; }));
  CHECK_EQ(std::size_t{3}, deleted.size());

  std::atomic<bool> closing{false};  // 창을 닫는다 (run_in_background): 합치기가 끝나기를 기다리지 않는다
  srf_engine::net::detail::call_stop() = &closing;
  const auto begin = std::chrono::steady_clock::now();
  CHECK_EQ(std::string("! cancelled"), merge("slow", [&](double progress, const std::string&) { return closing = progress > 0.4, true; }));
  CHECK(std::chrono::steady_clock::now() - begin < 2s);
  srf_engine::net::detail::call_stop() = nullptr;
}

// 터미널: map_merge 가 없는 앱이면 못 누르고, 있으면 불러온 지도 + 고른 것 + 새 이름이 그대로 간다
SRF_TEST(map_page_merges_the_loaded_map_with_the_chosen_ones) {
  using srf_engine::Json;
  using String = msgs::String;
  srf_engine::Context context;
  srf_engine::Node robot(context, "robot", {{"node_diagnostics_period", 0.0}});
  srf_viz::tui::App app(context, {.title = "t"});
  app.install(std::make_unique<srf_map::viz::MapsTuiPlugin>());
  srf_viz::tui::TuiDriver drive(app, 160, 36);
  robot.publish("map_list", String{R"([{"name":"hall"},{"name":"lab"},{"name":"office"}])"}, srf_engine::QOS_LATCHED);
  robot.publish("map_name", String{"lab"}, srf_engine::QOS_LATCHED);
  drive.open_tab("b");
  CHECK(until(drive, [&] { return drive.shows("3) office"); }));
  drive.press("j");
  CHECK(!drive.shows("Maps to add to lab"));
  std::mutex mutex;
  std::string asked;
  srf_engine::ActionServer<String, String, String> server(robot, srf_map::MAP_MERGE_ACTION, [&](auto& handle) {
    std::lock_guard<std::mutex> lock(mutex);
    asked = handle.goal().data;
    return String{R"({"ok":false,"reason":"a map has no walls"})"};
  });
  drive.press("j");
  CHECK(until(drive, [&] { return drive.shows("Maps to add to lab"); }));
  drive.press("down").press("space").press("enter");  // hall · office 가운데 office
  CHECK(until(drive, [&] { return drive.shows("lab-merged"); }));
  drive.press("enter");
  CHECK(until(drive, [&] { return drive.shows("Not merged, nothing was made: a map has no walls"); }));
  const Json goal = Json::parse(asked).value_or(Json::object());
  CHECK_EQ(std::string("lab-merged"), goal["name"].as_string());
  CHECK(goal["maps"].as_array().size() == 2 && goal["maps"].as_array()[0].as_string() == "lab" && goal["maps"].as_array()[1].as_string() == "office");
}
