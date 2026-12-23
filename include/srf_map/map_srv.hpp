#pragma once

#include <string>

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

}  // namespace srf_map
