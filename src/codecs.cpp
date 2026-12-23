// Wire codecs of the map services (map_server / map_saver / map_catalog). Byte layout and names are those the codecs had
// in srf-nav (and srf-engine before it), so peers on either side of the move still talk.

#include "srf_map/codecs.hpp"

#include <cstdint>
#include <mutex>

#include "srf_engine/net/rpc.hpp"
#include "srf_engine/net/rpc_codec.hpp"
#include "srf_map/map_srv.hpp"

namespace srf_map {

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
  });
}

}  // namespace srf_map
