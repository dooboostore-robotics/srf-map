English · [한국어](README_KO.md)

# srf-map — map files and map markers

> **Summary**: Maps for srf robots. **map_io** reads and writes the nav2 map file format (`map.yaml` + PGM) into `OccupancyGrid`; the **map_marker** node keeps named markers and zones (keepout, speed, …) on the map in one `MapMarkers` message, with add / update / delete services and a `markers.yaml` file.

Part of the [srf family](https://github.com/dooboostore-robotics/srf#the-srf-family): one static library, `srf_map` (CMake target `srf_map::srf_map`), built on [srf-engine](https://github.com/dooboostore-robotics/srf-engine). Moved out of srf-engine (was `srf_engine/nodes/map/`, `srf_engine::nodes::`). The messages (`OccupancyGrid`, `MapMarker`, `MapZone`, `MapMarkers`) stay in srf-engine; node name, services, topics and file formats are unchanged. [srf-nav](https://github.com/dooboostore-robotics/srf-nav)'s map server, map saver, map catalog and costmap filters build on this library.

| Part | Header | Docs |
|---|---|---|
| map_io: `load_map` / `save_map` | [`srf_map/map_io.hpp`](include/srf_map/map_io.hpp) | [map_io](docs/map_io.md) |
| map_marker node + marker / zone helpers (`zones_at`, `speed_limit_at`, `load_markers`, …) | [`srf_map/nodes/map_marker_node.hpp`](include/srf_map/nodes/map_marker_node.hpp) | [map_marker](docs/map_marker.md) |

## Build

Put srf-engine next to this repo (or pass `-DSRF_ENGINE_DIR=`; without either it is fetched from GitHub once):

```bash
git clone https://github.com/dooboostore-robotics/srf-engine.git
git clone https://github.com/dooboostore-robotics/srf-map.git && cd srf-map
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j 4
ctest --test-dir build --output-on-failure      # srf_map_tests
```

In your project, after srf-engine:

```cmake
add_subdirectory(../srf-map srf_map)
target_link_libraries(my_robot PRIVATE srf_map::srf_map)
```

## Viewer plugin

The web viewer panel for this node lives here in `viz/` (like srf-nav's), built only where srf-viz's `srf_viz::web` exists:

| Viewer | Target | Register |
|---|---|---|
| Web | `srf_map::viz_web` | `srf_map::viz::register_web_plugins(registry, {"map"})` — the map display (`/plugins/map.js`, no panel): the `map` topic on the 2D and 3D views (hidden while `slam_status` is idle), and what `Fit` fits |
| Web | `srf_map::viz_web` | `srf_map::viz::register_web_plugins(registry, {"markers"})` (`srf_map_web_plugins.hpp`) — the map markers · zones panel (`/plugins/markers.js`) and the `markers/upsert`·`remove`·`save` RPCs (`map_marker/*` services) |

In an app viewer's CMake (after srf-viz): `add_subdirectory(<libs>/srf-map/viz ...)`, then link the target. The panel only calls the node's services, so the viewer does not need the library itself.

## License

MIT — see [LICENSE](LICENSE).
