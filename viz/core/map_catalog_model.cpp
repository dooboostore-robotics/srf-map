#include "core/map_catalog_model.hpp"

#include <stdexcept>
#include <utility>

#include "srf_engine/qos.hpp"
#include "srf_map/codecs.hpp"
#include "srf_map/map_srv.hpp"
#include "srf_viz/core/i18n.hpp"
#include "srf_viz/core/services/service_service.hpp"
#include "srf_viz/core/services/topic_service.hpp"

namespace srf_map::viz {

using srf_viz::core::Task;
using srf_viz::core::Unit;
namespace msgs = srf_engine::msgs;

namespace {
std::string text_of(const srf_viz::core::TopicSlot<msgs::String>& slot) {
  const auto message = slot.latest();
  return message ? message->data : std::string();
}

// call_service 의 read 가 끝에 부른다: 거절이면 던져서 Task 의 오류로
Unit fail_if(bool failed, const std::string& why) {
  if (failed) throw std::runtime_error(why);
  return {};
}
}  // namespace

MapCatalogModel::MapCatalogModel(srf_viz::core::TopicService& topics, srf_viz::core::ServiceService& services)
    : services_(services),
      map_name_(topics.subscribe<msgs::String>("map_name", srf_engine::QOS_LATCHED)),
      map_status_(topics.subscribe<msgs::String>("map_status", srf_engine::QOS_LATCHED)),
      map_list_(topics.subscribe<msgs::String>("map_list", srf_engine::QOS_LATCHED)) {
  register_codecs();  // map_catalog 서비스가 peer 너머 로봇으로 간다
}

std::string MapCatalogModel::loaded_map() const { return text_of(map_name_); }
std::string MapCatalogModel::map_status() const { return text_of(map_status_); }

std::vector<MapEntry> MapCatalogModel::maps() const { return map_entries(text_of(map_list_)); }

Task<Unit> MapCatalogModel::load(std::string name) {
  return services_.call_service<srf_map::LoadMapRequest, srf_map::LoadMapResponse>(
      "map_catalog/load_map", srf_map::LoadMapRequest{name}, [name](const srf_map::LoadMapResponse& r) {
        return fail_if(r.result != srf_map::LoadMapResponse::RESULT_SUCCESS, srf_viz::i18n::text("srf-map.map_catalog_model.could_not_load_code", name.c_str(), static_cast<int>(r.result)));
      });
}

Task<Unit> MapCatalogModel::unload() {
  return services_.call_service<msgs::Empty, msgs::Empty>("map_catalog/unload_map", msgs::Empty{}, [](const msgs::Empty&) { return Unit{}; });
}

Task<Unit> MapCatalogModel::save(std::string name) {
  srf_map::SaveMapRequest request;
  request.map_url = std::move(name);
  return services_.call_service<srf_map::SaveMapRequest, srf_map::SaveMapResponse>("map_catalog/save_map", request,
                                                                                    [](const srf_map::SaveMapResponse& r) { return fail_if(!r.result, srf_viz::tr("srf-map.map_catalog_model.the_robot_could_not_save")); });
}

Task<Unit> MapCatalogModel::remove(std::string name) {
  return services_.call_service<srf_map::DeleteMapRequest, srf_map::DeleteMapResponse>(
      "map_catalog/delete_map", srf_map::DeleteMapRequest{name},
      [](const srf_map::DeleteMapResponse& r) { return fail_if(!r.result, r.message.empty() ? std::string(srf_viz::tr("srf-map.common.not_deleted")) : srf_viz::i18n::received(r.message)); });
}

}  // namespace srf_map::viz
