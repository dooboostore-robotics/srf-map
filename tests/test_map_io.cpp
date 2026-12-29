#include <unistd.h>

#include <filesystem>
#include <string>

#include "srf_map/map_io.hpp"

#include "test_framework.hpp"

SRF_TEST(map_io_save_and_load_roundtrip) {
  srf_engine::msgs::OccupancyGrid grid;
  grid.header = srf_engine::msgs::Header{1.0, "map"};
  grid.info.resolution = 0.05;
  grid.info.width = 3;
  grid.info.height = 2;
  grid.info.origin.position = {-1.0, 2.0, 0.0};
  grid.info.origin.orientation.w = 1.0;
  grid.data = {0, 100, -1, 50, 0, -1};
  const auto directory = std::filesystem::temp_directory_path() / ("srf_map_io_test_" + std::to_string(getpid()));
  std::filesystem::remove_all(directory);
  const std::string yaml = srf_map::save_map(grid, (directory / "map").string());
  CHECK(std::filesystem::exists(yaml));
  CHECK(std::filesystem::exists(directory / "map.pgm"));
  const auto loaded = srf_map::load_map(yaml, "map", 2.0);
  CHECK_EQ(loaded.info.width, 3U);
  CHECK_EQ(loaded.info.height, 2U);
  CHECK_NEAR(loaded.info.resolution, 0.05, 1e-9);
  CHECK_NEAR(loaded.info.origin.position.x, -1.0, 1e-9);
  CHECK_NEAR(loaded.info.origin.position.y, 2.0, 1e-9);
  CHECK_EQ(loaded.data.size(), static_cast<std::size_t>(6));
  CHECK(loaded.data[1] >= 50);   // 벽
  CHECK(loaded.data[0] == 0);    // 빈 곳
  CHECK(loaded.data[2] < 0);     // 모름
  std::filesystem::remove_all(directory);
}

SRF_TEST(map_io_parse_map_from_bytes) {  // the map of another robot: no file here
  const std::string yaml = "image: map.pgm\nresolution: 0.1\norigin: [1.0, -2.0, 0.0]\n";
  std::string asked;
  const auto image = [&](const std::string& name) { asked = name; return std::string("P5\n# a comment\n2 1\n255\n") + '\0' + static_cast<char>(254); };
  const auto map = srf_map::parse_map(yaml, image);
  CHECK_EQ(asked, std::string("map.pgm"));
  CHECK_EQ(map.info.width, 2U);
  CHECK_NEAR(map.info.origin.position.y, -2.0, 1e-9);
  CHECK(map.data[0] == 100 && map.data[1] == 0);
  bool refused = false;
  try { (void)srf_map::parse_map(yaml, [](const std::string&) { return std::string("P5\n9 9\n255\nx"); }); } catch (const srf_map::MapIoError&) { refused = true; }
  CHECK(refused);
}
