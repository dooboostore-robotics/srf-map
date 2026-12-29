#pragma once

#include <QElapsedTimer>
#include <QMatrix4x4>
#include <QObject>

#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <vector>

#include "app_surface_view.hpp"
#include "core/app_surfaces.hpp"
#include "core/map3d_topics.hpp"
#include "srf_viz/qt/scene_canvas.hpp"
#include "srf_viz/qt/viz_plugin.hpp"

class QPainter;
class QTimer;

namespace srf_map::viz {

class MapSurfaceControls;
class SurfaceTopics;

// The 3D map in the 3D view (web map_surface.ts): the map being built and the loaded one, a switch above the views for each, as points, boxes, voxels, faces or splats. Of every App that is drawn, or of
// the one whose map lies on the floor
class MapSurfacePlugin final : public QObject, public srf_viz::qt::VizPlugin {
  Q_OBJECT

 public:
  explicit MapSurfacePlugin(Map3dTopics topics = {});
  ~MapSurfacePlugin() override;
  void initialize(srf_viz::qt::VizHost& host) override;
  void shutdown() override;

 private:
  [[nodiscard]] std::vector<std::string> apps() const;  // whose 3D map is drawn
  AppSurfaceView& view(const std::string& app);
  void listen();   // to what the chosen style needs
  void refresh();
  void explain();  // beside the style: why one cannot be chosen, how far the chosen one is
  void paint(QPainter& painter, const QMatrix4x4& map_to_clip);

  Map3dTopics topics_;
  srf_viz::qt::VizHost* host_ = nullptr;
  std::shared_ptr<AppSurfaces> surfaces_;
  std::unique_ptr<SurfaceTopics> subscriptions_;
  std::unique_ptr<MapSurfaceControls> controls_;
  std::map<std::string, std::unique_ptr<AppSurfaceView>> views_;
  srf_viz::qt::SceneCanvas canvas_;
  std::tuple<std::vector<std::string>, bool, bool, double> painted_;  // the Apps, the two switches, how big points are
  QTimer* timer_ = nullptr;
  int ticks_ = 0;
  QElapsedTimer faces_since_;  // Mesh was chosen
};

}  // namespace srf_map::viz
