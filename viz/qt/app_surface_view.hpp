#pragma once

#include <QElapsedTimer>
#include <QObject>

#include <cstddef>
#include <memory>
#include <optional>
#include <string>

#include "core/app_surface.hpp"
#include "srf_viz/qt/point_cloud_layer.hpp"

namespace srf_viz::qt {
class PointStyle;
class VizModel;
}  // namespace srf_viz::qt

namespace srf_map::viz {

// Draws the 3D map of one App in the style that is chosen, and does what that needs: asks its node for all the faces, closes the holes of the loaded ones. Screen thread only
class AppSurfaceView final : public QObject {
  Q_OBJECT

 public:
  enum class Part { loaded, live };

  AppSurfaceView(srf_viz::qt::VizModel& model, std::string app, std::shared_ptr<AppSurface> surface, const srf_viz::qt::PointStyle& style, QObject* parent = nullptr);

  [[nodiscard]] const AppSurface& surface() const { return *surface_; }
  void update();                                // takes what came
  void ask_for_faces(const std::string& service);  // of the map being built, when they are missing
  void fill_holes(double diameter);             // m, of the loaded faces. 0 = as they are saved
  [[nodiscard]] std::optional<std::size_t> filled() const { return holes_; }  // how many. nullopt = being filled
  [[nodiscard]] double box_size() const;

  bool draw(Part part, const srf_viz::core::ScreenMatrix& screen, srf_viz::core::PointCanvas& canvas, double scale, bool moving);  // true = roughly, because the eye moves

 signals:
  void changed();  // is to be drawn again

 private:
  srf_viz::qt::VizModel& model_;
  std::string app_;
  std::shared_ptr<AppSurface> surface_;
  const srf_viz::qt::PointStyle& style_;
  srf_viz::qt::PointCloudLayer live_, loaded_;
  bool asking_ = false;

  std::string filling_;               // "revision diameter" that is filled or being filled. "" = none
  std::optional<std::size_t> holes_;
  std::size_t revision_ = 0;          // of the loaded faces, and for how long it is the same: they may come in pieces
  QElapsedTimer quiet_;
};

}  // namespace srf_map::viz
