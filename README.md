English · [한국어](README_KO.md)

# srf-map — map files and map markers

**Give places a name. Give rooms a rule.** Map files, markers and zones for robots in C++, in the map format of Nav2. [See it on the site](https://dooboostore-robotics.github.io/package/srf-map).

![Top view of a map with two named markers and two zones drawn as blue rectangles](docs/images/front/hero.jpg)

*Two markers, two zones (blue) and a robot on the 2D map of a simulated room, in the web viewer. Red dots are the lidar.*

| Save and load by name | Mark places | Set rules |
|---|---|---|
| A map folder holds the 2D map, the 3D map and the markers. Load, save and delete it by name, also from the viewer. | Put a named marker on the dock or the shelf, and any node can look it up. | Draw a zone where the robot must not go, or must go slowly. [srf-nav](https://github.com/dooboostore-robotics/srf-nav) keeps to it. |

## Try it: slow at the door

One zone on the map, two questions: how fast may I go here, and there?

```text
at the door: 0.1 m/s
elsewhere: no limit
```

```cpp
#include <cstdio>
#include "srf_map/nodes/map_marker_node.hpp"

int main() {
  const auto markers = srf_map::markers_from_yaml(R"(
zones:
  - name: door
    kind: speed
    polygon: [[0, 0], [2, 0], [2, 1], [0, 1]]
    properties: {speed_limit: 0.1}
)");
  if (const auto limit = srf_map::speed_limit_at(markers, 1.0, 0.5))
    std::printf("at the door: %.1f m/s\n", *limit);
  if (!srf_map::speed_limit_at(markers, 5.0, 5.0)) std::printf("elsewhere: no limit\n");
}
```

The same text can live in the `markers.yaml` of a map folder. Build it as in [Build](#build).

## What is inside

> **Summary**: Maps for srf robots. **map_io** reads and writes the nav2 map file format (`map.yaml` + PGM) into `OccupancyGrid`; the **map_marker** node keeps named markers and zones (keepout, speed, …) on the map in one `MapMarkers` message, with add / update / delete services and a `markers.yaml` file.

Part of the [srf family](https://github.com/dooboostore-robotics/srf#the-srf-family): one static library, `srf_map` (CMake target `srf_map::srf_map`), built on [srf-engine](https://github.com/dooboostore-robotics/srf-engine) and [srf-tf](https://github.com/dooboostore-robotics/srf-tf). Moved out of srf-engine (was `srf_engine/nodes/map/`, `srf_engine::nodes::`). The messages (`OccupancyGrid`, `MapMarker`, `MapZone`, `MapMarkers`) stay in srf-engine; node name, services, topics and file formats are unchanged. The keepout and speed filters of [srf-nav](https://github.com/dooboostore-robotics/srf-nav)'s costmap use it.

| Part | Header | Docs |
|---|---|---|
| map_io: `load_map` / `save_map` | [`srf_map/map_io.hpp`](include/srf_map/map_io.hpp) | [map_io](docs/map_io.md) |
| map_marker node + marker / zone helpers (`zones_at`, `speed_limit_at`, `load_markers`, …) | [`srf_map/nodes/map_marker_node.hpp`](include/srf_map/nodes/map_marker_node.hpp) | [map_marker](docs/map_marker.md) |
| `srf_map::MapServerNode` (`map_server`): Serves a yaml + PGM map on the latched `map` topic; `load_map` / `unload_map` services (nav2_map_server) | [`srf_map/nodes/map_server_node.hpp`](include/srf_map/nodes/map_server_node.hpp) | [map_server](docs/map_server.md) |
| `srf_map::MapSaverNode` (`map_saver`): Saves the `map` topic as yaml + PGM via `save_map` | [`srf_map/nodes/map_saver_node.hpp`](include/srf_map/nodes/map_saver_node.hpp) | [map_saver](docs/map_saver.md) |
| `srf_map::MapCatalogNode` (`map_catalog`): Maps by name: load / save / delete / unload, SLAM mode switch, start marker, persists and restores the last map and pose | [`srf_map/nodes/map_catalog_node.hpp`](include/srf_map/nodes/map_catalog_node.hpp) | [map_catalog](docs/map_catalog.md) |
| Map service types `LoadMap` · `SaveMap` · `DeleteMap` · `GetMapFile` · `PutMapFile` and their wire codecs (`srf_map::register_codecs()`) | [`srf_map/map_srv.hpp`](include/srf_map/map_srv.hpp) · [`srf_map/codecs.hpp`](include/srf_map/codecs.hpp) | [messages](docs/messages.md) |

## Flow

```mermaid
flowchart LR
    U["viewer · app"] -->|"load · save · delete<br/>by name"| C["map_catalog"]
    C --> S["map_server"]
    C --> V["map_saver"]
    C --> K["map_marker"]
    F[("map folder<br/>map.yaml · map.pgm<br/>markers.yaml · 3D files")] <--> S & V & K
    S -->|"map · 3D map"| N["SLAM · navigation<br/>viewer"]
    K -->|map_markers| N
    N -->|"map being built"| V
```

Parts, threads, loading and saving from start to end: [architecture](docs/architecture.md). Services field by field: [messages](docs/messages.md).

## Build

Put srf-engine and srf-tf next to this repo (or pass `-DSRF_ENGINE_DIR=` / `-DSRF_TF_DIR=`; without either they are fetched from GitHub once):

```bash
git clone https://github.com/dooboostore-robotics/srf-engine.git
git clone https://github.com/dooboostore-robotics/srf-tf.git
git clone https://github.com/dooboostore-robotics/srf-map.git && cd srf-map
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j 4
ctest --test-dir build --output-on-failure      # srf_map_tests
```

In your project, after srf-engine and srf-tf:

```cmake
add_subdirectory(../srf-map srf_map)
target_link_libraries(my_robot PRIVATE srf_map::srf_map)
```

## Viewer plugin

![3D map of a simulated room in the web viewer, drawn as colored points, with the marker panel on the right](docs/images/map-surface-3d.jpg)

*The 3D map (`map_surface`) of a simulated room in the web viewer. Black areas are places the camera has not seen.*

The viewer plugins for these nodes live here in `viz/` (like srf-nav's), each built only where srf-viz's target for that viewer exists (`srf_viz::web`, `srf_viz::qt`, `srf_viz::tui`):

| Viewer | Target | Register |
|---|---|---|
| Web | `srf_map::viz_web` | `srf_map::viz::register_web_plugins(registry, {"map"})` — the map display (`viz/web/front/map/`, no panel): the `map` topic on the 2D and 3D views (hidden while `slam_status` is idle), and what `Fit` fits. The 3D map (`viz/web/front/map/surface/`): `Live 3D` (`map_surface`, being accumulated) and `Loaded 3D` on the 3D view (`map_surface_loaded` if it is non-empty, otherwise the points marked as loaded inside `map_surface`). `3D map Style` at the bottom right of the 3D view: `Points`, `Boxes` (each cell filled, so the map looks solid; the data is the same — `Size (m)` is the edge of a box, empty = found from the points), `Voxels` (space in cells of a chosen `Size` from the map origin, 5 cm at first: one rimmed cube per cell that holds at least `Min points` points, in their mean color; a cell that is not drawn may be empty or never seen) or `Mesh` (faces: `map_mesh_loaded` of the loaded map from `map_server`, with the faces being built by the reconstruction node over it) or `Splats` (the gaussian splats of the loaded map, `map_splats_loaded`; WebGL 2). Faces and splats are received only once their style is chosen, with the percentage beside it; without any (or without WebGL), the points stay and the reason is shown. `Fill holes` beside it (`None` · `Small holes only` · `All of it`) sets `fill_holes` of the reconstruction node on every target robot; `Fill holes of the loaded map` closes holes of the loaded map on this screen only, `Fill holes of the splats` sets `fill_holes` of the splat node (see “The hole filling controls” below). `Topics` picks other point / mesh topics than `map_surface` and `point_cloud_reconstruction/mesh`; an app gives its own defaults with `register_web_plugins(registry, {"map"}, {.points = …, .mesh = …})`. All kept in the address (srf-viz docs/web.md) |
| Qt | `srf_map::viz_qt` | `srf_map::viz::register_qt_plugins(registry, {"map"})` — the **floor map** box of the 2D and 3D views and the map each App uses under its name in the table of Apps (see below) |
| Qt | `srf_map::viz_qt` | `srf_map::viz::register_qt_plugins(registry, {"map_surface"})` (`srf_map_qt_plugins.hpp`) — the same in the 3D view: the switches `Live 3D` and `Loaded 3D` above it, and `Style`, `Fill holes`, `Size`, `Min points` and the topics in the line at its bottom right. Of every App that is drawn, or of the one whose map lies on the floor |
| Terminal | `srf_map::viz_tui` | `srf_map::viz::MapSurfaceTuiPlugin` (`tui/map_surface_plugin.hpp`, id `map_surface`) — shows and changes `Fill holes`; the faces themselves are not drawn |
| Web | `srf_map::viz_web` | `srf_map::viz::register_web_plugins(registry, {"maps"})` — the **Map** panel (`viz/web/front/maps/`): choose, load, unload, save, delete a saved map, copy one from another robot, merge maps into a new one, add one from files of this computer, filling when saving; the `map/load` · `save` · `delete` · `unload` · `copy` · `can_merge` · `merge` · `merge_cancel` · `upload` · `upload_end` · `image` · `image_put` and `slam/config` RPCs |
| Qt | `srf_map::viz_qt` | `srf_map::viz::register_qt_plugins(registry, {"maps"})` — the **Map** dock, the same |
| Terminal | `srf_map::viz_tui` | `srf_map::viz::MapsTuiPlugin` (`tui/maps_plugin.hpp`, id `maps`) — save, filling when saving, unload, merge maps of this robot, and load or delete a map of the list; copying is in web and Qt |
| Web | `srf_map::viz_web` | `srf_map::viz::register_web_plugins(registry, {"markers"})` (`srf_map_web_plugins.hpp`) — the map markers · zones panel (`viz/web/front/markers/`) and the `markers/upsert`·`remove`·`save` RPCs (`map_marker/*` services) |
| Qt | `srf_map::viz_qt` | `srf_map::viz::register_qt_plugins(registry, {"markers"})` — the `Map markers · zones` dock: list, show / hide, create and edit, delete, save |
| Terminal | `srf_map::viz_tui` | `srf_map::viz::MarkersTuiPlugin` (`tui/markers_plugin.hpp`, id `markers`) — lists markers and zones and draws them on the map; editing is in web and Qt |

With several robots in one viewer (see [srf-viz](https://github.com/dooboostore-robotics/srf-viz/blob/main/docs/web.md#multiple-robots-2d-map--3d-map)) the `map` plugin (web and Qt) adds the **floor map** box of the 2D / 3D map views: one map for all the robots — a robot's live map, or a stored map (grouped as "common" when robots share the same origin · id; fetched from the robot when nobody has it loaded). The table of Apps says which map each robot uses, in orange when it is not the one on the floor. The `markers` plugin keeps markers and zones per robot and draws each robot's own.

The **Map** panel lists the maps of the robot it is pointed at (`name · origin/id`, with the id of the loaded map). Load, unload and filling go to every target, save, delete and copy only to the ★ reference. Saving under a name that is there asks before it is written over. Save and delete are sent once: without an answer the panel says so, and the list shows what the robot did. **Copy a map from another robot** opens a popup: the other robot, one of its maps, a name to save it under (the original name by default, `-2`… if it exists), then **Copy and use** (copy, then `map/load` → localization) or **Copy only**. The gateway RPC `map/copy` {from: robot tag, name, as} does it: `map.yaml`, `map.pgm` and, if there, `map.id`, `markers.yaml`, `surface.ply`, `splats.ply`, `slam_state.bin`, `keyframe_clouds.bin` (the largest: 6 to 46 MB in maps of one real room). **Add map files from this computer** (web) puts the same files, picked as a folder or one by one, on the ★ robot under a name you give: the browser sends them in pieces (`map/upload`), the viewer writes them the way a copy is written (`map/upload_end`), so a break leaves the old map as it was. `map.yaml` and `map.pgm` are needed; other files in the folder are left out. **Initialpose Estimate** (web) sets where the robot is: press on the map and drag the way it faces, in the 2D or 3D view (`initialpose`, to the ★ robot). How holes are filled when a map is saved (cartographer `fill_holes_3d` · `fill_holes_2d`) is read from the app itself (`viz/core/slam_config.hpp`, shared with srf-nav's SLAM panel); an app without SLAM shows no such choice. **Merge maps** makes one new map of the loaded one and one or more you check, also maps of other robots (web and Qt: they are copied over as `name@robot`, and that copy is deleted afterwards). The robot does it with the `map_merge` action of srf-cartographer's `MapMergeNode`; in an app without that node the button cannot be pressed. The loaded map keeps its coordinates, the originals are not changed, and if the maps cannot be placed for sure nothing is made and the reason is shown. The panel needs no srf-nav.

![Map panel: copy a map from another robot](docs/images/map-copy.png)

Every map also has an **origin** and an **id** (`map.id`, published with each map in `map_list`) and can be copied between robots with `get_map_file` / `put_map_file` — see [map_catalog](docs/map_catalog.md#map-ids-mapid).

In an app viewer's CMake (after srf-viz): `add_subdirectory(<libs>/srf-map/viz ...)`, then link the target. The panel only calls the node's services, so the viewer does not need the library itself.

### The hole filling controls

They change the view only: saved files and the 2D map stay.

- **`Fill holes`** (shown while there is a reconstruction node): the faces being built. It is that node's `fill_holes`; the value it started with is marked `(from the settings file)`. Web, Qt and terminal.
- **`Fill holes of the loaded map`** (shown while the loaded map has faces): `None` (at first: as saved) or `Diameter` (a diameter in m, up to 10). The viewer closes the holes left in the saved faces whose enclosing ball is smaller than this. Remembered per robot. Web and Qt; the terminal draws no faces and does not have it.
- Both close holes by the same rule. A hole with more than 1000 edges around it stays. 5–7 % of the added triangles lie on the back of a face that is already there (measured then on two maps at 0.5 m, 2026-12-23).
- `All of it` needs the space the camera saw as empty, so only the node's control and saving have it.
- While the splat node is making splats, its progress (`Splats building: 35 % · ~4 min`, from its `diagnostics`) is beside `Fill holes of the splats` in web, Qt and terminal; when it stopped or cannot use the photos (`level` above 0), the reason is. Saving the map then keeps the splats made so far. When the reconstruction node had to leave the GPU or lost its map, `3D map` and the reason are beside `Fill holes` (its `diagnostics`).

## License

MIT — see [LICENSE](LICENSE).
