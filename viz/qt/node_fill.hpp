#pragma once

#include <QObject>
#include <QString>

#include <functional>
#include <map>
#include <string>
#include <vector>

#include "srf_engine/net/app_filter.hpp"
#include "srf_viz/core/fill_choice.hpp"

namespace srf_viz::qt {
class FillBox;
class VizModel;
}  // namespace srf_viz::qt

namespace srf_map::viz {

// The box that shows and changes fill_holes of a node (the reconstruction · the splats). The value is read from the node of the ★ reference (another screen may change it, a node may join late), a change goes to
// all the targets. No node, no box
class NodeFill final : public QObject {
  Q_OBJECT

 public:
  // node() = its name, late() = it is known to be there (only its answer is late)
  NodeFill(srf_viz::qt::VizModel& model, const QString& label, const QString& help, std::function<std::string()> node, std::function<bool()> late, QObject* parent = nullptr);

  [[nodiscard]] srf_viz::qt::FillBox* box() const { return box_; }
  void restart();  // another App is the reference
  void forget();   // another node
  void read();

 private:
  void show();
  void pick(std::string value);
  void send(const std::string& value, std::vector<srf_engine::net::AppFilter> filters);

  srf_viz::qt::VizModel& model_;
  std::function<std::string()> node_;
  std::function<bool()> late_;
  std::map<std::string, srf_viz::core::FillChoice> by_app_;  // by its name: what was chosen stays when the App starts again with a new id
  srf_viz::core::FillChoice* now_ = &by_app_[""];
  QString error_;  // why the node refused
  int turn_ = 0;   // a late answer does not cover a newer value
  srf_viz::qt::FillBox* box_;
};

}  // namespace srf_map::viz
