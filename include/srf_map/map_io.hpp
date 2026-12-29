#pragma once

#include <filesystem>
#include <functional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "srf_engine/msgs.hpp"

namespace srf_map {

class MapIoError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

// nav2 map_server 형식(yaml + PGM P5) 읽기/쓰기. yaml 안의 image는 yaml 파일 기준 상대 경로다.
// origin의 yaw 회전은 읽을 때 무시한다 (map_server 지도는 보통 0).
srf_engine::msgs::OccupancyGrid load_map(const std::string& yaml_path, const std::string& frame_id = "map", double stamp = 0.0);

// The same from the text of map.yaml, for a map that is not on this disk. read_image gives the bytes of the file that `image` names
srf_engine::msgs::OccupancyGrid parse_map(const std::string& yaml, const std::function<std::string(const std::string& image)>& read_image, const std::string& frame_id = "map", double stamp = 0.0);

// {파일, 내용} 들을 옆의 <파일>.tmp 에 모두 쓴 뒤에 이름을 바꾼다. 하나라도 못 쓰면 (디스크가 참) 임시 파일을 지우고 MapIoError: 앞 파일들은 그대로다.
void replace_files(const std::vector<std::pair<std::filesystem::path, std::string>>& files);

// path_without_extension에 .pgm + .yaml을 쓴다. 쓴 yaml 경로를 돌려준다. 못 쓰면 MapIoError, 같은 이름의 앞 지도는 그대로다.
std::string save_map(const srf_engine::msgs::OccupancyGrid& grid, const std::string& path_without_extension,
                     double free_thresh = 0.196, double occupied_thresh = 0.65);

}  // namespace srf_map
