#pragma once

#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "core/app_surface.hpp"

namespace srf_map::viz {

// The 3D map of each App, by its name ("" = of this process). Any thread
class AppSurfaces {
 public:
  [[nodiscard]] std::shared_ptr<AppSurface> of(const std::string& app);  // made when it is asked for
  [[nodiscard]] std::shared_ptr<AppSurface> of_sender();                 // inside a subscription: of the App that sent the message
  [[nodiscard]] std::map<std::string, std::shared_ptr<AppSurface>> all() const;
  void keep(const std::vector<std::string>& apps);  // the maps of the Apps that left go: some hold hundreds of MB

 private:
  mutable std::mutex mutex_;
  std::map<std::string, std::shared_ptr<AppSurface>> surfaces_;
};

}  // namespace srf_map::viz
