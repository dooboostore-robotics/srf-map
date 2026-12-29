#pragma once

#include <QObject>

#include <map>
#include <string>

#include "srf_viz/core/fill_choice.hpp"

namespace srf_viz::qt {
class FillBox;
}

namespace srf_map::viz {

class AppSurfaceView;

// The box for the holes left in the faces of the loaded map, closed on this screen only. Kept for each App by its name (QSettings map_surface/fill/<App>)
class LoadedFill final : public QObject {
  Q_OBJECT

 public:
  explicit LoadedFill(QObject* parent = nullptr);

  [[nodiscard]] srf_viz::qt::FillBox* box() const { return box_; }
  [[nodiscard]] double diameter(const std::string& app);  // m, 0 = as saved
  void show(const std::string& app, const AppSurfaceView& view);  // the box is about this App

 private:
  const std::string& value(const std::string& app);

  std::map<std::string, std::string> values_;  // App → "none" or the diameter
  std::string app_;
  srf_viz::core::FillChoice choice_;
  srf_viz::qt::FillBox* box_;
};

}  // namespace srf_map::viz
