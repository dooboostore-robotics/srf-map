#include "core/floor_maps.hpp"

#include <algorithm>

#include "srf_viz/core/i18n.hpp"

namespace srf_map::viz {

using srf_viz::i18n::text;
using Kind = FloorChoice::Kind;

namespace {
std::string ids(const MapEntry& map) { return map_id_text({map}, map.name, false); }  // " · 1a2b3c/4d5e6f"
}  // namespace

bool FloorMaps::same(const FloorChoice& a, const FloorChoice& b) {
  if (a.kind != b.kind) return false;
  if (a.kind == Kind::saved && !a.map.id.empty() && !b.map.id.empty()) return a.map.id == b.map.id && a.map.origin == b.map.origin;
  return a.kind == Kind::own || (a.app == b.app && a.map.name == b.map.name);
}

const FloorMaps::App* FloorMaps::find(const std::string& name) const {
  const auto found = std::find_if(apps_.begin(), apps_.end(), [&](const App& app) { return app.name == name; });
  return found == apps_.end() ? nullptr : &*found;
}

const MapEntry* FloorMaps::entry(const App& app, const FloorChoice& choice) {
  const auto found = std::find_if(app.maps.begin(), app.maps.end(), [&](const MapEntry& map) { return same(choice, {Kind::saved, app.name, map}); });
  return found == app.maps.end() ? nullptr : &*found;
}

std::vector<const FloorMaps::App*> FloorMaps::owners(const FloorChoice& choice) const {
  std::vector<const App*> out;
  for (const auto& app : apps_)
    if (choice.kind == Kind::live ? app.name == choice.app : choice.kind == Kind::saved && entry(app, choice) != nullptr) out.push_back(&app);
  return out;
}

std::vector<const FloorMaps::App*> FloorMaps::users(const FloorChoice& choice) const {
  auto out = owners(choice);
  std::erase_if(out, [&](const App* app) { return !same(choice, used_by(*app)); });
  return out;
}

FloorChoice FloorMaps::used_by(const App& app) {
  if (app.loaded.empty()) return {Kind::live, app.name};
  const auto found = std::find_if(app.maps.begin(), app.maps.end(), [&](const MapEntry& map) { return map.name == app.loaded; });
  return {Kind::saved, app.name, found == app.maps.end() ? MapEntry{app.loaded, "", ""} : *found};
}

std::vector<FloorMaps::Group> FloorMaps::groups() const {
  std::vector<Group> out;
  Group common{text("srf-map.map.common_the_same_map_same"), {}};
  const auto is_common = [&](const FloorChoice& choice) { return !choice.map.id.empty() && owners(choice).size() > 1; };
  for (const auto& app : apps_) {
    for (const auto& map : app.maps) {
      const FloorChoice choice{Kind::saved, app.name, map};
      if (!is_common(choice) || std::any_of(common.options.begin(), common.options.end(), [&](const Option& one) { return same(one.choice, choice); })) continue;
      std::string who;
      for (const auto* owner : owners(choice)) who += (who.empty() ? "" : ", ") + owner->label;
      common.options.push_back({choice, map.name + ids(map) + " — " + who});
    }
  }
  if (!common.options.empty()) out.push_back(std::move(common));
  for (const auto& app : apps_) {
    Group mine{app.label, {{{Kind::live, app.name}, text("srf-map.map.current_map_live", app.label.c_str())}}};
    for (const auto& map : app.maps)
      if (const FloorChoice choice{Kind::saved, app.name, map}; !is_common(choice)) mine.options.push_back({choice, app.label + "-" + map.name + ids(map)});
    out.push_back(std::move(mine));
  }
  return out;
}

FloorMaps::Note FloorMaps::note(const std::string& name, const FloorChoice& floor) const {
  const auto* app = find(name);
  if (app == nullptr) return {};
  const FloorChoice used = used_by(*app);
  Note note{used.kind == Kind::live ? text("srf-map.map.slam_running") + " (live)" : app->loaded + ids(used.map), ""};
  if (floor.kind == Kind::live) note.tone = floor.app == name ? "base" : "other";
  if (floor.kind == Kind::saved) note.tone = same(floor, used) ? "same" : "other";
  if (note.tone == "other") note.text += " · " + text("srf-map.map.another_map");
  return note;
}

}  // namespace srf_map::viz
