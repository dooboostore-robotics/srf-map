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
| Web | `srf_map::viz_web` | `srf_map::viz::register_web_plugins(registry, {"map"})` — the map display (`/plugins/map.js`, no panel): the `map` topic on the 2D and 3D views (hidden while `slam_status` is idle), and what `Fit` fits. The 3D map (`/plugins/map_surface.js`): `Live 3D` (`map_surface`, being accumulated) and `Loaded 3D` on the 3D view (`map_surface_loaded` if it is non-empty, otherwise the points marked as loaded inside `map_surface`). `3D 지도 Style` at the bottom right of the 3D view: `Points`, `Boxes` (each cell filled, so the map looks solid; the data is the same — `Size (m)` is the edge of a box, empty = found from the points), `Voxels` (space in cells of a chosen `Size` from the map origin, 5 cm at first: one rimmed cube per cell that holds at least `Min points` points, in their mean color; a cell that is not drawn may be empty or never seen) or `Mesh` (faces: `map_mesh_loaded` of the loaded map from `map_server`, with the faces being built by the reconstruction node over it) or `Splats` (the gaussian splats of the loaded map, `map_splats_loaded`; WebGL 2). Faces and splats are received only once their style is chosen, with the percentage beside it; without any (or without WebGL), the points stay and the reason is shown. `구멍 채우기` beside it (`없음` none · `작은 구멍만` small holes · `전부` full) sets `fill_holes` of the reconstruction node on every target robot; `불러온 지도 구멍 채우기` closes holes of the loaded map on this screen only, `스플랫 구멍 채우기` sets `fill_holes` of the splat node (see “The hole filling controls” below). `토픽` picks other point / mesh topics than `map_surface` and `point_cloud_reconstruction/mesh`; an app gives its own defaults with `register_web_plugins(registry, {"map"}, {.points = …, .mesh = …})`. All kept in the address (srf-viz docs/web.md) |
| Qt | `srf_map::viz_qt` | `srf_map::viz::register_qt_plugins(registry, {"map_surface"})` (`srf_map_qt_plugins.hpp`) — the `3D 지도` tab: the same two clouds, with the same `Style`, `구멍 채우기`, `Size`, `Min points` and topics, and also on the main 3D view (`3D 화면에도`) |
| Terminal | `srf_map::viz_tui` | `srf_map::viz::MapSurfaceTuiPlugin` (`tui/map_surface_plugin.hpp`, id `map_surface`) — shows and changes `구멍 채우기`; the faces themselves are not drawn |
| Web | `srf_map::viz_web` | `srf_map::viz::register_web_plugins(registry, {"markers"})` (`srf_map_web_plugins.hpp`) — the map markers · zones panel (`/plugins/markers.js`) and the `markers/upsert`·`remove`·`save` RPCs (`map_marker/*` services) |

With several robots in one viewer (see [srf-viz](https://github.com/dooboostore-robotics/srf-viz/blob/main/docs/web.md#multiple-robots-2d-맵--3d-맵)) the `map` plugin adds the **floor map** box of the 2D / 3D map views: one map for all the robots — a robot's live map, or a stored map (grouped as "common" when robots share the same origin · id; fetched with `map/image` when nobody has it loaded) — and a `기준` button per robot to take the map it uses. The `markers` plugin keeps markers and zones per robot and draws each robot's own.

Every map also has an **origin** and an **id** (`map.id`, published with each map in `map_list`) and can be copied between robots with `get_map_file` / `put_map_file` — see [map_catalog](docs/map_catalog.md#map-ids-mapid).

In an app viewer's CMake (after srf-viz): `add_subdirectory(<libs>/srf-map/viz ...)`, then link the target. The panel only calls the node's services, so the viewer does not need the library itself.

### The hole filling controls

They change the view only: saved files and the 2D map stay.

- **`구멍 채우기`** (fill holes; shown while there is a reconstruction node): the faces being built. It is that node's `fill_holes`; the value it started with is marked `(설정 파일 값)` (from the config file). Web, Qt and terminal.
- **`불러온 지도 구멍 채우기`** (fill holes of the loaded map; shown while the loaded map has faces): `없음` (none, at first: as saved) or `지름` (a diameter in m, up to 10). The viewer closes the holes left in the saved faces whose enclosing ball is smaller than this. Remembered per robot. Web and Qt; the terminal draws no faces and does not have it.
- Both close holes by the same rule. A hole with more than 1000 edges around it stays. 5–7 % of the added triangles lie on the back of a face that is already there (measured on two maps at 0.5 m).
- `전부` (full) needs the space the camera saw as empty, so only the node's control and saving have it.
- While the splat node is making splats, its progress (`스플랫 만드는 중 35 % · 약 4 분`, from its `diagnostics`) is beside `스플랫 구멍 채우기` in web, Qt and terminal; when it stopped or cannot use the photos (`level` above 0), the reason is. Saving the map then keeps the splats made so far. When the reconstruction node had to leave the GPU or lost its map, `3D 지도` and the reason are beside `구멍 채우기` (its `diagnostics`).

## License

MIT — see [LICENSE](LICENSE).
