#pragma once

#include <QObject>

#include <memory>

#include "core/map3d_topics.hpp"
#include "srf_viz/qt/viz_plugin.hpp"

class QWidget;

namespace srf_map::viz {

// 3D 지도 탭 (web map_surface.js): map_surface (지금 쌓는 점) · map_surface_loaded (불러온 지도) 를 색 점 · 상자 · voxel 로,
// 그 면 (재구성 노드의 메시 · map_mesh_loaded) 을 면으로 (Style · Size), Live / Loaded 따로 켜고 끈다. 지금 쌓는 토픽은 화면에서 고른다.
// 탭은 자기 궤도 카메라 (끌기 = 돌리기, 휠 = 확대) 로 모든 점을, '3D 화면에도' 가 켜져 있으면 메인 3D 장면에도 (SceneView::add_overlay, 점 수 상한) 그린다.
class MapSurfacePlugin final : public QObject, public srf_viz::qt::VizPlugin {
  Q_OBJECT

 public:
  explicit MapSurfacePlugin(Map3dTopics topics = {});
  void initialize(srf_viz::qt::VizHost& host) override;
  void shutdown() override;

 private:
  Map3dTopics topics_;
  QWidget* tab_ = nullptr;
};

}  // namespace srf_map::viz
