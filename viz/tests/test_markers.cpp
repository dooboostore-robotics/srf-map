// 마커 · 구역 시험: 진짜 map_markers 토픽 → 목록 글 · 지도 겹침 항목 · 겹침 켜고 끄기
#include <chrono>
#include <thread>

#include "core/marker_catalog.hpp"
#include "tui/markers_plugin.hpp"
#include "srf_engine/context.hpp"
#include "srf_engine/msgs.hpp"
#include "srf_engine/node.hpp"
#include "srf_viz/tui/app.hpp"
#include "srf_viz/tui/testing/tui_driver.hpp"
#include "test_framework.hpp"

using namespace std::chrono_literals;
namespace msgs = srf_engine::msgs;

SRF_TEST(markers_screen_lists_zones_markers_and_toggles_layers) {
  srf_engine::Context context;
  srf_engine::Node robot(context, "robot", {{"node_diagnostics_period", 0.0}});
  srf_viz::tui::App app(context, {.title = "t"});
  app.install(std::make_unique<srf_map::viz::MarkersTuiPlugin>());
  srf_viz::tui::TuiDriver drive(app, 120, 30);

  drive.press("k");  // 탭 글자 = 바로 그 탭
  CHECK(drive.shows("Main › Markers · zones"));
  CHECK(drive.shows("No markers or zones (no map_marker"));

  msgs::MapMarkers data;
  msgs::MapZone room;
  room.name = "room1";
  room.kind = "room";
  room.polygon = {{0, 0, 0}, {2, 0, 0}, {2, 2, 0}, {0, 2, 0}};
  data.zones.push_back(room);
  msgs::MapMarker dock;
  dock.name = "dock";
  dock.kind = "charger";
  dock.persistent = false;
  dock.pose.position.x = 3.0;
  dock.pose.position.y = -1.5;
  data.markers.push_back(dock);
  robot.publish("map_markers", data, srf_engine::QOS_LATCHED);
  for (int i = 0; i < 100 && !drive.shows("zones 1 · markers 1"); ++i) {
    std::this_thread::sleep_for(10ms);
    drive.draw();
  }
  CHECK(drive.shows("zones 1 · markers 1"));
  CHECK(drive.shows("polygon room1  ·  room  (1.00, 1.00, 0.00)"));
  CHECK(drive.shows("● dock  ·  charger (temporary)  (3.00, -1.50, 0.00)"));

  // 지도 겹침 항목
  srf_map::viz::MarkerCatalog catalog(app.store());
  CHECK(catalog.points().size() == 1u && catalog.points()[0].label == "dock");
  CHECK(catalog.areas().size() == 1u && catalog.areas()[0].points.size() == 4u);

  CHECK(drive.shows("On the map: Markers: ● on"));
  drive.press("1").press("enter");
  CHECK(app.map().layer("markers")->visible() == false);
  CHECK(app.map().layer("zones")->visible());
}
