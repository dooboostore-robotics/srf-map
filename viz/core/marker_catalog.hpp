#pragma once
// 마커 · 구역 모델: 보는 로봇의 map_markers (map_marker 노드) 를 목록 줄 · 지도 겹침 항목 (점 · 다각형) 으로. 보기만 — 편집은 web · Qt.
#include <string>
#include <vector>

#include "srf_engine/msgs.hpp"
#include "srf_viz/core/map/layers/polygon_layer.hpp"
#include "srf_viz/core/map/layers/pose_list_layer.hpp"
#include "srf_viz/core/topic_slot.hpp"

namespace srf_viz::core {
class TopicService;
}

namespace srf_map::viz {

class MarkerCatalog {
 public:
  // 목록 한 줄. 바닥 구역 (polygon · path) 의 자리는 점들의 가운데, 높이는 min_z
  struct Row {
    std::string shape;  // "●" (마커) · "polygon" · "box" · "sphere" · "path"
    std::string name;
    std::string kind;
    bool persistent = true;
    double x = 0.0, y = 0.0, z = 0.0;
    // "polygon 방1  ·  room (일시)  (1.00, 2.00, 0.00)"
    [[nodiscard]] std::string text() const;
  };

  explicit MarkerCatalog(srf_viz::core::TopicService& topics);

  [[nodiscard]] bool received() const { return slot_.latest() != nullptr; }
  // 구역 먼저, 그다음 마커
  [[nodiscard]] std::vector<Row> rows() const;
  [[nodiscard]] std::size_t zone_count() const;
  [[nodiscard]] std::size_t marker_count() const;

  // 지도 겹침: 마커 · 상자/구 구역 = 점 (이름표), polygon · path 구역 = 다각형.
  // shortcut: frame_id 는 보지 않는다 (map_marker 는 늘 "map"), 다른 좌표계 마커가 생기면 Frames 로 옮긴다
  [[nodiscard]] std::vector<srf_viz::core::PoseListLayer::Item> points() const;
  [[nodiscard]] std::vector<srf_viz::core::PolygonLayer::Item> areas() const;

 private:
  srf_viz::core::TopicSlot<srf_engine::msgs::MapMarkers>& slot_;
};

}  // namespace srf_map::viz
