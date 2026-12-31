#pragma once

#include <QObject>
#include <QPointer>

#include <memory>
#include <optional>
#include <vector>

#include "core/floor_maps.hpp"
#include "srf_engine/msgs.hpp"
#include "srf_viz/qt/viz_plugin.hpp"

class QTimer;

namespace srf_map::viz {

class FloorMapBox;

// The map on the floor of the 2D and 3D views, one for all the Apps (web map/FloorMap.ts): a box to choose it, and the map each App uses under its name in the table of Apps
class FloorMapPlugin final : public QObject, public srf_viz::qt::VizPlugin {
  Q_OBJECT

 public:
  FloorMapPlugin();
  ~FloorMapPlugin() override;

  void initialize(srf_viz::qt::VizHost& host) override;
  void shutdown() override;

 private:
  struct State;  // what the Apps say of their maps
  [[nodiscard]] FloorMaps maps() const;
  void refresh();
  void lay(const FloorMaps& maps, const FloorChoice& choice);  // puts it on the floor and says what it is
  void fetch(const FloorMaps::App& owner, const FloorChoice& choice);
  void choose(const FloorChoice& choice);
  void say(const std::string& note, bool common);

  srf_viz::qt::VizHost* host_ = nullptr;
  std::shared_ptr<State> state_;
  QTimer* timer_ = nullptr;
  std::vector<QPointer<FloorMapBox>> boxes_;
  FloorChoice choice_;  // kept while the App that has it is away
  struct Saved {
    FloorChoice choice;
    std::shared_ptr<const srf_engine::msgs::OccupancyGrid> grid;
  };
  std::optional<Saved> saved_;           // the last one that was got
  std::optional<FloorChoice> fetching_;
};

}  // namespace srf_map::viz
