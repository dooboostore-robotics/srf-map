// The 3D map of an App: which points are the loaded ones, asking again for faces that got lost, one map for each App
#include <cstdint>
#include <cstring>
#include <string>

#include "core/app_surfaces.hpp"
#include "test_framework.hpp"

namespace msgs = srf_engine::msgs;
using srf_map::viz::AppSurface;
using srf_map::viz::AppSurfaces;

namespace {

msgs::PointCloud2 cloud(std::initializer_list<bool> loaded) {  // points in a line, marked or not as those of the loaded map
  msgs::PointCloud2 out;
  out.height = 1, out.width = static_cast<std::uint32_t>(loaded.size());
  out.point_step = 16, out.row_step = 16 * out.width;
  std::uint32_t offset = 0;
  for (const char* name : {"x", "y", "z", "rgb"}) {
    out.fields.push_back({name, offset, 7, 1});
    offset += 4;
  }
  float x = 0.0F;
  for (const bool marked : loaded) {
    const float at[3] = {x += 1.0F, 0.0F, 0.0F};
    const std::uint32_t rgb = (marked ? 0x01000000U : 0U) | 0x123456U;
    const auto start = out.data.size();
    out.data.resize(start + 16);
    std::memcpy(&out.data[start], at, 12);
    std::memcpy(&out.data[start + 12], &rgb, 4);
  }
  return out;
}

msgs::srf_msgs::Mesh faces(std::uint32_t seq, bool all, int block) {
  msgs::srf_msgs::Mesh out;
  out.seq = seq, out.clear = all, out.block_size_m = 1.0;
  out.block_indices.push_back({block, 0, 0});
  auto& one = out.blocks.emplace_back();
  one.vertices = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}};
  one.triangles = {0, 1, 2};
  return out;
}

}  // namespace

SRF_TEST(points_of_the_loaded_map_come_from_the_map_server_or_are_marked) {
  AppSurface surface;
  CHECK(!surface.new_points());
  surface.take_points(cloud({false, true, true}));
  auto points = surface.new_points();
  CHECK(points && points->live.count() == 1 && points->loaded.count() == 2);
  CHECK(!surface.new_points());  // once for each change
  surface.take_loaded_points(cloud({false, true, false, false}));  // every point of the map server is a loaded one
  points = surface.new_points();
  CHECK(points && points->live.count() == 1 && points->loaded.count() == 4);
  surface.take_loaded_points(cloud({}));  // no map is loaded
  points = surface.new_points();
  CHECK(points && points->loaded.count() == 2);
}

SRF_TEST(faces_that_got_lost_are_asked_for_again) {
  AppSurface surface;
  const auto turn = surface.wants_whole();
  CHECK(turn.has_value() && !surface.wants_whole());  // at first, once
  surface.take_live_faces(faces(5, false, 5));        // waits for the whole
  CHECK(!surface.has_live_faces());
  surface.take_whole_faces(*turn, faces(4, true, 4));
  CHECK(surface.has_live_faces() && !surface.wants_whole());
  surface.take_live_faces(faces(7, false, 7));  // 6 is missing
  const auto again = surface.wants_whole();
  CHECK(again.has_value());
  surface.expect_live_faces();  // another topic meanwhile
  surface.take_whole_faces(*again, faces(7, true, 7));
  CHECK(!surface.has_live_faces());  // the answer of the old one is not taken
  CHECK(surface.wants_whole().has_value());
  surface.want_whole_again();
  CHECK(surface.wants_whole().has_value());
}

SRF_TEST(filled_holes_belong_to_the_faces_they_were_made_for) {
  AppSurface surface;
  surface.take_loaded_faces(faces(0, true, 0));
  const auto revision = surface.loaded_revision();
  (void)surface.changed();
  surface.take_loaded_faces(faces(0, true, 1));
  CHECK(surface.changed());
  surface.set_filled(revision, {});  // of the faces before
  CHECK(!surface.changed());
  surface.set_filled(surface.loaded_revision(), {});
  CHECK(surface.changed());
}

SRF_TEST(each_app_has_its_own_3d_map) {
  AppSurfaces surfaces;
  surfaces.of("a")->take_points(cloud({false}));
  CHECK(!surfaces.of("b")->new_points() && surfaces.of("a")->new_points());
  surfaces.of("a")->take_map_list(R"([{"name": "hall", "mesh": true, "splats": 7}])");
  CHECK(!surfaces.of("a")->saved_faces());  // which map is loaded is not known yet
  surfaces.of("a")->take_map_name("hall");
  CHECK(surfaces.of("a")->saved_faces() == true && surfaces.of("a")->saved_splat_count() == 7U);
  (void)surfaces.of_sender();  // of this process
  surfaces.keep({"b"});
  CHECK(surfaces.all().size() == 2 && surfaces.all().count("a") == 0 && surfaces.all().count("") == 1);
}
