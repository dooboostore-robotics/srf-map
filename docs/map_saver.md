English · [한국어](map_saver_KO.md)

# map_saver — save the map from the `map` topic to files

> **Summary**: On a `map_saver/save_map` service call, takes one map from the `map` topic (latched) and saves it as yaml + PGM files. Same role as nav2's `map_saver_server`.

## When to use

- To keep a map built with [cartographer](https://github.com/dooboostore-robotics/srf-cartographer#readme) as files.
- To manage maps by name, use `save` on [map_catalog](map_catalog.md) — it calls this service internally and also saves markers and pose.

## Flow diagram

```mermaid
sequenceDiagram
    participant U as caller
    participant S as map_saver
    participant T as map topic (latched)
    participant F as files
    U->>S: save_map {map_topic, map_url, image_format, map_mode, thresh}
    alt not pgm/trinary
        S-->>U: result=false
    end
    S->>T: latched subscription (temporary)
    T-->>S: the map published last
    alt not received within save_map_timeout
        S-->>U: result=false
    else received
        S->>F: PATH.pgm + PATH.yaml (map_io::save_map)
        S->>F: surface.ply, if a 3D map has arrived
        S-->>U: result=true (false if the file cannot be written)
    end
```

## How it works

1. **Format check**: fails immediately unless `image_format` is `pgm` and `map_mode` is `trinary`.
2. **Get the map**: **briefly subscribes with latched QoS** to `map_topic` (`map` if empty). Because the topic is latched, the maps already published are there right away. Several nodes may publish the topic (map_server the loaded map, cartographer the one being built): **the one published last is saved**. When there is none yet, the first to arrive within `save_map_timeout` seconds is saved, or the save fails.
   - `map` is also subscribed all the time, so the maps of another App are here before a save. The newest counts whichever App published it: a robot may leave cartographer to a PC. In an App that gets the `map` of another robot through a relay, that map can be the one saved. Another `map_topic` is not: from another App with several publishing nodes, the first to arrive is saved.
3. **Path**: strips a `.yaml` extension from `map_url` (`map` if empty). Absolute paths are used as is; relative paths become `maps_directory / url`.
4. **Thresholds**: uses the request's `free_thresh`/`occupied_thresh` if greater than 0, otherwise the parameter defaults.
5. **Write**: writes `<path>.pgm` and `<path>.yaml` with [map_io](https://github.com/dooboostore-robotics/srf-map/blob/main/docs/map_io.md)'s `save_map` (creating the folder if needed). If they cannot be written (the disk is full), the save fails and a map saved before under the same name stays as it was.
6. **3D map (optional)**: the node keeps the latest point cloud from `map_surface_topic` (default `map_surface`, `""` = off; a streaming topic, so it is subscribed all the time). If one has arrived, it is written next to the map as `surface.ply` (binary PLY: x · y · z, red · green · blue). Failing to write it does not fail the save. This topic carries the thinned live cloud; when saving through [map_catalog](map_catalog.md), cartographer's `write_state` then overwrites `surface.ply` with the full-density points.
7. **Gaussian splats (optional)**: with `splats_save_service` set (for example `gaussian_splatting/save`), the splat node is asked in the background to write `splats.ply` into the same folder, once the faces of this save are in `surface.ply` (or after `splats_save_wait` s, for an app that makes none). The save answers before that and succeeds without it: why splats are missing is in `<node>: 스플랫 저장` on `diagnostics`, and in `message` when the service is not there. A `splats.ply` of the map saved here before is moved to `splats.ply.bak` first, so old splats never lie next to a new map. A splat node in another App may take longer than `rpc_timeout_sec` (filling holes takes tens of seconds): the saver then watches for the finished file, up to 10 minutes. Both Apps must see the same disk.

## Interface

### Topics

| Direction | Name | Type | QoS | Description |
|---|---|---|---|---|
| In (`map` all the time, another only during a request) | request's `map_topic` (default `map`) | `nav_msgs/OccupancyGrid` | `QOS_LATCHED` | Map to save |
| In | value of `map_surface_topic` (default `map_surface`) | `sensor_msgs/PointCloud2` | `QOS_SENSOR_DATA` | 3D map to save |
| Out (only with `splats_save_service`) | `diagnostics` | `diagnostic_msgs/DiagnosticArray` | `QOS_DEFAULT` | Every second, `NODE: save splats`: level 0 = saved or nothing saved yet, 1 = being written, or the reason why there are none |

### Services

| Name | Request → Response | Description |
|---|---|---|
| `<node_name>/save_map` (default `map_saver/save_map`) | `srf_map::SaveMapRequest` → `srf_map::SaveMapResponse{result, message}` | Save. `message`: what is missing although the map was saved |

`SaveMapRequest` fields and defaults: `map_topic="map"`, `map_url="map"`, `image_format="pgm"`, `map_mode="trinary"`, `free_thresh=0.0`, `occupied_thresh=0.0` (0 means use the parameter default).

### Parameters

| Name | Type | Default | Validation | Description |
|---|---|---|---|---|
| `save_map_timeout` | double | `2.0` | > 0 | Time to wait for the map (s) |
| `free_thresh_default` | double | `0.196` | 0 < x < 1 | |
| `occupied_thresh_default` | double | `0.65` | 0 < x < 1 | |
| `maps_directory` | string | `""` | | Base for relative paths |
| `map_surface_topic` | string | `"map_surface"` | | Read-only. `""` = no 3D map |
| `splats_save_service` | string | `""` | | Read-only. Service that writes the splats. `""` = none |
| `splats_save_wait` | double | `30.0` | ≥ 0 | How long to wait for a sign that this app makes faces (a new `keyframe_clouds.bin`) (s). Once there is one, the faces are waited for up to 10 minutes |

## Example

```cpp
#include "srf_map/map_srv.hpp"
#include "srf_map/nodes/map_saver_node.hpp"

nodes.push_back(std::make_unique<srf_map::MapSaverNode>(
    context, "map_saver", std::map<std::string, srf_engine::ParamValue>{{"maps_directory", std::string("maps")}}));

// From another node
srf_map::SaveMapRequest request;
request.map_url = "office/map";   // → maps/office/map.yaml + map.pgm
const auto response = call_service<srf_map::SaveMapRequest, srf_map::SaveMapResponse>(
    "map_saver/save_map", request);
```

## Differences from ROS 2

- Saves only `pgm` + `trinary` (no `png`, `scale`, or `raw`).
- There is no command-line `map_saver_cli`; saving is only via the service (or C++ `saver.save(request)`).
- Not a lifecycle node.

## Caveats and limitations

- The service handler runs on the caller's thread and **blocks that thread** for up to `save_map_timeout` seconds until the map arrives.
- Each save creates and cancels a temporary subscription. Canceled subscription handles stay inside the node, so they accumulate slowly over very many saves.

## Related docs

- [Architecture](architecture.md) — a save from start to end · [Messages](messages.md) — `SaveMap` field by field
- [map_io](https://github.com/dooboostore-robotics/srf-map/blob/main/docs/map_io.md) · [map_server](map_server.md) · [map_catalog](map_catalog.md)

## Source locations

- [`include/srf_map/nodes/map_saver_node.hpp`](../include/srf_map/nodes/map_saver_node.hpp)
- [`src/nodes/map_saver_node.cpp`](../src/nodes/map_saver_node.cpp)
