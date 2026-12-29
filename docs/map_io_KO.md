[English](map_io.md) · 한국어

# map_io — 지도 파일 읽고 쓰기 (yaml + PGM)

> **요약**: nav2 `map_server` 형식의 지도 파일 (`map.yaml` + 8 비트 `map.pgm`) 을 `OccupancyGrid` 로 읽고 (`load_map`), 다시 파일로 쓴다 (`save_map`). 노드가 아니라 **함수 둘** 이다.

## 언제 쓰나

- [map_server](https://github.com/dooboostore-robotics/srf-map/blob/main/docs/map_server_KO.md), [map_saver](https://github.com/dooboostore-robotics/srf-map/blob/main/docs/map_saver_KO.md), [map_catalog](https://github.com/dooboostore-robotics/srf-map/blob/main/docs/map_catalog_KO.md) 가 안에서 쓴다.
- 내 노드 · 도구 · 시험에서 지도 파일을 직접 읽거나 쓰고 싶을 때.
- 지도를 ROS 2 (nav2) 에서 SRF 로, 또는 SRF 에서 ROS 2 로 옮길 때. 형식이 같다.

## 흐름도

```mermaid
flowchart LR
    Y["map.yaml<br/>image · resolution · origin<br/>negate · free/occupied_thresh"] --> L[load_map]
    P["map.pgm<br/>(P5, 8 비트)"] --> L
    L --> G["nav_msgs/OccupancyGrid<br/>0 / 100 / -1"]
    G --> S[save_map]
    S --> Y2[경로.yaml]
    S --> P2[경로.pgm]
```

픽셀 ↔ 칸 값 바꾸기:

```mermaid
flowchart TD
    PX["픽셀 p (0~255)"] --> O["점유 = (255 − p)/255<br/>(negate=1 이면 p/255)"]
    O --> C1{"> occupied_thresh?"}
    C1 -- 예 --> W["100 (벽)"]
    C1 -- 아니오 --> C2{"< free_thresh?"}
    C2 -- 예 --> F["0 (빈 곳)"]
    C2 -- 아니오 --> U["-1 (모름)"]
```

## 동작 원리

### `load_map(yaml_path, frame_id = "map", stamp = 0.0)`

1. yaml 을 [`srf_engine::yaml`](https://github.com/dooboostore-robotics/srf-engine/blob/main/docs/README_KO.md#srfutil-도우미) 로 읽는다. 있어야 하는 키:
   - `image` (string, **yaml 파일 기준의 경로**) — 필수
   - `resolution` (> 0) — 필수
   - `origin: [x, y, yaw]` (숫자 3 개) — 필수
   - `mode` — 없으면 `trinary`. `trinary` 가 아니면 오류
   - `negate` (기본 0), `free_thresh` (기본 0.196), `occupied_thresh` (기본 0.65)
2. PGM 은 **최댓값이 255 인 P5** 만 읽는다 (`#` 주석은 된다).
3. PGM 의 맨 윗줄이 지도에서 y 가 가장 큰 줄이 되도록 줄을 뒤집는다 (ROS 관례: 칸 번호 = `y * width + x`, 원점은 왼쪽 아래).
4. 픽셀마다 위 그림대로 100 / 0 / −1 로 바꾼다.
5. yaml 의 yaw 는 `info.origin.orientation` 에 들어간다. `header.frame_id`, `header.stamp`, `info.map_load_time` 은 인자에서 온다.

오류는 모두 `MapIoError` 로 던진다 (파일 없음, 형식이 틀림, 숫자가 아님 …).

`parse_map(yaml, read_image, …)` 는 같은 일을 `map.yaml` 의 글로 한다. 이 디스크에 없는 지도에 쓴다: `read_image(이름)` 이 yaml 에 적힌 그림 파일의 내용을 준다. 뷰어가 다른 로봇의 지도를 이것으로 읽는다.

### `save_map(grid, path_without_extension, free_thresh = 0.196, occupied_thresh = 0.65)`

1. 크기가 0 이거나 `data` 길이가 `width × height` 와 다르면 `MapIoError` 를 던진다.
2. 윗 폴더가 없으면 만든다.
3. `<path>.pgm`: 칸 값 → 픽셀
   - −1 → 205 (회색, 모름)
   - `≥ occupied_thresh × 100` → 0 (검정, 벽)
   - `≤ free_thresh × 100` → 254 (흰색, 빈 곳)
   - 그 사이 → 205
4. `<path>.yaml`: `image` (파일 이름만), `mode: trinary`, `resolution`, `origin: [x, y, yaw]`, `negate: 0`, `occupied_thresh`, `free_thresh`.
5. 두 파일을 먼저 `<파일>.tmp` 로 끝까지 쓴 다음에 이름을 바꾼다. 하나라도 못 쓰면 (디스크가 참) 임시 파일을 지우고 `MapIoError` 를 던진다: 같은 이름으로 저장해 둔 앞 지도는 그대로다. `replace_files({{경로, 내용}, …})` 가 이 일을 하고, `markers.yaml` 도 이것으로 쓴다.
6. 쓴 yaml 의 경로를 돌려준다.

## 인터페이스

```cpp
#include <functional>
#include <stdexcept>
#include <string>
#include "srf_engine/msgs.hpp"

namespace srf_map {
class MapIoError : public std::runtime_error { using std::runtime_error::runtime_error; };

srf_engine::msgs::OccupancyGrid load_map(const std::string& yaml_path, const std::string& frame_id = "map", double stamp = 0.0);
srf_engine::msgs::OccupancyGrid parse_map(const std::string& yaml, const std::function<std::string(const std::string& image)>& read_image,
                                          const std::string& frame_id = "map", double stamp = 0.0);
std::string save_map(const srf_engine::msgs::OccupancyGrid& grid, const std::string& path_without_extension,
                     double free_thresh = 0.196, double occupied_thresh = 0.65);
}
```

파일 예:

```yaml
image: office.pgm
mode: trinary
resolution: 0.05
origin: [-10.0, -5.0, 0.0]
negate: 0
occupied_thresh: 0.65
free_thresh: 0.196
```

## 예제

```cpp
#include "srf_map/map_io.hpp"

try {
  srf_engine::msgs::OccupancyGrid grid = srf_map::load_map("maps/office/map.yaml");
  // ... edit the map ...
  const std::string written = srf_map::save_map(grid, "maps/office_edited/map");
} catch (const srf_map::MapIoError& error) {
  std::fprintf(stderr, "map error: %s\n", error.what());
}
```

## ROS 2 와 다른 점

- `mode: trinary` 만 지원한다 (`scale` 과 `raw` 는 없다).
- PNG 같은 다른 그림 형식은 없다. 8 비트 P5 PGM 만 읽고 쓴다.
- 지도 파일 형식 자체는 nav2 와 같아서 파일을 그대로 주고받을 수 있다.

## 주의와 한계

- yaml 파서는 SRF 의 YAML 일부만 안다 (여러 줄 문자열, anchor 등은 오류다).
- `origin` 의 yaw 는 메시지에 담기지만, [cartographer](https://github.com/dooboostore-robotics/srf-cartographer/blob/main/README_KO.md) 의 격자 변환처럼 SRF 안에는 회전을 무시하는 곳이 있다. 돌아가지 않은 (yaw 0) 지도를 쓴다. (헤더 주석에는 "읽을 때 무시" 라고 적혀 있지만 실제 코드는 yaw 를 orientation 에 넣는다.)
- 저장하면 `free_thresh` 와 `occupied_thresh` 사이의 확률은 모두 "모름" 이 된다. 원래 확률 값은 남지 않는다.

## 관련 문서

- [구조](architecture_KO.md) — 어느 노드가 어느 파일을 쓰나
- [map_server](https://github.com/dooboostore-robotics/srf-map/blob/main/docs/map_server_KO.md) · [map_saver](https://github.com/dooboostore-robotics/srf-map/blob/main/docs/map_saver_KO.md) · [map_catalog](https://github.com/dooboostore-robotics/srf-map/blob/main/docs/map_catalog_KO.md)

## 소스 위치

- [`include/srf_map/map_io.hpp`](../include/srf_map/map_io.hpp)
- [`src/map_io.cpp`](../src/map_io.cpp)
- 시험: [`tests/test_map_io.cpp`](../tests/test_map_io.cpp)
