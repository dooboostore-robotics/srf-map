#include "core/saved_map.hpp"

#include <stdexcept>

#include "srf_engine/context.hpp"
#include "srf_engine/util/i18n/text.hpp"
#include "srf_map/map_io.hpp"
#include "srf_map/map_srv.hpp"

namespace srf_map::viz {

srf_engine::msgs::OccupancyGrid saved_map(srf_engine::Context& context, const srf_engine::net::AppFilter& from, const std::string& name) {
  const auto read = [&](const std::string& file) {
    const auto got = context.services().call<GetMapFileRequest, GetMapFileResponse>("map_catalog/get_map_file", {name, file}, from);
    if (!got.result) throw std::runtime_error(file + ": " + srf_engine::i18n::received(got.message));
    return std::string(got.data.begin(), got.data.end());
  };
  return parse_map(read("map.yaml"), [&](const std::string&) { return read("map.pgm"); });
}

}  // namespace srf_map::viz
