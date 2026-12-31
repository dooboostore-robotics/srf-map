#pragma once

#include <string>
#include <vector>

#include "core/map_text.hpp"

namespace srf_map::viz {

// What lies on the floor of the 2D and 3D views, one map for all the Apps
struct FloorChoice {
  enum class Kind { own, live, saved };  // every App its own · the map an App has now · a saved map
  Kind kind = Kind::own;
  std::string app;  // live: whose it is. saved: an App that has it
  MapEntry map{};   // saved
};

// What there is to choose for the floor (web map/FloorMapChoice.ts): of each App the map it has now and its saved ones. A map that several Apps have (the same origin and id) stands once, under "common"
class FloorMaps {
 public:
  struct App {
    std::string name, label;     // label: as the viewers write it
    std::vector<MapEntry> maps;  // the saved ones
    std::string loaded;          // which of them it uses. "" = SLAM is making one
  };
  struct Option {
    FloorChoice choice;
    std::string text;
  };
  struct Group {
    std::string title;
    std::vector<Option> options;
  };

  explicit FloorMaps(std::vector<App> apps) : apps_(std::move(apps)) {}

  [[nodiscard]] std::vector<Group> groups() const;
  [[nodiscard]] static bool same(const FloorChoice& a, const FloorChoice& b);
  [[nodiscard]] std::vector<const App*> owners(const FloorChoice& choice) const;  // of a live or saved map. Empty = nobody has it (now)
  [[nodiscard]] std::vector<const App*> users(const FloorChoice& choice) const;   // the owners of a saved map that have it loaded

  // The map an App uses, for the line under its name. tone: base = the floor is its map, same = the floor is the same map, other = another one, whose places may not fit. "" = every App has its own
  struct Note {
    std::string text, tone;
  };
  [[nodiscard]] Note note(const std::string& app, const FloorChoice& floor) const;

 private:
  [[nodiscard]] const App* find(const std::string& name) const;
  [[nodiscard]] static FloorChoice used_by(const App& app);  // its loaded map, else the live one
  [[nodiscard]] static const MapEntry* entry(const App& app, const FloorChoice& choice);  // the saved map as that App has it

  std::vector<App> apps_;
};

}  // namespace srf_map::viz
