// viz/qt 의 GUI 없는 로직: 마커 입력 → upsert 요청, map_surface 점 풀기.
#include "marker_draw.hpp"
#include "marker_form.hpp"
#include "surface_decode.hpp"
#include "test_framework.hpp"

#include <cstring>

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

SRF_TEST(viz_surface_decode_splits_loaded_points) {
  srf_engine::msgs::PointCloud2 cloud;
  cloud.width = 2;
  cloud.point_step = 16;
  cloud.fields = {{"x", 0, 7, 1}, {"y", 4, 7, 1}, {"z", 8, 7, 1}, {"rgb", 12, 6, 1}};
  cloud.data.resize(32);
  const float xyz[2][3] = {{1, 2, 3}, {4, 5, 6}};
  const std::uint32_t rgb[2] = {0x00112233, 0x01445566};  // 두 번째는 맨 위 바이트 = 불러온 점
  for (int i = 0; i < 2; ++i) {
    std::memcpy(cloud.data.data() + i * 16, xyz[i], 12);
    std::memcpy(cloud.data.data() + i * 16 + 12, &rgb[i], 4);
  }
  const auto parts = decode_surface(cloud);
  CHECK(parts.has_value());
  CHECK((*parts)[0].count() == 1 && (*parts)[1].count() == 1);
  CHECK((*parts)[1].xyz[2] == 6.0F && (*parts)[1].rgb[0] == 0x445566);
  cloud.data.resize(10);
  CHECK(!decode_surface(cloud).has_value());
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
