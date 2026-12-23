[English](README.md) · 한국어

# srf-map — 지도 파일과 지도 마커

> **요약**: srf 로봇용 지도 라이브러리입니다. **map_io**는 nav2 지도 파일 형식(`map.yaml` + PGM)을 `OccupancyGrid`로 읽고 씁니다. **map_marker** node는 지도 위의 이름 붙은 마커와 구역(keepout, speed, …)을 `MapMarkers` 메시지 하나에 담아 관리하며, 추가 / 수정 / 삭제 service와 `markers.yaml` 파일을 제공합니다.

[srf 패밀리](https://github.com/dooboostore-robotics/srf#the-srf-family)의 일부입니다: 정적 라이브러리 하나 `srf_map`(CMake target `srf_map::srf_map`)이며 [srf-engine](https://github.com/dooboostore-robotics/srf-engine)과 [srf-tf](https://github.com/dooboostore-robotics/srf-tf) 위에 만들어졌습니다. srf-engine에서 분리되어 나왔습니다(이전에는 `srf_engine/nodes/map/`, `srf_engine::nodes::`). 메시지(`OccupancyGrid`, `MapMarker`, `MapZone`, `MapMarkers`)는 srf-engine에 그대로 있고, node 이름, service, topic, 파일 형식은 바뀌지 않았습니다. [srf-nav](https://github.com/dooboostore-robotics/srf-nav)의 map server, map saver, map catalog, costmap filter가 이 라이브러리 위에 만들어집니다.

| 구성 요소 | 헤더 | 문서 |
|---|---|---|
| map_io: `load_map` / `save_map` | [`srf_map/map_io.hpp`](include/srf_map/map_io.hpp) | [map_io](docs/map_io.md) |
| map_marker node + 마커 / 구역 헬퍼(`zones_at`, `speed_limit_at`, `load_markers`, …) | [`srf_map/nodes/map_marker_node.hpp`](include/srf_map/nodes/map_marker_node.hpp) | [map_marker](docs/map_marker.md) |
| `srf_map::MapServerNode` (`map_server`): yaml + PGM 지도를 latched `map` topic으로 제공; `load_map` / `unload_map` service (nav2_map_server) | [`srf_map/nodes/map_server_node.hpp`](include/srf_map/nodes/map_server_node.hpp) | [map_server](docs/map_server.md) |
| `srf_map::MapSaverNode` (`map_saver`): `save_map`으로 `map` topic을 yaml + PGM으로 저장 | [`srf_map/nodes/map_saver_node.hpp`](include/srf_map/nodes/map_saver_node.hpp) | [map_saver](docs/map_saver.md) |
| `srf_map::MapCatalogNode` (`map_catalog`): 이름으로 지도 관리: load / save / delete / unload, SLAM 모드 전환, 시작 마커, 마지막 지도와 pose를 저장하고 복원 | [`srf_map/nodes/map_catalog_node.hpp`](include/srf_map/nodes/map_catalog_node.hpp) | [map_catalog](docs/map_catalog.md) |
| 지도 service 타입 `LoadMap` · `SaveMap` · `DeleteMap` 과 그 wire codec(`srf_map::register_codecs()`) | [`srf_map/map_srv.hpp`](include/srf_map/map_srv.hpp) · [`srf_map/codecs.hpp`](include/srf_map/codecs.hpp) | |

## 빌드

srf-engine을 이 저장소 옆에 두세요(또는 `-DSRF_ENGINE_DIR=`를 넘기세요. 둘 다 없으면 GitHub에서 한 번 받아옵니다):

```bash
git clone https://github.com/dooboostore-robotics/srf-engine.git
git clone https://github.com/dooboostore-robotics/srf-map.git && cd srf-map
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j 4
ctest --test-dir build --output-on-failure      # srf_map_tests
```

내 프로젝트에서는 srf-engine 다음에 추가합니다:

```cmake
add_subdirectory(../srf-map srf_map)
target_link_libraries(my_robot PRIVATE srf_map::srf_map)
```

## 뷰어 플러그인

이 node용 웹 뷰어 패널은 여기 `viz/`에 있고(srf-nav와 같은 방식), srf-viz의 `srf_viz::web` target이 있는 곳에서만 빌드된다:

| 뷰어 | Target | 등록 |
|---|---|---|
| 웹 | `srf_map::viz_web` | `srf_map::viz::register_web_plugins(registry, {"map"})` — 지도 표시(`/plugins/map.js`, 패널 없음): `map` 토픽을 2D · 3D 화면에 그린다 (`slam_status` 가 idle 이면 숨김). `Fit` 이 맞추는 범위. 3D 지도 (`/plugins/map_surface.js`): 3D 화면의 `Live 3D` (`map_surface`, 지금 쌓은 것) · `Loaded 3D` (불러온 지도: `map_surface_loaded` 가 비어 있지 않으면 그것, 아니면 `map_surface` 안에서 불러온 것으로 표시된 점). 3D 화면 오른쪽 아래 `3D 지도 Style`: `Points` (점) · `Boxes` (칸을 꽉 채운 상자 — 면처럼 보인다, 데이터는 같다. `Size (m)` 는 상자 한 변, 비우면 점에서 찾는다) · `Voxels` (공간을 지도 원점부터 고른 `Size` 의 칸으로 나눈다, 처음 5 cm. 점이 `Min points` 개 이상 든 칸마다 테두리 있는 정육면체 하나, 색은 그 칸 점들의 평균. 안 그려진 칸이 빈 곳인지 못 본 곳인지는 점만으로 모른다) · `Mesh` (면: `map_server` 가 내는 불러온 지도의 `map_mesh_loaded`, 그 위에 재구성 노드가 지금 쌓는 면) · `Splats` (불러온 지도의 가우시안 스플랫 `map_splats_loaded`, WebGL 2). 면과 스플랫은 그 Style 을 고르기 전에는 받지 않고, 받는 동안 몇 % 인지 적힌다. 면이 없거나 브라우저가 WebGL 을 못 쓰면 점으로 보이며 까닭이 적힌다. 그 옆 `구멍 채우기` (`없음` · `작은 구멍만` · `전부`) 는 대상 로봇 모두의 재구성 노드 `fill_holes` 를 바꾼다. `불러온 지도 구멍 채우기` 는 불러온 지도의 구멍을 이 화면에서만 메우고, `스플랫 구멍 채우기` 는 스플랫 노드의 `fill_holes` 를 바꾼다 (아래 “구멍 채우기 칸”). `토픽` 에서 `map_surface` · `point_cloud_reconstruction/mesh` 대신 다른 점 · 면 토픽을 고른다. App 은 `register_web_plugins(registry, {"map"}, {.points = …, .mesh = …})` 로 기본 이름을 정한다. 고른 것은 모두 주소에 남는다 (srf-viz docs/web.md) |
| Qt | `srf_map::viz_qt` | `srf_map::viz::register_qt_plugins(registry, {"map_surface"})` (`srf_map_qt_plugins.hpp`) — `3D 지도` 탭: 같은 두 점 묶음을 같은 `Style` · `구멍 채우기` · `Size` · `Min points` · 토픽 고르기로, 메인 3D 화면에도 (`3D 화면에도`). |
| 터미널 | `srf_map::viz_tui` | `srf_map::viz::MapSurfaceTuiPlugin` (`tui/map_surface_plugin.hpp`, id `map_surface`) — `구멍 채우기` 값을 보고 바꾼다. 면은 그리지 않는다 |
| 웹 | `srf_map::viz_web` | `srf_map::viz::register_web_plugins(registry, {"markers"})` (`srf_map_web_plugins.hpp`) — 지도 마커 · 구역 패널(`/plugins/markers.js`)과 `markers/upsert`·`remove`·`save` RPC(`map_marker/*` 서비스) |

로봇 여러 대를 한 뷰어에서 볼 때 (srf-viz [web.md](https://github.com/dooboostore-robotics/srf-viz/blob/main/docs/web.md#multiple-robots-2d-맵--3d-맵) 참고) `map` 플러그인이 2D · 3D 맵 화면에 **바닥 지도** 상자를 더한다: 모든 로봇에 지도 하나 — 로봇이 지금 쓰는 지도 (live) 또는 저장된 지도 (origin · id 가 같은 지도를 가진 로봇이 둘 이상이면 "공통" 으로 묶고, 아무도 안 불러왔으면 `map/image` 로 받아 온다) — 와 로봇마다 그 로봇이 쓰는 지도를 바닥으로 잡는 `기준` 버튼. `markers` 플러그인은 마커 · 구역을 로봇마다 들고 각자 것을 그린다.

지도마다 **origin** 과 **id** (`map.id`, `map_list` 의 지도마다 같이 나간다) 가 있고, `get_map_file` / `put_map_file` 로 로봇끼리 복사할 수 있다 — [map_catalog](docs/map_catalog.md#map-ids-mapid).

앱 뷰어 CMake에서 (srf-viz 다음에): `add_subdirectory(<libs>/srf-map/viz ...)` 하고 target을 링크한다. 패널은 node의 서비스만 부르므로 뷰어에 라이브러리 자체는 필요 없다.

### 구멍 채우기 칸

보기만 바뀐다. 저장한 파일과 2D 지도는 그대로다.

- **`구멍 채우기`** (재구성 노드가 있을 때): 지금 쌓는 면. 칸은 그 노드의 `fill_holes` 값이고, 설정 파일로 켤 때의 값에는 `(설정 파일 값)` 이 붙는다. 웹 · Qt · 터미널에 있다.
- **`불러온 지도 구멍 채우기`** (불러온 지도에 면이 있을 때): `없음` (처음, 저장된 그대로) 이나 `지름` (m, 10 까지). 저장된 면에 남은 구멍 가운데 담는 공이 이 지름보다 작은 것을 화면이 메워 보인다. 로봇마다 기억한다. 웹 · Qt 에 있고, 면을 그리지 않는 터미널에는 없다.
- 둘은 같은 규칙으로 메운다. 둘레의 모서리가 1000 개를 넘는 구멍은 남는다. 메운 삼각형의 5–7 % 는 이미 있는 면의 뒤에 겹친다 (지도 둘에서 0.5 m 로 잰 값).
- `전부` 는 카메라가 비었다고 본 공간이 있어야 해서 노드의 칸과 저장할 때만 있다.
- 스플랫 노드가 만드는 동안에는 `스플랫 구멍 채우기` 옆에 얼마나 됐는지 (`스플랫 만드는 중 35 % · 약 4 분`, 그 노드의 `diagnostics`) 가 보인다 (웹 · Qt · 터미널). 멈췄거나 쓸 사진이 없으면 (`level` 이 0 보다 크면) 그 까닭이 보인다. 그때 지도를 저장하면 거기까지 만든 스플랫이 들어간다. 재구성 노드가 GPU 를 못 쓰게 됐거나 지도를 잃었으면 `구멍 채우기` 옆에 `3D 지도` 와 그 까닭이 보인다 (그 노드의 `diagnostics`).

## 라이선스

MIT — [LICENSE](LICENSE) 참고.
