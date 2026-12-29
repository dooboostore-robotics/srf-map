#pragma once

#include <memory>
#include <string>

#include "core/app_surfaces.hpp"
#include "core/map3d_topics.hpp"
#include "srf_engine/node.hpp"

namespace srf_map::viz {

// The subscriptions of the 3D map: what the chosen Apps send goes into the AppSurface of each.
// Points come all the time. The faces being built only while they are drawn (the node makes them only for a subscriber: CPU). The loaded faces and splats are one message of tens of MB: from the first time they are
// drawn, and on after that (a new subscription would make the App send all of it again)
class SurfaceTopics {
 public:
  SurfaceTopics(srf_engine::Node& node, std::shared_ptr<AppSurfaces> surfaces, const Map3dTopics& topics);
  ~SurfaceTopics();

  void points(const std::string& topic);
  void live_faces(const std::string& topic);  // "" = no more
  void loaded_faces(const std::string& topic);
  void splats(const std::string& topic);

 private:
  template <class Message>
  srf_engine::Subscription<Message> listen(const std::string& topic, void (AppSurface::*take)(const Message&), const srf_engine::QoS& qos);

  srf_engine::Node& node_;
  std::shared_ptr<AppSurfaces> surfaces_;
  srf_engine::Subscription<srf_engine::msgs::PointCloud2> points_, loaded_points_, splats_;
  srf_engine::Subscription<srf_engine::msgs::srf_msgs::Mesh> live_faces_, loaded_faces_;
  srf_engine::Subscription<srf_engine::msgs::String> map_list_, map_name_;
  srf_engine::Subscription<srf_engine::msgs::DiagnosticArray> diagnostics_;
  std::string live_topic_, loaded_topic_, splats_topic_;
};

}  // namespace srf_map::viz
