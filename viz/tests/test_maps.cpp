// Map 화면 시험 (srf-nav 없이): 목록 · 불러오기 · 내려놓기 · 저장 이름 · 지우기 확인 · 채우기가 정말 서비스로 나가는지, 로봇에서 로봇으로 복사
#include <atomic>
#include <chrono>
#include <map>
#include <mutex>
#include <string>
#include <thread>

#include "core/slam_config.hpp"
#include "core/map_copy.hpp"
#include "tui/maps_plugin.hpp"
#include "srf_engine/context.hpp"
#include "srf_engine/msgs.hpp"
#include "srf_engine/net/net_peer.hpp"
#include "srf_engine/net/origin.hpp"
#include "srf_engine/node.hpp"
#include "srf_map/codecs.hpp"
#include "srf_map/map_srv.hpp"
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

  drive.press("b");  // 메뉴 글자 = 바로 그 화면
  CHECK(drive.shows("Main › Map"));
  CHECK(until(drive, [&] { return drive.shows("Loaded map") && drive.shows("loaded lab (localization)") && drive.shows("2 maps."); }));
  CHECK(until(drive, [&] { return drive.shows("2) lab · abcdef/012345"); }));
  CHECK(drive.shows("No saved maps") == false);
  CHECK(!drive.press("m").shows("Main › Map"));  // m 은 어디서나 메인
  CHECK(drive.press("b").shows("Main › Map"));

  drive.press("u");  // 항목 키 = 바로 실행
  CHECK(until(drive, [&] { std::lock_guard<std::mutex> lock(mutex); return unloaded && drive.shows("The map is unloaded"); }));

  drive.press("s").press("ctrl+u").type("first").press("enter");  // 저장 이름
  CHECK(until(drive, [&] { return get(saved) == "first" && drive.shows("Saved: first"); }));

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
  drive.press("b");
  CHECK(until(drive, [&] { return drive.shows("Fill 3D on save: up to 0.3 m") && drive.shows("2D on save: small gaps"); }));
  drive.press("f").press("down").press("enter");  // 작은 구멍만 → 전부
  CHECK(until(drive, [&] { return drive.shows("Fill 3D on save: All of it"); }));
  CHECK_EQ(std::string("full"), slam.get_parameter_as<std::string>("fill_holes_3d"));
  stop = true;
  driver.join();
}

// 지도 복사: 있는 파일은 모두 (SLAM 을 잇는 keyframe_clouds.bin 까지), 없는 것은 건너뛰고, 꼭 있어야 하는 것이 없으면 까닭을 던진다
SRF_TEST(map_copy_takes_every_file_of_the_map) {
  srf_engine::Context::Options options[3];
  options[0].network.name = "from", options[1].network.name = "to", options[2].network.name = "viz";
  for (auto& one : options) one.network.security = false;
  for (int i = 0; i < 2; ++i) options[i].network.host = "127.0.0.1", options[i].network.port = 0;
  srf_map::register_codecs();
  srf_engine::Context from(options[0]), to(options[1]);
  for (auto* app : {&from, &to}) options[2].network.add_server("127.0.0.1", app->peer_network()->port());
  srf_engine::Context viz(options[2]);
  srf_engine::Node reader(from, "from"), writer(to, "to");
  const std::map<std::string, std::string> files{{"map.yaml", "y"}, {"map.pgm", "p"}, {"map.id", "i"}, {"markers.yaml", "m"}, {"surface.ply", "f"}, {"slam_state.bin", "s"}, {"keyframe_clouds.bin", std::string(200000, 'k')}};
  std::mutex mutex;
  std::map<std::string, std::string> written;
  auto get = reader.create_service<srf_map::GetMapFileRequest, srf_map::GetMapFileResponse>("map_catalog/get_map_file", [&](const srf_map::GetMapFileRequest& r) {
    srf_map::GetMapFileResponse out;
    if (const auto found = files.find(r.file); r.name == "office" && found != files.end()) out.result = true, out.data.assign(found->second.begin(), found->second.end());
    else out.message = "none";
    return out;
  });
  auto put = writer.create_service<srf_map::PutMapFileRequest, srf_map::PutMapFileResponse>("map_catalog/put_map_file", [&](const srf_map::PutMapFileRequest& r) {
    std::lock_guard<std::mutex> lock(mutex);
    written[r.name + "/" + r.file].assign(r.data.begin(), r.data.end());
    srf_map::PutMapFileResponse out;
    out.result = true;
    return out;
  });
  const auto a = srf_engine::net::app_named("from"), b = srf_engine::net::app_named("to");
  std::string error;
  for (int i = 0; i < 100; ++i) {  // 이어질 때까지
    try {
      srf_map::viz::copy_map_files(viz, a, b, "office", "office-2");
      error.clear();
      break;
    } catch (const std::exception& e) {
      error = e.what();
      std::this_thread::sleep_for(50ms);
    }
  }
  CHECK_EQ(std::string(), error);
  CHECK_EQ(files.size(), written.size());
  for (const auto& [name, bytes] : files) CHECK(written["office-2/" + name] == bytes);
  bool refused = false;
  try {
    srf_map::viz::copy_map_files(viz, a, b, "none", "x");
  } catch (const std::exception&) {
    refused = true;
  }
  CHECK(refused);
}
