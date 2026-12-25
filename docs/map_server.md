English · [한국어](map_server_KO.md)

# map_server — serve a map file on the `map` topic

> **Summary**: Reads a yaml + PGM map file and publishes it on the `map` topic (latched); at runtime the `map_server/load_map` and `map_server/unload_map` services swap or remove it. Same role as nav2's `map_server`.

## When to use

- To feed a saved map to [cartographer](https://github.com/dooboostore-robotics/srf-cartographer#readme) (localization mode), nav2 costmaps, or viewers.
- To swap maps at runtime — though if you want to manage maps by name and also switch modes and handle markers, [map_catalog](map_catalog.md) calls these services for you.

## Flow diagram

```mermaid
flowchart LR
    F["maps_directory/…/map.yaml + .pgm"] --> MS[map_server]
    CALL["map_server/load_map<br/>map_server/unload_map"] --> MS
    MS -- "map (latched)" --> C[cartographer]
    MS -- "map (latched)" --> N[costmap · viewer · map_saver]
```

```mermaid
sequenceDiagram
    participant U as caller (map_catalog, etc.)
    participant M as map_server
    participant T as map topic (latched)
    U->>M: load_map {map_url: "office/map.yaml"}
    M->>M: resolve relative path against maps_directory
    alt file missing
        M-->>U: RESULT_MAP_DOES_NOT_EXIST (1)
    else format error
        M-->>U: RESULT_INVALID_MAP_DATA (2)
    else success
        M->>T: publish OccupancyGrid
        M-->>U: RESULT_SUCCESS (0)
    end
    U->>M: unload_map {}
    M->>T: publish empty map (0×0)
```

## How it works

1. **Startup**: if `yaml_filename` is not empty, the map is read and published at construction. On failure it only logs an error and the node still comes up.
2. **Path**: absolute paths are used as is; relative paths resolve to `maps_directory / url`.
3. **Read**: reads with [map_io](https://github.com/dooboostore-robotics/srf-map/blob/main/docs/map_io.md)'s `load_map(path, frame_id, now())` and publishes on the `topic_name` topic with `QOS_LATCHED`. Because it is latched, nodes that subscribe later receive it too.
4. **Result codes**: file missing → 1, `MapIoError` → 2, any other exception → 255, success → 0.
5. **Unload**: `unload_map` publishes an empty 0×0 map (resolution 0.05) on the same topic. Subscribers treat size 0 as "no map".
6. **3D map**: on load, `surface.ply` next to the yaml is read and published as one `PointCloud2` on `loaded_surface_topic` (latched). Over 1.5 million points only one point per cell is sent (cells from 1 cm, made larger until it fits); the file stays as it is. If there is none, or on unload, an empty cloud is published so the previous map's 3D does not remain. A failed read only logs a warning.
7. **Faces of the 3D map**: if `surface.ply` has faces (cartographer adds them on save when it builds the 3D map, or when its `map_mesh_memory_mb` is set), they go out as one latched `nvblox_msgs/Mesh` on `loaded_mesh_topic` (4.8 M triangles: 34 MB on the wire, figure of 2026-12-24; the network splits it and puts it together). So a viewer can draw surfaces on a robot without a reconstruction node. Filled faces (`property uchar filled`) have colour alpha 0.4, the others 0.9. The file is read when the first subscriber comes and the message is then kept until the map changes; each later subscriber gets it once, the earlier ones nothing more. It is sent again when the file changes after loading (cartographer finishes the faces in the background). A map without faces, or `unload_map`, sends an empty mesh with `clear`. Vertices that only belong to faces are not part of `loaded_surface_topic`, so they never become costmap obstacles.
8. **Gaussian splats**: `splats.ply` in the same folder goes out the same way on `loaded_splats_topic`, as one `PointCloud2` whose fields are the columns of the 3DGS `.ply` (500 000 splats: 52 MB, 44 MB on the wire, figures of 2026-12-24), in the `map` frame. No file, or `unload_map`: width 0. Only binary little-endian files with `float` columns are read, and `x y z`, `f_dc_0..2`, `opacity`, `scale_0..2` and `rot_0..3` must be there; otherwise a warning is logged and width 0 is sent.

## Interface

### Topics

| Direction | Name | Type | QoS | Description |
|---|---|---|---|---|
| Out | value of `topic_name` (default `map`) | `nav_msgs/OccupancyGrid` | `QOS_LATCHED` | Map |
| Out | value of `loaded_surface_topic` (default `map_surface_loaded`) | `sensor_msgs/PointCloud2` | `QOS_LATCHED` | 3D map of the loaded map |
| Out | value of `loaded_mesh_topic` (default `map_mesh_loaded`) | `nvblox_msgs/Mesh` | `QOS_LATCHED` | Faces of the loaded 3D map; empty with `clear` if it has none |
| Out | value of `loaded_splats_topic` (default `map_splats_loaded`) | `sensor_msgs/PointCloud2` | `QOS_LATCHED` | Gaussian splats of the loaded map; width 0 if it has none |

### Services

| Name | Request → Response | Description |
|---|---|---|
| `<node_name>/load_map` (default `map_server/load_map`) | `srf_map::LoadMapRequest{map_url}` → `srf_map::LoadMapResponse{result}` | Read and publish a map |
| `<node_name>/unload_map` | `std_msgs/Empty` → `std_msgs/Empty` | Publish an empty map |

`LoadMapResponse` result values: `RESULT_SUCCESS=0`, `RESULT_MAP_DOES_NOT_EXIST=1`, `RESULT_INVALID_MAP_DATA=2`, `RESULT_INVALID_MAP_METADATA=3` (currently unused), `RESULT_UNDEFINED_FAILURE=255`.

### Parameters

| Name | Type | Default | Description |
|---|---|---|---|
| `yaml_filename` | string | `""` | Map to serve at startup (read-only, construction only) |
| `topic_name` | string | `"map"` | Topic to publish on |
| `frame_id` | string | `"map"` | Map `header.frame_id` |
| `maps_directory` | string | `""` | Base folder for relative paths |
| `loaded_surface_topic` | string | `"map_surface_loaded"` | Topic for the loaded 3D map (read-only; `""` = not published) |
| `loaded_mesh_topic` | string | `"map_mesh_loaded"` | Topic for the faces of the loaded 3D map (read-only; `""` = not published) |
| `loaded_splats_topic` | string | `"map_splats_loaded"` | Topic for the splats of the loaded map (read-only; `""` = not published) |
| `enable_map` · `enable_map_surface_loaded` · `enable_map_mesh_loaded` · `enable_map_splats_loaded` | bool | `true` | Publish that topic. Changeable at run time: nothing empty is sent when switched off (receivers would unload the map), and a map loaded meanwhile goes out when switched on |

## Example

```cpp
#include "srf_map/nodes/map_server_node.hpp"

nodes.push_back(std::make_unique<srf_map::MapServerNode>(
    context, "map_server",
    std::map<std::string, srf_engine::ParamValue>{
        {"maps_directory", std::string("maps")},
        {"yaml_filename", std::string("office/map.yaml")},
    }));
```

Swapping the map from another node:

```cpp
#include "srf_map/map_srv.hpp"

const auto response = call_service<srf_map::LoadMapRequest, srf_map::LoadMapResponse>(
    "map_server/load_map", srf_map::LoadMapRequest{"lab/map.yaml"});
if (response.result != srf_map::LoadMapResponse::RESULT_SUCCESS) { /* ... */ }
```

You can also call it directly from C++: `server.load("lab/map.yaml")`, `server.unload()`.

## Differences from ROS 2

- Not a lifecycle node; it works as soon as it is created.
- There is a separate `unload_map` service (not in nav2) — it publishes an empty map latched to tell subscribers "no map".
- `maps_directory` sets the base for relative paths.
- There is no `map_metadata` topic.

## Caveats and limitations

- Service names follow the node name (`<node_name>/load_map`). If you rename the node, also change [map_catalog](map_catalog.md)'s `map_server` parameter.
- For map format constraints (trinary, P5), see [map_io](https://github.com/dooboostore-robotics/srf-map/blob/main/docs/map_io.md).

## Related docs

- [Architecture](architecture.md) — when the big files are read · [Messages](messages.md) — `LoadMap` field by field
- [map_io](https://github.com/dooboostore-robotics/srf-map/blob/main/docs/map_io.md) · [map_saver](map_saver.md) · [map_catalog](map_catalog.md)
- [cartographer](https://github.com/dooboostore-robotics/srf-cartographer#readme)

## Source locations

- [`include/srf_map/nodes/map_server_node.hpp`](../include/srf_map/nodes/map_server_node.hpp)
- [`src/nodes/map_server_node.cpp`](../src/nodes/map_server_node.cpp)
- [`include/srf_map/map_srv.hpp`](../include/srf_map/map_srv.hpp)
