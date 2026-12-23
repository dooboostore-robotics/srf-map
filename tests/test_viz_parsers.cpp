// viz/qt 의 GUI 없는 로직: 마커 입력 → upsert 요청.
#include "map3d_topics.hpp"
#include "marker_draw.hpp"
#include "marker_form.hpp"
#include "test_framework.hpp"

using namespace srf_map::viz;

SRF_TEST(viz_marker_form_marker_and_polygon) {
  std::string error;
  MarkerForm form;
  form.kind = "pick";
  form.position = "1.5,-2";
  form.geometry = "z=0.1; yaw=90; size=0.3,0.3,0.2";
  form.properties = "category=can; capacity=5";
  auto marker = make_upsert(form, {"pick_1"}, error);
  CHECK(marker.has_value());
  CHECK(marker->markers.size() == 1 && marker->markers[0].name == "pick_2");  // 자동 이름이 겹치지 않는다
  CHECK(std::abs(yaw_of(marker->markers[0].pose.orientation) - M_PI / 2) < 1e-9);
  CHECK(marker->markers[0].properties.size() == 2);

  form.shape = "polygon";
  form.points = "0,0 1,0 1";
  CHECK(!make_upsert(form, {}, error).has_value());
  form.points = "0,0 1,0 1,1";
  auto zone = make_upsert(form, {}, error);
  CHECK(zone.has_value() && zone->zones[0].polygon.size() == 3);
}

SRF_TEST(viz_marker_draw_color_footprint_label) {
  using srf_engine::msgs::KeyValue;
  CHECK((item_color("keepout", {}) == std::array<int, 3>{255, 82, 72}));
  CHECK((item_color("nope", {}) == std::array<int, 3>{176, 132, 255}));
  CHECK((item_color("info", {KeyValue{"color", "#0a0b0c"}}) == std::array<int, 3>{10, 11, 12}));
  CHECK((item_color("info", {KeyValue{"color", "1,2,3"}}) == std::array<int, 3>{1, 2, 3}));
  CHECK((item_color("info", {KeyValue{"color", "1,2,300"}}) == std::array<int, 3>{92, 156, 255}));  // 범위 밖이면 kind 색

  srf_engine::msgs::MapZone box;
  box.shape = "box";
  box.pose.position = {1, 2, 0};
  box.pose.orientation = {0, 0, std::sin(M_PI / 4), std::cos(M_PI / 4)};  // 90°
  box.size = {2, 1, 1};
  const auto corners = footprint(box);
  CHECK(corners.size() == 4);
  CHECK(std::abs(corners[0].first - 1.5) < 1e-9 && std::abs(corners[0].second - 1.0) < 1e-9);  // (-1,-0.5) 를 90° 돌림
  box.shape = "sphere";
  CHECK(footprint(box).size() == 32);

  srf_engine::msgs::MapMarker m;
  m.name = "can_1";
  m.scale = {0.17, 0.07, 0.04};
  m.pose.position.z = 0.25;
  m.properties = {{"locked", "yes"}, {"class", "can"}, {"pose", "lying"}};
  CHECK(marker_label(m) == "🔒 can_1 can 17×7×4 cm z0.25 누움 0°");

  CHECK(set_field("z=0.1; size=1,2", "size", "3,4,5") == "z=0.1; size=3,4,5");
  CHECK(set_field("z=0.1", "size", "0.5") == "z=0.1; size=0.5");
  CHECK(set_field("", "size", "0.5") == "size=0.5");
}

SRF_TEST(viz_mesh_resend_service_is_next_to_the_topic) {
  CHECK(resend_service("point_cloud_reconstruction/mesh") == "point_cloud_reconstruction/resend_mesh");
  CHECK(resend_service("mesh") == "resend_mesh");
  CHECK(resend_service("map_mesh_loaded") == "map_server/resend_mesh");
}

SRF_TEST(viz_knows_from_the_map_list_how_the_map_was_filled) {
  CHECK(mesh_node("point_cloud_reconstruction/mesh") == "point_cloud_reconstruction" && mesh_node("mesh").empty());
  const std::string list = R"([{"name":"a","mesh":true,"filled":true,"fill_holes":"0.3"},{"name":"b","mesh":true,"filled":false,"fill_holes":""},{"name":"c","mesh":true}])";
  CHECK(saved_fill(list, "a").filled == true && saved_fill(list, "a").value == "0.3");
  CHECK(saved_fill(list, "b").filled == false && saved_fill(list, "b").value.empty());
  for (const char* unknown : {"c", "d", ""}) CHECK(!saved_fill(list, unknown).filled);
}

SRF_TEST(viz_knows_from_the_map_list_whether_the_map_has_faces) {
  const std::string list = R"([{"name":"a","mesh":true},{"name":"b","mesh":false},{"name":"c"}])";
  CHECK(saved_mesh(list, "a") == true && saved_mesh(list, "b") == false && saved_mesh(list, "") == false);
  CHECK(!saved_mesh(list, "c") && !saved_mesh(list, "d") && !saved_mesh("{", "a"));
}
