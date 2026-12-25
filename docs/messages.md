English · [한국어](messages_KO.md)

# Messages

> **Summary**: The map services of [`srf_map/map_srv.hpp`](../include/srf_map/map_srv.hpp), field by field, their bytes on the wire ([`src/codecs.cpp`](../src/codecs.cpp)), and the JSON that some services and topics of [map_catalog](map_catalog.md) carry in a `std_msgs/String`. The topics (`nav_msgs/OccupancyGrid`, `srf_msgs/MapMarkers`, …) are messages of srf-engine.

```mermaid
classDiagram
    direction LR
    class LoadMapRequest {
        string map_url
    }
    class LoadMapResponse {
        int result
    }
    class SaveMapRequest {
        string map_topic
        string map_url
        string image_format
        string map_mode
        double free_thresh
        double occupied_thresh
    }
    class SaveMapResponse {
        bool result
        string message
    }
    class DeleteMapRequest {
        string map_url
    }
    class DeleteMapResponse {
        bool result
        string message
    }
    class GetMapFileRequest {
        string name
        string file
    }
    class GetMapFileResponse {
        bool result
        string message
        uint8[] data
    }
    class PutMapFileRequest {
        string name
        string file
        uint8[] data
    }
    class PutMapFileResponse {
        bool result
        string message
    }
    LoadMapRequest --> LoadMapResponse
    SaveMapRequest --> SaveMapResponse
    DeleteMapRequest --> DeleteMapResponse
    GetMapFileRequest --> GetMapFileResponse
    PutMapFileRequest --> PutMapFileResponse
```

## LoadMap

Services `map_server/load_map` and `map_catalog/load_map`. ROS 2: `nav2_msgs/srv/LoadMap`; its response also carries the map, here the map only goes out on the `map` topic.

| Field | Type | Meaning |
|---|---|---|
| request `map_url` | string | map_server: path of the yaml (absolute, or relative to `maps_directory`). map_catalog: name of the map |
| response `result` | int (one byte on the wire) | 0 success · 1 map does not exist · 2 invalid map data · 3 invalid metadata (not used) · 255 other failure (first value) |

## SaveMap

Services `map_saver/save_map` and `map_catalog/save_map`. ROS 2: `nav2_msgs/srv/SaveMap`; `message` is added here.

| Field | Type | First value | Meaning |
|---|---|---|---|
| request `map_topic` | string | `map` | Topic of the map to save (empty = `map`) |
| request `map_url` | string | `map` | map_saver: path without extension (a `.yaml` is cut off). map_catalog: name of the map, empty = date and time |
| request `image_format` | string | `pgm` | Only `pgm` |
| request `map_mode` | string | `trinary` | Only `trinary` |
| request `free_thresh` | double, 0–1 | 0 | 0 = the node's `free_thresh_default` |
| request `occupied_thresh` | double, 0–1 | 0 | 0 = the node's `occupied_thresh_default` |
| response `result` | bool | false | The 2D map was saved |
| response `message` | string | empty | What is missing or still being written although the map was saved (splats) |

## DeleteMap

Service `map_catalog/delete_map`. Specific to srf.

| Field | Type | Meaning |
|---|---|---|
| request `map_url` | string | Name of the map |
| response `result` | bool | The folder was deleted |
| response `message` | string | What was deleted, or why not |

## GetMapFile · PutMapFile

Services `map_catalog/get_map_file` and `map_catalog/put_map_file`: one file of a map folder, whole. Specific to srf. Which files are allowed: [map_catalog](map_catalog.md#copying-a-map-between-robots).

| Field | Type | Meaning |
|---|---|---|
| get request, put request `name` | string | Name of the map |
| get request, put request `file` | string | File name inside the folder (`map.yaml`, `surface.ply`, …) |
| get response, put request `data` | uint8[] | The bytes of the file |
| get response, put response `result` | bool | false: the file does not exist, is not allowed, or cannot be read or written |
| get response, put response `message` | string | The reason |

## Bytes on the wire

Between two processes, in the order of the table, little endian. A **string** is its length (u16) and its bytes; from 65535 bytes on, u16 `0xFFFF`, the length (u32) and the bytes. A **bool** is one byte. Between nodes of one process nothing is encoded.

| Type name | Bytes |
|---|---|
| `nav2_msgs/srv/LoadMap_Request` | string `map_url` |
| `nav2_msgs/srv/LoadMap_Response` | u8 `result` |
| `nav2_msgs/srv/SaveMap_Request` | string `map_topic`, `map_url`, `image_format`, `map_mode` · f64 `free_thresh`, `occupied_thresh` |
| `nav2_msgs/srv/SaveMap_Response` | bool `result` · string `message` |
| `nav2_msgs/srv/DeleteMap_Request` | string `map_url` |
| `nav2_msgs/srv/DeleteMap_Response` | bool `result` · string `message` |
| `srf_msgs/srv/GetMapFile_Request` | string `name`, `file` |
| `srf_msgs/srv/GetMapFile_Response` | bool `result` · string `message` · `data`: all bytes that are left |
| `srf_msgs/srv/PutMapFile_Request` | string `name`, `file` · `data`: all bytes that are left |
| `srf_msgs/srv/PutMapFile_Response` | bool `result` · string `message` |

`srf_map::register_codecs()` registers them. The three map nodes call it; a program that only calls these services in another process calls it itself.

## JSON in a String

`map_catalog/get_map_image` (request → response), for a map editor:

| Field | Type | Meaning |
|---|---|---|
| request `name` | string | Name of the map |
| request `offset` | int, bytes | Where in `map.pgm` this piece starts |
| request `length` | int, bytes | Size of the piece, at most (and without it) 30000 |
| response `ok` | bool | false: only `message` comes with it |
| response `total` | int, bytes | Size of `map.pgm` |
| response `pgm` | string, base64 | The piece |
| response `yaml` | string | `map.yaml`, only with `offset` 0 |
| response `start` | `{x, y, yaw}`, m and rad | Start marker, only with `offset` 0 and if there is one |

`map_catalog/put_map_image`:

| Field | Type | Meaning |
|---|---|---|
| request `name` | string | Map to write |
| request `from` | string | For a new name: the map it is made from |
| request `pgm` | string, base64 | The piece. Pieces are sent in order |
| request `offset`, `total` | int, bytes | Where the piece starts, and the size of the whole `map.pgm`. `total` 0 = the picture stays |
| request `yaml` | string | New `map.yaml`; empty = it stays |
| request `start` | `{x, y, yaw}`, m and rad | New place of the start marker; without it, it stays |
| response `ok` | bool | The piece was taken; with the last one, the map was written |
| response `message` | string | The reason |

The `map_list` topic is an array sorted by name:

| Field | Type | Meaning |
|---|---|---|
| `name` | string | Name of the map |
| `origin`, `id` | string, 16 hex digits | See [map ids](map_catalog.md#map-ids-mapid); `""` = none |
| `mesh` | bool | `surface.ply` has faces |
| `filled` | bool | Some faces fill holes. Only with `mesh` |
| `fill_holes` | string | The `fill_holes_3d` it was saved with, `""` = not written in the file. Only with `mesh` |
| `splats` | int | Number of splats in `splats.ply`, 0 = none |

The state file (`map.json`) is described in [map_catalog](map_catalog.md#persistence--state_file-eg-mapsmapjson).
