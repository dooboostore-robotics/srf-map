[English](map_catalog.md) · 한국어

# map_catalog — 이름으로 지도 다루기 (불러오기, 저장, 삭제, 모드 바꾸기, 마지막 자세 기억)

> **요약**: `maps_directory/<name>/map.yaml` 로 놓인 지도를 **이름으로** 불러오고 저장하고 지운다. 파일을 실제로 읽고 쓰는 일은 [map_server](map_server_KO.md) 와 [map_saver](map_saver_KO.md) 서비스에 맡긴다. 여기에 더해 [cartographer](https://github.com/dooboostore-robotics/srf-cartographer/blob/main/README_KO.md) 모드 바꾸기, [map_marker](https://github.com/dooboostore-robotics/srf-map/blob/main/docs/map_marker_KO.md) 마커 파일 잇기, 시작 자세 알리기 (`initialpose`), **마지막 지도와 자세를 저장했다가 다시 켤 때 되살리기** 까지 한 번에 한다.

## 언제 쓰나

- 웹 · Qt 뷰어의 "지도" 패널처럼 **지도 목록을 보여 주고 고르게** 하고 싶을 때.
- "지도 불러오기 = 지도 내기 + SLAM 을 localization 으로 + 마커 불러오기 + 시작 자세 알리기" 를 서비스 한 번으로 하고 싶을 때.
- 로봇을 껐다 켠 뒤 바로 **마지막 지도와 마지막 자세에서** 일을 이어 가게 하고 싶을 때 (`state_file`).

## 흐름도

다른 노드와의 관계:

```mermaid
flowchart LR
    UI["뷰어 · LLM · 스크립트"] -- "map_catalog/load_map<br/>save_map · delete_map<br/>unload_map · set_slam_mode" --> MC[map_catalog]
    MC -- "map_server/load_map · unload_map" --> MS[map_server]
    MC -- "map_saver/save_map" --> SV[map_saver]
    MC -- "cartographer_node/set_parameters<br/>(mode)" --> CA[cartographer]
    MC -- "map_marker/load · save · clear" --> MM[map_marker]
    MC -- "initialpose<br/>(시작 마커 / 마지막 자세)" --> CA
    MC -- "map_list · map_name · map_status<br/>(String, latched)" --> UI
    TF["tf (map → base_footprint)"] -. 자세 따라가기 .-> MC
    MC <-. "state_file (map.json)" .-> FS[(디스크)]
```

지도를 불러오는 차례:

```mermaid
sequenceDiagram
    participant U as 부른 쪽
    participant C as map_catalog
    participant S as map_server
    participant K as cartographer
    participant M as map_marker
    participant F as state_file
    U->>C: load_map {map_url: "office"}
    C->>C: 이름 확인 · maps/office/map.yaml 이 있나
    C->>S: load_map {"office/map.yaml"}
    S-->>C: RESULT_SUCCESS
    C->>K: set_parameters mode=localization
    C->>K: load_state {"maps/office/slam_state.bin"}
    C->>M: load {"maps/office/markers.yaml"}
    C->>F: 저장 {"map":"office", "pose":null}
    C->>C: pose_settle 초 동안 자세 기록 멈춤
    C-->>K: initialpose ×6 (0.5 초 간격)<br/>시작 마커 σ5cm·3° 또는 되살린 자세 σ10cm·5°
    C-->>U: map_name="office", map_status="loaded office"
```

다시 켤 때 무엇을 불러오나 (`restore`):

```mermaid
flowchart TD
    A["노드를 만들고 1 초 뒤<br/>(state_file 이 있고 restore ≠ off)"] --> B{startup_map 이 있나?}
    B -- 예 --> N[그 이름]
    B -- 아니오 --> C["state_file 의 map"]
    N & C --> D{"maps/이름/map.yaml 이 있나?"}
    D -- 아니오 --> E[default_map]
    D -- 예 --> G[그 지도]
    E --> H{이름이 있나?}
    H -- 아니오 --> X[안 불러옴]
    H -- 예 --> G
    G --> P{"restore = map_and_pose 이고<br/>파일의 지도가 같은 이름이며 자세가 있나?"}
    P -- 예 --> R["불러온 뒤 저장된 자세를 initialpose 로<br/>σ 10 cm · 5°"]
    P -- 아니오 --> S["불러온 뒤 시작 마커 (start_marker_role) 를 initialpose 로<br/>σ 5 cm · 3° (마커가 없으면 안 보냄)"]
```

## 동작 원리

### 지도 폴더의 짜임

```
maps_directory/            (비우면 지금 작업 폴더)
├── map.json               ← state_file 의 예 (없어도 됨)
├── office/
│   ├── map.yaml
│   ├── map.pgm
│   ├── map.id             ← 이 지도의 origin 과 id (두 줄). id 는 저장하거나 고칠 때마다 새로 난다
│   ├── surface.ply        ← 3D 지도. 저장할 때 map_saver 가 쓰고, cartographer 의 write_state 가 솎지 않은 점으로 덮어쓴 뒤 뒤에서 면을 더한다 (`map_mesh_memory_mb`)
│   ├── slam_state.bin     ← cartographer 의 영상 랜드마크 (visual odometry 를 쓸 때만)
│   ├── splats.ply         ← 가우시안 스플랫 (3DGS `.ply`). map_saver 에 `splats_save_service` 가 있으면 스플랫 노드가 쓴다 (`splats.ply.bak`: 전에 여기 저장한 지도의 것)
│   ├── keyframe_clouds.bin ← 키프레임마다의 점구름과 센서 자세. 나중에 면을 다시 만들 때 쓴다 (cartographer 가 3D 지도를 만들거나 `map_mesh_memory_mb` 가 정해져 있을 때)
│   └── markers.yaml       ← map_marker 가 읽고 쓴다
└── map_20261129_101500/   ← 이름 없이 저장하면 시각으로 된 이름을 쓴다
```

- **목록**: `list_period` 초마다 `maps_directory` 아래에서 `map.yaml` 이 든 폴더의 이름을 모아 차례로 놓고, 목록이 바뀔 때만 `map_list` 에 낸다: 이름 차례의 JSON 배열 `[{"name": "office", "origin": "…", "id": "…", "mesh": true, "splats": 0}, …]` (`splats`: `splats.ply` 에 든 스플랫 수. `mesh`: `surface.ply` 에 면이 있다. 그때는 `filled`: 구멍을 메운 면이 있다, `fill_holes`: 저장할 때의 `fill_holes_3d` 값이고 파일에 없으면 `""`. id 가 없는 지도는 `origin` · `id` 가 `""` 다, "지도 id" 를 보라).
- **이름 규칙**: 비어 있지 않고, `.` 이나 `..` 이 아니며, `/` · `\` · 제어 글자 (0x20 아래) 가 없어야 한다. 요청에 `office/map.yaml` (불러오기, 삭제) 이나 `office/map` (저장) 처럼 뒤가 붙어 오면 떼고 이름만 쓴다.

### 지도 id (`map.id`)

지도 폴더마다 **origin** 과 **id** (각각 16 진수 16 자리) 가 있다. 새 지도는 `origin = id` 다. 복사본 (`put_map_file`, 또는 다른 지도에서 새 이름으로 저장) 은 origin 을 그대로 갖고, 지도를 저장하거나 고치면 (`save_map`, `put_map_image`) id 가 새로 난다. origin 과 id 가 같은 두 지도는 같은 지도다. 뷰어는 이것으로 같은 지도를 쓰는 로봇을 묶는다. `map_list` 에 지도마다 같이 나가고, `map.id` 가 없는 지도에는 다음에 목록을 볼 때 하나 만들어 준다.

### 로봇끼리 지도 복사

로봇끼리는 이어져 있지 않다. 중앙 서버가 한 로봇에서 파일을 읽어 (`get_map_file`) 다른 로봇에 쓴다 (`put_map_file`. `.tmp` 파일에 쓴 뒤 이름을 바꾼다. 폴더의 다른 파일은 그대로 둔다). 뷰어의 지도 복사는 먼저 `<이름>.<16 진수 8 자리>.copying` 에 모두 보내고 (`map.yaml` 이 맨 뒤) `replace_map` 을 부른다: 로봇이 거기 있던 지도의 파일을 모두 `<파일>.bak` 으로 옮기고 새것을 제자리에 놓아, 두 지도가 섞이지 않는다. 복사가 도중에 끊기면 옛 지도는 그대로고, 받다 만 것은 그 이름으로 다시 복사할 때 치운다. 목록에는 뜨지 않는다. 같은 이름으로 두 복사가 겹치면 늦은 쪽은 지도를 통째로 바꾸거나 거절된다. 부름 한 번에 파일 전체가 바이트로 가고, 나누는 것은 네트워크 층이 한다. 파일을 복사하는 동안 로봇의 메모리는 파일 크기의 두 배쯤 늘어난다 (2026-12-24 에 PC 의 두 프로세스 사이에서 111 MB `surface.ply` 로, 토큰이 있을 때와 없을 때 쟀다: 읽을 때 2.0 배, 쓸 때 2.0–2.3 배). `max_message_size` (256 MiB) 를 넘는 파일은 복사할 수 없고, 그렇다고 알리며 실패한다. 되는 파일: `map.yaml`, `map.pgm`, `map.id`, `markers.yaml`, `surface.ply`, `splats.ply`, `slam_state.bin`, `keyframe_clouds.bin`. 무엇을 달라고 할지는 읽는 쪽이 정한다: 뷰어의 지도 복사는 모두 달라고 한다. `keyframe_clouds.bin` 이 가장 크고 (진짜 방 하나의 지도들에서 6–46 MB) `map.yaml` 바로 앞에 간다.

고친 지도를 새 이름으로 저장하면 (`from` 을 준 `put_map_image`) `keyframe_clouds.bin` 과 `splats.ply` 도 따라간다. 하드 링크라 자리를 더 쓰지 않는다. 하드 링크가 안 되는 디스크에서는 빠진다.

### 서비스마다 하는 일

| 서비스 | 하는 일 |
|---|---|
| `load_map` | `map_server/load_map` → 성공하면 cartographer `mode=localization` → cartographer `load_state` (`<name>/slam_state.bin`) → 마커 `load` → 지도 이름을 상태 파일에 저장 → `pose_settle` 동안 자세 기록 멈춤 → 시작 자세 알리기 → `map_name` 내기. 지금 불러와 있는 지도를 다시 불러오면 시작 마커 대신 따라가던 자세에서 시작한다 |
| `save_map` | 이름이 비어 있으면 `map_YYYYMMDD_HHMMSS` → `map_saver/save_map` (`<name>/map`) → 마커 `save` (`<name>/markers.yaml`) → cartographer `write_state` (`<name>/slam_state.bin`) → 이 이름을 **지금 지도** 로 → 지금 자세와 함께 상태 파일 저장 → id 새로. SLAM 모드는 그대로 둔다. `message` 는 지도는 저장했지만 빠진 것 (스플랫) 을 알린다 |
| `delete_map` | 폴더를 통째로 지운다. 지금 불러온 지도였으면: `map_server/unload_map` → `mode=idle` → 마커 `clear` → 상태 파일의 지도 비우기 |
| `unload_map` | `map_server/unload_map` → `mode=idle` → 마커 `clear` → 상태 파일의 지도 비우기 (폴더는 남는다) |
| `set_slam_mode` | `mapping`/`localization`/`idle` 만 받는다. cartographer 의 `mode` 파라미터를 바꾼다. `mapping` 으로 바꾸면 **앞 지도의 마커를 비우고** (새 지도는 좌표계가 다르다), 불러온 지도가 있으면 `map_server` 에서 내리고, 상태 파일의 지도를 비운다 |
| `get_map_image` | JSON `{name, offset, length}` → `{ok, total, pgm (base64, at most 30000 bytes per call)}` (한 번에 최대 30000 바이트), 첫 조각에는 `yaml` 과 `start` (시작 마커의 x, y, yaw) 도 있다. 지도 편집기용 |
| `put_map_image` | JSON `{name, from, pgm, offset, total, yaml, start}`: 조각을 차례로 보낸다 (`total=0` = yaml 만). 있던 지도는 pgm 크기가 같아야 하고 `.bak` 사본이 남는다. 새 이름이면 `from` 에서 `map.pgm`, `map.yaml`, `map.id`, `markers.yaml`, `surface.ply` 를 복사한다. `start` 는 시작 마커를 옮긴다 (없으면 `robot_home` 을 만든다). 불러와 있는 지도면 다시 불러온다 |

`map_status` 에는 마지막 결과가 latched 로 남는다: `"ready"`, `"loaded office"`, `"saved office"`, `"map not found: …"`, `"load failed: …"`, `"slam mode: mapping"` 등.

### 시작 자세 알리기 (`start_marker_role`)

지도를 불러오면 (서비스로든 복원으로든) `<map>/markers.yaml` 에서 `properties.role` 이 `start_marker_role` (기본 `start`) 과 같은 마커를 찾아 그 자세를 `initialpose` 로 낸다.

- 공분산: **σ 5 cm · 3°** (`cov[0] = cov[7] = 0.05²`, `cov[35] = (3°)²`). 지도에 적힌 자리는 정확하다고 믿으므로 cartographer 는 이 범위 안에서만 맞춘다 ([cartographer 가 찾는 창](https://github.com/dooboostore-robotics/srf-cartographer/blob/main/README_KO.md#3-재위치-추정--탐색-창-넓히기)).
- 지도를 바꾼 직후에는 odom TF 가 늦을 수 있어 같은 값을 **0.5 초 간격으로 6 번** 보낸다 (같은 자세라 해롭지 않다).
- `start_marker_role` 을 `""` 로 하면 꺼진다. 마커가 없으면 아무것도 보내지 않는다.

### 상태 저장 — `state_file` (예: `maps/map.json`)

`state_file` 을 주면 켜진다 (비워 두면 기능 전체가 꺼진다). 파일 내용:

```json
{"map": "office", "pose": {"x": 2.6, "y": 0.1, "yaw": 0.0, "frame": "map"}, "pose_source": "tracked", "updated": "2026-11-29 10:15:00"}
```

| 칸 | 뜻 |
|---|---|
| `map` | 지금 지도의 이름 (없으면 `""`) |
| `pose` | 마지막 자세 (`map` 프레임). 지도가 바뀌면 `null` 로 비운다. 다른 지도의 좌표는 뜻이 없다 |
| `pose_source` | `initialpose` (사람이나 노드가 알려 줌) / `tracked` (TF 를 따라가며 기록) / `restored` (되살린 자세) / `saved` (`save_map` 때 읽음) |
| `updated` | 저장한 때 (벽시계) |

**바로 저장하는 때**

- 지도 `load`, `save`, `unload`, `delete`, 그리고 `mapping` 으로 바꿀 때 (지도 이름이 바뀐다)
- `initialpose` 를 받았을 때 (지도를 불러와 있고 `frame_id` 가 `map_frame` 이면) → 그 뒤 `pose_settle` 초 동안 TF 기록을 멈춘다
- 움직이는 동안: `pose_save_period` 초마다 TF `map_frame → robot_base_frame` 을 보고, 마지막으로 저장한 자세에서 `pose_save_distance` 이상 움직였거나 `pose_save_angle` 이상 돌았으면 저장한다 (`pose_source=tracked`)
- 지도를 불러온 직후와 `initialpose` 직후의 `pose_settle` 초 동안은 추정이 자리를 잡는 중이라 TF 자세를 기록하지 않는다.

저장은 임시 파일 (`.tmp`) 에 쓴 뒤 이름을 바꾼다. 쓰는 중에 전원이 나가도 앞의 파일이 남는다.

**켤 때 되살리기** (`restore`, 노드를 만들고 1 초 뒤. map_server 와 cartographer 가 떠 있을 때)

| `restore` | 불러올 지도 | 자세 |
|---|---|---|
| `map_and_pose` (기본) | `startup_map` > 파일의 `map` > `default_map` | 파일의 `pose` 를 `initialpose` 로, **σ 10 cm · 5°** (꺼진 동안 로봇이 옮겨졌을 수 있어 시작 마커보다 넓다). 파일의 지도와 같은 지도일 때만 |
| `map` | 같음 | 그 지도의 시작 마커 (시뮬레이터처럼 켤 때마다 로봇이 시작 자리로 돌아가는 경우) |
| `off` | 아무것도 안 불러온다 | — |

`startup_map` 은 파일의 내용보다 앞선다 (강제). 고른 이름의 폴더가 없으면 `default_map` 을 쓴다.

## 인터페이스

### 토픽

| 방향 | 이름 | 타입 | QoS | 설명 |
|---|---|---|---|---|
| 출력 | `map_list_topic` 의 값 (기본 `map_list`) | `std_msgs/String` (JSON, "목록" 을 보라) | `QOS_LATCHED` | 모든 지도와 그 origin · id, 이름 차례 ("목록", "지도 id" 를 보라) |
| 출력 | `map_name_topic` 의 값 (기본 `map_name`) | `std_msgs/String` | `QOS_LATCHED` | 지금 지도의 이름 (없으면 `""`) |
| 출력 | `map_status_topic` 의 값 (기본 `map_status`) | `std_msgs/String` | `QOS_LATCHED` | 마지막 결과 |
| 출력 | `initialpose` | `geometry_msgs/PoseWithCovarianceStamped` | `QOS_DEFAULT` | 시작 마커 / 되살린 자세 |
| 입력 (`state_file` 을 줄 때) | `initialpose` | `geometry_msgs/PoseWithCovarianceStamped` | `QOS_DEFAULT` | 자세 기록 |
| 입력 (`state_file` 을 줄 때) | `tf`, `tf_static` | `tf2_msgs/TFMessage` | `QOS_TF` / `QOS_TF_STATIC` | 자세 따라가기 |

### 서비스 (여기서 주는 것)

| 이름 | 요청 → 응답 |
|---|---|
| `<node_name>/load_map` | `srf_map::LoadMapRequest{map_url=name}` → `srf_map::LoadMapResponse{result}` |
| `<node_name>/save_map` | `srf_map::SaveMapRequest{map_url=name, …}` → `srf_map::SaveMapResponse{result, message}` |
| `<node_name>/delete_map` | `srf_map::DeleteMapRequest{map_url=name}` → `srf_map::DeleteMapResponse{result, message}` |
| `<node_name>/unload_map` | `std_msgs/Empty` → `std_msgs/Empty` |
| `<node_name>/set_slam_mode` | `std_msgs/String{mapping\|localization\|idle}` → `std_msgs/Bool` |
| `<node_name>/get_map_image` · `<node_name>/put_map_image` | `std_msgs/String` (JSON) → `std_msgs/String` (JSON) |
| `<node_name>/replace_map` | `std_msgs/String` `{"from", "to", "files"}` → `std_msgs/String` `{"ok", "message"}`: 복사의 마지막 걸음 (위의 "로봇끼리 지도 복사") |
| `<node_name>/get_map_file` · `<node_name>/put_map_file` | `srf_map::GetMapFileRequest{name, file}` → `GetMapFileResponse{result, message, data}` · `srf_map::PutMapFileRequest{name, file, data}` → `PutMapFileResponse{result, message}`: 지도 파일 복사 (위의 "로봇끼리 지도 복사") |

### 서비스 (여기서 부르는 것)

`<map_server>/load_map`, `<map_server>/unload_map`, `<map_saver>/save_map`, `<cartographer_node>/set_parameters`, `<cartographer_node>/write_state|load_state` (없으면 조용히 건너뛴다), `<map_marker>/load|save|clear`. 하나가 없으면 그 단계만 실패하고 로그가 남는다 (마커 노드가 없으면 경고 한 번).

### 파라미터

| 이름 | 타입 | 기본값 | 검사 | 설명 |
|---|---|---|---|---|
| `maps_directory` | string | `""` | | 지도 폴더 (비우면 지금 작업 폴더) |
| `map_frame` | string | `"map"` | | |
| `list_period` | double | `1.0` | > 0 | 목록을 새로 보는 간격 (초. 바꾸면 타이머를 다시 만든다) |
| `map_server` | string | `"map_server"` | | map_server 노드 이름 |
| `map_saver` | string | `"map_saver"` | | map_saver 노드 이름 |
| `map_list_topic` | string | `"map_list"` | | |
| `map_name_topic` | string | `"map_name"` | | |
| `map_status_topic` | string | `"map_status"` | | |
| `cartographer_node` | string | `"cartographer_node"` | | 모드를 바꿀 노드 |
| `map_marker` | string | `"map_marker"` | | 마커 노드 이름 (`""` = 잇지 않는다) |
| `start_marker_role` | string | `"start"` | | 시작 마커의 `role` (`""` = 끔) |
| `state_file` | string | `""` | | 상태 파일 경로 (`""` = 상태 저장 끔) (읽기 전용) |
| `restore` | string | `"map_and_pose"` | `map_and_pose`·`map`·`off` | 켤 때 되살리기 (읽기 전용) |
| `startup_map` | string | `""` | | 켤 때 꼭 불러올 지도 (읽기 전용) |
| `default_map` | string | `""` | | 달리 불러올 것이 없을 때 쓰는 지도 (읽기 전용) |
| `robot_base_frame` | string | `"base_footprint"` | | 자세를 따라갈 프레임 |
| `pose_save_period` | double | `1.0` | > 0 | 자세를 보는 간격 (초. 바꾸면 타이머를 다시 만든다) |
| `pose_save_distance` | double | `0.05` | > 0 | 이만큼 움직이면 저장 (m) |
| `pose_save_angle` | double | `3°` (0.0524 rad) | > 0 | 이만큼 돌면 저장 (rad) |
| `pose_settle` | double | `5.0` | ≥ 0 | 불러오기나 initialpose 뒤에 자세 기록을 멈추는 시간 (초) |
| `enable_map_list` · `enable_map_name` · `enable_map_status` · `enable_initialpose` | bool | `true` | | 그 토픽을 낸다. 실행 중에 바꿀 수 있다 |

## 예제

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

다른 노드에서:

```cpp
#include "srf_map/map_srv.hpp"

call_service<srf_engine::msgs::String, srf_engine::msgs::Bool>("map_catalog/set_slam_mode", srf_engine::msgs::String{"mapping"});
// ... drive around building the map ...
srf_map::SaveMapRequest save;
save.map_url = "warehouse";                // if empty, map_YYYYMMDD_HHMMSS
call_service<srf_map::SaveMapRequest, srf_map::SaveMapResponse>("map_catalog/save_map", save);
call_service<srf_map::LoadMapRequest, srf_map::LoadMapResponse>("map_catalog/load_map", srf_map::LoadMapRequest{"warehouse"});
```

시작 마커 (`maps/warehouse/markers.yaml`):

```yaml
markers:
  - name: home
    kind: pose
    position: [1.25, 0.0, 0.0]
    yaw: 0
    properties: {role: start}
```

## ROS 2 와 다른 점

- ROS 2 (nav2) 에는 지도 목록과 이름을 다루는 노드가 따로 없다. SRF 에만 있는 이 노드는 nav2 의 `map_server`/`map_saver` 서비스를 그대로 쓰면서 "지도 하나 = 폴더 하나 (지도 + 마커)" 라는 규칙을 더한 것이다.
- 마지막 지도와 자세를 파일에 기억해 두었다가 다시 켤 때 지도 고르기와 시작 자세를 모두 이어 가는 것 (`state_file`) 도 SRF 에만 있다.

## 주의와 한계

- 서비스 핸들러는 부른 쪽 스레드에서 다른 서비스를 차례로 부르며 진행한다. 저장은 map_saver 의 `save_map_timeout` 만큼 걸릴 수 있다.
- 서비스 핸들러 (부른 쪽 스레드) 와 타이머 (노드의 strand) 가 같은 상태를 만진다. 목록 · 이름 · 상태 글 · 상태 저장은 mutex 로 지키지만, `settle_until_` 같은 몇몇 값은 지키지 않고 쓴다 (코드에서 확인).
- 지도를 불러올 때 되살린 자세를 `initialpose` 로 알리면 이 노드도 그 메시지를 받으므로 `pose_source` 가 곧 `initialpose` 로 바뀐다 (자세의 뜻은 같다).
- `save_map` 은 TF 조회가 될 때만 지금 자세를 기록한다 (`pose_source=saved`).
- `delete_map` 은 폴더를 통째로 지운다 (휴지통이 없다).

## 관련 문서

- [구조](architecture_KO.md) — 불러오기와 저장, 그리고 실패할 때 · [메시지](messages_KO.md) — 서비스의 칸 전부
- [map_server](map_server_KO.md) · [map_saver](map_saver_KO.md) · [map_io](https://github.com/dooboostore-robotics/srf-map/blob/main/docs/map_io_KO.md) · [map_marker](https://github.com/dooboostore-robotics/srf-map/blob/main/docs/map_marker_KO.md)
- [cartographer](https://github.com/dooboostore-robotics/srf-cartographer/blob/main/README_KO.md) — 모드, initialpose 의 공분산 → 찾는 창
- [scheduler](https://github.com/dooboostore-robotics/srf-scheduler/blob/main/README_KO.md) — 파일에 저장하는 방식이 같은 다른 노드

## 소스 위치

- [`include/srf_map/nodes/map_catalog_node.hpp`](../include/srf_map/nodes/map_catalog_node.hpp)
- [`src/nodes/map_catalog_node.cpp`](../src/nodes/map_catalog_node.cpp)
- 시험: [`tests/test_map_catalog_markers.cpp`](../tests/test_map_catalog_markers.cpp) (persistence and restore), [`tests/test_map_nodes.cpp`](../tests/test_map_nodes.cpp)
