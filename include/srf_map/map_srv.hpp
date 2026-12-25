#pragma once

#include <cstdint>
#include <string>
#include <vector>

// nav2_msgs/srv LoadMap / SaveMap의 축소판.
namespace srf_map {

struct LoadMapRequest {
  std::string map_url;
};

struct LoadMapResponse {
  static constexpr int RESULT_SUCCESS = 0;
  static constexpr int RESULT_MAP_DOES_NOT_EXIST = 1;
  static constexpr int RESULT_INVALID_MAP_DATA = 2;
  static constexpr int RESULT_INVALID_MAP_METADATA = 3;
  static constexpr int RESULT_UNDEFINED_FAILURE = 255;

  int result = RESULT_UNDEFINED_FAILURE;
};

struct SaveMapRequest {
  std::string map_topic = "map";
  std::string map_url = "map";
  std::string image_format = "pgm";
  std::string map_mode = "trinary";
  double free_thresh = 0.0;
  double occupied_thresh = 0.0;
};

struct SaveMapResponse {
  bool result = false;
  std::string message;  // 원본에 없는 칸: 지도는 저장했지만 빠진 것이 있을 때의 까닭 (스플랫). "" = 없다
};

struct DeleteMapRequest {
  std::string map_url;
};
struct DeleteMapResponse {
  bool result = false;
  std::string message;
};

// 지도 폴더의 파일 하나 (map_catalog 의 get_map_file · put_map_file — 로봇끼리 지도를 복사할 때). 원본에 없는 서비스. data 는 파일 그대로 (수십 MB 일 수 있다: 통신이 나눠 보낸다)
struct GetMapFileRequest {
  std::string name, file;  // 지도 이름 · 그 안의 파일 (map.yaml · surface.ply …)
};
struct GetMapFileResponse {
  bool result = false;  // false: 없다 (선택 파일이면 받는 쪽이 건너뛴다) · 못 읽는다
  std::string message;
  std::vector<std::uint8_t> data;
};
struct PutMapFileRequest {
  std::string name, file;
  std::vector<std::uint8_t> data;
};
struct PutMapFileResponse {
  bool result = false;
  std::string message;
};

// 저장된 지도 여럿 → 새 지도 하나 (srf_cartographer::MapMergeNode 가 하고 화면이 부른다). goal · feedback · result 는 srf_engine::msgs::String 의 JSON: map_merge_node.hpp
inline constexpr const char* MAP_MERGE_ACTION = "map_merge";

}  // namespace srf_map
