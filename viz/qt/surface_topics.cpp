#include "surface_topics.hpp"

#include <utility>

#include "srf_engine/qos.hpp"

namespace srf_map::viz {

namespace msgs = srf_engine::msgs;

template <class Message>
srf_engine::Subscription<Message> SurfaceTopics::listen(const std::string& topic, void (AppSurface::*take)(const Message&), const srf_engine::QoS& qos) {
  return node_.subscribe<Message>(topic, [surfaces = surfaces_, take](const Message& message) { ((*surfaces->of_sender()).*take)(message); }, qos);
}

SurfaceTopics::SurfaceTopics(srf_engine::Node& node, std::shared_ptr<AppSurfaces> surfaces, const Map3dTopics& topics) : node_(node), surfaces_(std::move(surfaces)) {
  loaded_points_ = listen(srf_engine::MAP_SURFACE_LOADED_TOPIC_NAME, &AppSurface::take_loaded_points, srf_engine::QOS_LATCHED);
  map_list_ = node_.subscribe<msgs::String>("map_list", [all = surfaces_](const msgs::String& list) { all->of_sender()->take_map_list(list.data); }, srf_engine::QOS_LATCHED);
  map_name_ = node_.subscribe<msgs::String>("map_name", [all = surfaces_](const msgs::String& name) { all->of_sender()->take_map_name(name.data); }, srf_engine::QOS_LATCHED);
  diagnostics_ = node_.subscribe<msgs::DiagnosticArray>(srf_engine::DIAGNOSTICS_TOPIC_NAME, [all = surfaces_, splats = splats_status(topics.splats_node)](const msgs::DiagnosticArray& array) {
    for (const auto& status : array.status)
      if (status.name == splats || status.name.ends_with(kLiveStatus)) all->of_sender()->take_status(status);
  });
}

SurfaceTopics::~SurfaceTopics() {
  for (auto* one : {&points_, &loaded_points_, &splats_}) one->cancel();
  for (auto* one : {&live_faces_, &loaded_faces_}) one->cancel();
  for (auto* one : {&map_list_, &map_name_}) one->cancel();
  diagnostics_.cancel();
}

void SurfaceTopics::points(const std::string& topic) {
  points_.cancel();
  for (const auto& [app, surface] : surfaces_->all()) surface->forget_points();
  points_ = listen(topic, &AppSurface::take_points, srf_engine::QOS_LATCHED);
}

void SurfaceTopics::live_faces(const std::string& topic) {
  if (std::exchange(live_topic_, topic) == topic) return;
  live_faces_.cancel();
  for (const auto& [app, surface] : surfaces_->all()) surface->expect_live_faces();
  if (!topic.empty()) live_faces_ = listen(topic, &AppSurface::take_live_faces, srf_engine::QOS_KEEP_ALL);
}

void SurfaceTopics::loaded_faces(const std::string& topic) {
  if (std::exchange(loaded_topic_, topic) == topic) return;
  loaded_faces_.cancel();
  for (const auto& [app, surface] : surfaces_->all()) surface->forget_loaded_faces();
  loaded_faces_ = listen(topic, &AppSurface::take_loaded_faces, srf_engine::QOS_LATCHED);
}

void SurfaceTopics::splats(const std::string& topic) {
  if (std::exchange(splats_topic_, topic) == topic) return;
  splats_.cancel();
  for (const auto& [app, surface] : surfaces_->all()) surface->forget_splats();
  splats_ = listen(topic, &AppSurface::take_splats, srf_engine::QOS_LATCHED);
}

}  // namespace srf_map::viz
