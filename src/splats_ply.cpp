#include "srf_map/splats_ply.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace srf_map {

std::optional<SplatsHeader> read_splats_header(const std::string& path) {
  using srf_engine::msgs::PointField;
  std::error_code error;
  const auto size = std::filesystem::file_size(path, error);
  std::ifstream in(path, std::ios::binary);
  std::string line;
  if (error || !in || !std::getline(in, line) || line != "ply") return std::nullopt;
  SplatsHeader header;
  bool little = false, vertices = false;
  for (int lines = 0; std::getline(in, line) && lines < 200; ++lines) {
    std::istringstream words(line);
    std::string word, type, name;
    words >> word;
    if (word == "end_header") {
      const auto has = [&](const std::string& want) { return std::any_of(header.fields.begin(), header.fields.end(), [&](const PointField& f) { return f.name == want; }); };
      for (const char* want : {"x", "y", "z", "f_dc_0", "f_dc_1", "f_dc_2", "opacity", "scale_0", "scale_1", "scale_2", "rot_0", "rot_1", "rot_2", "rot_3"})
        if (!has(want)) return std::nullopt;
      header.begin = static_cast<std::size_t>(in.tellg());
      if (!little || header.count == 0 || header.count > (size - header.begin) / header.step) return std::nullopt;
      return header;
    }
    if (word == "format") {
      words >> type;
      little = type == "binary_little_endian";
    } else if (word == "element") {
      words >> name;
      if (name != "vertex" && !vertices) return std::nullopt;  // 스플랫보다 앞에 다른 것이 있다
      if (vertices) break;                                     // 스플랫 뒤에 다른 것이 있다 (면이 든 surface.ply 따위)
      vertices = true;
      if (!(words >> header.count)) return std::nullopt;
    } else if (word == "property") {
      words >> type >> name;
      if (!vertices || (type != "float" && type != "float32")) return std::nullopt;
      header.fields.push_back({name, header.step, PointField::FLOAT32, 1});
      header.step += 4;
    }
  }
  return std::nullopt;
}

}  // namespace srf_map
