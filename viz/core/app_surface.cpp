#include "core/app_surface.hpp"

#include <utility>

#include "core/map3d_topics.hpp"

namespace srf_map::viz {

using srf_viz::core::BlockMesh;
using srf_viz::core::ColorPoints;
namespace msgs = srf_engine::msgs;
using Lock = std::lock_guard<std::mutex>;

AppSurface::AppSurface() { expect_live_faces(); }

void AppSurface::take_points(const msgs::PointCloud2& cloud) {
  auto parts = srf_viz::core::decode_points(cloud);
  if (!parts) return;
  const Lock lock(mutex_);
  points_ = {std::move((*parts)[0]), std::move((*parts)[1])};
  points_changed_ = true;
}

void AppSurface::take_loaded_points(const msgs::PointCloud2& cloud) {
  auto parts = srf_viz::core::decode_points(cloud);
  if (!parts) return;
  auto& [all, marked] = *parts;  // every point is a loaded one, marked or not
  all.xyz.insert(all.xyz.end(), marked.xyz.begin(), marked.xyz.end());
  all.rgb.insert(all.rgb.end(), marked.rgb.begin(), marked.rgb.end());
  const Lock lock(mutex_);
  loaded_points_ = std::move(all);
  points_changed_ = true;
}

void AppSurface::take_live_faces(const msgs::srf_msgs::Mesh& message) {
  BlockMesh fresh;  // the whole is read before the lock: the screen does not wait for it
  if (message.clear) fresh.apply(message);
  const Lock lock(mutex_);
  changed_ = true;
  if (message.clear) live_faces_ = std::move(fresh);
  else if (!live_faces_.apply(message)) wants_whole_ = true;
}

void AppSurface::take_loaded_faces(const msgs::srf_msgs::Mesh& message) {
  BlockMesh fresh;
  if (message.clear) fresh.apply(message);
  const Lock lock(mutex_);
  changed_ = true;
  ++loaded_revision_;
  filled_.clear();
  if (message.clear) loaded_faces_ = std::move(fresh);
  else loaded_faces_.apply(message);
}

void AppSurface::take_splats(const msgs::PointCloud2& cloud) {
  auto splats = srf_viz::core::decode_splats(cloud);
  const Lock lock(mutex_);
  changed_ = true;
  splats_wrong_ = !splats;
  splats_ = splats ? std::make_shared<const srf_viz::core::Splats>(std::move(*splats)) : nullptr;
}

void AppSurface::take_map_list(std::string list) {
  const Lock lock(mutex_);
  map_list_ = std::move(list);
}

void AppSurface::take_map_name(std::string name) {
  const Lock lock(mutex_);
  map_name_ = std::move(name);
}

void AppSurface::take_status(const msgs::DiagnosticStatus& status) {
  const bool shown = status.level > 0 || shows_splats(status.level, status.message);
  const Lock lock(mutex_);
  told_[status.name] = {shown ? status.message : std::string(), std::chrono::steady_clock::now()};
}

std::optional<AppSurface::Points> AppSurface::new_points() {
  const Lock lock(mutex_);
  if (!std::exchange(points_changed_, false)) return std::nullopt;
  return Points{points_.live, loaded_points_.count() > 0 ? loaded_points_ : points_.loaded};
}

void AppSurface::forget_points() {
  const Lock lock(mutex_);
  points_ = {};
  points_changed_ = true;
}

void AppSurface::expect_live_faces() {
  const Lock lock(mutex_);
  live_faces_.wait_whole();
  ++turn_;
  changed_ = wants_whole_ = true;
}

std::optional<int> AppSurface::wants_whole() {
  const Lock lock(mutex_);
  return std::exchange(wants_whole_, false) ? std::optional(turn_) : std::nullopt;
}

void AppSurface::want_whole_again() {
  const Lock lock(mutex_);
  wants_whole_ = true;
}

void AppSurface::take_whole_faces(int turn, const msgs::srf_msgs::Mesh& whole) {
  BlockMesh fresh;
  fresh.apply(whole);
  const Lock lock(mutex_);
  if (turn != turn_) return;
  changed_ = true;
  if (!live_faces_.apply_whole(std::move(fresh))) wants_whole_ = true;  // one of those that came meanwhile got lost
}

void AppSurface::forget_loaded_faces() {
  const Lock lock(mutex_);
  loaded_faces_.clear(), filled_.clear();
  ++loaded_revision_;
  changed_ = true;
}

void AppSurface::forget_splats() {
  const Lock lock(mutex_);
  splats_.reset();
  splats_wrong_ = false;
  changed_ = true;
}

std::size_t AppSurface::loaded_revision() const {
  const Lock lock(mutex_);
  return loaded_revision_;
}

AppSurface::Faces AppSurface::loaded_faces() const {
  const Lock lock(mutex_);
  return loaded_faces_.gather();
}

void AppSurface::set_filled(std::size_t revision, srf_viz::core::HolePatch patch) {
  const Lock lock(mutex_);
  if (revision != loaded_revision_) return;
  filled_.clear();
  filled_.set_block({0, 0, 0}, 1.0, std::move(patch.vertices), std::move(patch.triangles));
  changed_ = true;
}

void AppSurface::forget_filled() {
  const Lock lock(mutex_);
  if (filled_.empty()) return;
  filled_.clear();
  changed_ = true;
}

bool AppSurface::has_live_faces() const {
  const Lock lock(mutex_);
  return !live_faces_.empty();
}

bool AppSurface::has_loaded_faces() const {
  const Lock lock(mutex_);
  return !loaded_faces_.empty();
}

void AppSurface::draw_live_faces(const srf_viz::core::ScreenMatrix& screen, srf_viz::core::PointCanvas& canvas) const {
  const Lock lock(mutex_);
  live_faces_.draw(screen, canvas);
}

void AppSurface::draw_loaded_faces(const srf_viz::core::ScreenMatrix& screen, srf_viz::core::PointCanvas& canvas) const {
  const Lock lock(mutex_);
  loaded_faces_.draw(screen, canvas);
  filled_.draw(screen, canvas);
}

std::shared_ptr<const srf_viz::core::Splats> AppSurface::splats() const {
  const Lock lock(mutex_);
  return splats_;
}

bool AppSurface::splats_wrong() const {
  const Lock lock(mutex_);
  return splats_wrong_;
}

std::optional<bool> AppSurface::saved_faces() const {
  const Lock lock(mutex_);
  return map_name_ ? saved_mesh(map_list_, *map_name_) : std::nullopt;
}

std::optional<std::size_t> AppSurface::saved_splat_count() const {
  const Lock lock(mutex_);
  return map_name_ ? saved_splats(map_list_, *map_name_) : std::nullopt;
}

std::string AppSurface::status(const std::string& name) const {
  const Lock lock(mutex_);
  const auto found = told_.find(name);
  return found == told_.end() || std::chrono::steady_clock::now() - found->second.at > std::chrono::seconds(3) ? std::string() : found->second.text;
}

bool AppSurface::changed() {
  const Lock lock(mutex_);
  return std::exchange(changed_, false);
}

}  // namespace srf_map::viz
