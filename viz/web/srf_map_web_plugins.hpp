#pragma once

#include <string>
#include <vector>

#include "../core/map3d_topics.hpp"
#include "srf_viz/web/viz_web_plugins.hpp"

namespace srf_map::viz {

// Map display "map": /plugins/map.js draws the map topic (nav_msgs/OccupancyGrid) on the 2D and 3D views — the walls,
// free space and unknown cells — and gives Fit its bounds. No panel. configure() adds viz/web/www and relays "map".
class MapWebPlugin final : public srf_viz::web::VizWebPlugin {
 public:
  explicit MapWebPlugin(Map3dTopics topics = {});
  void configure(srf_viz::web::VizWebHost& host) override;

 private:
  Map3dTopics topics_;
};

// Web viewer panel "markers" (지도 마커 · 구역): /plugins/markers.js. configure() adds this repo's viz/web/www and the
// gateway RPCs markers/upsert, markers/remove, markers/save (the map_marker node's services), and relays the
// map_markers topic it draws.
class MarkersWebPlugin final : public srf_viz::web::VizWebPlugin {
 public:
  MarkersWebPlugin();
  void configure(srf_viz::web::VizWebHost& host) override;
};

// Web viewer panel "maps" (Map): /plugins/maps.js — choose, load, unload, save, delete, copy from another robot, filling when saving.
class MapsWebPlugin final : public srf_viz::web::VizWebPlugin {
 public:
  MapsWebPlugin();
  void configure(srf_viz::web::VizWebHost& host) override;
};

// What the panels that work with saved maps share ("maps" here, "mapeditor" of srf-nav): relays map, map_list, map_name, map_status and adds
// map/load, map/save, map/delete, map/unload, map/copy, map/image, map/image_put (the map_catalog services). Adding twice just replaces them.
void add_map_catalog(srf_viz::web::VizWebHost& host);
// slam/config and /plugins/slam_config.js: the SLAM setup running in the app (core/slam_config.hpp). "maps" and srf-nav's "slam" use it.
void add_slam_config(srf_viz::web::VizWebHost& host);

// Adds the plugins named in ids ("map", "maps", "markers") — like srf_viz::web::register_web_plugins. topics: default 3D map topics of the app.
void register_web_plugins(srf_viz::web::VizWebPluginRegistry& registry, const std::vector<std::string>& ids, const Map3dTopics& topics = {});

}  // namespace srf_map::viz
