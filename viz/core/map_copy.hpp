#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "srf_engine/net/app_filter.hpp"

namespace srf_engine {
class Context;
}

namespace srf_map::viz {

// 지도를 다른 로봇으로 복사한다 (web · Qt): 원본 로봇 (from) 에서 파일을 읽어 (get_map_file) to 에 쓴다 (put_map_file) — 로봇끼리는 이어져 있지 않아 이 PC 가 중개한다.
//   지도 = map.yaml · map.pgm (꼭) + map.id · markers.yaml · surface.ply · splats.ply · slam_state.bin · keyframe_clouds.bin (있으면; keyframe_clouds.bin 은 진짜 지도에서 6–46 MB). 실패하면 까닭을 던진다. 작업 스레드에서 부른다
//   "<as>.<8 자리>.copying" 에 다 받은 뒤 한 번에 바꾼다 (replace_map): 도중에 끊기면 옛 as 가 그대로고, 바꾸면 옛 파일은 모두 .bak 이 된다
void copy_map_files(srf_engine::Context& context, const srf_engine::net::AppFilter& from, const srf_engine::net::AppFilter& to, const std::string& name, const std::string& as);

// 지도의 파일 하나를 data 에. 없으면 false 이고 까닭을 message 에
using ReadMapFile = std::function<bool(const std::string& file, std::vector<std::uint8_t>& data, std::string& message)>;
// 같은 일을 다른 로봇이 아닌 곳의 파일로 (웹에서 고른 파일)
void copy_map_files(srf_engine::Context& context, const ReadMapFile& read, const srf_engine::net::AppFilter& to, const std::string& as);

}  // namespace srf_map::viz
