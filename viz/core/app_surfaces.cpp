#include "core/app_surfaces.hpp"

#include <algorithm>

#include "srf_engine/net/app_filter.hpp"

namespace srf_map::viz {

std::shared_ptr<AppSurface> AppSurfaces::of(const std::string& app) {
  const std::lock_guard<std::mutex> lock(mutex_);
  auto& surface = surfaces_[app];
  if (!surface) surface = std::make_shared<AppSurface>();
  return surface;
}

std::shared_ptr<AppSurface> AppSurfaces::of_sender() { return of(srf_engine::net::message_origin().name); }

std::map<std::string, std::shared_ptr<AppSurface>> AppSurfaces::all() const {
  const std::lock_guard<std::mutex> lock(mutex_);
  return surfaces_;
}

void AppSurfaces::keep(const std::vector<std::string>& apps) {
  const std::lock_guard<std::mutex> lock(mutex_);
  std::erase_if(surfaces_, [&](const auto& surface) { return !surface.first.empty() && std::find(apps.begin(), apps.end(), surface.first) == apps.end(); });
}

}  // namespace srf_map::viz
