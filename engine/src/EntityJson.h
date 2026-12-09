#pragma once

#include "hyko/SceneSerializer.h"

#include <nlohmann/json.hpp>

namespace hyko {

nlohmann::json WriteEntity(const Entity& entity, const SceneAssetLookup& assets);
bool ReadEntity(const nlohmann::json& node, const SceneAssetLookup& assets, int version, Entity& entity);

}  // namespace hyko
