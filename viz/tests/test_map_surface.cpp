// 3D 지도 탭 시험: 진짜 fill_holes 파라미터 → 지금 값 · 바꾸기 · 거절 까닭 · 노드가 없으면 칸이 없다
#include <chrono>
#include <cstdio>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "srf_engine/context.hpp"
#include "srf_engine/msgs/rcl_interfaces.hpp"
#include "srf_engine/node.hpp"
#include "srf_engine/parameter_rpc.hpp"
#include "srf_viz/tui/app.hpp"
#include "srf_viz/tui/testing/tui_driver.hpp"
#include "test_framework.hpp"
#include "tui/map_surface_plugin.hpp"

using namespace std::chrono_literals;

namespace {
bool shows_soon(srf_viz::tui::TuiDriver& drive, const std::string& text) {
  for (int i = 0; i < 700 && !drive.shows(text); ++i) {
    std::this_thread::sleep_for(10ms);
    drive.draw();
  }
  if (!drive.shows(text)) std::puts(drive.last().c_str());
  return drive.shows(text);
}
}  // namespace

SRF_TEST(map_surface_screen_shows_and_changes_the_holes_to_fill) {
  srf_engine::Context context;
  srf_viz::tui::App app(context, {.title = "t"});
  app.install(std::make_unique<srf_map::viz::MapSurfaceTuiPlugin>());
  srf_viz::tui::TuiDriver drive(app, 120, 30);
  drive.press("3");
  CHECK(shows_soon(drive, "면을 만드는 노드가 없다"));
  CHECK(!drive.shows("구멍 채우기"));

  srf_engine::Node node(context, "point_cloud_reconstruction", {{"node_diagnostics_period", 0.0}});
  auto fill = node.declare_parameter<std::string>("fill_holes", std::string("0.3"), [](const std::string& value) {
    if (value == "full") throw srf_engine::ParameterRejectedError("too big");
    return true;
  });
  node.declare_parameter<std::string>("fill_holes_initial", std::string("0.3"));
  CHECK(shows_soon(drive, "구멍 채우기   0.3 m 까지"));
  CHECK(drive.shows("설정 파일 값  0.3 m 까지"));  // 늦게 붙은 노드 · 그 노드의 지름
  drive.press("h").press("up").press("enter");
  CHECK(shows_soon(drive, "구멍 채우기   없음"));
  CHECK(fill.value() == "none");
  drive.press("h").press("down").press("down").press("enter");
  CHECK(shows_soon(drive, "too big"));
  CHECK(fill.value() == "none" && drive.shows("구멍 채우기   없음"));
  drive.press("h").press("down").press("enter");  // 작은 구멍만 → 지름을 묻는다 (처음 글 = 설정 파일 값)
  CHECK(shows_soon(drive, "지름 (m)"));
  drive.type("0.39").press("enter");
  CHECK(shows_soon(drive, "구멍 채우기   0.39 m 까지"));
  CHECK(fill.value() == "0.39");

  // 스플랫 노드의 칸은 따로다
  CHECK(!drive.shows("스플랫 구멍"));
  srf_engine::Node splats(context, "gaussian_splatting", {{"node_diagnostics_period", 0.0}});
  auto splat_fill = splats.declare_parameter<std::string>("fill_holes", std::string("full"));
  CHECK(shows_soon(drive, "스플랫 구멍 채우기  전부"));
  drive.press("g").press("up").press("up").press("enter");
  CHECK(shows_soon(drive, "스플랫 구멍 채우기  없음"));
  CHECK(splat_fill.value() == "none" && fill.value() == "0.39");
}

// 스플랫을 얼마나 만들었나: 노드의 진단의 글 그대로, 노드가 없어지면 감춘다
SRF_TEST(map_surface_screen_shows_how_far_the_splats_are) {
  srf_engine::Context context;
  srf_viz::tui::App app(context, {.title = "t"});
  app.install(std::make_unique<srf_map::viz::MapSurfaceTuiPlugin>());
  srf_viz::tui::TuiDriver drive(app, 120, 30);
  drive.press("3");
  srf_engine::Node node(context, "other");
  const auto tell = [&](const std::string& name, const std::string& message, std::int8_t level = 0) {
    srf_engine::msgs::DiagnosticArray array;
    array.status.push_back({level, name, message, "", {{"steps", "3500"}, {"steps_total", "10000"}, {"remaining_s", "240"}}});
    node.publish(srf_engine::DIAGNOSTICS_TOPIC_NAME, array);
  };
  tell("gaussian_splatting: 스플랫", "만드는 중 35 % · 약 4 분");
  tell("camera: 스플랫", "다른 노드");  // 노드마다 배열을 따로 낸다
  CHECK(shows_soon(drive, "만드는 중 35 % · 약 4 분"));
  CHECK(!drive.shows("다른 노드"));
  tell("gaussian_splatting: 스플랫", "사진을 기다린다");  // 만드는 중일 때만: 불러온 스플랫이 안 온 것처럼 읽히지 않게
  for (int i = 0; i < 100 && drive.shows("만드는 중"); ++i) std::this_thread::sleep_for(10ms), drive.draw();
  CHECK(!drive.shows("만드는 중") && !drive.shows("사진을 기다린다"));
  tell("gaussian_splatting: 스플랫", "멈췄다 — 까닭", 2);  // 탈이 났으면 보인다
  CHECK(shows_soon(drive, "멈췄다 — 까닭"));
  tell("point_cloud_reconstruction: 3D 지도", "cpu 로 바뀌었다 — 까닭", 1);
  tell("other: 3D 지도", "다른 노드의 탈", 1);
  CHECK(shows_soon(drive, "cpu 로 바뀌었다 — 까닭"));
  CHECK(!drive.shows("다른 노드의 탈"));
  tell("point_cloud_reconstruction: 3D 지도", "ok");
  for (int i = 0; i < 100 && drive.shows("cpu 로 바뀌었다"); ++i) std::this_thread::sleep_for(10ms), drive.draw();
  CHECK(!drive.shows("cpu 로 바뀌었다"));
  tell("gaussian_splatting: 스플랫", "만드는 중 36 % · 약 4 분");
  CHECK(shows_soon(drive, "만드는 중 36 %"));
  for (int i = 0; i < 500 && drive.shows("만드는 중"); ++i) std::this_thread::sleep_for(10ms), drive.draw();
  CHECK(!drive.shows("만드는 중"));
}

SRF_TEST(map_surface_screen_sends_what_was_picked_when_the_node_comes_back) {
  namespace rcl = srf_engine::msgs::rcl_interfaces;
  srf_engine::Context context;
  srf_viz::tui::App app(context, {.title = "t"});
  app.install(std::make_unique<srf_map::viz::MapSurfaceTuiPlugin>());
  srf_viz::tui::TuiDriver drive(app, 120, 30);
  auto node = std::make_unique<srf_engine::Node>(context, "point_cloud_reconstruction");
  node->declare_parameter<std::string>("fill_holes", std::string("full"));
  drive.press("3");
  CHECK(shows_soon(drive, "구멍 채우기  전부"));
  drive.press("h").press("up").press("up").press("enter");
  CHECK(shows_soon(drive, "구멍 채우기  없음"));
  node.reset();
  CHECK(shows_soon(drive, "면을 만드는 노드가 없다"));
  // 다시 뜬 노드: 한 Context 는 같은 이름의 노드를 두 번 못 만들어 그 두 서비스를 다른 노드가 낸다
  std::mutex mutex;
  std::string fill = "full";
  srf_engine::Node again(context, "again");
  const auto get = again.create_service<rcl::GetParametersRequest, rcl::GetParametersResponse>("point_cloud_reconstruction/get_parameters", [&](const rcl::GetParametersRequest&) {
    std::lock_guard<std::mutex> lock(mutex);
    return rcl::GetParametersResponse{{srf_engine::parameter_value_message(fill), srf_engine::parameter_value_message(std::string("full"))}};
  });
  const auto set = again.create_service<rcl::SetParametersRequest, rcl::SetParametersResponse>("point_cloud_reconstruction/set_parameters", [&](const rcl::SetParametersRequest& request) {
    std::lock_guard<std::mutex> lock(mutex);
    fill = request.parameters.at(0).value.string_value;
    return rcl::SetParametersResponse{{{.successful = true, .reason = {}}}};
  });
  const auto now = [&] { std::lock_guard<std::mutex> lock(mutex); return fill; };
  for (int i = 0; i < 700 && now() != "none"; ++i) std::this_thread::sleep_for(10ms), drive.draw();
  CHECK(now() == "none");
}
