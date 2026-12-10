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
bool PackTilesetImage(
    const std::filesystem::path& source,
    int tileWidth,
    int tileHeight,
    int columns,
    int rows,
    int margin,
    int spacing,
    const std::filesystem::path& destination,
    std::string& error) {
    if (tileWidth <= 0 || tileHeight <= 0 || columns <= 0 || rows <= 0) {
        error = "Tileset grid is invalid";
        return false;
    }
    int imageWidth = 0;
    int imageHeight = 0;
    int channels = 0;
    unsigned char* pixels = stbi_load(source.string().c_str(), &imageWidth, &imageHeight, &channels, 4);
    if (pixels == nullptr) {
        error = "Could not read " + source.generic_string();
        return false;
    }
    const int strideX = tileWidth + std::max(spacing, 0);
    const int strideY = tileHeight + std::max(spacing, 0);
    const int packedWidth = columns * tileWidth;
    const int packedHeight = rows * tileHeight;
    std::vector<unsigned char> packed(static_cast<std::size_t>(packedWidth * packedHeight * 4), 0);
    for (int row = 0; row < rows; ++row) {
        for (int column = 0; column < columns; ++column) {
            const int sourceX = margin + column * strideX;
            const int sourceY = margin + row * strideY;
            for (int y = 0; y < tileHeight; ++y) {
                if (sourceY + y < 0 || sourceY + y >= imageHeight) {
                    continue;
                }
                for (int x = 0; x < tileWidth; ++x) {
                    if (sourceX + x < 0 || sourceX + x >= imageWidth) {
                        continue;
                    }
                    const std::size_t from = static_cast<std::size_t>(((sourceY + y) * imageWidth + (sourceX + x)) * 4);
                    const std::size_t to = static_cast<std::size_t>(((row * tileHeight + y) * packedWidth + (column * tileWidth + x)) * 4);
                    std::memcpy(packed.data() + to, pixels + from, 4);
                }
            }
        }
    }
    stbi_image_free(pixels);
    std::error_code failure;
    if (destination.has_parent_path()) {
        std::filesystem::create_directories(destination.parent_path(), failure);
    }
    if (failure || stbi_write_png(destination.string().c_str(), packedWidth, packedHeight, 4, packed.data(), packedWidth * 4) == 0) {
        error = "Could not write " + destination.generic_string();
        return false;
    }
    return true;
}
}  // namespace hyko
