#pragma once

#include <QObject>
#include <QPointer>

#include <string>
#include <vector>

#include "core/map3d_topics.hpp"

class QLabel;
class QWidget;

namespace srf_viz::qt {
class PointStyle;
class TopicPicker;
class VizHost;
}  // namespace srf_viz::qt

namespace srf_map::viz {

class AppSurface;
class AppSurfaceView;
class LoadedFill;
class NodeFill;

// What the 3D map puts in the line at the bottom right of the 3D view (web <srf-map-surface-controls>): how it is drawn, filling the holes, what its nodes say, its topics. They are gone with this
class MapSurfaceControls final : public QObject {
  Q_OBJECT

 public:
  MapSurfaceControls(srf_viz::qt::VizHost& host, Map3dTopics topics, QObject* parent = nullptr);
  ~MapSurfaceControls() override;

  [[nodiscard]] srf_viz::qt::PointStyle& style() const { return *style_; }
  [[nodiscard]] LoadedFill& loaded_fill() const { return *loaded_fill_; }
  [[nodiscard]] srf_viz::qt::TopicPicker& points() const { return *points_; }
  [[nodiscard]] srf_viz::qt::TopicPicker& live_faces() const { return *live_faces_; }
  [[nodiscard]] srf_viz::qt::TopicPicker& loaded_faces() const { return *loaded_faces_; }
  [[nodiscard]] srf_viz::qt::TopicPicker& splats() const { return *splats_; }

  void show(const std::string& app, const AppSurfaceView& view);  // the ★ reference and its 3D map
  void read_nodes();                                               // another screen may have changed them, a node may have joined

 private:
  void place(QWidget* widget);
  QLabel* status_label(const char* help);

  Map3dTopics topics_;
  srf_viz::qt::VizHost& host_;
  std::vector<QPointer<QWidget>> widgets_;
  srf_viz::qt::PointStyle* style_ = nullptr;
  srf_viz::qt::TopicPicker *points_ = nullptr, *live_faces_ = nullptr, *loaded_faces_ = nullptr, *splats_ = nullptr;
  NodeFill *live_fill_ = nullptr, *splats_fill_ = nullptr;
  LoadedFill* loaded_fill_ = nullptr;
  QLabel *live_status_ = nullptr, *splats_status_ = nullptr;
  std::string app_;
};

}  // namespace srf_map::viz
