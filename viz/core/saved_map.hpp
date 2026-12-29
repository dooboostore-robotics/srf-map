#pragma once

#include <string>

#include "srf_engine/msgs.hpp"
#include "srf_engine/net/app_filter.hpp"

namespace srf_engine {
class Context;
}

namespace srf_map::viz {

// A saved map of an App, read from its files (map_catalog/get_map_file). Throws the reason. Not for the screen thread
srf_engine::msgs::OccupancyGrid saved_map(srf_engine::Context& context, const srf_engine::net::AppFilter& from, const std::string& name);

}  // namespace srf_map::viz
