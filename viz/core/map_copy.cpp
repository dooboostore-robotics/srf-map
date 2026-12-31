#include "core/map_copy.hpp"

#include <cstdio>
#include <random>
#include <stdexcept>
#include <utility>

#include "srf_engine/context.hpp"
#include "srf_engine/msgs.hpp"
#include "srf_engine/util/json.hpp"
#include "srf_map/map_srv.hpp"
#include "srf_viz/core/i18n.hpp"

namespace srf_map::viz {

void copy_map_files(srf_engine::Context& context, const srf_engine::net::AppFilter& from, const srf_engine::net::AppFilter& to, const std::string& name, const std::string& as) {
  copy_map_files(context, [&](const std::string& file, std::vector<std::uint8_t>& data, std::string& message) {
    auto got = context.services().call<srf_map::GetMapFileRequest, srf_map::GetMapFileResponse>("map_catalog/get_map_file", {name, file}, from);
    data = std::move(got.data), message = srf_viz::i18n::received(got.message);
    return got.result;
  }, to, as);
}

void copy_map_files(srf_engine::Context& context, const ReadMapFile& read, const srf_engine::net::AppFilter& to, const std::string& as) {
  char id[9];  // 복사마다 다른 자리: 같은 지도로 두 복사가 겹쳐도 섞이지 않는다
  std::snprintf(id, sizeof(id), "%08x", std::random_device{}());
  const std::string part = as + "." + id + ".copying";  // 다 올 때까지 옛 지도를 건드리지 않는다. map.yaml 이 맨 뒤라 그 전에는 목록에도 안 뜬다
  srf_engine::Json files = srf_engine::Json::array();
  try {
    for (const std::string file : {"map.pgm", "map.id", "markers.yaml", "surface.ply", "splats.ply", "slam_state.bin", "keyframe_clouds.bin", "map.yaml"}) {
      std::vector<std::uint8_t> data;
      std::string message;
      if (!read(file, data, message)) {
        if (file == "map.yaml" || file == "map.pgm") throw std::runtime_error(srf_viz::i18n::text("srf-map.map_copy.cannot_read", file.c_str(), message.c_str()));
        continue;
      }
      const auto put = context.services().call<srf_map::PutMapFileRequest, srf_map::PutMapFileResponse>("map_catalog/put_map_file", {part, file, std::move(data)}, to);
      if (!put.result) throw std::runtime_error(srf_viz::i18n::text("srf-map.map_copy.cannot_write", file.c_str(), srf_viz::i18n::received(put.message).c_str()));
      files.push(srf_engine::Json(file));
    }
    srf_engine::Json request = srf_engine::Json::object();
    request["from"] = part;
    request["to"] = as;
    request["files"] = files;
    const auto reply = srf_engine::Json::parse(context.services().call<srf_engine::msgs::String, srf_engine::msgs::String>("map_catalog/replace_map", srf_engine::msgs::String{request.dump()}, to).data).value_or(srf_engine::Json::object());
    if (!reply["ok"].as_bool()) throw std::runtime_error(srf_viz::i18n::text("srf-map.map_copy.cannot_write", as.c_str(), reply["message"].as_string().c_str()));
  } catch (...) {
    if (!files.as_array().empty()) {
      try {  // 받다 만 것을 치운다. 연결이 끊겼으면 남고, 그 이름으로 다음 복사가 끝날 때 로봇이 치운다
        (void)context.services().call<srf_map::DeleteMapRequest, srf_map::DeleteMapResponse>("map_catalog/delete_map", srf_map::DeleteMapRequest{part}, to);
      } catch (const std::exception&) {
      }
    }
    throw;
  }
}

}  // namespace srf_map::viz
