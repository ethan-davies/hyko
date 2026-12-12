#include "hyko/ScriptRuntime.h"

#include "script/ScriptRuntimeImpl.h"

#include "hyko/ActionMap.h"
#include "hyko/AudioEngine.h"
#include "hyko/DataAsset.h"
#include "hyko/Log.h"
#include "hyko/SceneSerializer.h"
#include "hyko/PhysicsWorld.h"
#include "hyko/PhysicsWorld3D.h"
#include "hyko/Progress.h"
#include "hyko/ResourceManager.h"
#include "hyko/Sound.h"

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cstring>
#include <unordered_set>
#include <utility>

namespace hyko {
int ScriptRuntime::Impl::LoadScene(const char* id) {
    if (!playing || services.scene == nullptr || id == nullptr || id[0] == '\0') {
        return 0;
    }
    pendingSceneSwitches.push_back(PendingSceneOp{PendingSceneOp::Kind::Replace, id});
    return 1;
}

int ScriptRuntime::Impl::LoadSceneAdditive(const char* id) {
    if (!playing || services.scene == nullptr || id == nullptr || id[0] == '\0') {
        return 0;
    }
    pendingSceneSwitches.push_back(PendingSceneOp{PendingSceneOp::Kind::Additive, id});
    return 1;
}

int ScriptRuntime::Impl::UnloadScene(const char* id) {
    if (!playing || services.scene == nullptr || id == nullptr || id[0] == '\0') {
        return 0;
    }
    pendingSceneSwitches.push_back(PendingSceneOp{PendingSceneOp::Kind::Unload, id});
    return 1;
}

int ScriptRuntime::Impl::LoadedSceneCount() const {
    if (services.scene == nullptr) {
        return 0;
    }
    return static_cast<int>(services.scene->LoadedScenes().size());
}

const char* ScriptRuntime::Impl::LoadedSceneAt(int index) {
    scratch.clear();
    if (services.scene != nullptr && index >= 0) {
        const auto& scenes = services.scene->LoadedScenes();
        const auto idx = static_cast<std::size_t>(index);
        if (idx < scenes.size()) {
            scratch = scenes[idx].id;
        }
    }
    return scratch.c_str();
}

int ScriptRuntime::Impl::IsSceneLoaded(const char* id) const {
    if (services.scene == nullptr || id == nullptr || id[0] == '\0') {
        return 0;
    }
    return services.scene->IsSceneLoaded(id) ? 1 : 0;
}

void ScriptRuntime::Impl::DontDestroy(EntityId id) {
    if (!playing || services.scene == nullptr || id == kNullEntity) {
        return;
    }
    (void)services.scene->SetPersistent(id, true);
}

int ScriptRuntime::Impl::IsPersistent(EntityId id) const {
    if (services.scene == nullptr || id == kNullEntity) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    return entity != nullptr && entity->persistent ? 1 : 0;
}

int ScriptRuntime::Impl::LoadDataAsset(
    const char* id,
    const char* expectedType,
    void* object,
    const HykoFieldDesc* fields,
    int fieldCount) {
    if (id == nullptr || id[0] == '\0' || object == nullptr) {
        return 0;
    }
    const std::filesystem::path resolved = ResolveAssetPath(id);
    DataAssetDocument doc;
    if (!LoadDataAssetFile(resolved, doc)) {
        return 0;
    }
    if (expectedType != nullptr && expectedType[0] != '\0' && doc.type != expectedType) {
        return 0;
    }
    if (fields != nullptr && fieldCount > 0) {
        for (int i = 0; i < fieldCount; ++i) {
            const HykoFieldDesc& desc = fields[i];
            if (desc.name == nullptr || desc.set == nullptr) {
                continue;
            }
            for (const ScriptField& stored : doc.fields) {
                if (stored.name == desc.name && static_cast<int>(stored.type) == desc.type) {
                    const HykoValue value = ToValue(stored);
                    desc.set(object, &value);
                    break;
                }
            }
        }
    }
    return 1;
}

SceneAssetLookup ScriptRuntime::Impl::MakeLookup(bool includeAudioAndPaths) const {
    SceneAssetLookup assets;
    if (services.spriteFromId) {
        assets.spriteFromId = services.spriteFromId;
    }
    if (services.meshFromId) {
        assets.meshFromId = services.meshFromId;
    }
    if (services.textureFromId) {
        assets.textureFromId = services.textureFromId;
    }
    if (services.shaderFromPaths) {
        assets.shaderFromPaths = services.shaderFromPaths;
    }
    if (includeAudioAndPaths) {
        if (services.soundFromId) {
            assets.soundFromId = services.soundFromId;
        }
        if (services.fontFromId) {
            assets.fontFromId = services.fontFromId;
        }
        if (services.pathFromId) {
            assets.pathFromId = services.pathFromId;
        }
    }
    return assets;
}

bool ScriptRuntime::Impl::InstallIncoming(
    const std::filesystem::path& path,
    const SceneAssetLookup& assets,
    glm::vec4& clearColor) {
    if (services.scene == nullptr || path.empty()) {
        return false;
    }
    Scene incoming;
    glm::vec4 incomingClearColor = clearColor;
    if (!hyko::LoadScene(incoming, path, assets, incomingClearColor)) {
        return false;
    }
    services.scene->ReplaceKeepingPersistent(std::move(incoming));
    clearColor = incomingClearColor;
    debugOverlay.Clear();
    if (!instances.empty()) {
        std::vector<LiveInstance> doomed;
        std::vector<EntityId> removedEntities;
        doomed.reserve(instances.size());
        for (auto it = instances.begin(); it != instances.end();) {
            EntityId entity = it->entity;
            const Entity* sceneEntity = services.scene->Find(entity);
            const bool alive = sceneEntity != nullptr && FindScript(*sceneEntity, it->behavior) != nullptr;
            if (alive) {
                ++it;
                continue;
            }
            removedEntities.push_back(entity);
            doomed.push_back(*it);
            it = instances.erase(it);
        }
        for (EntityId entity : removedEntities) {
            ForgetOverlaps(entity);
            if (services.physics != nullptr) {
                services.physics->Forget(entity);
            }
            if (services.physics3D != nullptr) {
                services.physics3D->Forget(entity);
            }
        }
        if (!doomed.empty()) {
            Release(std::move(doomed), true);
        }
    }
    CreateMissing();
    Flush();
    return true;
}

std::size_t ScriptRuntime::Impl::ApplySceneSwitches(std::size_t maxLoads, glm::vec4& clearColor) {
    if (!playing || services.scene == nullptr || pendingSceneSwitches.empty()) {
        return 0;
    }

    std::size_t applied = 0;
    maxLoads = std::max<std::size_t>(1, maxLoads);
    const SceneAssetLookup assets = MakeLookup(false);

    while (applied < maxLoads && !pendingSceneSwitches.empty()) {
        const PendingSceneOp op = std::move(pendingSceneSwitches.front());
        pendingSceneSwitches.erase(pendingSceneSwitches.begin());
        if (op.id.empty()) {
            continue;
        }
        if (op.kind == PendingSceneOp::Kind::Replace) {
            if (!services.resolve) {
                continue;
            }
            if (InstallIncoming(services.resolve(op.id), assets, clearColor)) {
                ++applied;
            }
        } else if (op.kind == PendingSceneOp::Kind::Additive) {
            if (!services.resolve) {
                continue;
            }
            const std::filesystem::path path = services.resolve(op.id);
            Scene incoming;
            glm::vec4 incomingClear = clearColor;
            if (!path.empty() && hyko::LoadScene(incoming, path, assets, incomingClear)) {
                const std::string displayName = path.stem().string();
                if (services.scene->LoadAdditive(std::move(incoming), op.id, displayName, path)) {
                    CreateMissing();
                    Flush();
                    ++applied;
                }
            }
        } else if (op.kind == PendingSceneOp::Kind::Unload) {
            if (services.scene->UnloadScene(op.id)) {
                if (!instances.empty()) {
                    std::vector<LiveInstance> doomed;
                    std::vector<EntityId> removedEntities;
                    for (auto it = instances.begin(); it != instances.end();) {
                        const Entity* sceneEntity = services.scene->Find(it->entity);
                        if (sceneEntity != nullptr && FindScript(*sceneEntity, it->behavior) != nullptr) {
                            ++it;
                            continue;
                        }
                        removedEntities.push_back(it->entity);
                        doomed.push_back(*it);
                        it = instances.erase(it);
                    }
                    for (EntityId entity : removedEntities) {
                        ForgetOverlaps(entity);
                        if (services.physics != nullptr) {
                            services.physics->Forget(entity);
                        }
                        if (services.physics3D != nullptr) {
                            services.physics3D->Forget(entity);
                        }
                    }
                    if (!doomed.empty()) {
                        Release(std::move(doomed), true);
                    }
                }
                Flush();
                ++applied;
            }
        }
    }

    return applied;
}


EntityId ScriptRuntime::Impl::CreateEntity(const char* name, EntityId parent) {
    if (services.scene == nullptr) {
        return kNullEntity;
    }
    return services.scene->CreateEntity(name != nullptr ? name : "", parent);
}

void ScriptRuntime::Impl::DestroyEntity(EntityId id) {
    if (depth > 0) {
        if (!Pending(id)) {
            pendingDestroy.push_back(id);
        }
        return;
    }
    DestroyNow(id);
}

EntityId ScriptRuntime::Impl::FindEntity(const char* name) {
    if (services.scene == nullptr || name == nullptr || name[0] == '\0') {
        return kNullEntity;
    }
    const std::string_view wanted(name);
    for (const Entity& entity : services.scene->Entities()) {
        if (entity.name == wanted) {
            return entity.id;
        }
    }
    return kNullEntity;
}

const char* ScriptRuntime::Impl::EntityName(EntityId id) {
    scratch.clear();
    if (services.scene != nullptr) {
        const Entity* entity = services.scene->Find(id);
        if (entity != nullptr) {
            scratch = entity->name;
        }
    }
    return scratch.c_str();
}

void ScriptRuntime::Impl::SetEntityName(EntityId id, const char* name) {
    if (services.scene != nullptr && name != nullptr) {
        services.scene->Rename(id, name);
    }
}

int ScriptRuntime::Impl::GetPosition(EntityId id, HykoVec2* out) {
    if (out == nullptr || services.scene == nullptr) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    if (entity == nullptr || !entity->transform) {
        return 0;
    }
    out->x = entity->transform->position.x;
    out->y = entity->transform->position.y;
    return 1;
}

void ScriptRuntime::Impl::SetPosition(EntityId id, const HykoVec2* value) {
    if (value == nullptr || services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->transform) {
        entity->transform->position.x = value->x;
        entity->transform->position.y = value->y;
        TouchBodies(id);
    }
}

int ScriptRuntime::Impl::GetRotation(EntityId id, float* out) {
    if (out == nullptr || services.scene == nullptr) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    if (entity == nullptr || !entity->transform) {
        return 0;
    }
    *out = entity->transform->ZRadians();
    return 1;
}

void ScriptRuntime::Impl::SetRotation(EntityId id, float radians) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->transform) {
        entity->transform->rotation = glm::angleAxis(radians, glm::vec3(0.0f, 0.0f, 1.0f));
        TouchBodies(id);
    }
}

int ScriptRuntime::Impl::GetScale(EntityId id, HykoVec2* out) {
    if (out == nullptr || services.scene == nullptr) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    if (entity == nullptr || !entity->transform) {
        return 0;
    }
    out->x = entity->transform->scale.x;
    out->y = entity->transform->scale.y;
    return 1;
}

void ScriptRuntime::Impl::SetScale(EntityId id, const HykoVec2* value) {
    if (value == nullptr || services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->transform) {
        entity->transform->scale.x = value->x;
        entity->transform->scale.y = value->y;
    }
}

int ScriptRuntime::Impl::GetWorldPosition(EntityId id, HykoVec2* out) {
    if (out == nullptr || services.scene == nullptr) {
        return 0;
    }
    if (services.scene->Find(id) == nullptr) {
        return 0;
    }
    const Scene::WorldTransform world = services.scene->GetWorldTransform(id);
    out->x = world.position.x;
    out->y = world.position.y;
    return 1;
}

int ScriptRuntime::Impl::GetPosition3D(EntityId id, HykoVec3* out) const {
    if (out == nullptr || services.scene == nullptr) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    if (entity == nullptr || !entity->transform) {
        return 0;
    }
    out->x = entity->transform->position.x;
    out->y = entity->transform->position.y;
    out->z = entity->transform->position.z;
    return 1;
}

void ScriptRuntime::Impl::SetPosition3D(EntityId id, const HykoVec3* value) {
    if (value == nullptr || services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->transform) {
        entity->transform->position = glm::vec3(value->x, value->y, value->z);
        TouchBodies(id);
    }
}

int ScriptRuntime::Impl::GetRotation3D(EntityId id, HykoQuat* out) const {
    if (out == nullptr || services.scene == nullptr) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    if (entity == nullptr || !entity->transform) {
        return 0;
    }
    out->w = entity->transform->rotation.w;
    out->x = entity->transform->rotation.x;
    out->y = entity->transform->rotation.y;
    out->z = entity->transform->rotation.z;
    return 1;
}

void ScriptRuntime::Impl::SetRotation3D(EntityId id, const HykoQuat* value) {
    if (value == nullptr || services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->transform) {
        const glm::quat q(value->w, value->x, value->y, value->z);
        const float lenSq = glm::dot(q, q);
        entity->transform->rotation = lenSq > 1e-12f ? glm::normalize(q) : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        TouchBodies(id);
    }
}

int ScriptRuntime::Impl::GetScale3D(EntityId id, HykoVec3* out) const {
    if (out == nullptr || services.scene == nullptr) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    if (entity == nullptr || !entity->transform) {
        return 0;
    }
    out->x = entity->transform->scale.x;
    out->y = entity->transform->scale.y;
    out->z = entity->transform->scale.z;
    return 1;
}

void ScriptRuntime::Impl::SetScale3D(EntityId id, const HykoVec3* value) {
    if (value == nullptr || services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->transform) {
        entity->transform->scale = glm::vec3(value->x, value->y, value->z);
    }
}

int ScriptRuntime::Impl::GetWorldPosition3D(EntityId id, HykoVec3* out) const {
    if (out == nullptr || services.scene == nullptr || services.scene->Find(id) == nullptr) {
        return 0;
    }
    const Scene::WorldTransform world = services.scene->GetWorldTransform(id);
    out->x = world.position.x;
    out->y = world.position.y;
    out->z = world.position.z;
    return 1;
}

int ScriptRuntime::Impl::GetWorldRotation3D(EntityId id, HykoQuat* out) const {
    if (out == nullptr || services.scene == nullptr || services.scene->Find(id) == nullptr) {
        return 0;
    }
    const Scene::WorldTransform world = services.scene->GetWorldTransform(id);
    out->w = world.rotation.w;
    out->x = world.rotation.x;
    out->y = world.rotation.y;
    out->z = world.rotation.z;
    return 1;
}

int ScriptRuntime::Impl::GetWorldScale3D(EntityId id, HykoVec3* out) const {
    if (out == nullptr || services.scene == nullptr || services.scene->Find(id) == nullptr) {
        return 0;
    }
    const Scene::WorldTransform world = services.scene->GetWorldTransform(id);
    out->x = world.scale.x;
    out->y = world.scale.y;
    out->z = world.scale.z;
    return 1;
}

const char* ScriptRuntime::Impl::SpritePath(EntityId id) {
    scratch.clear();
    if (services.scene != nullptr) {
        const Entity* entity = services.scene->Find(id);
        if (entity != nullptr && entity->sprite) {
            scratch = entity->sprite->spritePath;
        }
    }
    return scratch.c_str();
}

void ScriptRuntime::Impl::SetSpritePath(EntityId id, const char* path) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity == nullptr) {
        return;
    }
    const std::string text = path != nullptr ? path : "";
    if (!entity->sprite && text.empty()) {
        return;
    }
    if (!entity->sprite) {
        services.scene->AddComponent(id, ComponentType::Sprite);
        entity = services.scene->Find(id);
        if (entity == nullptr || !entity->sprite) {
            return;
        }
    }
    entity->sprite->spritePath = text;
    entity->sprite->asset = {};
    if (!text.empty() && services.spriteFromId) {
        entity->sprite->asset = services.spriteFromId(text);
    }
}

int ScriptRuntime::Impl::ActionHeld(const char* name) const {
    if (services.actions == nullptr || name == nullptr) {
        return 0;
    }
    return services.actions->IsActionHeld(name) ? 1 : 0;
}

int ScriptRuntime::Impl::ActionPressed(const char* name) const {
    if (services.actions == nullptr || name == nullptr) {
        return 0;
    }
    return services.actions->IsActionPressed(name) ? 1 : 0;
}

int ScriptRuntime::Impl::ActionReleased(const char* name) const {
    if (services.actions == nullptr || name == nullptr) {
        return 0;
    }
    return services.actions->IsActionReleased(name) ? 1 : 0;
}

float ScriptRuntime::Impl::ActionValue(const char* name) const {
    if (services.actions == nullptr || name == nullptr) {
        return 0.0f;
    }
    return services.actions->ActionValue(name);
}

int ScriptRuntime::Impl::ClearActionBindings(const char* name) {
    if (services.actions == nullptr || name == nullptr || name[0] == '\0') {
        return 0;
    }
    return services.actions->ClearBindings(name) ? 1 : 0;
}

int ScriptRuntime::Impl::BindActionKey(const char* name, int key, float scale) {
    if (services.actions == nullptr || name == nullptr || name[0] == '\0') {
        return 0;
    }
    bool exists = false;
    for (const ActionMap::Action& action : services.actions->Actions()) {
        if (action.name == name) {
            exists = true;
            break;
        }
    }
    if (!exists && !services.actions->AddAction(name)) {
        return 0;
    }
    ActionMap::Binding binding;
    binding.control = ActionMap::Control::Key;
    binding.code = key;
    binding.scale = scale;
    return services.actions->AddBinding(name, binding) ? 1 : 0;
}

int ScriptRuntime::Impl::BindActionPadButton(const char* name, int button, int padSlot, float scale) {
    if (services.actions == nullptr || name == nullptr || name[0] == '\0') {
        return 0;
    }
    bool exists = false;
    for (const ActionMap::Action& action : services.actions->Actions()) {
        if (action.name == name) {
            exists = true;
            break;
        }
    }
    if (!exists && !services.actions->AddAction(name)) {
        return 0;
    }
    ActionMap::Binding binding;
    binding.control = ActionMap::Control::PadButton;
    binding.code = button;
    binding.padSlot = padSlot;
    binding.scale = scale;
    return services.actions->AddBinding(name, binding) ? 1 : 0;
}

int ScriptRuntime::Impl::BindActionPadAxis(
    const char* name,
    int axis,
    int padSlot,
    float scale,
    float deadzone) {
    if (services.actions == nullptr || name == nullptr || name[0] == '\0') {
        return 0;
    }
    bool exists = false;
    for (const ActionMap::Action& action : services.actions->Actions()) {
        if (action.name == name) {
            exists = true;
            break;
        }
    }
    if (!exists && !services.actions->AddAction(name)) {
        return 0;
    }
    ActionMap::Binding binding;
    binding.control = ActionMap::Control::PadAxis;
    binding.code = axis;
    binding.padSlot = padSlot;
    binding.scale = scale;
    binding.deadzone = deadzone;
    return services.actions->AddBinding(name, binding) ? 1 : 0;
}

int ScriptRuntime::Impl::SaveInputOverrides() {
    if (services.actions == nullptr || !services.inputOverridesPath) {
        return 0;
    }
    const std::filesystem::path path = services.inputOverridesPath();
    if (path.empty()) {
        return 0;
    }
    std::error_code error;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), error);
        if (error) {
            return 0;
        }
    }
    return services.actions->SaveOverrides(path) ? 1 : 0;
}

int ScriptRuntime::Impl::LoadInputOverrides() {
    if (services.actions == nullptr || !services.inputOverridesPath) {
        return 0;
    }
    const std::filesystem::path path = services.inputOverridesPath();
    if (path.empty()) {
        return 0;
    }
    std::error_code error;
    if (!std::filesystem::is_regular_file(path, error) || error) {
        return 0;
    }
    return services.actions->LoadOverrides(path) ? 1 : 0;
}

void ScriptRuntime::Impl::BeginRebind(const char* name) {
    if (name == nullptr || name[0] == '\0' || services.input == nullptr) {
        rebindListening = false;
        rebindAction.clear();
        return;
    }
    rebindAction = name;
    rebindBaseline = services.input->Capture();
    rebindListening = true;
}

int ScriptRuntime::Impl::PollRebind() {
    if (!rebindListening || services.input == nullptr || services.actions == nullptr || rebindAction.empty()) {
        return 0;
    }
    const InputSnapshot snapshot = services.input->Capture();
    if (snapshot.keys[static_cast<std::size_t>(Key::Escape)] &&
        !rebindBaseline.keys[static_cast<std::size_t>(Key::Escape)]) {
        CancelRebind();
        return 0;
    }

    ActionMap::Binding binding;
    for (const NamedKey& entry : AllKeys()) {
        const std::size_t idx = static_cast<std::size_t>(entry.key);
        if (idx < kKeySlotCount && snapshot.keys[idx] && !rebindBaseline.keys[idx]) {
            binding.control = ActionMap::Control::Key;
            binding.code = static_cast<int>(entry.key);
            services.actions->ClearBindings(rebindAction);
            bool exists = false;
            for (const ActionMap::Action& action : services.actions->Actions()) {
                if (action.name == rebindAction) {
                    exists = true;
                    break;
                }
            }
            if (!exists) {
                services.actions->AddAction(rebindAction);
            }
            services.actions->AddBinding(rebindAction, binding);
            CancelRebind();
            return 1;
        }
    }
    for (int slot = 0; slot < kMaxGamepads; ++slot) {
        const GamepadSnapshot& pad = snapshot.pads[static_cast<std::size_t>(slot)];
        const GamepadSnapshot& baseline = rebindBaseline.pads[static_cast<std::size_t>(slot)];
        if (!pad.connected) {
            continue;
        }
        for (const NamedGamepadButton& entry : AllGamepadButtons()) {
            const std::size_t idx = static_cast<std::size_t>(entry.button);
            if (idx < kGamepadButtonCount && pad.buttons[idx] && !baseline.buttons[idx]) {
                binding.control = ActionMap::Control::PadButton;
                binding.code = static_cast<int>(entry.button);
                binding.padSlot = slot;
                services.actions->ClearBindings(rebindAction);
                bool exists = false;
                for (const ActionMap::Action& action : services.actions->Actions()) {
                    if (action.name == rebindAction) {
                        exists = true;
                        break;
                    }
                }
                if (!exists) {
                    services.actions->AddAction(rebindAction);
                }
                services.actions->AddBinding(rebindAction, binding);
                CancelRebind();
                return 1;
            }
        }
    }
    return 0;
}

void ScriptRuntime::Impl::CancelRebind() {
    rebindListening = false;
    rebindAction.clear();
    rebindBaseline = {};
}

void ScriptRuntime::Impl::SetGamepadRumble(int slot, float lowFreq, float highFreq, float durationSec) {
    if (services.input != nullptr) {
        services.input->SetRumble(slot, lowFreq, highFreq, durationSec);
    }
}

void ScriptRuntime::Impl::ReadPointer(HykoPointer* out) const {
    if (out == nullptr) {
        return;
    }
    *out = {};
    if (services.scene == nullptr) {
        return;
    }
    const ViewportPointer& pointer = services.scene->Pointer();
    out->over = pointer.over ? 1 : 0;
    out->worldX = pointer.world.x;
    out->worldY = pointer.world.y;
    out->left = pointer.left ? 1 : 0;
    out->right = pointer.right ? 1 : 0;
    out->middle = pointer.middle ? 1 : 0;
    out->scrollY = pointer.scrollY;
}

EntityId ScriptRuntime::Impl::Instantiate(const char* path, const HykoVec2* position) {
    if (!services.instantiate || path == nullptr || position == nullptr) {
        return kNullEntity;
    }
    const EntityId id = services.instantiate(path, Vec2{position->x, position->y});
    CreateMissing();
    return id;
}

std::filesystem::path ScriptRuntime::Impl::ResolveAssetPath(const char* path) const {
    if (path == nullptr || path[0] == '\0') {
        return {};
    }
    if (services.resolve) {
        return services.resolve(path);
    }
    return std::filesystem::path(path);
}


static AnimatorParameter* FindAnimatorParameter(Entity* entity, const char* name) {
    if (entity == nullptr || !entity->animator || name == nullptr) {
        return nullptr;
    }
    for (AnimatorParameter& parameter : entity->animator->parameters) {
        if (parameter.name == name) {
            return &parameter;
        }
    }
    return nullptr;
}

void ScriptRuntime::Impl::SetBool(EntityId id, const char* name, int value) {
    if (services.scene == nullptr) {
        return;
    }
    AnimatorParameter* parameter = FindAnimatorParameter(services.scene->Find(id), name);
    if (parameter != nullptr && parameter->type == AnimatorParamType::Bool) {
        parameter->boolean = value != 0;
    }
}

void ScriptRuntime::Impl::SetFloat(EntityId id, const char* name, float value) {
    if (services.scene == nullptr) {
        return;
    }
    AnimatorParameter* parameter = FindAnimatorParameter(services.scene->Find(id), name);
    if (parameter != nullptr && parameter->type == AnimatorParamType::Float) {
        parameter->number = value;
    }
}

void ScriptRuntime::Impl::SetTrigger(EntityId id, const char* name) {
    if (services.scene == nullptr) {
        return;
    }
    AnimatorParameter* parameter = FindAnimatorParameter(services.scene->Find(id), name);
    if (parameter != nullptr && parameter->type == AnimatorParamType::Trigger) {
        parameter->trigger = true;
    }
}

int ScriptRuntime::Impl::GetBool(EntityId id, const char* name) {
    if (services.scene == nullptr) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    if (entity == nullptr || !entity->animator || name == nullptr) {
        return 0;
    }
    for (const AnimatorParameter& parameter : entity->animator->parameters) {
        if (parameter.name == name && parameter.type == AnimatorParamType::Bool) {
            return parameter.boolean ? 1 : 0;
        }
    }
    return 0;
}

float ScriptRuntime::Impl::GetFloat(EntityId id, const char* name) {
    if (services.scene == nullptr) {
        return 0.0f;
    }
    const Entity* entity = services.scene->Find(id);
    if (entity == nullptr || !entity->animator || name == nullptr) {
        return 0.0f;
    }
    for (const AnimatorParameter& parameter : entity->animator->parameters) {
        if (parameter.name == name && parameter.type == AnimatorParamType::Float) {
            return parameter.number;
        }
    }
    return 0.0f;
}

const char* ScriptRuntime::Impl::AnimatorState(EntityId id) {
    scratch.clear();
    if (services.scene != nullptr) {
        const Entity* entity = services.scene->Find(id);
        if (entity != nullptr && entity->animator) {
            scratch = entity->animator->current;
        }
    }
    return scratch.c_str();
}

void ScriptRuntime::Impl::SetApplyRootMotion(EntityId id, int enabled) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->animator) {
        entity->animator->applyRootMotion = enabled != 0;
    }
}

int ScriptRuntime::Impl::GetApplyRootMotion(EntityId id) const {
    if (services.scene == nullptr) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    return entity != nullptr && entity->animator && entity->animator->applyRootMotion ? 1 : 0;
}

int ScriptRuntime::Impl::RootMotionDelta(EntityId id, HykoVec3* out) const {
    if (out == nullptr || services.scene == nullptr) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    if (entity == nullptr || !entity->animator) {
        return 0;
    }
    out->x = entity->animator->rootMotionDelta.x;
    out->y = entity->animator->rootMotionDelta.y;
    out->z = entity->animator->rootMotionDelta.z;
    return 1;
}

int ScriptRuntime::Impl::RootMotionRotation(EntityId id, HykoQuat* out) const {
    if (out == nullptr || services.scene == nullptr) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    if (entity == nullptr || !entity->animator) {
        return 0;
    }
    out->w = entity->animator->rootMotionRotation.w;
    out->x = entity->animator->rootMotionRotation.x;
    out->y = entity->animator->rootMotionRotation.y;
    out->z = entity->animator->rootMotionRotation.z;
    return 1;
}

void ScriptRuntime::Impl::SetTwoBoneIkTarget(
    EntityId id,
    EntityId targetEntity,
    const HykoVec3* targetPosition,
    float weight) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity == nullptr) {
        return;
    }
    if (!entity->twoBoneIk) {
        services.scene->AddComponent(id, ComponentType::TwoBoneIk);
    }
    if (!entity->twoBoneIk) {
        return;
    }
    entity->twoBoneIk->targetEntity = targetEntity;
    if (targetPosition != nullptr) {
        entity->twoBoneIk->targetPosition = glm::vec3(targetPosition->x, targetPosition->y, targetPosition->z);
    }
    entity->twoBoneIk->weight = weight;
    entity->twoBoneIk->enabled = true;
}

void ScriptRuntime::Impl::SetLookAtIkTarget(
    EntityId id,
    EntityId targetEntity,
    const HykoVec3* targetPosition,
    float weight) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity == nullptr) {
        return;
    }
    if (!entity->lookAtIk) {
        services.scene->AddComponent(id, ComponentType::LookAtIk);
    }
    if (!entity->lookAtIk) {
        return;
    }
    entity->lookAtIk->targetEntity = targetEntity;
    if (targetPosition != nullptr) {
        entity->lookAtIk->targetPosition = glm::vec3(targetPosition->x, targetPosition->y, targetPosition->z);
    }
    entity->lookAtIk->weight = weight;
    entity->lookAtIk->enabled = true;
}


void ScriptRuntime::Impl::AddCameraShake(EntityId camera, float trauma) {
    if (services.scene == nullptr) {
        return;
    }
    services.scene->AddCameraShake(camera, trauma);
}

void ScriptRuntime::Impl::SetCameraFollowTarget(EntityId camera, EntityId target) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* cam = camera != kNullEntity ? services.scene->Find(camera) : nullptr;
    if (cam == nullptr) {
        if (const Entity* primary = services.scene->PrimaryCamera()) {
            cam = services.scene->Find(primary->id);
        }
    }
    if (cam == nullptr || !cam->camera2D) {
        return;
    }
    cam->camera2D->followTarget = target;
}

void ScriptRuntime::Impl::SetCameraBounds(EntityId camera, const HykoVec2* min, const HykoVec2* max, int enabled) {
    if (services.scene == nullptr || min == nullptr || max == nullptr) {
        return;
    }
    Entity* cam = camera != kNullEntity ? services.scene->Find(camera) : nullptr;
    if (cam == nullptr) {
        if (const Entity* primary = services.scene->PrimaryCamera()) {
            cam = services.scene->Find(primary->id);
        }
    }
    if (cam == nullptr || !cam->camera2D) {
        return;
    }
    cam->camera2D->clampToBounds = enabled != 0;
    cam->camera2D->boundsMin = glm::vec2(min->x, min->y);
    cam->camera2D->boundsMax = glm::vec2(max->x, max->y);
}

void ScriptRuntime::Impl::SetCameraPixelPerfect(EntityId camera, int enabled, float pixelsPerUnit) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* cam = camera != kNullEntity ? services.scene->Find(camera) : nullptr;
    if (cam == nullptr) {
        if (const Entity* primary = services.scene->PrimaryCamera()) {
            cam = services.scene->Find(primary->id);
        }
    }
    if (cam == nullptr || !cam->camera2D) {
        return;
    }
    cam->camera2D->pixelPerfect = enabled != 0;
    if (pixelsPerUnit > 0.0f) {
        cam->camera2D->pixelsPerUnit = pixelsPerUnit;
    }
}

void ScriptRuntime::Impl::SetLight2DColor(EntityId id, const HykoVec3* color) {
    if (services.scene == nullptr || color == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity == nullptr || !entity->light2D) {
        return;
    }
    entity->light2D->color = glm::vec3(color->x, color->y, color->z);
}

void ScriptRuntime::Impl::SetLight2DIntensity(EntityId id, float intensity) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity == nullptr || !entity->light2D) {
        return;
    }
    entity->light2D->intensity = std::max(0.0f, intensity);
}

void ScriptRuntime::Impl::SetLight2DRadius(EntityId id, float radius) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity == nullptr || !entity->light2D) {
        return;
    }
    entity->light2D->radius = std::max(0.0f, radius);
}

void ScriptRuntime::Impl::SetAmbientLight2D(const HykoVec3* color, float intensity, int enabled) {
    if (services.scene == nullptr || color == nullptr) {
        return;
    }
    Lighting2DSettings settings = services.scene->Lighting2D();
    settings.ambientColor = glm::vec3(color->x, color->y, color->z);
    settings.ambientIntensity = std::max(0.0f, intensity);
    settings.enabled = enabled != 0;
    services.scene->SetLighting2D(settings);
}


int ScriptRuntime::Impl::EntityExists(EntityId id) const {
    if (services.scene == nullptr || id == kNullEntity) {
        return 0;
    }
    return services.scene->Find(id) != nullptr ? 1 : 0;
}

bool ScriptRuntime::Impl::IsEntityActive(EntityId id) const {
    if (services.scene == nullptr || id == kNullEntity) {
        return false;
    }
    return services.scene->IsActiveInHierarchy(id);
}

void ScriptRuntime::Impl::SetActive(EntityId id, int active) {
    if (services.scene == nullptr) {
        return;
    }
    services.scene->SetActive(id, active != 0);
    if (playing && active != 0 && depth == 0) {
        Flush();
    }
}

int ScriptRuntime::Impl::IsActiveSelf(EntityId id) const {
    if (services.scene == nullptr) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    return entity != nullptr && entity->active ? 1 : 0;
}

int ScriptRuntime::Impl::IsActive(EntityId id) const {
    return IsEntityActive(id) ? 1 : 0;
}

const char* ScriptRuntime::Impl::EntityTag(EntityId id) {
    scratch.clear();
    if (services.scene != nullptr) {
        const Entity* entity = services.scene->Find(id);
        if (entity != nullptr) {
            scratch = entity->tag;
        }
    }
    return scratch.c_str();
}

void ScriptRuntime::Impl::SetEntityTag(EntityId id, const char* tag) {
    if (services.scene != nullptr) {
        services.scene->SetTag(id, tag != nullptr ? tag : "");
    }
}

int ScriptRuntime::Impl::HasTag(EntityId id, const char* tag) const {
    if (services.scene == nullptr || tag == nullptr || tag[0] == '\0') {
        return 0;
    }
    return services.scene->HasTag(id, tag) ? 1 : 0;
}

int ScriptRuntime::Impl::FindByTagCount(const char* tag) const {
    if (services.scene == nullptr || tag == nullptr || tag[0] == '\0') {
        return 0;
    }
    const std::string_view wanted(tag);
    int count = 0;
    for (const Entity& entity : services.scene->Entities()) {
        if (entity.tag == wanted) {
            ++count;
        }
    }
    return count;
}

EntityId ScriptRuntime::Impl::FindByTagAt(const char* tag, int index) const {
    if (services.scene == nullptr || tag == nullptr || tag[0] == '\0' || index < 0) {
        return kNullEntity;
    }
    const std::string_view wanted(tag);
    int seen = 0;
    for (const Entity& entity : services.scene->Entities()) {
        if (entity.tag == wanted) {
            if (seen == index) {
                return entity.id;
            }
            ++seen;
        }
    }
    return kNullEntity;
}

EntityId ScriptRuntime::Impl::GetParent(EntityId id) const {
    if (services.scene == nullptr) {
        return kNullEntity;
    }
    const Entity* entity = services.scene->Find(id);
    return entity != nullptr ? entity->parent : kNullEntity;
}

int ScriptRuntime::Impl::SetParent(EntityId id, EntityId parent) {
    if (services.scene == nullptr) {
        return 0;
    }
    return services.scene->Reparent(id, parent) ? 1 : 0;
}

int ScriptRuntime::Impl::ChildCount(EntityId id) const {
    if (services.scene == nullptr) {
        return 0;
    }
    return static_cast<int>(services.scene->Children(id).size());
}

EntityId ScriptRuntime::Impl::ChildAt(EntityId id, int index) const {
    if (services.scene == nullptr || index < 0) {
        return kNullEntity;
    }
    const std::vector<EntityId> children = services.scene->Children(id);
    const auto idx = static_cast<std::size_t>(index);
    return idx < children.size() ? children[idx] : kNullEntity;
}

int ScriptRuntime::Impl::FindEntitiesCount(const char* name) const {
    if (services.scene == nullptr || name == nullptr || name[0] == '\0') {
        return 0;
    }
    const std::string_view wanted(name);
    int count = 0;
    for (const Entity& entity : services.scene->Entities()) {
        if (entity.name == wanted) {
            ++count;
        }
    }
    return count;
}

EntityId ScriptRuntime::Impl::FindEntitiesAt(const char* name, int index) const {
    if (services.scene == nullptr || name == nullptr || name[0] == '\0' || index < 0) {
        return kNullEntity;
    }
    const std::string_view wanted(name);
    int seen = 0;
    for (const Entity& entity : services.scene->Entities()) {
        if (entity.name == wanted) {
            if (seen == index) {
                return entity.id;
            }
            ++seen;
        }
    }
    return kNullEntity;
}

int ScriptRuntime::Impl::GetWorldRotation(EntityId id, float* out) const {
    if (out == nullptr || services.scene == nullptr || services.scene->Find(id) == nullptr) {
        return 0;
    }
    *out = services.scene->GetWorldTransform(id).ZRadians();
    return 1;
}

int ScriptRuntime::Impl::GetWorldScale(EntityId id, HykoVec2* out) const {
    if (out == nullptr || services.scene == nullptr || services.scene->Find(id) == nullptr) {
        return 0;
    }
    const Scene::WorldTransform world = services.scene->GetWorldTransform(id);
    out->x = world.scale.x;
    out->y = world.scale.y;
    return 1;
}

int ScriptRuntime::Impl::HasComponent(EntityId id, int type) const {
    if (services.scene == nullptr || !ValidComponentType(type)) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    if (entity == nullptr) {
        return 0;
    }
    switch (static_cast<ComponentType>(type)) {
    case ComponentType::Transform:
        return entity->transform.has_value() ? 1 : 0;
    case ComponentType::Sprite:
        return entity->sprite.has_value() ? 1 : 0;
    case ComponentType::Tilemap:
        return entity->tilemap.has_value() ? 1 : 0;
    case ComponentType::BoxCollider:
        return entity->collider.has_value() ? 1 : 0;
    case ComponentType::Rigidbody:
        return entity->rigidbody.has_value() ? 1 : 0;
    case ComponentType::Animator:
        return entity->animator.has_value() ? 1 : 0;
    case ComponentType::Ui:
        return entity->ui.has_value() ? 1 : 0;
    case ComponentType::Camera:
        return entity->camera.has_value() ? 1 : 0;
    case ComponentType::ParticleEmitter:
        return entity->particles.has_value() ? 1 : 0;
    case ComponentType::Shape:
        return entity->shape.has_value() ? 1 : 0;
    case ComponentType::Mesh:
        return entity->mesh.has_value() ? 1 : 0;
    case ComponentType::Material:
        return entity->material.has_value() ? 1 : 0;
    case ComponentType::AudioSource:
        return entity->audioSource.has_value() ? 1 : 0;
    case ComponentType::CircleCollider2D:
        return entity->circleCollider.has_value() ? 1 : 0;
    case ComponentType::CapsuleCollider2D:
        return entity->capsuleCollider.has_value() ? 1 : 0;
    case ComponentType::PolygonCollider2D:
        return entity->polygonCollider.has_value() ? 1 : 0;
    case ComponentType::Joint2D:
        return entity->joint2D.has_value() ? 1 : 0;
    case ComponentType::Camera2DController:
        return entity->camera2D.has_value() ? 1 : 0;
    case ComponentType::Light2D:
        return entity->light2D.has_value() ? 1 : 0;
    case ComponentType::ShadowCaster2D:
        return entity->shadowCaster2D.has_value() ? 1 : 0;
    case ComponentType::BoxCollider3D:
        return entity->boxCollider3D.has_value() ? 1 : 0;
    case ComponentType::SphereCollider3D:
        return entity->sphereCollider3D.has_value() ? 1 : 0;
    case ComponentType::CapsuleCollider3D:
        return entity->capsuleCollider3D.has_value() ? 1 : 0;
    case ComponentType::ConvexHullCollider3D:
        return entity->convexHullCollider3D.has_value() ? 1 : 0;
    case ComponentType::MeshCollider3D:
        return entity->meshCollider3D.has_value() ? 1 : 0;
    case ComponentType::Rigidbody3D:
        return entity->rigidbody3D.has_value() ? 1 : 0;
    case ComponentType::Joint3D:
        return entity->joint3D.has_value() ? 1 : 0;
    case ComponentType::CharacterController3D:
        return entity->character3D.has_value() ? 1 : 0;
    case ComponentType::Light3D:
        return entity->light3D.has_value() ? 1 : 0;
    case ComponentType::Skybox:
        return entity->skybox.has_value() ? 1 : 0;
    case ComponentType::Camera3DController:
        return entity->camera3D.has_value() ? 1 : 0;
    case ComponentType::Text:
        return entity->text.has_value() ? 1 : 0;
    case ComponentType::NavAgent2D:
        return entity->navAgent2D.has_value() ? 1 : 0;
    case ComponentType::NavAgent3D:
        return entity->navAgent3D.has_value() ? 1 : 0;
    case ComponentType::OffMeshLink3D:
        return entity->offMeshLink3D.has_value() ? 1 : 0;
    case ComponentType::TwoBoneIk:
        return entity->twoBoneIk.has_value() ? 1 : 0;
    case ComponentType::LookAtIk:
        return entity->lookAtIk.has_value() ? 1 : 0;
    }
    return 0;
}

int ScriptRuntime::Impl::AddComponent(EntityId id, int type) {
    if (services.scene == nullptr || !ValidComponentType(type)) {
        return 0;
    }
    return services.scene->AddComponent(id, static_cast<ComponentType>(type)) ? 1 : 0;
}

int ScriptRuntime::Impl::RemoveComponent(EntityId id, int type) {
    if (services.scene == nullptr || !ValidComponentType(type)) {
        return 0;
    }
    return services.scene->RemoveComponent(id, static_cast<ComponentType>(type)) ? 1 : 0;
}

int ScriptRuntime::Impl::HasBehaviorOn(EntityId id, const char* name) const {
    if (services.scene == nullptr || name == nullptr || name[0] == '\0') {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    return entity != nullptr && FindScript(*entity, name) != nullptr ? 1 : 0;
}

int ScriptRuntime::Impl::AddBehaviorOn(EntityId id, const char* name) {
    if (services.scene == nullptr || name == nullptr || name[0] == '\0') {
        return 0;
    }
    ScriptComponent component;
    component.behavior = name;
    const BehaviorRecord* record = FindRecord(name);
    if (record != nullptr && record->create != nullptr && record->destroy != nullptr) {
        if (void* object = record->create()) {
            for (const FieldRecord& field : record->fields) {
                if (field.get == nullptr) {
                    continue;
                }
                HykoValue value{};
                field.get(object, &value);
                value.type = field.type;
                component.fields.push_back(FromValue(field.name, value));
            }
            record->destroy(object);
        }
    }
    if (!services.scene->AddScript(id, std::move(component))) {
        return 0;
    }
    if (playing) {
        CreateMissing();
        if (depth == 0) {
            Flush();
        }
    }
    return 1;
}

int ScriptRuntime::Impl::RemoveBehaviorOn(EntityId id, const char* name) {
    if (services.scene == nullptr || name == nullptr || name[0] == '\0') {
        return 0;
    }
    if (!services.scene->RemoveScript(id, name)) {
        return 0;
    }
    std::vector<LiveInstance> doomed;
    for (auto it = instances.begin(); it != instances.end();) {
        if (it->entity == id && it->behavior == name) {
            doomed.push_back(*it);
            it = instances.erase(it);
        } else {
            ++it;
        }
    }
    Release(std::move(doomed), true);
    if (depth == 0) {
        Flush();
    }
    return 1;
}

int ScriptRuntime::Impl::GetSpriteTint(EntityId id, HykoColor* out) const {
    if (out == nullptr || services.scene == nullptr) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    if (entity == nullptr || !entity->sprite) {
        return 0;
    }
    out->r = entity->sprite->tint.r;
    out->g = entity->sprite->tint.g;
    out->b = entity->sprite->tint.b;
    out->a = entity->sprite->tint.a;
    return 1;
}

void ScriptRuntime::Impl::SetSpriteTint(EntityId id, const HykoColor* color) {
    if (services.scene == nullptr || color == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->sprite) {
        entity->sprite->tint = glm::vec4(color->r, color->g, color->b, color->a);
    }
}

int ScriptRuntime::Impl::GetSpriteFrame(EntityId id) const {
    if (services.scene == nullptr) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    return entity != nullptr && entity->sprite ? entity->sprite->frame : 0;
}

void ScriptRuntime::Impl::SetSpriteFrame(EntityId id, int frame) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->sprite) {
        entity->sprite->frame = std::max(0, frame);
    }
}

const char* ScriptRuntime::Impl::GetSpriteAnimation(EntityId id) {
    scratch.clear();
    if (services.scene != nullptr) {
        const Entity* entity = services.scene->Find(id);
        if (entity != nullptr && entity->sprite) {
            scratch = entity->sprite->animation;
        }
    }
    return scratch.c_str();
}

void ScriptRuntime::Impl::SetSpriteAnimation(EntityId id, const char* clip) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->sprite) {
        const std::string next = clip != nullptr ? clip : "";
        if (entity->sprite->animation != next) {
            entity->sprite->animation = next;
            entity->sprite->frame = 0;
            entity->sprite->accumulator = 0.0f;
        }
    }
}

int ScriptRuntime::Impl::GetSpriteFlipX(EntityId id) {
    if (services.scene == nullptr) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    return (entity != nullptr && entity->sprite && entity->sprite->flipX) ? 1 : 0;
}

void ScriptRuntime::Impl::SetSpriteFlipX(EntityId id, int flip) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->sprite) {
        entity->sprite->flipX = flip != 0;
    }
}

int ScriptRuntime::Impl::GetSpriteFlipY(EntityId id) {
    if (services.scene == nullptr) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    return (entity != nullptr && entity->sprite && entity->sprite->flipY) ? 1 : 0;
}

void ScriptRuntime::Impl::SetSpriteFlipY(EntityId id, int flip) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->sprite) {
        entity->sprite->flipY = flip != 0;
    }
}

const char* ScriptRuntime::Impl::GetSortingLayer(EntityId id) {
    scratch.clear();
    if (services.scene != nullptr) {
        const Entity* entity = services.scene->Find(id);
        if (entity != nullptr) {
            if (entity->sprite) {
                scratch = entity->sprite->sortingLayer;
            } else if (entity->tilemap) {
                scratch = entity->tilemap->sortingLayer;
            } else if (entity->particles) {
                scratch = entity->particles->sortingLayer;
            }
        }
    }
    return scratch.c_str();
}

void ScriptRuntime::Impl::SetSortingLayer(EntityId id, const char* layer) {
    if (services.scene == nullptr || layer == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity == nullptr) {
        return;
    }
    if (entity->sprite) {
        entity->sprite->sortingLayer = layer;
    }
    if (entity->tilemap) {
        entity->tilemap->sortingLayer = layer;
    }
    if (entity->particles) {
        entity->particles->sortingLayer = layer;
    }
}

int ScriptRuntime::Impl::GetOrderInLayer(EntityId id) const {
    if (services.scene == nullptr) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    if (entity == nullptr) {
        return 0;
    }
    if (entity->sprite) {
        return entity->sprite->orderInLayer;
    }
    if (entity->tilemap) {
        return entity->tilemap->orderInLayer;
    }
    if (entity->particles) {
        return entity->particles->orderInLayer;
    }
    return 0;
}

void ScriptRuntime::Impl::SetOrderInLayer(EntityId id, int order) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity == nullptr) {
        return;
    }
    if (entity->sprite) {
        entity->sprite->orderInLayer = order;
    }
    if (entity->tilemap) {
        entity->tilemap->orderInLayer = order;
    }
    if (entity->particles) {
        entity->particles->orderInLayer = order;
    }
}


EntityId ScriptRuntime::Impl::PrimaryCamera() const {
    if (services.scene == nullptr) {
        return kNullEntity;
    }
    const Entity* camera = services.scene->PrimaryCamera();
    return camera != nullptr ? camera->id : kNullEntity;
}

void ScriptRuntime::Impl::SetPrimaryCamera(EntityId id) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* target = services.scene->Find(id);
    if (target == nullptr || !target->camera) {
        return;
    }
    std::vector<EntityId> ids;
    ids.reserve(services.scene->Entities().size());
    for (const Entity& entity : services.scene->Entities()) {
        if (entity.camera) {
            ids.push_back(entity.id);
        }
    }
    for (EntityId camId : ids) {
        if (Entity* entity = services.scene->Find(camId); entity != nullptr && entity->camera) {
            entity->camera->primary = (camId == id);
        }
    }
}

float ScriptRuntime::Impl::GetCameraSize(EntityId id) const {
    if (services.scene == nullptr) {
        return 0.0f;
    }
    const Entity* entity = services.scene->Find(id);
    return entity != nullptr && entity->camera ? entity->camera->orthographicSize : 0.0f;
}

void ScriptRuntime::Impl::SetCameraSize(EntityId id, float size) {
    if (services.scene == nullptr || size <= 0.0f) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->camera) {
        entity->camera->orthographicSize = size;
    }
}

int ScriptRuntime::Impl::TileAt(EntityId id, int x, int y) const {
    if (services.scene == nullptr) {
        return -1;
    }
    const Entity* entity = services.scene->Find(id);
    return entity != nullptr && entity->tilemap ? entity->tilemap->Get(x, y) : -1;
}

void ScriptRuntime::Impl::SetTile(EntityId id, int x, int y, int frame) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->tilemap) {
        entity->tilemap->Set(x, y, frame);
    }
}

float ScriptRuntime::Impl::GetParticleRate(EntityId id) const {
    if (services.scene == nullptr) {
        return 0.0f;
    }
    const Entity* entity = services.scene->Find(id);
    return entity != nullptr && entity->particles ? entity->particles->spawnRate : 0.0f;
}

void ScriptRuntime::Impl::SetParticleRate(EntityId id, float rate) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->particles) {
        entity->particles->spawnRate = std::max(0.0f, rate);
    }
}

int ScriptRuntime::Impl::ParticleCount(EntityId id) const {
    if (services.scene == nullptr) {
        return 0;
    }
    return static_cast<int>(services.scene->ActiveParticleCount(id));
}

void ScriptRuntime::Impl::PlayParticles(EntityId id) {
    if (services.scene != nullptr) {
        services.scene->PlayParticles(id);
    }
}

void ScriptRuntime::Impl::StopParticles(EntityId id) {
    if (services.scene != nullptr) {
        services.scene->StopParticles(id);
    }
}

void ScriptRuntime::Impl::BurstParticles(EntityId id, int count) {
    if (services.scene != nullptr) {
        services.scene->BurstParticles(id, count);
    }
}

void ScriptRuntime::Impl::SetParticleColors(EntityId id, const HykoColor* start, const HykoColor* end) {
    if (services.scene == nullptr || start == nullptr || end == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->particles) {
        entity->particles->colorStart = glm::vec4(start->r, start->g, start->b, start->a);
        entity->particles->colorEnd = glm::vec4(end->r, end->g, end->b, end->a);
    }
}

void ScriptRuntime::Impl::EmitEvent(const char* name, const char* payload) {
    if (name == nullptr || name[0] == '\0') {
        return;
    }
    pendingEvents.push_back(QueuedEvent{name, payload != nullptr ? payload : ""});
    if (depth == 0) {
        Flush();
    }
}

void ScriptRuntime::Impl::DispatchEvent(const QueuedEvent& event) {
    struct Target {
        void* object = nullptr;
        void (*fn)(void*, HykoHost*, EntityId, const char*, const char*) = nullptr;
        EntityId entity = kNullEntity;
    };
    std::vector<Target> targets;
    targets.reserve(instances.size());
    for (const LiveInstance& instance : instances) {
        if (!instance.started || instance.object == nullptr || instance.record == nullptr ||
            instance.record->onEvent == nullptr || !IsEntityActive(instance.entity)) {
            continue;
        }
        targets.push_back(Target{instance.object, instance.record->onEvent, instance.entity});
    }
    ++depth;
    for (const Target& target : targets) {
        if (Pending(target.entity) || !IsEntityActive(target.entity)) {
            continue;
        }
        target.fn(target.object, &host, target.entity, event.name.c_str(), event.payload.c_str());
    }
    --depth;
}

void ScriptRuntime::Impl::DispatchAnimationEvents() {
    if (services.scene == nullptr) {
        return;
    }
    const std::vector<AnimationNotification> events = services.scene->AnimationEvents();
    struct Hit {
        void* object = nullptr;
        void (*fn)(void*, HykoHost*, EntityId, const char*) = nullptr;
        EntityId entity = kNullEntity;
        std::string name;
    };
    for (const AnimationNotification& event : events) {
        std::vector<Hit> hits;
        for (const LiveInstance& instance : instances) {
            if (instance.entity != event.entity || !instance.started || instance.object == nullptr ||
                instance.record == nullptr || instance.record->onAnimationEvent == nullptr ||
                !IsEntityActive(instance.entity)) {
                continue;
            }
            Hit hit;
            hit.object = instance.object;
            hit.fn = instance.record->onAnimationEvent;
            hit.entity = instance.entity;
            hit.name = event.name;
            hits.push_back(std::move(hit));
        }
        ++depth;
        for (const Hit& hit : hits) {
            if (hit.fn == nullptr || Pending(hit.entity)) {
                continue;
            }
            hit.fn(hit.object, &host, hit.entity, hit.name.c_str());
        }
        --depth;
    }
}
}  // namespace hyko
