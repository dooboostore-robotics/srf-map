English · [한국어](README_KO.md)

# srf-map — map files and map markers

> **Summary**: Maps for srf robots. **map_io** reads and writes the nav2 map file format (`map.yaml` + PGM) into `OccupancyGrid`; the **map_marker** node keeps named markers and zones (keepout, speed, …) on the map in one `MapMarkers` message, with add / update / delete services and a `markers.yaml` file.

Part of the [srf family](https://github.com/dooboostore-robotics/srf#the-srf-family): one static library, `srf_map` (CMake target `srf_map::srf_map`), built on [srf-engine](https://github.com/dooboostore-robotics/srf-engine) and [srf-tf](https://github.com/dooboostore-robotics/srf-tf). Moved out of srf-engine (was `srf_engine/nodes/map/`, `srf_engine::nodes::`). The messages (`OccupancyGrid`, `MapMarker`, `MapZone`, `MapMarkers`) stay in srf-engine; node name, services, topics and file formats are unchanged. [srf-nav](https://github.com/dooboostore-robotics/srf-nav)'s map server, map saver, map catalog and costmap filters build on this library.

| Part | Header | Docs |
|---|---|---|
| map_io: `load_map` / `save_map` | [`srf_map/map_io.hpp`](include/srf_map/map_io.hpp) | [map_io](docs/map_io.md) |
| map_marker node + marker / zone helpers (`zones_at`, `speed_limit_at`, `load_markers`, …) | [`srf_map/nodes/map_marker_node.hpp`](include/srf_map/nodes/map_marker_node.hpp) | [map_marker](docs/map_marker.md) |
| `srf_map::MapServerNode` (`map_server`): Serves a yaml + PGM map on the latched `map` topic; `load_map` / `unload_map` services (nav2_map_server) | [`srf_map/nodes/map_server_node.hpp`](include/srf_map/nodes/map_server_node.hpp) | [map_server](docs/map_server.md) |
| `srf_map::MapSaverNode` (`map_saver`): Saves the `map` topic as yaml + PGM via `save_map` | [`srf_map/nodes/map_saver_node.hpp`](include/srf_map/nodes/map_saver_node.hpp) | [map_saver](docs/map_saver.md) |
| `srf_map::MapCatalogNode` (`map_catalog`): Maps by name: load / save / delete / unload, SLAM mode switch, start marker, persists and restores the last map and pose | [`srf_map/nodes/map_catalog_node.hpp`](include/srf_map/nodes/map_catalog_node.hpp) | [map_catalog](docs/map_catalog.md) |
| Map service types `LoadMap` · `SaveMap` · `DeleteMap` and their wire codecs (`srf_map::register_codecs()`) | [`srf_map/map_srv.hpp`](include/srf_map/map_srv.hpp) · [`srf_map/codecs.hpp`](include/srf_map/codecs.hpp) | |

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
| Web | `srf_map::viz_web` | `srf_map::viz::register_web_plugins(registry, {"map"})` — the map display (`/plugins/map.js`, no panel): the `map` topic on the 2D and 3D views (hidden while `slam_status` is idle), and what `Fit` fits. The 3D map (`/plugins/map_surface.js`): `Live 3D` (`map_surface`, being accumulated) and `Loaded 3D` on the 3D view (`map_surface_loaded` if it is non-empty, otherwise the points marked as loaded inside `map_surface`). `3D 지도 Style` at the bottom right of the 3D view: `Points`, `Boxes` (each cell filled, so the map looks solid; the data is the same — `Size (m)` is the edge of a box, empty = found from the points) or `Mesh` (faces: `map_mesh_loaded` of the loaded map from `map_server`, with the faces being built by the reconstruction node over it). The faces are received only while `Mesh` is chosen; without any (or without WebGL), the points stay and the reason is shown. `구멍 채우기` beside it (`없음` none · `작은 구멍만` small holes · `전부` full) sets `fill_holes` of the reconstruction node on every target robot and decides which filled faces of the loaded map are shown (see “The hole filling control” below). `토픽` picks other point / mesh topics than `map_surface` and `point_cloud_reconstruction/mesh`; an app gives its own defaults with `register_web_plugins(registry, {"map"}, {.points = …, .mesh = …})`. All kept in the address (srf-viz docs/web.md) |
| Qt | `srf_map::viz_qt` | `srf_map::viz::register_qt_plugins(registry, {"map_surface"})` (`srf_map_qt_plugins.hpp`) — the `3D 지도` tab: the same two clouds, with the same `Style`, `구멍 채우기`, `Size (m)` and topics, and also on the main 3D view (`3D 화면에도`) |
| Terminal | `srf_map::viz_tui` | `srf_map::viz::MapSurfaceTuiPlugin` (`tui/map_surface_plugin.hpp`, id `map_surface`) — shows and changes `구멍 채우기`; the faces themselves are not drawn |
| Web | `srf_map::viz_web` | `srf_map::viz::register_web_plugins(registry, {"markers"})` (`srf_map_web_plugins.hpp`) — the map markers · zones panel (`/plugins/markers.js`) and the `markers/upsert`·`remove`·`save` RPCs (`map_marker/*` services) |

With several robots in one viewer (see [srf-viz](https://github.com/dooboostore-robotics/srf-viz/blob/main/docs/web.md#multiple-robots-2d-맵--3d-맵)) the `map` plugin adds the **floor map** box of the 2D / 3D map views: one map for all the robots — a robot's live map, or a stored map (grouped as "common" when robots share the same origin · id; fetched with `map/image` when nobody has it loaded) — and a `기준` button per robot to take the map it uses. The `markers` plugin keeps markers and zones per robot and draws each robot's own.

Every map also has an **origin** and an **id** (`map.id`, published with each map in `map_list`) and can be copied between robots with `get_map_file` / `put_map_file` — see [map_catalog](docs/map_catalog.md#map-ids-mapid).

In an app viewer's CMake (after srf-viz): `add_subdirectory(<libs>/srf-map/viz ...)`, then link the target. The panel only calls the node's services, so the viewer does not need the library itself.

### The hole filling control

It changes the view only: saved files and the 2D map stay. Web, Qt and terminal follow the same rules (srf-viz `core/fill_choice.hpp`, `fill_choice.js`).

- **With a reconstruction node**, the control is that node's value. The value it started with is marked `(설정 파일 값)` (from the config file).
- **Without one**, it chooses how much of the loaded map's filling to show. The value used when saving is marked `(저장된 값)`; it comes from `comment srf_fill_holes` in the header of `surface.ply`. For an older map without that line, only whether it has filled faces is known. What is picked here is sent once when a node appears.
- **`작은 구멍만`** (small holes) takes a diameter in m: above 0, up to 10.
- **For a loaded map the diameter is an estimate.** The saved faces do not say which hole they closed, so filled faces joined by their edges are measured as one hole (diameter of the enclosing ball, in 7 % steps). A small hole attached to a large piece is hidden with it. In a real classroom saved with `full` (walk_1223_1402), one 17 m piece was 94 % of the filled faces: any number hides it, only `전부` (full) shows it.

## License

MIT — see [LICENSE](LICENSE).
