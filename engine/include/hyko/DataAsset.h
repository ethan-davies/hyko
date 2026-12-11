#pragma once

#include "hyko/Components.h"

#include <filesystem>
#include <string>
#include <vector>

namespace hyko {

struct DataAssetDocument {
    int version = 1;
    std::string type;
    std::vector<ScriptField> fields;
};

bool LoadDataAssetFile(const std::filesystem::path& path, DataAssetDocument& out);
bool SaveDataAssetFile(const std::filesystem::path& path, const DataAssetDocument& doc);

}  // namespace hyko
