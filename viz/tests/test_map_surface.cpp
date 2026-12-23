// 3D 지도 탭 시험: 진짜 fill_holes 파라미터 → 지금 값 · 바꾸기 · 거절 까닭 · 노드가 없으면 칸이 없다
#include <chrono>
#include <cstdio>
#include <string>
#include <thread>

#include "srf_engine/context.hpp"
#include "srf_engine/msgs.hpp"
#include "srf_engine/node.hpp"
#include "srf_engine/qos.hpp"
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
}

SRF_TEST(map_surface_screen_keeps_what_was_picked_before_the_node_starts) {
  srf_engine::Context context;
  srf_viz::tui::App app(context, {.title = "t"});
  app.install(std::make_unique<srf_map::viz::MapSurfaceTuiPlugin>());
  srf_viz::tui::TuiDriver drive(app, 120, 30);
  srf_engine::Node robot(context, "robot", {{"node_diagnostics_period", 0.0}});
  robot.publish("map_list", srf_engine::msgs::String{R"([{"name":"a","mesh":true,"filled":true,"fill_holes":"full"}])"}, srf_engine::QOS_LATCHED);
  robot.publish("map_name", srf_engine::msgs::String{"a"}, srf_engine::QOS_LATCHED);
  drive.press("3");
  CHECK(shows_soon(drive, "구멍 채우기  전부"));
  drive.press("h").press("up").press("enter");
  CHECK(shows_soon(drive, "구멍 채우기  없음"));
  srf_engine::Node node(context, "point_cloud_reconstruction", {{"node_diagnostics_period", 0.0}});
  auto fill = node.declare_parameter<std::string>("fill_holes", std::string("full"));
  for (int i = 0; i < 700 && fill.value() != "none"; ++i) std::this_thread::sleep_for(10ms), drive.draw();
  CHECK(fill.value() == "none");  // 노드가 생기면 고른 값을 보낸다
}
