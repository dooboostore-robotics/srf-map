[English](map_saver.md) · 한국어

# map_saver — `map` 토픽의 지도를 파일로 저장

> **요약**: `map_saver/save_map` 서비스를 부르면 `map` 토픽 (latched) 에서 지도 하나를 받아 yaml + PGM 파일로 저장한다. nav2 의 `map_saver_server` 와 같은 일을 한다.

## 언제 쓰나

- [cartographer](https://github.com/dooboostore-robotics/srf-cartographer/blob/main/README_KO.md) 로 만든 지도를 파일로 남길 때.
- 이름으로 지도를 다루려면 [map_catalog](map_catalog_KO.md) 의 `save` 를 쓴다. 안에서 이 서비스를 부르고 마커와 자세도 함께 저장한다.

## 흐름도

```mermaid
sequenceDiagram
    participant U as 부른 쪽
    participant S as map_saver
    participant T as map 토픽 (latched)
    participant F as 파일
    U->>S: save_map {map_topic, map_url, image_format, map_mode, thresh}
    alt pgm/trinary 가 아님
        S-->>U: result=false
    end
    S->>T: latched 구독 (잠깐)
    T-->>S: 마지막에 나온 지도
    alt save_map_timeout 안에 안 옴
        S-->>U: result=false
    else 받음
        S->>F: 경로.pgm + 경로.yaml (map_io::save_map)
        S->>F: 3D 지도가 왔으면 surface.ply
        S-->>U: result=true (파일을 못 쓰면 false)
    end
```

## 동작 원리

1. **형식 확인**: `image_format` 은 `pgm`, `map_mode` 는 `trinary` 여야 한다. 하나라도 다르면 바로 실패한다.
2. **지도 받기**: `map_topic` (비우면 `map`) 을 **latched QoS 로 잠깐 구독한다**. latched 토픽이라 이미 나온 지도가 바로 있다. 이 토픽은 여러 노드가 낼 수 있다 (map_server 는 불러온 지도, cartographer 는 만드는 지도): **마지막에 나온 것을 저장한다**. 아직 하나도 없으면 `save_map_timeout` 초 안에 처음 온 것을 저장하고, 안 오면 실패한다.
   - `map` 은 늘 구독하기도 한다. 그래서 다른 App 의 지도도 저장하기 전에 와 있다. 어느 App 이 냈든 가장 새것을 저장한다: cartographer 를 PC 에 맡긴 로봇도 있다. relay 로 다른 로봇의 `map` 을 받는 App 에서는 그 지도가 저장될 수 있다. 다른 `map_topic` 은 그렇지 않다: 여러 노드가 내는 다른 App 의 것이면 처음 온 것을 저장한다.
3. **경로**: `map_url` (비우면 `map`) 에서 `.yaml` 확장자를 뗀다. 절대 경로는 그대로 쓰고, 상대 경로는 `maps_directory / url` 이 된다.
4. **문턱값**: 요청의 `free_thresh`/`occupied_thresh` 가 0 보다 크면 그것을, 아니면 파라미터 기본값을 쓴다.
5. **쓰기**: [map_io](https://github.com/dooboostore-robotics/srf-map/blob/main/docs/map_io_KO.md) 의 `save_map` 으로 `<path>.pgm` 과 `<path>.yaml` 을 쓴다 (필요하면 폴더를 만든다). 못 쓰면 (디스크가 참) 저장은 실패하고, 같은 이름으로 저장해 둔 앞 지도는 그대로다.
6. **3D 지도 (없어도 됨)**: 노드는 `map_surface_topic` (기본 `map_surface`, `""` = 끔. 계속 흐르는 토픽이라 늘 구독한다) 의 가장 최근 점구름을 갖고 있는다. 온 것이 있으면 지도 옆에 `surface.ply` (바이너리 PLY: x · y · z, red · green · blue) 로 쓴다. 이것을 못 써도 저장은 실패가 아니다. 이 토픽에는 솎아 낸 점구름이 온다. [map_catalog](map_catalog_KO.md) 로 저장하면 그 뒤에 cartographer 의 `write_state` 가 `surface.ply` 를 솎지 않은 점으로 덮어쓴다.
7. **가우시안 스플랫 (없어도 됨)**: `splats_save_service` 를 주면 (예: `gaussian_splatting/save`), 이번 저장의 면이 `surface.ply` 에 들어간 뒤 (면을 안 만드는 앱이면 `splats_save_wait` 초 뒤) 스플랫 노드에게 같은 폴더에 `splats.ply` 를 쓰라고 뒤에서 부탁한다. 저장은 그 전에 답하고, 스플랫이 없어도 성공이다. 스플랫이 없는 까닭은 `diagnostics` 의 `<node>: 스플랫 저장` 에 있고, 서비스가 없으면 `message` 에도 있다. 전에 여기 저장한 지도의 `splats.ply` 는 먼저 `splats.ply.bak` 으로 옮기므로, 옛 스플랫이 새 지도 옆에 남지 않는다. 다른 App 의 스플랫 노드는 `rpc_timeout_sec` 보다 오래 걸릴 수 있다 (구멍을 메우는 데 수십 초). 그러면 map_saver 는 파일이 다 될 때까지 최대 10 분 지켜본다. 두 App 이 같은 디스크를 봐야 한다.

## 인터페이스

### 토픽

| 방향 | 이름 | 타입 | QoS | 설명 |
|---|---|---|---|---|
| 입력 (`map` 은 늘, 다른 것은 요청하는 동안만) | 요청의 `map_topic` (기본 `map`) | `nav_msgs/OccupancyGrid` | `QOS_LATCHED` | 저장할 지도 |
| 입력 | `map_surface_topic` 의 값 (기본 `map_surface`) | `sensor_msgs/PointCloud2` | `QOS_SENSOR_DATA` | 저장할 3D 지도 |
| 출력 (`splats_save_service` 를 줄 때만) | `diagnostics` | `diagnostic_msgs/DiagnosticArray` | `QOS_DEFAULT` | 1 초마다 `NODE: save splats`: level 0 = 저장했거나 아직 저장한 것이 없음, 1 = 쓰는 중, 또는 없는 까닭 |

### 서비스

| 이름 | 요청 → 응답 | 설명 |
|---|---|---|
| `<node_name>/save_map` (기본 `map_saver/save_map`) | `srf_map::SaveMapRequest` → `srf_map::SaveMapResponse{result, message}` | 저장. `message`: 지도는 저장했지만 빠진 것 |

`SaveMapRequest` 의 칸과 기본값: `map_topic="map"`, `map_url="map"`, `image_format="pgm"`, `map_mode="trinary"`, `free_thresh=0.0`, `occupied_thresh=0.0` (0 이면 파라미터 기본값을 쓴다).

### 파라미터

| 이름 | 타입 | 기본값 | 검사 | 설명 |
|---|---|---|---|---|
| `save_map_timeout` | double | `2.0` | > 0 | 지도를 기다리는 시간 (초) |
| `free_thresh_default` | double | `0.196` | 0 < x < 1 | |
| `occupied_thresh_default` | double | `0.65` | 0 < x < 1 | |
| `maps_directory` | string | `""` | | 상대 경로의 기준 |
| `map_surface_topic` | string | `"map_surface"` | | 읽기 전용. `""` = 3D 지도 없음 |
| `splats_save_service` | string | `""` | | 읽기 전용. 스플랫을 쓰는 서비스. `""` = 없음 |
| `splats_save_wait` | double | `30.0` | ≥ 0 | 이 앱이 면을 만든다는 표시 (새 `keyframe_clouds.bin`) 를 기다리는 시간 (초). 표시가 있으면 면을 최대 10 분 기다린다 |

## 예제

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

## ROS 2 와 다른 점

- `pgm` + `trinary` 로만 저장한다 (`png`, `scale`, `raw` 는 없다).
- 명령줄 `map_saver_cli` 가 없다. 서비스 (또는 C++ `saver.save(request)`) 로만 저장한다.
- lifecycle 노드가 아니다.

## 주의와 한계

- 서비스 핸들러는 부른 쪽 스레드에서 돌고, 지도가 올 때까지 최대 `save_map_timeout` 초 **그 스레드를 막는다**.
- 저장할 때마다 임시 구독을 만들고 취소한다. 취소한 구독의 핸들은 노드 안에 남아, 저장을 아주 많이 하면 조금씩 쌓인다.

## 관련 문서

- [구조](architecture_KO.md) — 저장의 처음부터 끝까지 · [메시지](messages_KO.md) — `SaveMap` 의 칸마다
- [map_io](https://github.com/dooboostore-robotics/srf-map/blob/main/docs/map_io_KO.md) · [map_server](map_server_KO.md) · [map_catalog](map_catalog_KO.md)

## 소스 위치

- [`include/srf_map/nodes/map_saver_node.hpp`](../include/srf_map/nodes/map_saver_node.hpp)
- [`src/nodes/map_saver_node.cpp`](../src/nodes/map_saver_node.cpp)
