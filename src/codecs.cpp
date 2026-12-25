// Wire codecs of the map services (map_server / map_saver / map_catalog). Byte layout and names are those the codecs had
// in srf-nav (and srf-engine before it), so peers on either side of the move still talk.

#include "srf_map/codecs.hpp"

#include <any>
#include <cstdint>
#include <mutex>
#include <utility>
#include <vector>

#include "srf_engine/msgs.hpp"
#include "srf_engine/net/rpc.hpp"
#include "srf_engine/net/rpc_codec.hpp"
#include "srf_map/map_srv.hpp"

namespace srf_map {

namespace {
bool take_rest(srf_engine::net::RpcReader& r, std::vector<std::uint8_t>& data) {
  if (!r.ok()) return false;
  data.assign(r.rest(), r.rest() + r.remaining());
  r.skip(r.remaining());
  return true;
}
}  // namespace

void register_codecs() {
  static std::once_flag once;
  std::call_once(once, [] {
    srf_engine::net::register_rpc_codec<srf_map::LoadMapRequest>(
        "nav2_msgs/srv/LoadMap_Request",
        [](srf_engine::net::RpcWriter& w, const srf_map::LoadMapRequest& value) { w.str(value.map_url); },
        [](srf_engine::net::RpcReader& r, srf_map::LoadMapRequest& value) {
          value.map_url = r.str();
          return true;
        });
    srf_engine::net::register_rpc_codec<srf_map::LoadMapResponse>(
        "nav2_msgs/srv/LoadMap_Response",
        [](srf_engine::net::RpcWriter& w, const srf_map::LoadMapResponse& value) {
          w.u8(static_cast<std::uint8_t>(value.result));
        },
        [](srf_engine::net::RpcReader& r, srf_map::LoadMapResponse& value) {
          value.result = r.u8();
          return true;
        });
    srf_engine::net::register_rpc_codec<srf_map::SaveMapRequest>(
        "nav2_msgs/srv/SaveMap_Request",
        [](srf_engine::net::RpcWriter& w, const srf_map::SaveMapRequest& value) {
          w.str(value.map_topic);
          w.str(value.map_url);
          w.str(value.image_format);
          w.str(value.map_mode);
          w.f64(value.free_thresh);
          w.f64(value.occupied_thresh);
        },
        [](srf_engine::net::RpcReader& r, srf_map::SaveMapRequest& value) {
          value.map_topic = r.str();
          value.map_url = r.str();
          value.image_format = r.str();
          value.map_mode = r.str();
          value.free_thresh = r.f64();
          value.occupied_thresh = r.f64();
          return true;
        });
    srf_engine::net::register_rpc_codec<srf_map::SaveMapResponse>(
        "nav2_msgs/srv/SaveMap_Response",
        [](srf_engine::net::RpcWriter& w, const srf_map::SaveMapResponse& value) {
          w.u8(value.result ? 1U : 0U);
          w.str(value.message);
        },
        [](srf_engine::net::RpcReader& r, srf_map::SaveMapResponse& value) {
          value.result = r.u8() != 0;
          value.message = r.str();
          return true;
        });
    srf_engine::net::register_rpc_codec<srf_map::DeleteMapRequest>(
        "nav2_msgs/srv/DeleteMap_Request",
        [](srf_engine::net::RpcWriter& w, const srf_map::DeleteMapRequest& value) { w.str(value.map_url); },
        [](srf_engine::net::RpcReader& r, srf_map::DeleteMapRequest& value) {
          value.map_url = r.str();
          return true;
        });
    srf_engine::net::register_rpc_codec<srf_map::DeleteMapResponse>(
        "nav2_msgs/srv/DeleteMap_Response",
        [](srf_engine::net::RpcWriter& w, const srf_map::DeleteMapResponse& value) {
          w.u8(value.result ? 1U : 0U);
          w.str(value.message);
        },
        [](srf_engine::net::RpcReader& r, srf_map::DeleteMapResponse& value) {
          value.result = r.u8() != 0;
          value.message = r.str();
          return true;
        });
    srf_engine::net::register_rpc_codec<srf_map::GetMapFileRequest>(
        "srf_msgs/srv/GetMapFile_Request",
        [](srf_engine::net::RpcWriter& w, const srf_map::GetMapFileRequest& value) { w.str(value.name), w.str(value.file); },
        [](srf_engine::net::RpcReader& r, srf_map::GetMapFileRequest& value) {
          value.name = r.str(), value.file = r.str();
          return true;
        });
    // 파일의 바이트는 맨 끝에 (남은 것 전부)
    srf_engine::net::register_rpc_codec<srf_map::GetMapFileResponse>(
        "srf_msgs/srv/GetMapFile_Response",
        [](srf_engine::net::RpcWriter& w, const srf_map::GetMapFileResponse& value) {
          w.data.reserve(5 + value.message.size() + value.data.size());
          w.u8(value.result ? 1U : 0U), w.str(value.message), w.bytes(value.data);
        },
        [](srf_engine::net::RpcReader& r, srf_map::GetMapFileResponse& value) {
          value.result = r.u8() != 0, value.message = r.str();
          return take_rest(r, value.data);
        });
    srf_engine::net::register_rpc_codec<srf_map::PutMapFileRequest>(
        "srf_msgs/srv/PutMapFile_Request",
        [](srf_engine::net::RpcWriter& w, const srf_map::PutMapFileRequest& value) {
          w.data.reserve(8 + value.name.size() + value.file.size() + value.data.size());
          w.str(value.name), w.str(value.file), w.bytes(value.data);
        },
        [](srf_engine::net::RpcReader& r, srf_map::PutMapFileRequest& value) {
          value.name = r.str(), value.file = r.str();
          return take_rest(r, value.data);
        });
    srf_engine::net::register_rpc_codec<srf_map::PutMapFileResponse>(
        "srf_msgs/srv/PutMapFile_Response",
        [](srf_engine::net::RpcWriter& w, const srf_map::PutMapFileResponse& value) { w.u8(value.result ? 1U : 0U), w.str(value.message); },
        [](srf_engine::net::RpcReader& r, srf_map::PutMapFileResponse& value) {
          value.result = r.u8() != 0, value.message = r.str();
          return true;
        });
    const auto encode = [](const std::any& value) -> std::vector<std::uint8_t> {
      const auto* text = std::any_cast<srf_engine::msgs::String>(&value);
      if (text == nullptr) return {};
      srf_engine::net::RpcWriter w;
      w.str(text->data);
      return std::move(w.data);
    };
    const auto decode = [](const std::uint8_t* data, std::size_t size) -> std::any {
      srf_engine::net::RpcReader r(data, size);
      srf_engine::msgs::String text{r.str()};
      return r.ok() ? std::any(std::move(text)) : std::any{};
    };
    srf_engine::net::register_action_codec({MAP_MERGE_ACTION, encode, decode, encode, decode, encode, decode});
  });
}

}  // namespace srf_map
