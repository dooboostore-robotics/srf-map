#pragma once

#include <memory>
#include <string>
#include <vector>

#include "map_surface_plugin.hpp"
#include "markers_plugin.hpp"
#include "srf_viz/qt/viz_plugin.hpp"

namespace srf_map::viz {

// Adds the Qt viewer panels named in ids — like srf_viz::qt::register_qt_plugins:
//   "markers"     — map markers · zones list, create/edit (map_marker/upsert), delete, save
//   "map_surface" — "3D 지도" tab: map_surface (live) and map_surface_loaded points
inline void register_qt_plugins(srf_viz::qt::VizPluginRegistry& registry, const std::vector<std::string>& ids) {
  for (const auto& id : ids) {
    if (id == "markers") registry.add(id, [] { return std::make_unique<MarkersPlugin>(); });
    else if (id == "map_surface") registry.add(id, [] { return std::make_unique<MapSurfacePlugin>(); });
  }
}

}  // namespace srf_map::viz
