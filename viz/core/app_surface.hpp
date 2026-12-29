#pragma once

#include <chrono>
#include <cstddef>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "srf_engine/msgs.hpp"
#include "srf_engine/msgs/srf_msgs.hpp"
#include "srf_viz/core/block_mesh.hpp"
#include "srf_viz/core/hole_fill.hpp"
#include "srf_viz/core/point_boxes.hpp"
#include "srf_viz/core/splats.hpp"

namespace srf_map::viz {

// The 3D map of one App as its topics gave it: points, faces and splats, of the map being built (live) and of the loaded one. take_… from the threads of the subscriptions, the rest from the screen thread
class AppSurface {
 public:
  AppSurface();

  void take_points(const srf_engine::msgs::PointCloud2& cloud);         // the map being built, and in it the points it has from the loaded map
  void take_loaded_points(const srf_engine::msgs::PointCloud2& cloud);  // of the map server. Empty = those of take_points
  void take_live_faces(const srf_engine::msgs::srf_msgs::Mesh& message);
  void take_loaded_faces(const srf_engine::msgs::srf_msgs::Mesh& message);
  void take_splats(const srf_engine::msgs::PointCloud2& cloud);
  void take_map_list(std::string list);
  void take_map_name(std::string name);
  void take_status(const srf_engine::msgs::DiagnosticStatus& status);

  // points to draw, once for each change
  struct Points {
    srf_viz::core::ColorPoints live, loaded;
  };
  [[nodiscard]] std::optional<Points> new_points();
  void forget_points();  // of another topic. Those of the map server stay

  // The faces being built come as the blocks that changed: at first, and when one got lost, the whole is asked for
  void expect_live_faces();                    // a new subscription: empty, and the whole is needed
  [[nodiscard]] std::optional<int> wants_whole();  // once: ask for the whole and give it to take_whole_faces with this number, or want it again
  void take_whole_faces(int turn, const srf_engine::msgs::srf_msgs::Mesh& whole);
  void want_whole_again();
  void forget_loaded_faces();
  void forget_splats();

  [[nodiscard]] std::size_t loaded_revision() const;  // grows with each change of the loaded faces
  using Faces = std::pair<std::vector<srf_viz::core::MeshVertex>, std::vector<std::uint32_t>>;
  [[nodiscard]] Faces loaded_faces() const;
  void set_filled(std::size_t revision, srf_viz::core::HolePatch patch);  // the holes of the loaded faces of that revision, closed on this screen
  void forget_filled();

  [[nodiscard]] bool has_live_faces() const;
  [[nodiscard]] bool has_loaded_faces() const;
  void draw_live_faces(const srf_viz::core::ScreenMatrix& screen, srf_viz::core::PointCanvas& canvas) const;
  void draw_loaded_faces(const srf_viz::core::ScreenMatrix& screen, srf_viz::core::PointCanvas& canvas) const;
  [[nodiscard]] std::shared_ptr<const srf_viz::core::Splats> splats() const;  // nullptr = did not come, 0 of them = a map without splats
  [[nodiscard]] bool splats_wrong() const;                                    // what came has not the shape of splats

  // What the catalog of maps says of the loaded one, before anything is received. nullopt = not known
  [[nodiscard]] std::optional<bool> saved_faces() const;
  [[nodiscard]] std::optional<std::size_t> saved_splat_count() const;

  // what is wrong with this node, or how far it is ("" = nothing, or it said nothing for 3 s)
  [[nodiscard]] std::string status(const std::string& name) const;

  [[nodiscard]] bool changed();  // the faces or splats, since the last call

 private:
  struct Told {
    std::string text;
    std::chrono::steady_clock::time_point at;
  };
  mutable std::mutex mutex_;
  Points points_;                             // live · the points of the loaded map inside the same cloud
  srf_viz::core::ColorPoints loaded_points_;  // of the map server
  bool points_changed_ = false, changed_ = false, wants_whole_ = false;
  int turn_ = 0;  // of the subscription to the faces being built: an answer to an older one is not taken
  srf_viz::core::BlockMesh live_faces_, loaded_faces_, filled_;
  std::size_t loaded_revision_ = 0;
  std::shared_ptr<const srf_viz::core::Splats> splats_;
  bool splats_wrong_ = false;
  std::string map_list_;
  std::optional<std::string> map_name_;
  std::map<std::string, Told> told_;
};

}  // namespace srf_map::viz
