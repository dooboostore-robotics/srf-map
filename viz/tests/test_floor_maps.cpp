#include "core/floor_maps.hpp"
#include "test_framework.hpp"

using srf_map::viz::FloorChoice;
using srf_map::viz::FloorMaps;
using Kind = FloorChoice::Kind;

SRF_TEST(floor_maps_groups_and_notes) {
  const FloorMaps maps({{"a", "a#1", {{"office", "o1", "i1"}, {"old", "", ""}}, "office"},
                        {"b", "b#2", {{"hall", "o1", "i1"}, {"old", "", ""}}, ""}});
  const auto groups = maps.groups();
  CHECK_EQ(groups.size(), 3U);  // common, a, b
  CHECK_EQ(groups[0].options.size(), 1U);  // the same map under two names stands once
  CHECK(groups[0].options[0].text.find("a#1, b#2") != std::string::npos);
  CHECK_EQ(groups[1].options.size(), 2U);  // live and "old": maps without an id are two maps
  const FloorChoice common = groups[0].options[0].choice;
  CHECK_EQ(maps.owners(common).size(), 2U);
  CHECK_EQ(maps.users(common).size(), 1U);
  CHECK_EQ(maps.users(common)[0]->name, std::string("a"));
  CHECK(!FloorMaps::same(groups[1].options[1].choice, groups[2].options[1].choice));
  CHECK_EQ(maps.note("a", {}).tone, std::string());
  CHECK_EQ(maps.note("a", common).tone, std::string("same"));
  CHECK_EQ(maps.note("b", common).tone, std::string("other"));  // it makes its own with SLAM
  CHECK_EQ(maps.note("a", {Kind::live, "a"}).tone, std::string("base"));
  CHECK_EQ(maps.note("b", {Kind::live, "a"}).tone, std::string("other"));
  CHECK(maps.owners({Kind::live, "gone"}).empty());
}
