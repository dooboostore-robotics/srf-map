[English](README.md) · 한국어

# srf-map — 지도 파일과 지도 마커

**장소에는 이름을, 방에는 규칙을.** 로봇이 쓰는 지도 파일, 마커, 구역을 C++로 다룬다. 지도 형식은 Nav2와 같다. [소개 페이지](https://dooboostore-robotics.github.io/package/srf-map).

![위에서 본 지도에 이름 붙은 마커 둘과 파란 사각형 구역 둘](docs/images/front/hero.jpg)

*시뮬레이션 방의 2D 지도에 놓은 마커 둘, 구역 둘(파랑), 로봇을 웹 뷰어로 본 것. 붉은 점은 라이다다.*

| 이름으로 저장하고 불러온다 | 자리를 표시한다 | 규칙을 정한다 |
|---|---|---|
| 지도 폴더 하나에 2D 지도, 3D 지도, 마커가 들어간다. 뷰어에서도 이름으로 불러오고 저장하고 지운다. | 충전 자리나 선반에 이름 붙은 마커를 놓으면 어느 노드든 찾아 쓴다. | 가면 안 되는 곳이나 천천히 갈 곳을 구역으로 그린다. [srf-nav](https://github.com/dooboostore-robotics/srf-nav)가 그것을 지킨다. |

## 해 보기: 문 앞에서는 천천히

지도에 구역 하나, 질문 둘: 여기서는 얼마나 빨리 가도 되나, 저기서는?

```text
at the door: 0.1 m/s
elsewhere: no limit
```

```cpp
#include <cstdio>
#include "srf_map/nodes/map_marker_node.hpp"

int main() {
  const auto markers = srf_map::markers_from_yaml(R"(
zones:
  - name: door
    kind: speed
    polygon: [[0, 0], [2, 0], [2, 1], [0, 1]]
    properties: {speed_limit: 0.1}
)");
  if (const auto limit = srf_map::speed_limit_at(markers, 1.0, 0.5))
    std::printf("at the door: %.1f m/s\n", *limit);
  if (!srf_map::speed_limit_at(markers, 5.0, 5.0)) std::printf("elsewhere: no limit\n");
}
```

같은 글을 지도 폴더의 `markers.yaml`에 두어도 된다. [빌드](#빌드)대로 빌드한다.

## 무엇이 들어 있나

> **요약**: srf 로봇용 지도 라이브러리다. **map_io**는 nav2 지도 파일 형식(`map.yaml` + PGM)을 `OccupancyGrid`로 읽고 쓴다. **map_marker** node는 지도 위의 이름 붙은 마커와 구역(keepout, speed, …)을 `MapMarkers` 메시지 하나에 담아 관리하며, 추가 / 수정 / 삭제 service와 `markers.yaml` 파일을 제공한다.

[srf 패밀리](https://github.com/dooboostore-robotics/srf/blob/main/README_KO.md#srf-패밀리)의 일부다: 정적 라이브러리 하나 `srf_map`(CMake target `srf_map::srf_map`)이며 [srf-engine](https://github.com/dooboostore-robotics/srf-engine)과 [srf-tf](https://github.com/dooboostore-robotics/srf-tf) 위에 만들었다. srf-engine에서 분리되어 나왔다(이전에는 `srf_engine/nodes/map/`, `srf_engine::nodes::`). 메시지(`OccupancyGrid`, `MapMarker`, `MapZone`, `MapMarkers`)는 srf-engine에 그대로 있고, node 이름, service, topic, 파일 형식은 바뀌지 않았다. [srf-nav](https://github.com/dooboostore-robotics/srf-nav) costmap 의 keepout · speed filter 가 이 라이브러리를 쓴다.

| 구성 요소 | 헤더 | 문서 |
|---|---|---|
| map_io: `load_map` / `save_map` | [`srf_map/map_io.hpp`](include/srf_map/map_io.hpp) | [map_io](docs/map_io_KO.md) |
| map_marker node + 마커 / 구역 헬퍼(`zones_at`, `speed_limit_at`, `load_markers`, …) | [`srf_map/nodes/map_marker_node.hpp`](include/srf_map/nodes/map_marker_node.hpp) | [map_marker](docs/map_marker_KO.md) |
| `srf_map::MapServerNode` (`map_server`): yaml + PGM 지도를 latched `map` topic으로 제공; `load_map` / `unload_map` service (nav2_map_server) | [`srf_map/nodes/map_server_node.hpp`](include/srf_map/nodes/map_server_node.hpp) | [map_server](docs/map_server_KO.md) |
| `srf_map::MapSaverNode` (`map_saver`): `save_map`으로 `map` topic을 yaml + PGM으로 저장 | [`srf_map/nodes/map_saver_node.hpp`](include/srf_map/nodes/map_saver_node.hpp) | [map_saver](docs/map_saver_KO.md) |
| `srf_map::MapCatalogNode` (`map_catalog`): 이름으로 지도 관리: load / save / delete / unload, SLAM 모드 전환, 시작 마커, 마지막 지도와 pose를 저장하고 복원 | [`srf_map/nodes/map_catalog_node.hpp`](include/srf_map/nodes/map_catalog_node.hpp) | [map_catalog](docs/map_catalog_KO.md) |
| 지도 service 타입 `LoadMap` · `SaveMap` · `DeleteMap` · `GetMapFile` · `PutMapFile` 과 그 wire codec(`srf_map::register_codecs()`) | [`srf_map/map_srv.hpp`](include/srf_map/map_srv.hpp) · [`srf_map/codecs.hpp`](include/srf_map/codecs.hpp) | [messages](docs/messages_KO.md) |

## 흐름

```mermaid
flowchart LR
    U["뷰어 · 앱"] -->|"이름으로<br/>불러오기<br/>저장 · 삭제"| C["map_catalog"]
    C --> S["map_server"]
    C --> V["map_saver"]
    C --> K["map_marker"]
    F[("지도 폴더<br/>map.yaml<br/>map.pgm<br/>markers.yaml<br/>3D 파일")] <--> S & V & K
    S -->|"map<br/>3D 지도"| N["SLAM<br/>주행<br/>뷰어"]
    K -->|map_markers| N
    N -->|"만들고 있는<br/>지도"| V
```

짜임 · 스레드 · 불러오기와 저장의 차례: [architecture](docs/architecture_KO.md). 서비스의 칸: [messages](docs/messages_KO.md).

## 빌드

srf-engine과 srf-tf를 이 저장소 옆에 두세요(또는 `-DSRF_ENGINE_DIR=` / `-DSRF_TF_DIR=`를 넘기세요. 둘 다 없으면 GitHub에서 한 번 받아온다):

```bash
git clone https://github.com/dooboostore-robotics/srf-engine.git
git clone https://github.com/dooboostore-robotics/srf-tf.git
git clone https://github.com/dooboostore-robotics/srf-map.git && cd srf-map
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j 4
ctest --test-dir build --output-on-failure      # srf_map_tests
```

내 프로젝트에서는 srf-engine · srf-tf 다음에 추가한다:

```cmake
add_subdirectory(../srf-map srf_map)
target_link_libraries(my_robot PRIVATE srf_map::srf_map)
```

## 뷰어 플러그인

![웹 뷰어에서 본 시뮬레이션 방의 3D 지도 (색 점), 오른쪽은 마커 패널](docs/images/map-surface-3d.jpg)

*시뮬레이션 방의 3D 지도 (`map_surface`) 를 웹 뷰어로 본 모습. 검은 곳은 카메라가 아직 못 본 자리다.*

이 node들의 뷰어 플러그인은 여기 `viz/`에 있고(srf-nav와 같은 방식), 뷰어마다 srf-viz의 그 target(`srf_viz::web` · `srf_viz::qt` · `srf_viz::tui`)이 있는 곳에서만 빌드된다:

| 뷰어 | Target | 등록 |
|---|---|---|
| 웹 | `srf_map::viz_web` | `srf_map::viz::register_web_plugins(registry, {"map"})` — 지도 표시(`viz/web/front/map/`, 패널 없음): `map` 토픽을 2D · 3D 화면에 그린다 (`slam_status` 가 idle 이면 숨김). `Fit` 이 맞추는 범위. 3D 지도 (`viz/web/front/map/surface/`): 3D 화면의 `Live 3D` (`map_surface`, 지금 쌓은 것) · `Loaded 3D` (불러온 지도: `map_surface_loaded` 가 비어 있지 않으면 그것, 아니면 `map_surface` 안에서 불러온 것으로 표시된 점). 3D 화면 오른쪽 아래 `3D 지도 Style`: `Points` (점) · `Boxes` (칸을 꽉 채운 상자 — 면처럼 보인다, 데이터는 같다. `Size (m)` 는 상자 한 변, 비우면 점에서 찾는다) · `Voxels` (공간을 지도 원점부터 고른 `Size` 의 칸으로 나눈다, 처음 5 cm. 점이 `Min points` 개 이상 든 칸마다 테두리 있는 정육면체 하나, 색은 그 칸 점들의 평균. 안 그려진 칸이 빈 곳인지 못 본 곳인지는 점만으로 모른다) · `Mesh` (면: `map_server` 가 내는 불러온 지도의 `map_mesh_loaded`, 그 위에 재구성 노드가 지금 쌓는 면) · `Splats` (불러온 지도의 가우시안 스플랫 `map_splats_loaded`, WebGL 2). 면과 스플랫은 그 Style 을 고르기 전에는 받지 않고, 받는 동안 몇 % 인지 적힌다. 면이 없거나 브라우저가 WebGL 을 못 쓰면 점으로 보이며 까닭이 적힌다. 그 옆 `구멍 채우기` (`없음` · `작은 구멍만` · `전부`) 는 대상 로봇 모두의 재구성 노드 `fill_holes` 를 바꾼다. `불러온 지도 구멍 채우기` 는 불러온 지도의 구멍을 이 화면에서만 메우고, `스플랫 구멍 채우기` 는 스플랫 노드의 `fill_holes` 를 바꾼다 (아래 “구멍 채우기 칸”). `토픽` 에서 `map_surface` · `point_cloud_reconstruction/mesh` 대신 다른 점 · 면 토픽을 고른다. App 은 `register_web_plugins(registry, {"map"}, {.points = …, .mesh = …})` 로 기본 이름을 정한다. 고른 것은 모두 주소에 남는다 (srf-viz docs/web.md) |
| Qt | `srf_map::viz_qt` | `srf_map::viz::register_qt_plugins(registry, {"map"})` — 2D · 3D 화면의 **바닥 지도** 상자와, 앱 표의 이름 아래에 그 앱이 쓰는 지도 (아래 참고) |
| Qt | `srf_map::viz_qt` | `srf_map::viz::register_qt_plugins(registry, {"map_surface"})` (`srf_map_qt_plugins.hpp`) — 3D 화면에 웹과 같게: 위 줄의 `실시간 3D` · `불러온 3D` 스위치, 오른쪽 아래 줄의 `모양` · `구멍 채우기` · `크기` · `최소 점 수` · 토픽. 그리는 App 마다, 바닥 지도를 하나로 골랐으면 그 App 의 것. |
| 터미널 | `srf_map::viz_tui` | `srf_map::viz::MapSurfaceTuiPlugin` (`tui/map_surface_plugin.hpp`, id `map_surface`) — `구멍 채우기` 값을 보고 바꾼다. 면은 그리지 않는다 |
| 웹 | `srf_map::viz_web` | `srf_map::viz::register_web_plugins(registry, {"maps"})` — **지도** 패널(`viz/web/front/maps/`): 저장된 지도 고르기 · 불러오기 · 내려놓기 · 저장 · 삭제, 다른 로봇에서 복사, 여러 지도를 새 지도로 합치기, 이 컴퓨터의 파일로 넣기, 저장할 때 채우기. `map/load` · `save` · `delete` · `unload` · `copy` · `can_merge` · `merge` · `merge_cancel` · `upload` · `upload_end` · `image` · `image_put` 과 `slam/config` RPC |
| Qt | `srf_map::viz_qt` | `srf_map::viz::register_qt_plugins(registry, {"maps"})` — **지도** 독, 같은 것 |
| 터미널 | `srf_map::viz_tui` | `srf_map::viz::MapsTuiPlugin` (`tui/maps_plugin.hpp`, id `maps`) — 저장, 저장할 때 채우기, 내려놓기, 이 로봇의 지도 합치기, 목록의 지도 불러오기 · 삭제. 복사는 웹 · Qt 에서 |
| 웹 | `srf_map::viz_web` | `srf_map::viz::register_web_plugins(registry, {"markers"})` (`srf_map_web_plugins.hpp`) — 지도 마커 · 구역 패널(`viz/web/front/markers/`)과 `markers/upsert`·`remove`·`save` RPC(`map_marker/*` 서비스) |
| Qt | `srf_map::viz_qt` | `srf_map::viz::register_qt_plugins(registry, {"markers"})` — `Map markers / zones` 독: 목록, 보이기 / 숨기기, 만들기 · 고치기, 삭제, 저장 |
| 터미널 | `srf_map::viz_tui` | `srf_map::viz::MarkersTuiPlugin` (`tui/markers_plugin.hpp`, id `markers`) — 마커 · 구역을 목록으로 보이고 지도에 그린다. 고치기는 웹 · Qt 에서 |

로봇 여러 대를 한 뷰어에서 볼 때 (srf-viz [web.md](https://github.com/dooboostore-robotics/srf-viz/blob/main/docs/web_KO.md#로봇-여러-대-2d-맵--3d-맵) 참고) `map` 플러그인이 (웹 · Qt) 2D · 3D 맵 화면에 **바닥 지도** 상자를 더한다: 모든 로봇에 지도 하나 — 로봇이 지금 쓰는 지도 (live) 또는 저장된 지도 (origin · id 가 같은 지도를 가진 로봇이 둘 이상이면 "공통" 으로 묶고, 아무도 안 불러왔으면 로봇에서 받아 온다). 앱 표에는 로봇마다 지금 쓰는 지도가 나오고, 바닥 지도와 다르면 주황색이다. `markers` 플러그인은 마커 · 구역을 로봇마다 들고 각자 것을 그린다.

**지도** 패널은 고른 로봇의 지도 목록을 보인다 (`이름 · origin/id`, 불러온 지도의 id 도). 불러오기 · 내려놓기 · 채우기는 대상 모두에게, 저장 · 삭제 · 복사는 ★ 기준에게만 간다. 있는 이름으로 저장하면 덮어쓸지 먼저 묻는다. 저장과 삭제는 한 번만 보낸다: 답이 없으면 없다고 알리고, 로봇이 한 일은 목록에 보인다. **다른 로봇에서 지도 복사** 단추는 팝업을 연다: 다른 로봇, 그 로봇의 지도, 저장할 이름 (기본은 원래 이름, 있으면 `-2`…) 을 고르고 **복사하고 사용** (복사 → `map/load` → localization) 이나 **복사만** 을 누른다. 복사는 gateway RPC `map/copy` {from: 로봇 꼬리표, name, as} 가 한다: `map.yaml`, `map.pgm`, 있으면 `map.id`, `markers.yaml`, `surface.ply`, `splats.ply`, `slam_state.bin`, `keyframe_clouds.bin` (가장 크다: 진짜 방 하나의 지도들에서 6–46 MB). **이 컴퓨터의 지도 파일 넣기** (웹) 는 같은 파일들을 폴더째나 하나씩 골라 이름을 주고 ★ 로봇에 넣는다: 브라우저가 나눠 보내고 (`map/upload`), 뷰어가 복사와 같은 길로 쓴다 (`map/upload_end`). 도중에 끊기면 옛 지도가 그대로다. `map.yaml` 과 `map.pgm` 은 꼭 있어야 하고, 폴더의 다른 파일은 넣지 않는다. **초기 위치 추정** (웹) 은 로봇이 있는 자리를 알려 준다: 2D · 3D 화면에서 지도를 누르고 보는 방향으로 끈다 (`initialpose`, ★ 로봇에게). 저장할 때 구멍을 어떻게 채울지 (cartographer `fill_holes_3d` · `fill_holes_2d`) 는 앱에게 물어 보인다 (`viz/core/slam_config.hpp`, srf-nav 의 SLAM 패널과 같이 쓴다). SLAM 이 없는 앱에서는 이 칸이 없다. **지도 합치기** 는 불러온 지도와 고른 하나 이상으로 새 지도를 만든다. 다른 로봇의 지도도 된다 (웹 · Qt: `이름@로봇` 으로 복사해 쓰고, 끝나면 그 복사본을 지운다). 로봇에서 srf-cartographer 의 `MapMergeNode` 가 `map_merge` 액션으로 한다: 그 노드가 없는 앱에서는 단추를 누를 수 없다. 불러온 지도의 좌표가 그대로 남고 원본은 바뀌지 않는다. 자리를 확실히 못 찾으면 아무것도 만들지 않고 까닭을 보인다. srf-nav 가 없어도 된다.

![지도 패널: 다른 로봇의 지도 복사](docs/images/map-copy.png)

지도마다 **origin** 과 **id** (`map.id`, `map_list` 의 지도마다 같이 나간다) 가 있고, `get_map_file` / `put_map_file` 로 로봇끼리 복사할 수 있다 — [map_catalog](docs/map_catalog_KO.md#지도-id-mapid).

앱 뷰어 CMake에서 (srf-viz 다음에): `add_subdirectory(<libs>/srf-map/viz ...)` 하고 target을 링크한다. 패널은 node의 서비스만 부르므로 뷰어에 라이브러리 자체는 필요 없다.

### 구멍 채우기 칸

보기만 바뀐다. 저장한 파일과 2D 지도는 그대로다.

- **`구멍 채우기`** (재구성 노드가 있을 때): 지금 쌓는 면. 칸은 그 노드의 `fill_holes` 값이고, 설정 파일로 켤 때의 값에는 `(설정 파일 값)` 이 붙는다. 웹 · Qt · 터미널에 있다.
- **`불러온 지도 구멍 채우기`** (불러온 지도에 면이 있을 때): `없음` (처음, 저장된 그대로) 이나 `지름` (m, 10 까지). 저장된 면에 남은 구멍 가운데 담는 공이 이 지름보다 작은 것을 화면이 메워 보인다. 로봇마다 기억한다. 웹 · Qt 에 있고, 면을 그리지 않는 터미널에는 없다.
- 둘은 같은 규칙으로 메운다. 둘레의 모서리가 1000 개를 넘는 구멍은 남는다. 메운 삼각형의 5–7 % 는 이미 있는 면의 뒤에 겹친다 (2026-12-23 에 지도 둘에서 0.5 m 로 잰 값).
- `전부` 는 카메라가 비었다고 본 공간이 있어야 해서 노드의 칸과 저장할 때만 있다.
- 스플랫 노드가 만드는 동안에는 `스플랫 구멍 채우기` 옆에 얼마나 됐는지 (`스플랫 만드는 중: 35 % · ~4 min`, 그 노드의 `diagnostics`) 가 보인다 (웹 · Qt · 터미널). 멈췄거나 쓸 사진이 없으면 (`level` 이 0 보다 크면) 그 까닭이 보인다. 그때 지도를 저장하면 거기까지 만든 스플랫이 들어간다. 재구성 노드가 GPU 를 못 쓰게 됐거나 지도를 잃었으면 `구멍 채우기` 옆에 `3D 지도` 와 그 까닭이 보인다 (그 노드의 `diagnostics`).

## 라이선스

MIT — [LICENSE](LICENSE) 참고.
