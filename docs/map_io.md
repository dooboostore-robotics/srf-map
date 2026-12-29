English · [한국어](map_io_KO.md)

# map_io — read and write map files (yaml + PGM)

> **Summary**: Reads map files in nav2 `map_server` format (`map.yaml` + 8-bit `map.pgm`) into an `OccupancyGrid` (`load_map`) and writes them back to files (`save_map`). Not a node, just **two functions**.

## When to use

- [map_server](https://github.com/dooboostore-robotics/srf-map/blob/main/docs/map_server.md), [map_saver](https://github.com/dooboostore-robotics/srf-map/blob/main/docs/map_saver.md), and [map_catalog](https://github.com/dooboostore-robotics/srf-map/blob/main/docs/map_catalog.md) use them internally.
- When you want to read or write map files directly in your own nodes, tools, or tests.
- When moving maps from ROS 2 (nav2) to SRF or from SRF to ROS 2 — the format is the same.

## Flow diagram

```mermaid
flowchart LR
    Y["map.yaml<br/>image · resolution · origin<br/>negate · free/occupied_thresh"] --> L[load_map]
    P["map.pgm<br/>(P5, 8-bit)"] --> L
    L --> G["nav_msgs/OccupancyGrid<br/>0 / 100 / -1"]
    G --> S[save_map]
    S --> Y2[path.yaml]
    S --> P2[path.pgm]
```

Pixel ↔ cell value conversion:

```mermaid
flowchart TD
    PX["pixel p (0~255)"] --> O["occupancy = (255 − p)/255<br/>(p/255 if negate=1)"]
    O --> C1{"> occupied_thresh?"}
    C1 -- yes --> W["100 (wall)"]
    C1 -- no --> C2{"< free_thresh?"}
    C2 -- yes --> F["0 (free)"]
    C2 -- no --> U["-1 (unknown)"]
```

## How it works

### `load_map(yaml_path, frame_id = "map", stamp = 0.0)`

1. Reads the yaml with [`srf_engine::yaml`](https://github.com/dooboostore-robotics/srf-engine/blob/main/docs/README.md#srfutil-helpers). Required keys:
   - `image` (string, **path relative to the yaml file**) — required
   - `resolution` (> 0) — required
   - `origin: [x, y, yaw]` (3 numbers) — required
   - `mode` — `trinary` if absent. Anything other than `trinary` is an error
   - `negate` (default 0), `free_thresh` (default 0.196), `occupied_thresh` (default 0.65)
2. Only PGM **P5 with max value 255** is read (`#` comments allowed).
3. Rows are flipped so that the top row of the PGM becomes the largest y of the map (ROS convention: cell index = `y * width + x`, origin at the bottom left).
4. Each pixel is converted to 100 / 0 / −1 as in the diagram above.
5. `info.origin.orientation` holds the yaw from the yaml. `header.frame_id`, `header.stamp`, and `info.map_load_time` come from the arguments.

All errors are thrown as `MapIoError` (file missing, bad format, not a number, …).

`parse_map(yaml, read_image, …)` does the same from the text of `map.yaml`, for a map that is not on this disk: `read_image(name)` gives the bytes of the image that the yaml names. The viewers read maps of other robots with it.

### `save_map(grid, path_without_extension, free_thresh = 0.196, occupied_thresh = 0.65)`

1. Throws `MapIoError` if the size is 0 or the `data` length differs from `width × height`.
2. Creates the parent folder if it doesn't exist.
3. `<path>.pgm`: cell value → pixel
   - −1 → 205 (gray, unknown)
   - `≥ occupied_thresh × 100` → 0 (black, wall)
   - `≤ free_thresh × 100` → 254 (white, free)
   - in between → 205
4. `<path>.yaml`: `image` (file name only), `mode: trinary`, `resolution`, `origin: [x, y, yaw]`, `negate: 0`, `occupied_thresh`, `free_thresh`.
5. Both files are written completely as `<file>.tmp` first and only then renamed. If either cannot be written (the disk is full), the temporary files are removed and `MapIoError` is thrown: a map saved before under the same name stays as it was. `replace_files({{path, content}, …})` does this, also for `markers.yaml`.
6. Returns the path of the yaml written.

## Interface

```cpp
#include <functional>
#include <stdexcept>
#include <string>
#include "srf_engine/msgs.hpp"

namespace srf_map {
class MapIoError : public std::runtime_error { using std::runtime_error::runtime_error; };

srf_engine::msgs::OccupancyGrid load_map(const std::string& yaml_path, const std::string& frame_id = "map", double stamp = 0.0);
srf_engine::msgs::OccupancyGrid parse_map(const std::string& yaml, const std::function<std::string(const std::string& image)>& read_image,
                                          const std::string& frame_id = "map", double stamp = 0.0);
std::string save_map(const srf_engine::msgs::OccupancyGrid& grid, const std::string& path_without_extension,
                     double free_thresh = 0.196, double occupied_thresh = 0.65);
}
```

Example file:

```yaml
image: office.pgm
mode: trinary
resolution: 0.05
origin: [-10.0, -5.0, 0.0]
negate: 0
occupied_thresh: 0.65
free_thresh: 0.196
```

## Example

```cpp
#include "srf_map/map_io.hpp"

try {
  srf_engine::msgs::OccupancyGrid grid = srf_map::load_map("maps/office/map.yaml");
  // ... edit the map ...
  const std::string written = srf_map::save_map(grid, "maps/office_edited/map");
} catch (const srf_map::MapIoError& error) {
  std::fprintf(stderr, "map error: %s\n", error.what());
}
```

## Differences from ROS 2

- Only `mode: trinary` is supported (no `scale` or `raw`).
- No PNG or other image formats; only 8-bit P5 PGM is read and written.
- The map file format itself is the same as nav2, so files are interchangeable as is.

## Caveats and limitations

- The yaml parser is SRF's YAML subset (multi-line strings, anchors, etc. are errors).
- The `origin` yaw is stored in the message, but some consumers inside SRF, such as [cartographer](https://github.com/dooboostore-robotics/srf-cartographer#readme)'s grid conversion, ignore rotation. Use maps without rotation (yaw 0). (The header comment says it is "ignored on read", but the actual code puts the yaw into orientation.)
- On save, every probability between `free_thresh` and `occupied_thresh` becomes "unknown" — the original probability values are not preserved.

## Related docs

- [Architecture](architecture.md) — which node uses which file
- [map_server](https://github.com/dooboostore-robotics/srf-map/blob/main/docs/map_server.md) · [map_saver](https://github.com/dooboostore-robotics/srf-map/blob/main/docs/map_saver.md) · [map_catalog](https://github.com/dooboostore-robotics/srf-map/blob/main/docs/map_catalog.md)

## Source locations

- [`include/srf_map/map_io.hpp`](../include/srf_map/map_io.hpp)
- [`src/map_io.cpp`](../src/map_io.cpp)
- Tests: [`tests/test_map_io.cpp`](../tests/test_map_io.cpp)
