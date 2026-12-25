English · [한국어](architecture_KO.md)

# Architecture

> **Summary**: Four nodes around one map folder. [map_server](map_server.md) publishes a saved map, [map_saver](map_saver.md) writes one, [map_marker](map_marker.md) keeps markers and zones, and [map_catalog](map_catalog.md) gives maps names and calls the other three. Reading and writing the files is in [map_io](map_io.md).

## Parts

```mermaid
flowchart LR
    U["viewer · app"] --> C["map_catalog"]
    C -->|"load_map<br/>unload_map"| S["map_server"]
    C -->|save_map| V["map_saver"]
    C -->|"load · save<br/>clear"| K["map_marker"]
    C -->|"mode · load_state<br/>write_state"| L["cartographer"]
    V -->|"splats_save_service<br/>(optional)"| G["splat node"]
    S -->|map| L
    L -->|map| V
```

| Part | Code | What it does |
|---|---|---|
| map_io | `map_io.hpp`, `map_io.cpp` | `map.yaml` + `map.pgm` ↔ `OccupancyGrid` |
| splats_ply | `splats_ply.hpp`, `splats_ply.cpp` | Reads the header of `splats.ply` and checks its columns |
| map_server | `MapServerNode` | The loaded map on latched topics: 2D map, 3D points, faces, splats |
| map_saver | `MapSaverNode` | Takes the last map from its topic and writes it; asks for the splats |
| map_marker | `MapMarkerNode` and the helpers in its header | Markers and zones, `markers.yaml` |
| map_catalog | `MapCatalogNode` | Maps by name, ids, map editor and copying, last map and pose |
| codecs | `codecs.hpp`, `codecs.cpp` | The services between processes ([messages](messages.md)) |
| viewers | `viz/` | Web, Qt and terminal plugins; they only use topics and services |

## Threads

Service handlers run on the **caller's** thread, timers and subscriptions on the node's strand (executor of srf-engine), so each node guards what both use with mutexes.

| Node | On the caller's thread | On the strand | Its own thread |
|---|---|---|---|
| map_server | reads the 2D map and the 3D points, publishes them | every 0.1 s: reads the faces and splats once somebody subscribes, or when the file has changed | — |
| map_saver | one save at a time; waits for the map | keeps the latest 3D points; diagnostics every 1 s | one background job per save when `splats_save_service` is set; the next waits for the one before |
| map_marker | all services | every 0.5 s: removes entries whose `lifetime` is over | — |
| map_catalog | all services; they call the other nodes one after another and return when all is done | the list (`list_period`), the pose (`pose_save_period`), the start pose (0.5 s, 6 times), restoring 1 s after the start | — |

## Flow

Loading by name, with what can go wrong:

```mermaid
sequenceDiagram
    participant U as caller
    participant C as map_catalog
    participant S as map_server
    participant O as cartographer · map_marker
    U->>C: load_map "office"
    alt bad name, or no maps/office/map.yaml
        C-->>U: result 2 or 1, map_status says why
    end
    C->>S: load_map "office/map.yaml"
    alt the file cannot be read
        S-->>C: result 1, 2 or 255
        C-->>U: the same result, the old map stays
    end
    S->>S: publish map and 3D points
    S-->>C: result 0
    C->>O: mode, load_state, markers
    Note over C,O: a node that is not there is skipped,<br/>the load still succeeds
    C-->>U: result 0
    C->>O: initialpose, 6 times in 3 s
    S->>S: faces and splats, when a viewer subscribes
```

Saving by name. The splats come later, in the background:

```mermaid
sequenceDiagram
    participant U as caller
    participant C as map_catalog
    participant V as map_saver
    participant L as cartographer
    participant G as splat node
    U->>C: save_map "office"
    C->>V: save_map "office/map"
    alt no map within save_map_timeout, or not writable
        V-->>C: result false
        C-->>U: result false
    end
    V->>V: map.pgm, map.yaml, surface.ply
    V-->>C: result true
    C->>L: write_state
    Note over C: markers.yaml, state file, new id
    C-->>U: result true
    L->>L: adds the faces to surface.ply
    Note over V: waits for the faces
    V->>G: save the splats
    alt written
        G-->>V: true
        V->>V: splats.ply
    else no service, no splats, or 10 minutes over
        V->>V: diagnostics level 1 with the reason
    else the same map is saved again meanwhile
        V->>V: this job is dropped, the new save has its own
    end
```

## States

map_catalog either has a current map or not (`map_name`):

```mermaid
stateDiagram-v2
    [*] --> NoMap
    NoMap --> HasMap: load_map, save_map, or restore at start
    HasMap --> HasMap: load_map or save_map
    HasMap --> NoMap: unload_map, delete_map (SLAM idle)
    HasMap --> NoMap: set_slam_mode mapping (a new map begins)
```

Only with a current map is the pose written to `state_file`. The life of one marker is drawn in [map_marker](map_marker.md#flow-diagram).

## Messages

The map services are defined here: [messages](messages.md). The topics are messages of [srf-engine](https://github.com/dooboostore-robotics/srf-engine) (`srf_engine/msgs.hpp`).
