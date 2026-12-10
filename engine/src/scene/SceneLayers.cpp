#include "hyko/Scene.h"

#include "hyko/ActionMap.h"
#include "hyko/AudioEngine.h"
#include "hyko/EventBus.h"
#include "hyko/Events.h"
#include "hyko/Font.h"
#include "hyko/Camera.h"
#include "hyko/Frustum.h"
#include "hyko/Mesh.h"
#include "hyko/PhysicsWorld3D.h"
#include "hyko/Renderer2D.h"
#include "hyko/Renderer3D.h"
#include "hyko/ResourceManager.h"
#include "hyko/Shader.h"
#include "hyko/Shading.h"
#include "hyko/Sound.h"
#include "hyko/SpriteAsset.h"

#include "scene/SceneDetail.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/mat3x3.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <random>
#include <span>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace hyko {
void Scene::SetLayers(std::vector<SortingLayer> layers) {
    std::vector<SortingLayer> unique;
    for (SortingLayer& layer : layers) {
        if (layer.name.empty() || LayerByName(unique, layer.name) >= 0) {
            continue;
        }
        unique.push_back(std::move(layer));
    }
    if (unique.empty()) {
        unique.push_back(SortingLayer{"Default"});
    }
    m_Layers = std::move(unique);
}

bool Scene::AddLayer(const std::string& name) {
    if (name.empty() || LayerByName(m_Layers, name) >= 0) {
        return false;
    }
    m_Layers.push_back(SortingLayer{name, false});
    return true;
}

bool Scene::RenameLayer(const std::string& from, const std::string& to) {
    const int index = LayerByName(m_Layers, from);
    if (index < 0 || to.empty()) {
        return false;
    }
    if (to != from && LayerByName(m_Layers, to) >= 0) {
        return false;
    }
    m_Layers[static_cast<std::size_t>(index)].name = to;
    for (Entity& entity : m_Entities) {
        if (entity.sprite && entity.sprite->sortingLayer == from) {
            entity.sprite->sortingLayer = to;
        }
        if (entity.shape && entity.shape->sortingLayer == from) {
            entity.shape->sortingLayer = to;
        }
        if (entity.tilemap && entity.tilemap->sortingLayer == from) {
            entity.tilemap->sortingLayer = to;
        }
        if (entity.particles && entity.particles->sortingLayer == from) {
            entity.particles->sortingLayer = to;
        }
        if (entity.text && entity.text->sortingLayer == from) {
            entity.text->sortingLayer = to;
        }
    }
    return true;
}

bool Scene::RemoveLayer(const std::string& name) {
    if (name == "Default" || m_Layers.size() <= 1 || LayerInUse(name)) {
        return false;
    }
    const int index = LayerByName(m_Layers, name);
    if (index < 0) {
        return false;
    }
    m_Layers.erase(m_Layers.begin() + index);
    return true;
}

bool Scene::MoveLayer(int fromIndex, int toIndex) {
    if (fromIndex < 0 || toIndex < 0 || fromIndex >= static_cast<int>(m_Layers.size()) ||
        toIndex >= static_cast<int>(m_Layers.size()) || fromIndex == toIndex) {
        return false;
    }
    SortingLayer layer = std::move(m_Layers[static_cast<std::size_t>(fromIndex)]);
    m_Layers.erase(m_Layers.begin() + fromIndex);
    m_Layers.insert(m_Layers.begin() + toIndex, std::move(layer));
    return true;
}

bool Scene::SetLayerYSort(const std::string& name, bool ySort) {
    const int index = LayerByName(m_Layers, name);
    if (index < 0) {
        return false;
    }
    m_Layers[static_cast<std::size_t>(index)].ySort = ySort;
    return true;
}

bool Scene::LayerYSort(const std::string& name) const {
    const int index = LayerByName(m_Layers, name);
    if (index < 0) {
        return false;
    }
    return m_Layers[static_cast<std::size_t>(index)].ySort;
}

int Scene::LayerIndex(const std::string& name) const {
    const int index = LayerByName(m_Layers, name);
    return index < 0 ? 0 : index;
}

bool Scene::LayerInUse(const std::string& name) const {
    for (const Entity& entity : m_Entities) {
        if (entity.sprite && entity.sprite->sortingLayer == name) {
            return true;
        }
        if (entity.shape && entity.shape->sortingLayer == name) {
            return true;
        }
        if (entity.tilemap && entity.tilemap->sortingLayer == name) {
            return true;
        }
        if (entity.particles && entity.particles->sortingLayer == name) {
            return true;
        }
        if (entity.text && entity.text->sortingLayer == name) {
            return true;
        }
    }
    return false;
}
}  // namespace hyko
