#pragma once

namespace srf_map {

// Registers the wire codecs of the map services (LoadMap / SaveMap / DeleteMap …) and of the map_merge action (srf_map/map_srv.hpp) with the engine's
// peer network. Without them these calls stay local to one process. Idempotent and thread-safe.
// MapServerNode, MapSaverNode and MapCatalogNode call it themselves; call it too from code that only sends these calls
// to another process (e.g. a viewer). srf_nav::register_codecs() calls it as well.
void register_codecs();

}  // namespace srf_map
