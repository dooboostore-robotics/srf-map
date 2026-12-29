#pragma once

#include <memory>
#include <string>
#include <vector>

#include "floor_map_plugin.hpp"
#include "map_surface_plugin.hpp"
#include "maps_plugin.hpp"
#include "markers_plugin.hpp"
#include "srf_viz/qt/viz_plugin.hpp"

namespace srf_map::viz {

// Adds the Qt viewer panels named in ids — like srf_viz::qt::register_qt_plugins:
//   "map"         — the map on the floor of the 2D and 3D views, one for all the Apps, and which map each App uses
//   "maps"        — Map: saved maps — load, unload, save, delete, copy from another robot, filling when saving (map_catalog)
//   "markers"     — map markers · zones list, create/edit (map_marker/upsert), delete, save
//   "map_surface" — the 3D map in the 3D view: map_surface (live) and map_surface_loaded points, their faces (map_mesh_loaded, the reconstruction node's mesh) and splats. topics: default names of the app
inline void register_qt_plugins(srf_viz::qt::VizPluginRegistry& registry, const std::vector<std::string>& ids, const Map3dTopics& topics = {}) {
  for (const auto& id : ids) {
    if (id == "map") registry.add(id, [] { return std::make_unique<FloorMapPlugin>(); });
    else if (id == "maps") registry.add(id, [] { return std::make_unique<MapsPlugin>(); });
    else if (id == "markers") registry.add(id, [] { return std::make_unique<MarkersPlugin>(); });
    else if (id == "map_surface") registry.add(id, [topics] { return std::make_unique<MapSurfacePlugin>(topics); });
  }
}

}  // namespace srf_map::viz
