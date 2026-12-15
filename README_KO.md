[English](README.md) · 한국어

# srf-map — 지도 파일과 지도 마커

> **요약**: srf 로봇용 지도 라이브러리입니다. **map_io**는 nav2 지도 파일 형식(`map.yaml` + PGM)을 `OccupancyGrid`로 읽고 씁니다. **map_marker** node는 지도 위의 이름 붙은 마커와 구역(keepout, speed, …)을 `MapMarkers` 메시지 하나에 담아 관리하며, 추가 / 수정 / 삭제 service와 `markers.yaml` 파일을 제공합니다.

[srf 패밀리](https://github.com/dooboostore-robotics/srf#the-srf-family)의 일부입니다: 정적 라이브러리 하나 `srf_map`(CMake target `srf_map::srf_map`)이며 [srf-engine](https://github.com/dooboostore-robotics/srf-engine) 위에 만들어졌습니다. srf-engine에서 분리되어 나왔습니다(이전에는 `srf_engine/nodes/map/`, `srf_engine::nodes::`). 메시지(`OccupancyGrid`, `MapMarker`, `MapZone`, `MapMarkers`)는 srf-engine에 그대로 있고, node 이름, service, topic, 파일 형식은 바뀌지 않았습니다. [srf-nav](https://github.com/dooboostore-robotics/srf-nav)의 map server, map saver, map catalog, costmap filter가 이 라이브러리 위에 만들어집니다.

| 구성 요소 | 헤더 | 문서 |
|---|---|---|
| map_io: `load_map` / `save_map` | [`srf_map/map_io.hpp`](include/srf_map/map_io.hpp) | [map_io](docs/map_io.md) |
| map_marker node + 마커 / 구역 헬퍼(`zones_at`, `speed_limit_at`, `load_markers`, …) | [`srf_map/nodes/map_marker_node.hpp`](include/srf_map/nodes/map_marker_node.hpp) | [map_marker](docs/map_marker.md) |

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
| 웹 | `srf_map::viz_web` | `srf_map::viz::register_web_plugins(registry, {"map"})` — 지도 표시(`/plugins/map.js`, 패널 없음): `map` 토픽을 2D · 3D 화면에 그린다 (`slam_status` 가 idle 이면 숨김). `Fit` 이 맞추는 범위 |
| 웹 | `srf_map::viz_web` | `srf_map::viz::register_web_plugins(registry, {"markers"})` (`srf_map_web_plugins.hpp`) — 지도 마커 · 구역 패널(`/plugins/markers.js`)과 `markers/upsert`·`remove`·`save` RPC(`map_marker/*` 서비스) |

앱 뷰어 CMake에서 (srf-viz 다음에): `add_subdirectory(<libs>/srf-map/viz ...)` 하고 target을 링크한다. 패널은 node의 서비스만 부르므로 뷰어에 라이브러리 자체는 필요 없다.

## 라이선스

MIT — [LICENSE](LICENSE) 참고.
