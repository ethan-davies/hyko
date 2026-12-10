#include "hyko/MapImport.h"

#include "map/MapImportDetail.h"

#include "stb_image.h"
#include "stb_image_write.h"

#include <nlohmann/json.hpp>
#include <zlib.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <utility>

namespace hyko {
ImportedMap ImportMap(const std::filesystem::path& path) {
    ImportedMap map;
    map.name = path.stem().string();
    std::string error;
    const std::string text = ReadFile(path, error);
    if (!error.empty()) {
        map.warnings.push_back(error);
        return map;
    }
    const std::string extension = ExtensionOf(path);
    try {
        if (extension == ".ldtk") {
            return ImportLdtk(json::parse(text), path);
        }
        if (extension == ".tmx") {
            return ImportTmx(text, path);
        }
        if (extension == ".tmj" || extension == ".json") {
            return ImportTiledJson(json::parse(text), path);
        }
    } catch (const json::exception&) {
        map.warnings.push_back("Map JSON could not be parsed");
        return map;
    }
    map.warnings.push_back("Unsupported map file " + path.filename().string());
    return map;
}
}  // namespace hyko
