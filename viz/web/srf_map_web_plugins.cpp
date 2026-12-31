#include "srf_map_web_plugins.hpp"

#include <chrono>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "core/map_copy.hpp"
#include "core/map_merge.hpp"
#include "core/slam_config.hpp"
#include "srf_engine/context.hpp"
#include "srf_engine/msgs.hpp"
#include "srf_engine/msgs/srf_msgs.hpp"
#include "srf_engine/net/net_protocol.hpp"
#include "srf_engine/qos.hpp"
#include "srf_engine/util/base64.hpp"
#include "srf_engine/util/json.hpp"
#include "srf_map/codecs.hpp"
#include "srf_map/map_srv.hpp"
#include "srf_viz/core/i18n.hpp"
#include "srf_viz/web/context_link.hpp"
#include "srf_viz/web/web_rpc.hpp"

namespace srf_map::viz {

using srf_viz::web::WebRpc;

MapWebPlugin::MapWebPlugin(Map3dTopics topics)
    : VizWebPlugin({"map", "Map", "/srf_map.js", {{"points", topics.points}, {"mesh", topics.mesh}, {"splats", topics.splats_node}}}), topics_(std::move(topics)) {}

void MapWebPlugin::configure(srf_viz::web::VizWebHost& host) {
  host.add_www(SRF_MAP_VIZ_WEB_WWW);
  host.add_topic({"map", srf_engine::net::Kind::Grid, srf_engine::QOS_LATCHED, true});  // 바닥 지도 고르개는 고르지 않은 App 의 지도도 보인다 (map_list · map_name 도)
  host.add_topic({topics_.points, srf_engine::net::Kind::PointCloud, srf_engine::QOS_LATCHED});  // latch: 새로고침한 브라우저도 마지막 것을 받는다 (로봇이 서 있으면 다시 안 온다)  // 3D 지도 (3D 탭의 Live 3D · Loaded 3D — map/surface/)
  host.add_topic({srf_engine::MAP_SURFACE_LOADED_TOPIC_NAME, srf_engine::net::Kind::PointCloud, srf_engine::QOS_LATCHED});  // 재구성 노드가 없으면 불러온 3D 지도는 여기로만 온다
  host.add_topic({"map_list", srf_engine::net::Kind::String, srf_engine::QOS_LATCHED, true});  // 불러온 지도에 면 · 스플랫이 있는지
  host.add_topic({"map_name", srf_engine::net::Kind::String, srf_engine::QOS_LATCHED, true});
  host.rpc().add_message("map/get_mesh", [&context = host.context()](const srf_engine::Json& params) {  // 이 브라우저만 받는다
    const std::string topic = params["topic"].as_string();
    const auto mesh = context.services().call<srf_engine::msgs::Empty, srf_engine::msgs::srf_msgs::Mesh>(mesh_service(topic), {});
    srf_engine::net::RpcWriter writer;
    srf_engine::net::find_topic_type(srf_engine::net::Kind::Mesh)->encode(writer, &mesh);
    return srf_viz::web::WebRpc::Message{topic, srf_engine::net::Kind::Mesh, std::move(writer.data)};
  });
}

MarkersWebPlugin::MarkersWebPlugin() : VizWebPlugin({"markers", srf_viz::i18n::english("srf-map.common.map_markers_zones"), "/srf_map.js"}) {}

void MarkersWebPlugin::configure(srf_viz::web::VizWebHost& host) {
  host.add_www(SRF_MAP_VIZ_WEB_WWW);
  host.add_topic({"map_markers", srf_engine::net::Kind::MapMarkers, srf_engine::QOS_LATCHED});
  srf_engine::Context& context = host.context();
  // 지도 마커·구역 (map_marker 노드). JSON 모양은 map_markers 토픽과 같다.
  host.rpc().add("markers/upsert", [&context](const srf_engine::Json& params, const srf_viz::web::WebRpc::Notify&) {
    const auto pose_of = [](const srf_engine::Json& j) {
      srf_engine::msgs::Pose pose;
      pose.position = {j["position"]["x"].as_double(), j["position"]["y"].as_double(), j["position"]["z"].as_double()};
      const srf_engine::Json& q = j["orientation"];
      pose.orientation = q.is_object() ? srf_engine::msgs::Quaternion{q["x"].as_double(), q["y"].as_double(), q["z"].as_double(),
                                                          q["w"].as_double(1.0)}
                                       : srf_engine::msgs::Quaternion{0, 0, 0, 1};
      return pose;
    };
    const auto vector_of = [](const srf_engine::Json& j) {
      return srf_engine::msgs::Vector3{j["x"].as_double(), j["y"].as_double(), j["z"].as_double()};
    };
    const auto properties_of = [](const srf_engine::Json& j) {
      std::vector<srf_engine::msgs::KeyValue> out;
      if (j.is_object()) {
        for (const auto& [key, value] : j.as_object()) {
          out.push_back({key, value.is_string() ? value.as_string() : value.dump()});
        }
      }
      return out;
    };
    srf_engine::msgs::MapMarkers request;
    if (params["markers"].is_array()) {
      for (const auto& j : params["markers"].as_array()) {
        srf_engine::msgs::MapMarker m;
        m.name = j["name"].as_string();
        m.kind = j["kind"].as_string();
        m.frame_id = j["frame_id"].as_string("map");
        m.owner = j["owner"].as_string();
        m.pose = pose_of(j["pose"]);
        m.scale = vector_of(j["scale"]);
        m.properties = properties_of(j["properties"]);
        m.lifetime = j["lifetime"].as_double();
        m.persistent = j["persistent"].as_bool(true);
        if (!m.name.empty()) request.markers.push_back(std::move(m));
      }
    }
    if (params["zones"].is_array()) {
      for (const auto& j : params["zones"].as_array()) {
        srf_engine::msgs::MapZone z;
        z.name = j["name"].as_string();
        z.kind = j["kind"].as_string();
        z.frame_id = j["frame_id"].as_string("map");
        z.owner = j["owner"].as_string();
        z.shape = j["shape"].as_string("polygon");
        if (j["polygon"].is_array()) {
          for (const auto& p : j["polygon"].as_array()) z.polygon.push_back({p["x"].as_double(), p["y"].as_double(), 0.0});
        }
        z.min_z = j["min_z"].as_double();
        z.max_z = j["max_z"].as_double();
        if (j["pose"].is_object()) z.pose = pose_of(j["pose"]);
        z.size = vector_of(j["size"]);
        z.properties = properties_of(j["properties"]);
        z.lifetime = j["lifetime"].as_double();
        z.persistent = j["persistent"].as_bool(true);
        if (!z.name.empty()) request.zones.push_back(std::move(z));
      }
    }
    const auto response = context.services().call<srf_engine::msgs::MapMarkers, srf_engine::msgs::Bool>("map_marker/upsert", request);
    srf_engine::Json result = srf_engine::Json::object();
    result["ok"] = response.data;
    return result;
  });

  host.rpc().add("markers/remove", [&context](const srf_engine::Json& params, const srf_viz::web::WebRpc::Notify&) {
    std::string names;
    for (const auto& name : params["names"].as_array()) {
      names += name.as_string() + ",";
    }
    const auto response = context.services().call<srf_engine::msgs::String, srf_engine::msgs::Bool>("map_marker/remove", srf_engine::msgs::String{names});
    srf_engine::Json result = srf_engine::Json::object();
    result["ok"] = response.data;
    return result;
  });

  host.rpc().add("markers/save", [&context](const srf_engine::Json&, const srf_viz::web::WebRpc::Notify&) {
    // 빈 경로 = 지금 지도의 markers.yaml (map_catalog가 불러온 지도). 경로는 브라우저에게서 받지 않는다: 로봇의 아무 파일이나 덮어쓰게 된다
    const auto response = context.services().call<srf_engine::msgs::String, srf_engine::msgs::Bool>(
        "map_marker/save", srf_engine::msgs::String{});
    srf_engine::Json result = srf_engine::Json::object();
    result["ok"] = response.data;
    return result;
  });
}

void add_map_catalog(srf_viz::web::VizWebHost& host) {
  using srf_engine::net::Kind;
  register_codecs();  // the map services of an app in another process
  host.add_topic({"map", Kind::Grid, srf_engine::QOS_LATCHED});
  for (const char* topic : {"map_list", "map_name", "map_status"}) host.add_topic({topic, Kind::String, srf_engine::QOS_LATCHED});
  WebRpc& rpc = host.rpc();
  srf_engine::Context& context = host.context();
  rpc.add("map/load", [&context](const srf_engine::Json& params, const WebRpc::Notify&) {
    const std::string name = params["name"].as_string();
    const auto response = context.services().call<srf_map::LoadMapRequest,
                                                  srf_map::LoadMapResponse>(
        "map_catalog/load_map", srf_map::LoadMapRequest{name});
    srf_engine::Json result = srf_engine::Json::object();
    result["result"] = response.result;
    return result;
  });

  rpc.add("map/save", [&context](const srf_engine::Json& params, const WebRpc::Notify&) {
    srf_map::SaveMapRequest request;
    request.map_url = params["name"].as_string();
    const auto response = context.services().call<srf_map::SaveMapRequest,
                                                  srf_map::SaveMapResponse>(
        "map_catalog/save_map", request);
    srf_engine::Json result = srf_engine::Json::object();
    result["result"] = response.result;
    result["message"] = response.message;
    return result;
  });

  // 지도 편집기: map.pgm 을 base64 로 주고받는다 (파일은 로봇 쪽 map_catalog 가 가진다)
  for (const char* method : {"map/image", "map/image_put"}) {
    const std::string service = std::string("map_catalog/") + (std::string(method) == "map/image" ? "get_map_image" : "put_map_image");
    rpc.add(method, [&context, service](const srf_engine::Json& params, const WebRpc::Notify&) -> srf_engine::Json {
      try {
        const auto response = context.services().call<srf_engine::msgs::String, srf_engine::msgs::String>(service, srf_engine::msgs::String{params.dump()});
        return srf_engine::Json::parse(response.data).value_or(srf_engine::Json::object());
      } catch (const std::exception& error) {
        srf_engine::Json result = srf_engine::Json::object();
        result["ok"] = false;
        result["message"] = error.what();
        return result;
      }
    });
  }

  // 다른 로봇의 지도를 보는 로봇 (이 요청의 app) 으로 복사한다: {from: "이름#id" 꼬리표, name, as}. 큰 지도는 오래 걸려 다른 명령을 막지 않게 따로 돈다
  rpc.add("map/copy", [&context](const srf_engine::Json& params, const WebRpc::Notify&) {
    srf_engine::Json result = srf_engine::Json::object();
    try {
      const std::string as = params["as"].as_string();
      copy_map_files(context, srf_engine::net::parse_app(params["from"].as_string()), srf_engine::net::detail::publish_target(), params["name"].as_string(), as);
      result["ok"] = true;
      result["name"] = as;
    } catch (const std::exception& error) {
      result["ok"] = false;
      result["message"] = error.what();
    }
    return result;
  }, true);

  // 브라우저에서 고른 지도 파일을 보는 로봇에 넣는다: map/upload {id, file, data (base64 조각)} 를 차례로 보내고 map/upload_end {id, as} 로 끝낸다
  //   rpc 하나는 1 MB 까지라 나눠 온다. 다 모일 때까지 이 PC 의 메모리에 두고, 로봇에는 지도 복사와 같은 길로 쓴다
  struct Upload {
    std::map<std::string, std::vector<std::uint8_t>> files;
    std::chrono::steady_clock::time_point touched;
  };
  struct Uploads {
    std::mutex mutex;
    std::map<std::string, Upload> all;
  };
  const auto uploads = std::make_shared<Uploads>();
  rpc.add("map/upload", [uploads](const srf_engine::Json& params, const WebRpc::Notify&) {
    constexpr std::size_t kMost = std::size_t{1} << 30;  // 바이트, 모두 합쳐
    const auto data = srf_engine::base64::decode(params["data"].as_string());
    if (!data) throw std::runtime_error("map/upload: bad base64");
    const auto now = std::chrono::steady_clock::now();
    std::lock_guard<std::mutex> lock(uploads->mutex);
    std::erase_if(uploads->all, [now](const auto& one) { return now - one.second.touched > std::chrono::minutes(10); });  // 보내다 만 것
    std::size_t held = data->size();
    for (const auto& [id, one] : uploads->all)
      for (const auto& [name, bytes] : one.files) held += bytes.size();
    if (held > kMost) throw std::runtime_error("map/upload: over 1 GB");
    auto& upload = uploads->all[params["id"].as_string()];
    auto& file = upload.files[params["file"].as_string()];
    file.insert(file.end(), data->begin(), data->end()), upload.touched = now;
    return srf_engine::Json::object();
  });
  rpc.add("map/upload_end", [&context, uploads](const srf_engine::Json& params, const WebRpc::Notify&) {
    srf_engine::Json result = srf_engine::Json::object();
    try {
      Upload upload;
      {
        std::lock_guard<std::mutex> lock(uploads->mutex);
        if (auto found = uploads->all.extract(params["id"].as_string())) upload = std::move(found.mapped());
      }
      copy_map_files(context, [&upload](const std::string& file, std::vector<std::uint8_t>& data, std::string& message) {
        const auto found = upload.files.find(file);
        if (found == upload.files.end()) return message = "no such file", false;
        data = std::move(found->second);
        return true;
      }, srf_engine::net::detail::publish_target(), params["as"].as_string());
      result["ok"] = true;
    } catch (const std::exception& error) {
      result["ok"] = false;
      result["message"] = error.what();
    }
    return result;
  }, true);

  // 지도 합치기: 보는 로봇의 map_merge 액션이 한다. {maps: [{app, name}, …], mine: [있는 지도 이름], name, id} → 진행 {progress, stage}, 결과 {message}. id 는 취소에 쓴다: 앞의 것이 끝나기를 기다리는 동안에도 취소할 수 있게 화면이 짓는다
  rpc.add_query("map/can_merge", [&context](const srf_engine::Json&, const WebRpc::Notify&) {
    srf_engine::Json result = srf_engine::Json::object();
    result["ok"] = can_merge_maps(context, srf_engine::net::detail::publish_target());
    return result;
  });
  struct Cancelled {
    std::mutex mutex;
    std::set<std::string> ids;
  };
  auto cancelled = std::make_shared<Cancelled>();
  rpc.add_stop("map/merge_cancel", [cancelled](const srf_engine::Json& params, const WebRpc::Notify&) {
    std::lock_guard<std::mutex> lock(cancelled->mutex);
    cancelled->ids.insert(params["id"].as_string());
    return srf_engine::Json::object();
  });
  rpc.add_action("map/merge", [&context, cancelled](const srf_engine::Json& params, const WebRpc::Feedback& feedback) -> WebRpc::Goal {
    const std::string id = params["id"].as_string();
    std::vector<MergeMap> maps;
    std::vector<std::string> mine;
    if (params["maps"].is_array())
      for (const auto& map : params["maps"].as_array()) maps.push_back({map["app"].as_string(), map["name"].as_string()});
    if (params["mine"].is_array())
      for (const auto& name : params["mine"].as_array()) mine.push_back(name.as_string());
    srf_engine::Json answer = srf_engine::Json::object();
    answer["accepted"] = true, answer["goal_id"] = id;
    return {answer, [&context, cancelled, feedback, id, maps, mine, name = params["name"].as_string()]() -> std::optional<srf_engine::Json> {
      srf_engine::Json result = srf_engine::Json::object();
      result["message"] = merge_maps(context, srf_engine::net::detail::publish_target(), maps, mine, name, [&](double progress, const std::string& stage) {
        srf_engine::Json said = srf_engine::Json::object();
        said["progress"] = progress, said["stage"] = stage;
        feedback(said);
        std::lock_guard<std::mutex> lock(cancelled->mutex);
        return cancelled->ids.erase(id) == 0;
      });
      return result;
    }};
  }, true);

  rpc.add("map/delete", [&context](const srf_engine::Json& params, const WebRpc::Notify&) {
    const auto response = context.services().call<srf_map::DeleteMapRequest,
                                                  srf_map::DeleteMapResponse>(
        "map_catalog/delete_map",
        srf_map::DeleteMapRequest{params["name"].as_string()});
    srf_engine::Json result = srf_engine::Json::object();
    result["result"] = response.result;
    result["message"] = response.message;
    return result;
  });

  rpc.add("map/unload", [&context](const srf_engine::Json&, const WebRpc::Notify&) {
    (void)context.services().call<srf_engine::msgs::Empty, srf_engine::msgs::Empty>("map_catalog/unload_map",
                                                            srf_engine::msgs::Empty{});
    return srf_engine::Json::object();
  });
}

void add_slam_config(srf_viz::web::VizWebHost& host) {
  host.add_www(SRF_MAP_VIZ_WEB_WWW);
  host.rpc().add_query("slam/config", [reader = std::make_shared<SlamConfigReader>(host.context())](const srf_engine::Json& params, const WebRpc::Notify&) {
    return reader->read(params["app"].as_string(), params["fresh"].as_bool()).json();
  }, true);
}

MapsWebPlugin::MapsWebPlugin() : VizWebPlugin({"maps", srf_viz::i18n::english("srf-map.common.map"), "/srf_map.js"}) {}

void MapsWebPlugin::configure(srf_viz::web::VizWebHost& host) {
  add_map_catalog(host);
  add_slam_config(host);
  host.add_topic({"slam_status", srf_engine::net::Kind::String, srf_engine::QOS_LATCHED});  // initial_pose/InitialPose.ts
}

void register_web_plugins(srf_viz::web::VizWebPluginRegistry& registry, const std::vector<std::string>& ids, const Map3dTopics& topics) {
  for (const auto& id : ids) {
    if (id == "map") registry.add(id, [topics] { return std::make_unique<MapWebPlugin>(topics); });
    if (id == "maps") registry.add(id, [] { return std::make_unique<MapsWebPlugin>(); });
    if (id == "markers") registry.add(id, [] { return std::make_unique<MarkersWebPlugin>(); });
  }
}

}  // namespace srf_map::viz
