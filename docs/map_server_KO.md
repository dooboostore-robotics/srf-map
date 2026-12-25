[English](map_server.md) · 한국어

# map_server — 지도 파일을 `map` 토픽으로 내기

> **요약**: yaml + PGM 지도 파일을 읽어 `map` 토픽 (latched) 으로 낸다. 실행 중에는 `map_server/load_map` 과 `map_server/unload_map` 서비스로 지도를 바꾸거나 내린다. nav2 의 `map_server` 와 같은 일을 한다.

## 언제 쓰나

- 저장한 지도를 [cartographer](https://github.com/dooboostore-robotics/srf-cartographer/blob/main/README_KO.md) (localization 모드), nav2 costmap, 뷰어에 줄 때.
- 실행 중에 지도를 바꿀 때. 다만 이름으로 지도를 다루고 모드 바꾸기와 마커까지 함께 하려면, 이 서비스들을 대신 불러 주는 [map_catalog](map_catalog_KO.md) 를 쓴다.

## 흐름도

```mermaid
flowchart LR
    F["maps_directory/…/map.yaml + .pgm"] --> MS[map_server]
    CALL["map_server/load_map<br/>map_server/unload_map"] --> MS
    MS -- "map (latched)" --> C[cartographer]
    MS -- "map (latched)" --> N[costmap · 뷰어 · map_saver]
```

```mermaid
sequenceDiagram
    participant U as 부른 쪽 (map_catalog 등)
    participant M as map_server
    participant T as map 토픽 (latched)
    U->>M: load_map {map_url: "office/map.yaml"}
    M->>M: 상대 경로는 maps_directory 기준으로
    alt 파일 없음
        M-->>U: RESULT_MAP_DOES_NOT_EXIST (1)
    else 형식 오류
        M-->>U: RESULT_INVALID_MAP_DATA (2)
    else 성공
        M->>T: OccupancyGrid 발행
        M-->>U: RESULT_SUCCESS (0)
    end
    U->>M: unload_map {}
    M->>T: 빈 지도 (0×0) 발행
```

## 동작 원리

1. **시작**: `yaml_filename` 이 비어 있지 않으면 만들어질 때 지도를 읽어 낸다. 실패해도 오류 로그만 남기고 노드는 뜬다.
2. **경로**: 절대 경로는 그대로 쓰고, 상대 경로는 `maps_directory / url` 이 된다.
3. **읽기**: [map_io](https://github.com/dooboostore-robotics/srf-map/blob/main/docs/map_io_KO.md) 의 `load_map(path, frame_id, now())` 로 읽어 `topic_name` 토픽에 `QOS_LATCHED` 로 낸다. latched 라서 나중에 구독한 노드도 받는다.
4. **결과 코드**: 파일 없음 → 1, `MapIoError` → 2, 그 밖의 예외 → 255, 성공 → 0.
5. **내리기**: `unload_map` 은 같은 토픽에 빈 0×0 지도 (resolution 0.05) 를 낸다. 구독하는 쪽은 크기 0 을 "지도 없음" 으로 본다.
6. **3D 지도**: 불러올 때 yaml 옆의 `surface.ply` 를 읽어 `loaded_surface_topic` (latched) 에 `PointCloud2` 하나로 낸다. 점이 150 만 개를 넘으면 칸마다 점 하나만 보낸다 (칸은 1 cm 부터, 들어갈 때까지 키운다). 파일은 그대로다. 파일이 없거나 지도를 내리면 빈 점구름을 내서 앞 지도의 3D 가 남지 않게 한다. 읽기에 실패하면 경고 로그만 남긴다.
7. **3D 지도의 면**: `surface.ply` 에 면이 있으면 (cartographer 가 3D 지도를 만들거나 `map_mesh_memory_mb` 가 정해져 있으면 저장할 때 더한다) `loaded_mesh_topic` 에 latched `nvblox_msgs/Mesh` 하나로 낸다 (삼각형 480 만 개: 통신으로 34 MB, 2026-12-24 의 값. 나누고 다시 잇는 것은 네트워크가 한다). 그래서 재구성 노드가 없는 로봇에서도 뷰어가 면을 그릴 수 있다. 메운 면 (`property uchar filled`) 은 색의 alpha 가 0.4, 나머지는 0.9 다. 파일은 첫 구독자가 올 때 읽고, 메시지는 지도가 바뀔 때까지 갖고 있는다. 나중에 온 구독자는 저마다 한 번 받고, 먼저 온 쪽에는 더 가지 않는다. 불러온 뒤 파일이 바뀌면 다시 보낸다 (cartographer 가 뒤에서 면을 마저 만든다). 면이 없는 지도나 `unload_map` 은 `clear` 가 든 빈 메시를 보낸다. 면에만 쓰이는 꼭짓점은 `loaded_surface_topic` 에 들어가지 않으므로 costmap 의 장애물이 되지 않는다.
8. **가우시안 스플랫**: 같은 폴더의 `splats.ply` 는 같은 방식으로 `loaded_splats_topic` 에 `PointCloud2` 하나로 나간다. 필드는 3DGS `.ply` 의 칸 그대로이고 (스플랫 500 000 개: 52 MB, 통신으로 44 MB, 2026-12-24 의 값) `map` 프레임이다. 파일이 없거나 `unload_map` 이면 width 0. `float` 칸으로 된 바이너리 little-endian 파일만 읽고, `x y z`, `f_dc_0..2`, `opacity`, `scale_0..2`, `rot_0..3` 이 있어야 한다. 아니면 경고 로그를 남기고 width 0 을 보낸다.

## 인터페이스

### 토픽

| 방향 | 이름 | 타입 | QoS | 설명 |
|---|---|---|---|---|
| 출력 | `topic_name` 의 값 (기본 `map`) | `nav_msgs/OccupancyGrid` | `QOS_LATCHED` | 지도 |
| 출력 | `loaded_surface_topic` 의 값 (기본 `map_surface_loaded`) | `sensor_msgs/PointCloud2` | `QOS_LATCHED` | 불러온 지도의 3D 지도 |
| 출력 | `loaded_mesh_topic` 의 값 (기본 `map_mesh_loaded`) | `nvblox_msgs/Mesh` | `QOS_LATCHED` | 불러온 3D 지도의 면. 없으면 `clear` 가 든 빈 것 |
| 출력 | `loaded_splats_topic` 의 값 (기본 `map_splats_loaded`) | `sensor_msgs/PointCloud2` | `QOS_LATCHED` | 불러온 지도의 가우시안 스플랫. 없으면 width 0 |

### 서비스

| 이름 | 요청 → 응답 | 설명 |
|---|---|---|
| `<node_name>/load_map` (기본 `map_server/load_map`) | `srf_map::LoadMapRequest{map_url}` → `srf_map::LoadMapResponse{result}` | 지도를 읽어 낸다 |
| `<node_name>/unload_map` | `std_msgs/Empty` → `std_msgs/Empty` | 빈 지도를 낸다 |

`LoadMapResponse` 의 result 값: `RESULT_SUCCESS=0`, `RESULT_MAP_DOES_NOT_EXIST=1`, `RESULT_INVALID_MAP_DATA=2`, `RESULT_INVALID_MAP_METADATA=3` (지금은 안 쓴다), `RESULT_UNDEFINED_FAILURE=255`.

### 파라미터

| 이름 | 타입 | 기본값 | 설명 |
|---|---|---|---|
| `yaml_filename` | string | `""` | 시작할 때 낼 지도 (읽기 전용, 만들 때만) |
| `topic_name` | string | `"map"` | 낼 토픽 |
| `frame_id` | string | `"map"` | 지도의 `header.frame_id` |
| `maps_directory` | string | `""` | 상대 경로의 기준 폴더 |
| `loaded_surface_topic` | string | `"map_surface_loaded"` | 불러온 3D 지도의 토픽 (읽기 전용. `""` = 안 낸다) |
| `loaded_mesh_topic` | string | `"map_mesh_loaded"` | 불러온 3D 지도의 면 토픽 (읽기 전용. `""` = 안 낸다) |
| `loaded_splats_topic` | string | `"map_splats_loaded"` | 불러온 지도의 스플랫 토픽 (읽기 전용. `""` = 안 낸다) |
| `enable_map` · `enable_map_surface_loaded` · `enable_map_mesh_loaded` · `enable_map_splats_loaded` | bool | `true` | 그 토픽을 낸다. 실행 중에 바꿀 수 있다: 끌 때 빈 것을 보내지 않고 (보내면 받는 쪽이 지도를 내린다), 그 사이 불러온 지도는 켤 때 나간다 |

## 예제

```cpp
#include "srf_map/nodes/map_server_node.hpp"

nodes.push_back(std::make_unique<srf_map::MapServerNode>(
    context, "map_server",
    std::map<std::string, srf_engine::ParamValue>{
        {"maps_directory", std::string("maps")},
        {"yaml_filename", std::string("office/map.yaml")},
    }));
```

다른 노드에서 지도 바꾸기:

```cpp
#include "srf_map/map_srv.hpp"

const auto response = call_service<srf_map::LoadMapRequest, srf_map::LoadMapResponse>(
    "map_server/load_map", srf_map::LoadMapRequest{"lab/map.yaml"});
if (response.result != srf_map::LoadMapResponse::RESULT_SUCCESS) { /* ... */ }
```

C++ 에서 바로 부를 수도 있다: `server.load("lab/map.yaml")`, `server.unload()`.

## ROS 2 와 다른 점

- lifecycle 노드가 아니다. 만들면 바로 동작한다.
- `unload_map` 서비스가 따로 있다 (nav2 에는 없다). 빈 지도를 latched 로 내서 구독하는 쪽에 "지도 없음" 을 알린다.
- `maps_directory` 로 상대 경로의 기준을 정한다.
- `map_metadata` 토픽이 없다.

## 주의와 한계

- 서비스 이름은 노드 이름을 따른다 (`<node_name>/load_map`). 노드 이름을 바꾸면 [map_catalog](map_catalog_KO.md) 의 `map_server` 파라미터도 바꾼다.
- 지도 형식의 제한 (trinary, P5) 은 [map_io](https://github.com/dooboostore-robotics/srf-map/blob/main/docs/map_io_KO.md) 를 보라.

## 관련 문서

- [구조](architecture_KO.md) — 큰 파일을 언제 읽나 · [메시지](messages_KO.md) — `LoadMap` 의 칸마다
- [map_io](https://github.com/dooboostore-robotics/srf-map/blob/main/docs/map_io_KO.md) · [map_saver](map_saver_KO.md) · [map_catalog](map_catalog_KO.md)
- [cartographer](https://github.com/dooboostore-robotics/srf-cartographer/blob/main/README_KO.md)

## 소스 위치

- [`include/srf_map/nodes/map_server_node.hpp`](../include/srf_map/nodes/map_server_node.hpp)
- [`src/nodes/map_server_node.cpp`](../src/nodes/map_server_node.cpp)
- [`include/srf_map/map_srv.hpp`](../include/srf_map/map_srv.hpp)
