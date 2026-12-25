[English](architecture.md) · 한국어

# 구조

> **요약**: 지도 폴더 하나를 둘러싼 노드 넷이다. [map_server](map_server_KO.md) 는 저장된 지도를 내고, [map_saver](map_saver_KO.md) 는 지도를 쓰고, [map_marker](map_marker_KO.md) 는 마커와 구역을 갖고 있으며, [map_catalog](map_catalog_KO.md) 는 지도에 이름을 붙이고 나머지 셋을 부른다. 파일을 읽고 쓰는 것은 [map_io](map_io_KO.md) 에 있다.

## 부분

```mermaid
flowchart LR
    U["뷰어 · 앱"] --> C["map_catalog"]
    C -->|"load_map<br/>unload_map"| S["map_server"]
    C -->|save_map| V["map_saver"]
    C -->|"load · save<br/>clear"| K["map_marker"]
    C -->|"mode · load_state<br/>write_state"| L["cartographer"]
    V -->|"splats_save_service<br/>(없어도 됨)"| G["스플랫 노드"]
    S -->|map| L
    L -->|map| V
```

| 부분 | 코드 | 하는 일 |
|---|---|---|
| map_io | `map_io.hpp`, `map_io.cpp` | `map.yaml` + `map.pgm` ↔ `OccupancyGrid` |
| splats_ply | `splats_ply.hpp`, `splats_ply.cpp` | `splats.ply` 의 머리글을 읽고 칸이 다 있는지 본다 |
| map_server | `MapServerNode` | 불러온 지도를 latched 토픽으로 낸다: 2D 지도, 3D 점, 면, 스플랫 |
| map_saver | `MapSaverNode` | 토픽에서 마지막 지도를 받아 쓰고, 스플랫을 저장해 달라고 한다 |
| map_marker | `MapMarkerNode` 와 그 헤더의 도움 함수 | 마커와 구역, `markers.yaml` |
| map_catalog | `MapCatalogNode` | 이름으로 다루는 지도, id, 지도 편집과 복사, 마지막 지도와 자세 |
| codec | `codecs.hpp`, `codecs.cpp` | 프로세스 사이의 서비스 ([메시지](messages_KO.md)) |
| 뷰어 | `viz/` | 웹 · Qt · 터미널 플러그인. 토픽과 서비스만 쓴다 |

## 스레드

서비스 핸들러는 **부른 쪽** 의 스레드에서, 타이머와 구독은 노드의 strand (srf-engine 의 executor) 에서 돈다. 그래서 양쪽이 함께 쓰는 것은 노드마다 mutex 로 지킨다.

| 노드 | 부른 쪽 스레드에서 | strand 에서 | 자기 스레드 |
|---|---|---|---|
| map_server | 2D 지도와 3D 점을 읽어 낸다 | 0.1 초마다: 누가 구독했거나 파일이 바뀌었으면 면과 스플랫을 읽는다 | — |
| map_saver | 저장은 한 번에 하나. 지도를 기다린다 | 가장 최근 3D 점을 갖고 있는다. 진단은 1 초마다 | `splats_save_service` 를 주면 저장마다 뒤에서 도는 일 하나. 다음 것은 앞의 것을 기다린다 |
| map_marker | 모든 서비스 | 0.5 초마다: `lifetime` 이 끝난 것을 뺀다 | — |
| map_catalog | 모든 서비스. 다른 노드를 차례로 부르고 다 끝나면 돌아온다 | 목록 (`list_period`), 자세 (`pose_save_period`), 시작 자세 (0.5 초 간격, 6 번), 시작 1 초 뒤의 복원 | — |

## 흐름

이름으로 불러오기와, 잘못될 수 있는 것:

```mermaid
sequenceDiagram
    participant U as 부른 쪽
    participant C as map_catalog
    participant S as map_server
    participant O as cartographer · map_marker
    U->>C: load_map "office"
    alt 이름이 틀렸거나 maps/office/map.yaml 이 없음
        C-->>U: result 2 또는 1, 까닭은 map_status 에
    end
    C->>S: load_map "office/map.yaml"
    alt 파일을 읽을 수 없음
        S-->>C: result 1, 2 또는 255
        C-->>U: 같은 result, 앞의 지도 유지
    end
    S->>S: 지도와 3D 점 발행
    S-->>C: result 0
    C->>O: mode, load_state, 마커
    Note over C,O: 없는 노드는 건너뛴다,<br/>그래도 불러오기는 성공
    C-->>U: result 0
    C->>O: initialpose, 3 초에 6 번
    S->>S: 뷰어가 구독하면 면과 스플랫
```

이름으로 저장하기. 스플랫은 나중에 뒤에서 온다:

```mermaid
sequenceDiagram
    participant U as 부른 쪽
    participant C as map_catalog
    participant V as map_saver
    participant L as cartographer
    participant G as 스플랫 노드
    U->>C: save_map "office"
    C->>V: save_map "office/map"
    alt save_map_timeout 안에 지도가 없거나 쓸 수 없음
        V-->>C: result false
        C-->>U: result false
    end
    V->>V: map.pgm, map.yaml, surface.ply
    V-->>C: result true
    C->>L: write_state
    Note over C: markers.yaml, 상태 파일, 새 id
    C-->>U: result true
    L->>L: surface.ply 에 면을 더함
    Note over V: 면을 기다린다
    V->>G: 스플랫 저장
    alt 썼음
        G-->>V: true
        V->>V: splats.ply
    else 서비스나 스플랫이 없거나 10 분이 지남
        V->>V: diagnostics level 1 과 까닭
    else 그 사이 같은 지도를 또 저장
        V->>V: 이 일은 버리고, 새 저장이 자기 일을 한다
    end
```

## 상태

map_catalog 에는 지금 지도가 있거나 없다 (`map_name`):

```mermaid
stateDiagram-v2
    state "지도 없음" as NoMap
    state "지도 있음" as HasMap
    [*] --> NoMap
    NoMap --> HasMap: load_map, save_map, 또는 시작할 때 복원
    HasMap --> HasMap: load_map 또는 save_map
    HasMap --> NoMap: unload_map, delete_map (SLAM 은 idle)
    HasMap --> NoMap: set_slam_mode mapping (새 지도 시작)
```

지금 지도가 있을 때만 자세를 `state_file` 에 쓴다. 마커 하나의 일생은 [map_marker](map_marker_KO.md#흐름도) 에 그려 두었다.

## 메시지

지도 서비스는 여기서 정의한다: [메시지](messages_KO.md). 토픽은 [srf-engine](https://github.com/dooboostore-robotics/srf-engine) 의 메시지다 (`srf_engine/msgs.hpp`).
