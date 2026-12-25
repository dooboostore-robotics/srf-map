[English](map_marker.md) · 한국어

# map_marker — 지도 위의 마커와 구역 (노드 하나, 메시지 하나)

> **요약**: 지도 위의 **마커** (이름 붙은 3D 자세 + 크기) 와 **구역** (다각형 기둥, 상자, 구, 길) 을 `srf_msgs/MapMarkers` 메시지 하나에 모아 `map_markers` 토픽 (latched) 으로 내고, 실행 중에 어느 노드든 서비스로 더하고 고치고 지울 수 있게 한다. 지도 폴더의 `markers.yaml` 과 함께 저장하고 불러온다.

## 언제 쓰나

- "수거함 앞", "충전기", "시작 위치" 처럼 **이름으로 찾을 자리** 를 지도에 적어 두고 작업 로직에서 쓰고 싶을 때.
- "이 통로는 들어가지 말 것 (keepout)", "여기서는 0.12 m/s 까지 (speed)" 같은 **구역 규칙** 이 필요할 때. nav2 costmap 의 `keepout_filter` 와 `speed_filter` 가 이 토픽을 읽는다.
- 카메라가 찾은 물건처럼 **잠깐만 있는 마커** (`lifetime`, `persistent=false`) 를 다른 노드와 나누고 싶을 때.

ROS 2 에서는 RViz Marker (그리기만), Nav2 costmap filter (마스크 그림), collision_monitor 다각형, waypoint YAML 로 흩어져 있는 것을 하나로 모은, SRF 에만 있는 노드다.

![지도 마커와 구역 (웹 Viz)](images/map_markers.png)

## 흐름도

```mermaid
flowchart LR
    W["웹 Viz 패널 · 작업 로직 · 인식 노드"] -- "map_marker/upsert · remove · set" --> MM[map_marker]
    MC[map_catalog] -- "map_marker/load · save · clear" --> MM
    MM <--> F[("maps/지도이름/markers.yaml")]
    MM -- "map_markers<br/>(srf_msgs/MapMarkers, latched)" --> CM["costmap keepout/speed 필터"]
    MM -- "map_markers" --> V["뷰어 · bag · 다른 노드"]
```

마커의 일생:

```mermaid
stateDiagram-v2
    state "메모리에 있음" as InMemory
    state "파일에도 있음" as AlsoInFile
    [*] --> InMemory: upsert (새 이름)
    InMemory --> InMemory: upsert (같은 이름 → 덮어쓰기)
    InMemory --> AlsoInFile: persistent=true, autosave, 지금 파일 있음
    InMemory --> [*]: remove / clear / set
    InMemory --> [*]: lifetime 초가 지남 (0.5 초마다 확인)
    AlsoInFile --> [*]: remove (파일도 다시 씀)
```

## 동작 원리

### 메시지

```cpp
struct MapMarker {            // named pose
  std::string name;           // unique (inserting with the same name updates it)
  std::string kind;           // free-form string
  std::string frame_id = "map";
  std::string owner;          // responsible node (empty = created by a human)
  Pose pose;
  Vector3 scale;              // size (0 = point)
  std::vector<KeyValue> properties;  // free-form key-value (category=can, capacity=5, role=start …)
  double lifetime = 0.0;      // > 0: disappears after that time (s)
  bool persistent = true;     // false: not saved to file
};
struct MapZone {              // 3D region
  std::string name, kind, frame_id = "map", owner;
  std::string shape = "polygon";     // "polygon" | "box" | "sphere" | "path"
  std::vector<Point> polygon;        // polygon: floor polygon with 3+ points; path: the line's points (no area)
  double min_z = 0.0, max_z = 0.0;   // polygon height range (both 0 = 2D, no height limit)
  Pose pose;                         // box/sphere center (box includes orientation)
  Vector3 size;                      // box: side lengths, sphere: x = radius
  std::vector<KeyValue> properties;
  double lifetime = 0.0;
  bool persistent = true;
};
struct MapMarkers { Header header; std::vector<MapMarker> markers; std::vector<MapZone> zones; };
```

`kind` 는 마음대로 적어도 되지만, 엔진이 뜻을 아는 구역 종류가 둘 있다.

| 구역 kind | 읽는 쪽 | 뜻 |
|---|---|---|
| `keepout` | costmap `keepout_filter` | 들어가지 말 것 |
| `speed` | costmap `speed_filter` → controller | `properties.speed_limit` (m/s) 까지만 |

`shape: path` 인 구역은 `polygon` 의 점들을 잇는 선 (길이나 차선의 가운데 선) 이다. 안쪽이 없다: `zone_contains` 는 늘 false 이고 `zone_footprint` 는 비어 있어, keepout 이나 speed 구역으로는 쓰이지 않는다.

### 서비스가 하는 일

- **`upsert`**: 들어온 마커 · 구역마다 **그 이름이 있으면 덮어쓰고, 없으면 더한다**. `lifetime > 0` 이면 사라질 때를 정하고, 0 이면 정해 둔 때를 지운다. `persistent` 인 것이 하나라도 있으면 자동 저장한다.
- **`remove`**: 이름 목록 (쉼표나 줄바꿈으로 나누고 앞뒤 빈칸은 무시) 을 마커와 구역 **양쪽** 에서 지운다. 하나라도 지웠으면 `true`.
- **`set`**: 모두 비우고 요청의 내용으로 바꾼 뒤 자동 저장한다 (빈 목록이어도 파일에 쓴다).
- **`clear`**: 모두 비우고 **지금 파일과의 연결도 끊는다** (지도를 내릴 때 쓴다). 파일은 건드리지 않는다.
- **`load`**: 그 경로를 읽어 내용을 바꾸고 지금 파일로 기억한다. **파일이 없으면 빈 목록으로 성공한다** (새 지도). 형식이 틀리면 `false`.
- **`save`**: 경로가 비어 있으면 지금 파일에 쓴다. 지금 파일도 없으면 `false`. 쓴 경로가 지금 파일이 된다.
- **자동 저장 (`autosave`)**: 켜져 있고 지금 파일이 있으면, 파일에 남는 것을 넣거나 지울 때마다 바로 파일에 쓴다. 아직 지도를 불러오지 않았으면 (지금 파일 없음) 메모리에 두었다가 나중에 [map_catalog](https://github.com/dooboostore-robotics/srf-map/blob/main/docs/map_catalog_KO.md) 가 지도를 저장할 때 함께 저장한다.
- **사라지기**: 0.5 초마다 `lifetime` 이 지난 것을 뺀다.
- 바뀔 때마다 전체 목록을 `header.frame_id = frame_id` 와 지금 시각으로 latched 로 낸다.

### 파일 형식 (`markers.yaml`)

```yaml
# srf map markers (map_marker). 단위: m, rad. 자세 = position + orientation[x,y,z,w]
markers:
  - name: bin_can
    kind: drop
    position: [7.6, 2.9, 0.1]      # two values (x, y) are fine too
    yaw: 0                          # or orientation: [x, y, z, w]
    scale: [0.3, 0.3, 0.5]
    properties: {category: can, capacity: 5}
zones:
  - name: walkway
    kind: keepout
    polygon: [[0, 7.2], [24, 7.2], [24, 8.2], [0, 8.2]]
    z: [0, 2.0]                     # optional: height range
  - name: near_mat
    kind: speed
    polygon: [[3, 3], [5, 3], [5, 5], [3, 5]]
    properties: {speed_limit: 0.12}
  - name: conveyor_space
    kind: info
    shape: box
    position: [13, 12, 1.2]
    size: [9.4, 0.8, 0.7]
```

- 손으로 써도 된다. 모르는 키, 그리고 맨 위에 `markers`/`zones` 말고 다른 키가 있으면 오류이고, 어느 항목인지 메시지에 나온다.
- 파일에 남는 것 (persistent) 만, 임시 파일에 쓴 뒤 이름을 바꿔 저장한다. `lifetime` 은 저장하지 않는다. 자세는 `orientation: [x, y, z, w]` 로 쓴다.
- 첫 줄은 노드가 저장할 때 쓰는 머리 주석이다.

### 도움 함수 (작업 로직과 costmap 용)

| 함수 | 하는 일 |
|---|---|
| `find_marker(markers, name)` / `find_zone(markers, name)` | 이름으로 찾기 (없으면 `nullptr`) |
| `zones_at(markers, x, y, kind = "")` | (x, y) 를 덮는 구역들 (바닥에 비춘 모양) |
| `zone_contains(zone, x, y, z = nullopt)` | 점이 구역 안에 있나. `z` 가 없으면 바닥에 비춘 모양 (2D) 으로 본다 |
| `zone_footprint(zone)` | 바닥에 비춘 다각형 (box: 꼭짓점 8 개의 볼록 껍질, sphere: 24 각형) |
| `speed_limit_at(markers, x, y)` | 그 자리를 덮는 `speed` 구역들 가운데 가장 작은 `speed_limit` |
| `marker_property(props, key)` / `marker_property_number(props, key)` | 속성 값 읽기 |
| `load_markers(path)` / `save_markers(m, path)` / `markers_to_yaml` / `markers_from_yaml` | 파일 입출력 |

## 인터페이스

### 토픽

| 방향 | 이름 | 타입 | QoS | 설명 |
|---|---|---|---|---|
| 출력 | `topic_name` 의 값 (기본 `map_markers`) | `srf_msgs/MapMarkers` | `QOS_LATCHED` | 지금 있는 마커와 구역 전부 |

### 서비스

| 이름 | 요청 → 응답 | 설명 |
|---|---|---|
| `<node_name>/upsert` | `MapMarkers` → `Bool` | 더하거나 고치기 |
| `<node_name>/remove` | `String` (이름들) → `Bool` | 지우기 |
| `<node_name>/set` | `MapMarkers` → `Bool` | 모두 바꾸기 |
| `<node_name>/clear` | `Empty` → `Empty` | 모두 비우고 파일과의 연결 끊기 |
| `<node_name>/load` | `String` (경로) → `Bool` | 파일에서 읽기 |
| `<node_name>/save` | `String` (경로, 비우면 지금 파일) → `Bool` | 파일에 쓰기 |

### 파라미터

| 이름 | 타입 | 기본값 | 설명 |
|---|---|---|---|
| `file` | string | `""` | 시작할 때 읽을 `markers.yaml` (있으면 읽고 지금 파일로 삼는다) (읽기 전용) |
| `topic_name` | string | `"map_markers"` | 낼 토픽 |
| `frame_id` | string | `"map"` | 내는 메시지의 `header.frame_id` |
| `autosave` | bool | `true` | 파일에 남는 것이 바뀌면 바로 지금 파일에 쓴다 |
| `enable_map_markers` | bool | `true` | 마커를 낸다. 실행 중에 바꿀 수 있다: 꺼도 받는 쪽은 갖고 있던 구역을 그대로 두고, 그 사이 바뀐 것은 켤 때 나간다 |

## 예제

노드 만들기:

```cpp
#include "srf_map/nodes/map_marker_node.hpp"
nodes.push_back(std::make_unique<srf_map::MapMarkerNode>(context));   // name "map_marker"
```

다른 노드에서 찾은 물건을 10 초짜리 임시 마커로 올리기:

```cpp
srf_engine::msgs::MapMarkers update;
srf_engine::msgs::MapMarker can;
can.name = "can_1";
can.kind = "detected";
can.pose.position = {3.2, 1.1, 0.0};
can.pose.orientation.w = 1.0;
can.properties = {{"category", "can"}};
can.lifetime = 10.0;
can.persistent = false;
update.markers.push_back(can);
call_service<srf_engine::msgs::MapMarkers, srf_engine::msgs::Bool>("map_marker/upsert", update);
```

구독해서 쓰기:

```cpp
#include "srf_engine/node.hpp"
#include "srf_engine/qos.hpp"
#include "srf_map/nodes/map_marker_node.hpp"

class MyTask final : public srf_engine::Node {
 public:
  explicit MyTask(srf_engine::Context& context) : Node(context, "my_task") {
    subscribe<srf_engine::msgs::MapMarkers>("map_markers", [this](const srf_engine::msgs::MapMarkers& markers) {
      if (const auto* bin = srf_map::find_marker(markers, "bin_can")) { goal_ = bin->pose; }
      if (auto limit = srf_map::speed_limit_at(markers, x_, y_)) { max_speed_ = *limit; }
    }, srf_engine::QOS_LATCHED);   // latched, so a late subscriber still gets the current list
  }
  ~MyTask() override { shutdown(); }   // no callback after this

 private:
  srf_engine::msgs::Pose goal_;
  double x_ = 0.0, y_ = 0.0, max_speed_ = 0.2;
};
```

같은 프로세스라면 노드 객체로 바로: `marker_node.upsert(update)`, `marker_node.remove({"can_1"})`, `marker_node.markers()`.

## ROS 2 와 다른 점

- ROS 2 에는 같은 노드가 없다. 보여 주기 (RViz Marker), keepout · speed 구역 (Nav2 costmap filter 의 마스크 그림 + `costmap_filter_info_server`), waypoint (YAML) 를 **다각형 데이터 한 벌** 로 대신한다. 마스크 그림을 따로 그릴 필요가 없다.
- latched 토픽 하나라서 네트워크, bag 녹화, 웹 뷰어가 모두 같은 데이터를 본다.

## 주의와 한계

- 이름은 마커와 구역을 통틀어 겹치지 않게 한다. `remove` 는 양쪽에서 그 이름을 지운다.
- 마커의 `frame_id` 는 그대로 저장하고 낼 뿐 변환하지 않는다. 도움 함수는 점과 구역이 같은 프레임에 있다고 본다.
- 서비스는 부른 쪽 스레드에서, 사라지기 타이머는 노드의 strand 에서 돈다. 안의 목록은 mutex 로 지킨다.
- `persistent=true` 이고 `lifetime > 0` 인 것은 사라질 때 파일에서도 지워진다.

## 관련 문서

- [구조](architecture_KO.md) — 마커 파일이 지도를 따라가는 방법
- [map_catalog](https://github.com/dooboostore-robotics/srf-map/blob/main/docs/map_catalog_KO.md) — 지도와 마커 파일을 묶는다, `role=start` 시작 마커
- [nav2](https://github.com/dooboostore-robotics/srf-nav/blob/main/docs/nav2/README_KO.md) — costmap `keepout_filter` / `speed_filter`
- [collision_monitor](https://github.com/dooboostore-robotics/srf-nav/blob/main/docs/collision_monitor_KO.md) — 로봇 둘레의 실시간 안전 구역 (지도의 구역과는 다른 것)

## 소스 위치

- [`include/srf_map/nodes/map_marker_node.hpp`](../include/srf_map/nodes/map_marker_node.hpp)
- [`src/nodes/map_marker_node.cpp`](../src/nodes/map_marker_node.cpp)
- 메시지: [`include/srf_engine/msgs.hpp`](https://github.com/dooboostore-robotics/srf-engine/blob/main/include/srf_engine/msgs.hpp) (`MapMarker`, `MapZone`, `MapMarkers`)
- 시험: [`tests/test_map_marker.cpp`](../tests/test_map_marker.cpp)
