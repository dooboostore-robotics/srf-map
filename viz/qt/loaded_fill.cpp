#include "loaded_fill.hpp"

#include <QSettings>

#include <utility>

#include "app_surface_view.hpp"
#include "core/map3d_topics.hpp"
#include "srf_viz/core/i18n.hpp"
#include "srf_viz/qt/fill_box.hpp"

namespace srf_map::viz {

namespace {
QString key_of(const std::string& app) { return "map_surface/fill/" + QString::fromStdString(app); }
}  // namespace

LoadedFill::LoadedFill(QObject* parent)
    : QObject(parent), box_(new srf_viz::qt::FillBox(srf_viz::i18n::tr_later("srf-map.map_surface.fill_holes_of_the_loaded"), kLoadedFillHelp, [this](std::string value) {
        QSettings("srf", "viz").setValue(key_of(app_), QString::fromStdString(value));
        values_[app_] = std::move(value);
      })) {
  choice_.full = false;
  box_->hide();
}

const std::string& LoadedFill::value(const std::string& app) {
  const auto [found, fresh] = values_.try_emplace(app);
  if (std::string error; fresh) found->second = srf_viz::core::fill_diameter(QSettings("srf", "viz").value(key_of(app)).toString().toStdString(), error).value_or("none");
  return found->second;
}

double LoadedFill::diameter(const std::string& app) { return QString::fromStdString(value(app)).toDouble(); }  // "none" → 0

void LoadedFill::show(const std::string& app, const AppSurfaceView& view) {
  if (std::exchange(app_, app) != app) box_->reset();
  choice_.value = value(app);
  const bool faces = view.surface().has_loaded_faces();
  box_->setVisible(faces || view.surface().saved_faces() == true);
  const QString note = !faces || diameter(app) <= 0.0 ? QString()
                       : view.filled()                ? QString::fromStdString(srf_viz::i18n::text("srf-map.map_surface.filled_2", std::to_string(*view.filled()).c_str()))
                                                      : QObject::tr("srf-map.map_surface.filling");
  box_->render(choice_, note);
}

}  // namespace srf_map::viz
