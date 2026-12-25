[English](messages.md) · 한국어

# 메시지

> **요약**: [`srf_map/map_srv.hpp`](../include/srf_map/map_srv.hpp) 의 지도 서비스를 칸마다 설명하고, 통신으로 나가는 바이트 ([`src/codecs.cpp`](../src/codecs.cpp)) 와, [map_catalog](map_catalog_KO.md) 의 몇몇 서비스 · 토픽이 `std_msgs/String` 에 담는 JSON 을 적는다. 토픽 (`nav_msgs/OccupancyGrid`, `srf_msgs/MapMarkers`, …) 은 srf-engine 의 메시지다.

```mermaid
classDiagram
    direction LR
    class LoadMapRequest {
        string map_url
    }
    class LoadMapResponse {
        int result
    }
    class SaveMapRequest {
        string map_topic
        string map_url
        string image_format
        string map_mode
        double free_thresh
        double occupied_thresh
    }
    class SaveMapResponse {
        bool result
        string message
    }
    class DeleteMapRequest {
        string map_url
    }
    class DeleteMapResponse {
        bool result
        string message
    }
    class GetMapFileRequest {
        string name
        string file
    }
    class GetMapFileResponse {
        bool result
        string message
        uint8[] data
    }
    class PutMapFileRequest {
        string name
        string file
        uint8[] data
    }
    class PutMapFileResponse {
        bool result
        string message
    }
    LoadMapRequest --> LoadMapResponse
    SaveMapRequest --> SaveMapResponse
    DeleteMapRequest --> DeleteMapResponse
    GetMapFileRequest --> GetMapFileResponse
    PutMapFileRequest --> PutMapFileResponse
```

## LoadMap

서비스 `map_server/load_map` 과 `map_catalog/load_map`. ROS 2: `nav2_msgs/srv/LoadMap`. 거기서는 응답에 지도도 들어 있지만, 여기서는 지도가 `map` 토픽으로만 나간다.

| 칸 | 타입 | 뜻 |
|---|---|---|
| 요청 `map_url` | string | map_server: yaml 의 경로 (절대 경로, 또는 `maps_directory` 기준). map_catalog: 지도 이름 |
| 응답 `result` | int (통신에서는 1 바이트) | 0 성공 · 1 지도가 없음 · 2 지도 데이터가 틀림 · 3 메타데이터가 틀림 (안 쓴다) · 255 그 밖의 실패 (처음 값) |

## SaveMap

서비스 `map_saver/save_map` 과 `map_catalog/save_map`. ROS 2: `nav2_msgs/srv/SaveMap`. `message` 는 여기서 더한 것이다.

| 칸 | 타입 | 처음 값 | 뜻 |
|---|---|---|---|
| 요청 `map_topic` | string | `map` | 저장할 지도의 토픽 (비우면 `map`) |
| 요청 `map_url` | string | `map` | map_saver: 확장자 없는 경로 (`.yaml` 이 있으면 떼어 낸다). map_catalog: 지도 이름, 비우면 날짜와 시각 |
| 요청 `image_format` | string | `pgm` | `pgm` 만 된다 |
| 요청 `map_mode` | string | `trinary` | `trinary` 만 된다 |
| 요청 `free_thresh` | double, 0–1 | 0 | 0 = 노드의 `free_thresh_default` |
| 요청 `occupied_thresh` | double, 0–1 | 0 | 0 = 노드의 `occupied_thresh_default` |
| 응답 `result` | bool | false | 2D 지도를 저장했다 |
| 응답 `message` | string | 비어 있음 | 지도는 저장했지만 빠졌거나 아직 쓰는 중인 것 (스플랫) |

## DeleteMap

서비스 `map_catalog/delete_map`. srf 에만 있다.

| 칸 | 타입 | 뜻 |
|---|---|---|
| 요청 `map_url` | string | 지도 이름 |
| 응답 `result` | bool | 폴더를 지웠다 |
| 응답 `message` | string | 무엇을 지웠는지, 또는 못 지운 까닭 |

## GetMapFile · PutMapFile

서비스 `map_catalog/get_map_file` 과 `map_catalog/put_map_file`: 지도 폴더의 파일 하나를 통째로 주고받는다. srf 에만 있다. 어떤 파일이 되는지: [map_catalog](map_catalog_KO.md#로봇끼리-지도-복사).

| 칸 | 타입 | 뜻 |
|---|---|---|
| get 요청, put 요청 `name` | string | 지도 이름 |
| get 요청, put 요청 `file` | string | 폴더 안의 파일 이름 (`map.yaml`, `surface.ply`, …) |
| get 응답, put 요청 `data` | uint8[] | 파일의 바이트 |
| get 응답, put 응답 `result` | bool | false: 파일이 없거나, 허용되지 않거나, 읽거나 쓸 수 없다 |
| get 응답, put 응답 `message` | string | 까닭 |

## 통신으로 나가는 바이트

프로세스 사이에서, 표의 차례대로, little endian 이다. **string** 은 길이 (u16) 와 바이트다. 65535 바이트부터는 u16 `0xFFFF`, 길이 (u32), 바이트다. **bool** 은 1 바이트다. 한 프로세스 안의 노드끼리는 아무것도 인코딩하지 않는다.

| 타입 이름 | 바이트 |
|---|---|
| `nav2_msgs/srv/LoadMap_Request` | string `map_url` |
| `nav2_msgs/srv/LoadMap_Response` | u8 `result` |
| `nav2_msgs/srv/SaveMap_Request` | string `map_topic`, `map_url`, `image_format`, `map_mode` · f64 `free_thresh`, `occupied_thresh` |
| `nav2_msgs/srv/SaveMap_Response` | bool `result` · string `message` |
| `nav2_msgs/srv/DeleteMap_Request` | string `map_url` |
| `nav2_msgs/srv/DeleteMap_Response` | bool `result` · string `message` |
| `srf_msgs/srv/GetMapFile_Request` | string `name`, `file` |
| `srf_msgs/srv/GetMapFile_Response` | bool `result` · string `message` · `data`: 남은 바이트 전부 |
| `srf_msgs/srv/PutMapFile_Request` | string `name`, `file` · `data`: 남은 바이트 전부 |
| `srf_msgs/srv/PutMapFile_Response` | bool `result` · string `message` |

등록은 `srf_map::register_codecs()` 가 한다. 지도 노드 셋은 스스로 부른다. 다른 프로세스의 이 서비스를 부르기만 하는 프로그램은 직접 불러야 한다.

## String 에 담는 JSON

지도 편집기를 위한 `map_catalog/get_map_image` (요청 → 응답):

| 칸 | 타입 | 뜻 |
|---|---|---|
| 요청 `name` | string | 지도 이름 |
| 요청 `offset` | int, 바이트 | 이 조각이 `map.pgm` 의 어디서 시작하나 |
| 요청 `length` | int, 바이트 | 조각의 크기. 최대 30000 이고, 안 주어도 30000 |
| 응답 `ok` | bool | false: `message` 만 같이 온다 |
| 응답 `total` | int, 바이트 | `map.pgm` 의 크기 |
| 응답 `pgm` | string, base64 | 조각 |
| 응답 `yaml` | string | `map.yaml`. `offset` 이 0 일 때만 |
| 응답 `start` | `{x, y, yaw}`, m 와 rad | 시작 마커. `offset` 이 0 이고 마커가 있을 때만 |

`map_catalog/put_map_image`:

| 칸 | 타입 | 뜻 |
|---|---|---|
| 요청 `name` | string | 쓸 지도 |
| 요청 `from` | string | 새 이름일 때: 바탕이 되는 지도 |
| 요청 `pgm` | string, base64 | 조각. 차례대로 보낸다 |
| 요청 `offset`, `total` | int, 바이트 | 조각이 시작하는 곳과 `map.pgm` 전체 크기. `total` 0 = 그림은 그대로 |
| 요청 `yaml` | string | 새 `map.yaml`. 비우면 그대로 |
| 요청 `start` | `{x, y, yaw}`, m 와 rad | 시작 마커의 새 자리. 없으면 그대로 |
| 응답 `ok` | bool | 조각을 받았다. 마지막 조각이면 지도를 썼다 |
| 응답 `message` | string | 까닭 |

`map_list` 토픽은 이름 차례의 배열이다:

| 칸 | 타입 | 뜻 |
|---|---|---|
| `name` | string | 지도 이름 |
| `origin`, `id` | string, 16 진수 16 자리 | [지도 id](map_catalog_KO.md#지도-id-mapid) 를 보라. `""` = 없음 |
| `mesh` | bool | `surface.ply` 에 면이 있다 |
| `filled` | bool | 구멍을 메운 면이 있다. `mesh` 일 때만 |
| `fill_holes` | string | 저장할 때의 `fill_holes_3d`. `""` = 파일에 적혀 있지 않다. `mesh` 일 때만 |
| `splats` | int | `splats.ply` 의 스플랫 수, 0 = 없음 |

상태 파일 (`map.json`) 은 [map_catalog](map_catalog_KO.md#상태-저장--state_file-예-mapsmapjson) 에 설명해 두었다.
