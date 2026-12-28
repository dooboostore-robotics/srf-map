#include "core/map_merge.hpp"

#include <any>
#include <atomic>
#include <memory>
#include <stdexcept>

#include "core/map_copy.hpp"
#include "core/map_text.hpp"
#include "srf_engine/action.hpp"
#include "srf_engine/context.hpp"
#include "srf_engine/net/origin.hpp"
#include "srf_engine/util/i18n.hpp"
#include "srf_engine/util/json.hpp"
#include "srf_map/codecs.hpp"
#include "srf_map/map_srv.hpp"
#include "srf_viz/core/i18n.hpp"

namespace srf_map::viz {

using srf_engine::Json;
using srf_engine::msgs::String;
using srf_viz::i18n::text;
using srf_viz::i18n::tr_later;

namespace {
// 노드가 돌려주는 까닭들 (영어) — 보는 사람의 언어로 찾는다. 노드가 낼 수 있는 까닭: srf-cartographer 의 src/map_merge.cpp
[[maybe_unused]] const char* const kReasons[] = {
    tr_later("srf-map.merge.different_cell_sizes"),
    tr_later("srf-map.merge.no_walls"),
    tr_later("srf-map.merge.no_place"),
    tr_later("srf-map.merge.too_little_overlap"),
    tr_later("srf-map.merge.too_small_overlap"),
    tr_later("srf-map.merge.too_few_walls"),
    tr_later("srf-map.merge.contradict"),
    tr_later("srf-map.merge.ambiguous"),
};
}  // namespace

bool can_merge_maps(srf_engine::Context& context, const srf_engine::net::AppFilter& to) {
  return !context.services().owners(std::string(MAP_MERGE_ACTION) + "/send_goal", to).empty();
}

std::string merge_maps(srf_engine::Context& context, const srf_engine::net::AppFilter& to, const std::vector<MergeMap>& maps, std::vector<std::string> mine, const std::string& name,
                       const std::function<bool(double, const std::string&)>& proceed) {
  register_codecs();
  struct Copies {  // 이번에 복사한 것: 되든 안 되든 지운다
    srf_engine::Context& context;
    const srf_engine::net::AppFilter& to;
    std::vector<std::string> names;
    ~Copies() {
      for (const auto& copy : names) {
        try {
          (void)context.services().call<DeleteMapRequest, DeleteMapResponse>("map_catalog/delete_map", DeleteMapRequest{copy}, to);
        } catch (const std::exception&) {  // 끊겼다: "지도@App" 이 목록에 남는다
        }
      }
    }
  } copies{context, to, {}};

  Json goal = Json::object(), names = Json::array();
  for (const auto& map : maps) {
    if (map.app.empty()) {
      names.push(map.name);
      continue;
    }
    if (!proceed(0.0, text("srf-map.merge.copying", map.name.c_str()))) throw srf_engine::i18n::Error("srf-map.merge.cancelled");
    const auto from = srf_engine::net::parse_app(map.app);
    const std::string copy = suggest_copy_name(map.name + "@" + map.app.substr(0, map.app.find('#')), mine);
    mine.push_back(copy), copies.names.push_back(copy);
    copy_map_files(context, from, to, map.name, copy);
    names.push(copy);
  }
  goal["maps"] = std::move(names), goal["name"] = name;

  std::atomic<bool> stop{false};
  srf_engine::ActionClient<String, String, String> client(context, MAP_MERGE_ACTION);
  const auto handle = client.send_goal({goal.dump()}, [&](const String& message) {
    const Json said = Json::parse(message.data).value_or(Json::object());
    if (!proceed(said["progress"].as_double(), said["stage"].as_string())) stop = true;
  }, to);
  bool cancelled = false;
  auto answer = handle->result(0.2);
  for (; answer.status == srf_engine::GoalStatus::Accepted; answer = handle->result(0.2)) {
    if (const auto* closing = srf_engine::net::detail::call_stop(); closing != nullptr && *closing) throw srf_engine::i18n::Error("srf-map.merge.cancelled");  // the window closes
    if (stop && !cancelled) cancelled = true, handle->cancel();
  }
  if (cancelled) throw srf_engine::i18n::Error("srf-map.merge.cancelled");
  const auto* message = std::any_cast<String>(&answer.result);
  if (message == nullptr) throw srf_engine::i18n::Error("srf-map.merge.no_answer");
  const Json result = Json::parse(message->data).value_or(Json::object());
  if (!result["ok"].as_bool()) {
    const std::string reason = result["reason"].as_string();  // "cannot place 'hall': 까닭" 이거나 까닭만
    const auto at = reason.find("': ");
    if (reason.rfind("cannot place '", 0) == 0 && at != std::string::npos)
      throw std::runtime_error(text("srf-map.merge.cannot_place", reason.substr(14, at - 14).c_str(), srf_viz::tr(reason.substr(at + 3).c_str())));
    throw std::runtime_error(srf_viz::tr(reason.c_str()));
  }

  std::string out = text("srf-map.merge.made", name.c_str());
  if (result["maps"].is_array())
    for (const auto& map : result["maps"].as_array()) {
      if (map["matched_m"].as_double() <= 0.0) continue;  // 첫 지도
      out += "\n" + text("srf-map.merge.placed", map["name"].as_string().c_str(), map["overlap_m2"].as_double(), 100.0 * map["agreement"].as_double(), map["wall_offset_cm"].as_double());
    }
  return out;
}

}  // namespace srf_map::viz
