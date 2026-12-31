#pragma once

#include <QFrame>

#include <vector>

#include "core/floor_maps.hpp"

class QComboBox;
class QLabel;

namespace srf_map::viz {

// The box at the bottom right of the 2D and 3D views that chooses the map on the floor (web <srf-map-floor-map>)
class FloorMapBox final : public QFrame {
  Q_OBJECT

 public:
  explicit FloorMapBox(QWidget* parent = nullptr);

  void show_choices(const std::vector<FloorMaps::Group>& groups, const FloorChoice& now);  // the list stays as it is while nothing of it changed
  void show_note(const QString& note, bool common);  // common: several Apps have the chosen map

 signals:
  void chosen(const srf_map::viz::FloorChoice& choice);

 private:
  QComboBox* list_ = nullptr;
  QLabel* note_ = nullptr;
  std::vector<FloorChoice> choices_;  // of each line of the list. The titles of the groups cannot be chosen
  QString shown_;
};

}  // namespace srf_map::viz
