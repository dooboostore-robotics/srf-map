English · [한국어](map_catalog_KO.md)

# map_catalog — manage maps by name (load, save, delete, switch modes, remember the last pose)

> **Summary**: Loads, saves, and deletes maps laid out as `maps_directory/<name>/map.yaml` **by name**. Actual file reading and writing is delegated to the [map_server](map_server.md) and [map_saver](map_saver.md) services; on top of that it handles [cartographer](https://github.com/dooboostore-robotics/srf-cartographer#readme) mode switching, linking [map_marker](https://github.com/dooboostore-robotics/srf-map/blob/main/docs/map_marker.md) marker files, announcing the start pose (`initialpose`), and **saving the last map and pose and restoring them on restart**, all in one go.

## When to use

- When you want to **show a list of maps and let the user pick one**, as in the "Map" panel of the web/Qt viewer.
- When you want "load map = serve the map + switch SLAM to localization + load markers + announce the start pose" as a single service call.
- When you want the robot to pick up work **from the last map and last pose** right after being turned off and on (`state_file`).

## Flow diagram

Relationship to other nodes:

```mermaid
flowchart LR
    UI["viewer · LLM · scripts"] -- "map_catalog/load_map<br/>save_map · delete_map<br/>unload_map · set_slam_mode" --> MC[map_catalog]
    MC -- "map_server/load_map · unload_map" --> MS[map_server]
    MC -- "map_saver/save_map" --> SV[map_saver]
    MC -- "cartographer_node/set_parameters<br/>(mode)" --> CA[cartographer]
    MC -- "map_marker/load · save · clear" --> MM[map_marker]
    MC -- "initialpose<br/>(start marker / last pose)" --> CA
    MC -- "map_list · map_name · map_status<br/>(String, latched)" --> UI
    TF["tf (map → base_footprint)"] -. pose tracking .-> MC
    MC <-. "state_file (map.json)" .-> FS[(disk)]
```

Map loading sequence:

```mermaid
sequenceDiagram
    participant U as caller
    participant C as map_catalog
    participant S as map_server
    participant K as cartographer
    participant M as map_marker
    participant F as state_file
    U->>C: load_map {map_url: "office"}
    C->>C: check name · does maps/office/map.yaml exist
    C->>S: load_map {"office/map.yaml"}
    S-->>C: RESULT_SUCCESS
    C->>K: set_parameters mode=localization
    C->>K: load_state {"maps/office/slam_state.bin"}
    C->>M: load {"maps/office/markers.yaml"}
    C->>F: save {"map":"office", "pose":null}
    C->>C: pause pose recording for pose_settle seconds
    C-->>K: initialpose ×6 (0.5 s apart)<br/>start marker σ5cm·3° or restored pose σ10cm·5°
    C-->>U: map_name="office", map_status="loaded office"
```

What gets loaded on restart (`restore`):

```mermaid
flowchart TD
    A["1 s after node creation<br/>(state_file set and restore ≠ off)"] --> B{startup_map set?}
    B -- yes --> N[that name]
    B -- no --> C["map from state_file"]
    N & C --> D{"does maps/NAME/map.yaml exist?"}
    D -- no --> E[default_map]
    D -- yes --> G[that map]
    E --> H{name present?}
    H -- no --> X[load nothing]
    H -- yes --> G
    G --> P{"restore = map_and_pose and<br/>the file's map has the same name and a pose?"}
    P -- yes --> R["after loading, send the saved pose as initialpose<br/>σ 10 cm · 5°"]
    P -- no --> S["after loading, send the start marker (start_marker_role) as initialpose<br/>σ 5 cm · 3° (not sent if there is no marker)"]
```

## How it works

### Map folder layout

```
maps_directory/            (current working directory if empty)
├── map.json               ← example state_file (optional)
├── office/
│   ├── map.yaml
│   ├── map.pgm
│   ├── map.id             ← origin and id of this map (two lines); the id is renewed on every save / edit
│   ├── surface.ply        ← the 3D map, written on save by map_saver then overwritten at full density by cartographer's write_state, which also adds the faces in the background (`map_mesh_memory_mb`)
│   ├── slam_state.bin     ← cartographer's visual landmarks (only with visual odometry)
│   ├── splats.ply         ← gaussian splats (3DGS `.ply`), written by the splat node when map_saver has `splats_save_service` (`splats.ply.bak`: those of the map saved here before)
│   ├── keyframe_clouds.bin ← the cloud and sensor pose of every keyframe, for rebuilding the surface later (when cartographer builds the 3D map, or its `map_mesh_memory_mb` is set)
│   └── markers.yaml       ← read and written by map_marker
└── map_20261129_101500/   ← saving without a name uses a timestamp name
```

- **List**: every `list_period` seconds, collects and sorts the names of folders under `maps_directory` that contain `map.yaml`, and publishes them on `map_list` only when the list changes: a JSON array sorted by name, `[{"name": "office", "origin": "…", "id": "…", "mesh": true, "splats": 0}, …]` (`splats`: the number of splats in its `splats.ply`; `mesh`: its `surface.ply` has faces, and then `filled`: some of them fill holes, `fill_holes`: the `fill_holes_3d` it was saved with, `""` when the file does not say; `origin` · `id` are `""` for a map without an id, see "Map ids").
- **Naming rules**: must be non-empty, not `.` or `..`, and contain no `/`, `\` or control character (below 0x20). If a request comes with a suffix such as `office/map.yaml` (load, delete) or `office/map` (save), the suffix is stripped and only the name is used.

### Map ids (`map.id`)

Every map folder has an **origin** and an **id** (16 hex digits each). A new map gets `origin = id`. A copy (`put_map_file`, or saving under a new name from another map) keeps the origin; saving or editing the map (`save_map`, `put_map_image`) renews the id. Two maps with the same origin and id are the same map — a viewer uses that to group robots that share a map. Published with each map in `map_list`; a map without `map.id` gets one on the next refresh.

### Copying a map between robots

Robots are not connected to each other; a gateway reads a file from one (`get_map_file`) and writes it to the other (`put_map_file`; written to a `.tmp` file, then renamed; the other files of the folder stay as they are). The viewers' map copy sends everything to `<name>.<8 hex digits>.copying` first, `map.yaml` last, and then calls `replace_map`: the robot moves all files of the map that was there to `<file>.bak` and puts the new ones in place, so nothing of the two maps mixes. If the copy breaks off, the old map is untouched, and what had arrived is removed by the next copy to that name; it is not in the list. When two copies to one name overlap, the later one either replaces the map as a whole or is refused. One call carries the whole file as bytes; the network layer splits it. While a file is copied, the robot's memory grows by about twice the file size (measured on 2026-12-24 with a 111 MB `surface.ply` between two processes on a PC, with and without a token: 2.0 times when it is read, 2.0–2.3 times when it is written). A file over `max_message_size` (256 MiB) cannot be copied and the call fails saying so. Allowed files: `map.yaml`, `map.pgm`, `map.id`, `markers.yaml`, `surface.ply`, `splats.ply`, `slam_state.bin`, `keyframe_clouds.bin`. The reader decides which of them to ask for: the viewers' map copy asks for all of them. `keyframe_clouds.bin` is the largest (6 to 46 MB in maps of one real room) and goes just before `map.yaml`.

Saving an edited map under a new name (`put_map_image` with `from`) also carries `keyframe_clouds.bin` and `splats.ply`, as hard links so they take no extra space. On a disk without hard links they are left behind.

### Per-service behavior

| Service | What it does |
|---|---|
| `load_map` | `map_server/load_map` → on success, cartographer `mode=localization` → cartographer `load_state` (`<name>/slam_state.bin`) → marker `load` → save the map name to the state file → pause pose recording for `pose_settle` → announce the start pose → publish `map_name`. Reloading the currently loaded map starts from the tracked pose instead of the start marker |
| `save_map` | If the name is empty, `map_YYYYMMDD_HHMMSS` → `map_saver/save_map` (`<name>/map`) → marker `save` (`<name>/markers.yaml`) → cartographer `write_state` (`<name>/slam_state.bin`) → make this name the **current map** → save the state file with the current pose → renew the id. The SLAM mode stays as it is. `message` says what is missing although the map was saved (splats) |
| `delete_map` | Deletes the whole folder. If it was the currently loaded map: `map_server/unload_map` → `mode=idle` → marker `clear` → clear the map in the state file |
| `unload_map` | `map_server/unload_map` → `mode=idle` → marker `clear` → clear the map in the state file (the folder stays) |
| `set_slam_mode` | Accepts only `mapping`/`localization`/`idle`. Changes cartographer's `mode` parameter. Switching to `mapping` **clears the old map's markers** (the new map has a different coordinate frame), unloads any loaded map from `map_server`, and clears the map in the state file |
| `get_map_image` | JSON `{name, offset, length}` → `{ok, total, pgm (base64, at most 30000 bytes per call)}`, plus `yaml` and `start` (start marker x, y, yaw) on the first chunk. For a map editor |
| `put_map_image` | JSON `{name, from, pgm, offset, total, yaml, start}`: chunks are sent in order (`total=0` = yaml only). An existing map must keep the same pgm size and gets `.bak` copies; a new name copies `map.pgm`, `map.yaml`, `map.id`, `markers.yaml`, `surface.ply` from `from`. `start` moves the start marker (`robot_home` is made if there is none). If it is the loaded map, it is reloaded |

`map_status` carries the latest result, latched, such as `"ready"`, `"loaded office"`, `"saved office"`, `"map not found: …"`, `"load failed: …"`, `"slam mode: mapping"`.

### Start pose announcement (`start_marker_role`)

When a map is loaded (via the service or by restore), it looks in `<map>/markers.yaml` for a marker whose `properties.role` equals `start_marker_role` (default `start`) and publishes its pose as `initialpose`.

- Covariance: **σ 5 cm · 3°** (`cov[0] = cov[7] = 0.05²`, `cov[35] = (3°)²`). A position written in the map is trusted as accurate, so cartographer only matches within this range ([cartographer search window](https://github.com/dooboostore-robotics/srf-cartographer#3-relocalization--widening-the-search-window)).
- Right after switching maps the odom TF can lag, so the same value is resent **6 times, 0.5 s apart** (harmless since it's the same pose).
- Setting `start_marker_role` to `""` disables it. Nothing is sent if there is no marker.

### Persistence — `state_file` (e.g. `maps/map.json`)

Enabled when `state_file` is set (leaving it empty disables the whole feature). File contents:

```json
{"map": "office", "pose": {"x": 2.6, "y": 0.1, "yaw": 0.0, "frame": "map"}, "pose_source": "tracked", "updated": "2026-11-29 10:15:00"}
```

| Field | Meaning |
|---|---|
| `map` | Current map name (`""` if none) |
| `pose` | Last pose (in the `map` frame). Cleared to `null` when the map changes — coordinates from another map are meaningless |
| `pose_source` | `initialpose` (announced by a person or node) / `tracked` (recorded by following TF) / `restored` (restored pose) / `saved` (read at `save_map`) |
| `updated` | Wall-clock time of the save |

**When it saves immediately**

- Map `load`, `save`, `unload`, `delete`, and switching to `mapping` (the map name changes)
- On receiving `initialpose` (when a map is loaded and `frame_id` is `map_frame`) → TF recording then pauses for `pose_settle` seconds
- While moving: every `pose_save_period` seconds it checks the TF `map_frame → robot_base_frame` and saves if the robot has moved at least `pose_save_distance` or turned at least `pose_save_angle` since the last saved pose (`pose_source=tracked`)
- For `pose_settle` seconds right after loading a map and right after an `initialpose`, the pose estimate is still settling, so TF poses are not recorded.

Saves write to a temporary file (`.tmp`) and rename it — if power is lost mid-write, the previous file survives.

**Restore on startup** (`restore`, 1 s after node creation — once map_server and cartographer are up)

| `restore` | Map to load | Pose |
|---|---|---|
| `map_and_pose` (default) | `startup_map` > the file's `map` > `default_map` | The file's `pose` as `initialpose`, **σ 10 cm · 5°** (wider than the start marker, since the robot may have been moved while off). Only if it's the same map as in the file |
| `map` | same | The map's start marker (for cases like a simulator, where the robot is placed back at the start on every launch) |
| `off` | nothing loaded | — |

`startup_map` takes precedence over (forces) the file contents, and if the chosen name's folder doesn't exist it falls back to `default_map`.

## Interface

### Topics

| Direction | Name | Type | QoS | Description |
|---|---|---|---|---|
| Out | value of `map_list_topic` (default `map_list`) | `std_msgs/String` (JSON, see "List") | `QOS_LATCHED` | Every map with its origin and id, sorted by name (see "List", "Map ids") |
| Out | value of `map_name_topic` (default `map_name`) | `std_msgs/String` | `QOS_LATCHED` | Current map name (`""` if none) |
| Out | value of `map_status_topic` (default `map_status`) | `std_msgs/String` | `QOS_LATCHED` | Latest result |
| Out | `initialpose` | `geometry_msgs/PoseWithCovarianceStamped` | `QOS_DEFAULT` | Start marker / restored pose |
| In (with `state_file`) | `initialpose` | `geometry_msgs/PoseWithCovarianceStamped` | `QOS_DEFAULT` | Pose recording |
| In (with `state_file`) | `tf`, `tf_static` | `tf2_msgs/TFMessage` | `QOS_TF` / `QOS_TF_STATIC` | Pose tracking |

### Services (provided)

| Name | Request → Response |
|---|---|
| `<node_name>/load_map` | `srf_map::LoadMapRequest{map_url=name}` → `srf_map::LoadMapResponse{result}` |
| `<node_name>/save_map` | `srf_map::SaveMapRequest{map_url=name, …}` → `srf_map::SaveMapResponse{result, message}` |
| `<node_name>/delete_map` | `srf_map::DeleteMapRequest{map_url=name}` → `srf_map::DeleteMapResponse{result, message}` |
| `<node_name>/unload_map` | `std_msgs/Empty` → `std_msgs/Empty` |
| `<node_name>/set_slam_mode` | `std_msgs/String{mapping\|localization\|idle}` → `std_msgs/Bool` |
| `<node_name>/get_map_image` · `<node_name>/put_map_image` | `std_msgs/String` (JSON) → `std_msgs/String` (JSON) |
| `<node_name>/replace_map` | `std_msgs/String` `{"from", "to", "files"}` → `std_msgs/String` `{"ok", "message"}`: the last step of a copy (below) |
| `<node_name>/get_map_file` · `<node_name>/put_map_file` | `srf_map::GetMapFileRequest{name, file}` → `GetMapFileResponse{result, message, data}` · `srf_map::PutMapFileRequest{name, file, data}` → `PutMapFileResponse{result, message}`: copy a map file (below) |

### Services (called)

`<map_server>/load_map`, `<map_server>/unload_map`, `<map_saver>/save_map`, `<cartographer_node>/set_parameters`, `<cartographer_node>/write_state|load_state` (silently skipped if absent), `<map_marker>/load|save|clear`. If one is missing, only that step fails and is logged (a single warning if there is no marker node).

### Parameters

| Name | Type | Default | Validation | Description |
|---|---|---|---|---|
| `maps_directory` | string | `""` | | Map folder (current working directory if empty) |
| `map_frame` | string | `"map"` | | |
| `list_period` | double | `1.0` | > 0 | List refresh period (s; a change rebuilds the timer) |
| `map_server` | string | `"map_server"` | | map_server node name |
| `map_saver` | string | `"map_saver"` | | map_saver node name |
| `map_list_topic` | string | `"map_list"` | | |
| `map_name_topic` | string | `"map_name"` | | |
| `map_status_topic` | string | `"map_status"` | | |
| `cartographer_node` | string | `"cartographer_node"` | | Node whose mode is switched |
| `map_marker` | string | `"map_marker"` | | Marker node name (`""` = don't link) |
| `start_marker_role` | string | `"start"` | | Start marker `role` (`""` = off) |
| `state_file` | string | `""` | | Persistence file path (`""` = persistence off) (read-only) |
| `restore` | string | `"map_and_pose"` | `map_and_pose`·`map`·`off` | Restore on startup (read-only) |
| `startup_map` | string | `""` | | Map to force-load on startup (read-only) |
| `default_map` | string | `""` | | Map to use when there's nothing else to load (read-only) |
| `robot_base_frame` | string | `"base_footprint"` | | Frame for pose tracking |
| `pose_save_period` | double | `1.0` | > 0 | Pose check period (s; a change rebuilds the timer) |
| `pose_save_distance` | double | `0.05` | > 0 | Save after moving this far (m) |
| `pose_save_angle` | double | `3°` (0.0524 rad) | > 0 | Save after turning this far (rad) |
| `pose_settle` | double | `5.0` | ≥ 0 | Pause pose recording after load or initialpose (s) |
| `enable_map_list` · `enable_map_name` · `enable_map_status` · `enable_initialpose` | bool | `true` | | Publish that topic. Changeable at run time |

## Example

```cpp
#include "srf_cartographer/nodes/cartographer_node.hpp"
#include "srf_map/nodes/map_catalog_node.hpp"
#include "srf_map/nodes/map_marker_node.hpp"
#include "srf_map/nodes/map_saver_node.hpp"
#include "srf_map/nodes/map_server_node.hpp"

const std::string maps = "maps";   // relative to the working directory, or an absolute path
nodes.push_back(std::make_unique<srf_map::MapServerNode>(
    context, "map_server", std::map<std::string, srf_engine::ParamValue>{{"maps_directory", maps}}));
nodes.push_back(std::make_unique<srf_map::MapSaverNode>(
    context, "map_saver", std::map<std::string, srf_engine::ParamValue>{{"maps_directory", maps}}));
nodes.push_back(std::make_unique<srf_map::MapMarkerNode>(context));
nodes.push_back(std::make_unique<srf_cartographer::CartographerNode>(
    context, "cartographer_node", std::map<std::string, srf_engine::ParamValue>{{"mode", std::string("idle")}}));
nodes.push_back(std::make_unique<srf_map::MapCatalogNode>(
    context, "map_catalog",
    std::map<std::string, srf_engine::ParamValue>{
        {"maps_directory", maps},
        {"state_file", maps + "/map.json"},   // on restart, resume from the last map and pose
        {"default_map", std::string("office")},
    }));
```

From another node:

```cpp
#include "srf_map/map_srv.hpp"

call_service<srf_engine::msgs::String, srf_engine::msgs::Bool>("map_catalog/set_slam_mode", srf_engine::msgs::String{"mapping"});
// ... drive around building the map ...
srf_map::SaveMapRequest save;
save.map_url = "warehouse";                // if empty, map_YYYYMMDD_HHMMSS
call_service<srf_map::SaveMapRequest, srf_map::SaveMapResponse>("map_catalog/save_map", save);
call_service<srf_map::LoadMapRequest, srf_map::LoadMapResponse>("map_catalog/load_map", srf_map::LoadMapRequest{"warehouse"});
```

Start marker (`maps/warehouse/markers.yaml`):

```yaml
markers:
  - name: home
    kind: pose
    position: [1.25, 0.0, 0.0]
    yaw: 0
    properties: {role: start}
```

## Differences from ROS 2

- ROS 2 (nav2) has no dedicated node for listing and naming maps. This SRF-specific node uses nav2's `map_server`/`map_saver` services as is and adds the rule "a map = one folder (map + markers)" on top.
- Remembering the last map and pose in a file and resuming both the map choice and the initial pose on restart (`state_file`) is also SRF-specific.

## Caveats and limitations

- Service handlers proceed by calling other services synchronously on the caller's thread. Saving can take as long as map_saver's `save_map_timeout`.
- Service handlers (caller thread) and timers (node strand) both touch state. The list, name, status, and persistence state are mutex-protected, but some values such as `settle_until_` are written without protection (per the code).
- When the restored pose is announced as `initialpose` on map load, this node receives that message too, so `pose_source` soon changes to `initialpose` (semantically the same pose).
- `save_map` records the current pose (`pose_source=saved`) only if the TF lookup succeeds.
- `delete_map` deletes the whole folder (no trash).

## Related docs

- [Architecture](architecture.md) — loading and saving with their failures · [Messages](messages.md) — every service field
- [map_server](map_server.md) · [map_saver](map_saver.md) · [map_io](https://github.com/dooboostore-robotics/srf-map/blob/main/docs/map_io.md) · [map_marker](https://github.com/dooboostore-robotics/srf-map/blob/main/docs/map_marker.md)
- [cartographer](https://github.com/dooboostore-robotics/srf-cartographer#readme) — modes, initialpose covariance → search window
- [scheduler](https://github.com/dooboostore-robotics/srf-scheduler#readme) — another node with the same file persistence approach

## Source locations

- [`include/srf_map/nodes/map_catalog_node.hpp`](../include/srf_map/nodes/map_catalog_node.hpp)
- [`src/nodes/map_catalog_node.cpp`](../src/nodes/map_catalog_node.cpp)
- Tests: [`tests/test_map_catalog_markers.cpp`](../tests/test_map_catalog_markers.cpp) (persistence and restore), [`tests/test_map_nodes.cpp`](../tests/test_map_nodes.cpp)
