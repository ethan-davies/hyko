#include "hyko/ScriptRuntime.h"

#include "script/ScriptRuntimeImpl.h"

#include "hyko/ActionMap.h"
#include "hyko/AudioEngine.h"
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
void ScriptRuntime::Impl::Apply(const LiveInstance& instance, const ScriptComponent& component) const {
    if (instance.object == nullptr || instance.record == nullptr) {
        return;
    }
    for (const ScriptField& field : component.fields) {
        const FieldRecord* record = nullptr;
        for (const FieldRecord& candidate : instance.record->fields) {
            if (candidate.name == field.name) {
                record = &candidate;
                break;
            }
        }
        if (record == nullptr || record->type != static_cast<int>(field.type) || record->set == nullptr) {
            continue;
        }
        const HykoValue value = ToValue(field);
        record->set(instance.object, &value);
    }
}

void ScriptRuntime::Impl::PullInstance(LiveInstance& instance) {
    if (services.scene == nullptr || instance.object == nullptr || instance.record == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(instance.entity);
    if (entity == nullptr) {
        return;
    }
    ScriptComponent* component = FindScript(*entity, instance.behavior);
    if (component == nullptr) {
        return;
    }
    for (const FieldRecord& field : instance.record->fields) {
        if (field.get == nullptr) {
            continue;
        }
        HykoValue value{};
        field.get(instance.object, &value);
        value.type = field.type;
        ScriptField stored = FromValue(field.name, value);
        bool replaced = false;
        for (ScriptField& existing : component->fields) {
            if (existing.name == field.name) {
                existing = std::move(stored);
                replaced = true;
                break;
            }
        }
        if (!replaced) {
            component->fields.push_back(std::move(stored));
        }
    }
}

void ScriptRuntime::Impl::PullAll() {
    for (LiveInstance& instance : instances) {
        PullInstance(instance);
    }
}

void ScriptRuntime::Impl::CreateMissing() {
    if (services.scene == nullptr) {
        return;
    }
    for (const Entity& entity : services.scene->Entities()) {
        for (const ScriptComponent& script : entity.scripts) {
            const bool exists = std::any_of(instances.begin(), instances.end(), [&](const LiveInstance& instance) {
                return instance.entity == entity.id && instance.behavior == script.behavior;
            });
            if (exists) {
                continue;
            }
            const BehaviorRecord* record = FindRecord(script.behavior);
            if (record == nullptr) {
                if (missing.insert(script.behavior).second) {
                    Warn("Behavior '{}' is not registered", script.behavior);
                }
                continue;
            }
            LiveInstance instance;
            instance.entity = entity.id;
            instance.behavior = script.behavior;
            instance.record = record;
            instance.object = record->create();
            instance.started = false;
            if (instance.object == nullptr) {
                continue;
            }
            Apply(instance, script);
            instances.push_back(instance);
        }
    }
}

void ScriptRuntime::Impl::Release(std::vector<LiveInstance> doomed, bool callOnDestroy) {
    ++depth;
    for (LiveInstance& instance : doomed) {
        if (callOnDestroy && instance.started && instance.object != nullptr && instance.record != nullptr &&
            instance.record->onDestroy != nullptr) {
            instance.record->onDestroy(instance.object, &host, instance.entity);
        }
        if (instance.object != nullptr && instance.record != nullptr && instance.record->destroy != nullptr) {
            instance.record->destroy(instance.object);
        }
        instance.object = nullptr;
    }
    --depth;
}

void ScriptRuntime::Impl::DestroyInstancesOf(EntityId id, bool callOnDestroy) {
    std::vector<LiveInstance> doomed;
    for (auto it = instances.begin(); it != instances.end();) {
        if (it->entity == id) {
            doomed.push_back(*it);
            it = instances.erase(it);
        } else {
            ++it;
        }
    }
    Release(std::move(doomed), callOnDestroy);
}

void ScriptRuntime::Impl::DestroyNamed(std::string_view behavior) {
    std::vector<LiveInstance> doomed;
    for (auto it = instances.begin(); it != instances.end();) {
        if (it->behavior == behavior) {
            doomed.push_back(*it);
            it = instances.erase(it);
        } else {
            ++it;
        }
    }
    Release(std::move(doomed), true);
}

void ScriptRuntime::Impl::DestroyLibraryInstances() {
    std::vector<LiveInstance> doomed;
    for (auto it = instances.begin(); it != instances.end();) {
        if (it->record != nullptr && it->record->fromLibrary) {
            doomed.push_back(*it);
            it = instances.erase(it);
        } else {
            ++it;
        }
    }
    Release(std::move(doomed), true);
    Flush();
}

void ScriptRuntime::Impl::DestroyAll() {
    std::vector<LiveInstance> doomed;
    doomed.swap(instances);
    Release(std::move(doomed), true);
    pendingDestroy.clear();
}

bool ScriptRuntime::Impl::Pending(EntityId id) const {
    return std::find(pendingDestroy.begin(), pendingDestroy.end(), id) != pendingDestroy.end();
}

void ScriptRuntime::Impl::ForgetOverlaps(EntityId id) {
    for (auto it = overlaps.begin(); it != overlaps.end();) {
        if (it->a == id || it->b == id) {
            it = overlaps.erase(it);
        } else {
            ++it;
        }
    }
}

void ScriptRuntime::Impl::DestroyNow(EntityId id) {
    if (services.scene == nullptr || services.scene->Find(id) == nullptr) {
        DestroyInstancesOf(id, false);
        return;
    }
    std::vector<EntityId> subtree;
    CollectSubtree(*services.scene, id, subtree);
    for (EntityId each : subtree) {
        ForgetOverlaps(each);
        if (services.physics != nullptr) {
            services.physics->Forget(each);
        }
        if (services.physics3D != nullptr) {
            services.physics3D->Forget(each);
        }
        DestroyInstancesOf(each, true);
    }
    services.scene->DestroyEntity(id);
}

void ScriptRuntime::Impl::Flush() {
    for (int guard = 0; guard < 32; ++guard) {
        const bool unstarted = std::any_of(instances.begin(), instances.end(), [&](const LiveInstance& instance) {
            return !instance.started && instance.object != nullptr && IsEntityActive(instance.entity);
        });
        if (pendingDestroy.empty() && !unstarted && pendingEvents.empty()) {
            return;
        }
        std::vector<EntityId> queued;
        queued.swap(pendingDestroy);
        for (EntityId id : queued) {
            if (!Pending(id)) {
                DestroyNow(id);
            }
        }
        std::vector<std::size_t> starts;
        for (std::size_t index = 0; index < instances.size(); ++index) {
            if (!instances[index].started && instances[index].object != nullptr &&
                !Pending(instances[index].entity) && IsEntityActive(instances[index].entity)) {
                starts.push_back(index);
            }
        }
        ++depth;
        for (std::size_t index : starts) {
            if (index >= instances.size()) {
                continue;
            }
            LiveInstance& instance = instances[index];
            if (instance.started || instance.object == nullptr || instance.record == nullptr ||
                Pending(instance.entity) || !IsEntityActive(instance.entity)) {
                continue;
            }
            instance.started = true;
            void* object = instance.object;
            auto* onStart = instance.record->onStart;
            const EntityId entity = instance.entity;
            if (onStart != nullptr) {
                onStart(object, &host, entity);
            }
        }
        --depth;
        if (!pendingEvents.empty()) {
            std::vector<QueuedEvent> events;
            events.swap(pendingEvents);
            for (const QueuedEvent& event : events) {
                DispatchEvent(event);
            }
        }
    }
    if (!pendingDestroy.empty()) {
        Error("Script callbacks kept destroying entities");
        pendingDestroy.clear();
    }
    if (!pendingEvents.empty()) {
        Error("Script callbacks kept emitting events");
        pendingEvents.clear();
    }
}

int ScriptRuntime::Impl::GetScriptField(EntityId id, const char* behavior, const char* field, HykoValue* out) {
    if (out == nullptr || behavior == nullptr || behavior[0] == '\0' || field == nullptr || field[0] == '\0') {
        return 0;
    }
    *out = {};
    for (const LiveInstance& instance : instances) {
        if (instance.entity != id || instance.behavior != behavior || instance.object == nullptr || instance.record == nullptr) {
            continue;
        }
        for (const FieldRecord& record : instance.record->fields) {
            if (record.name != field || record.get == nullptr) {
                continue;
            }
            record.get(instance.object, out);
            out->type = record.type;
            return 1;
        }
        return 0;
    }
    if (services.scene == nullptr) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    if (entity == nullptr) {
        return 0;
    }
    const ScriptComponent* component = FindScript(*entity, behavior);
    if (component == nullptr) {
        return 0;
    }
    for (const ScriptField& scriptField : component->fields) {
        if (scriptField.name != field) {
            continue;
        }
        *out = ToValue(scriptField);
        return 1;
    }
    return 0;
}

int ScriptRuntime::Impl::SetScriptField(EntityId id, const char* behavior, const char* field, const HykoValue* value) {
    if (value == nullptr || behavior == nullptr || behavior[0] == '\0' || field == nullptr || field[0] == '\0') {
        return 0;
    }
    HykoValue local = *value;
    std::string listCopy;
    std::string stringCopy;
    if (value->list != nullptr && value->listLength > 0) {
        listCopy.assign(value->list, static_cast<std::size_t>(value->listLength));
        local.list = listCopy.data();
        local.listLength = static_cast<int>(listCopy.size());
    }
    if (value->string != nullptr) {
        stringCopy = value->string;
        local.string = stringCopy.c_str();
    }

    LiveInstance* live = nullptr;
    const FieldRecord* record = nullptr;
    for (LiveInstance& instance : instances) {
        if (instance.entity != id || instance.behavior != behavior || instance.object == nullptr || instance.record == nullptr) {
            continue;
        }
        live = &instance;
        for (const FieldRecord& candidate : instance.record->fields) {
            if (candidate.name == field) {
                record = &candidate;
                break;
            }
        }
        break;
    }
    if (live == nullptr || record == nullptr || record->set == nullptr || record->type != local.type) {
        return 0;
    }
    if (record->type == HykoFieldVector && record->get != nullptr) {
        HykoValue current{};
        record->get(live->object, &current);
        if (current.extra != local.extra) {
            return 0;
        }
    }
    record->set(live->object, &local);
    if (services.scene == nullptr) {
        return 1;
    }
    Entity* entity = services.scene->Find(id);
    if (entity == nullptr) {
        return 1;
    }
    ScriptComponent* component = FindScript(*entity, behavior);
    if (component == nullptr || record->get == nullptr) {
        return 1;
    }
    HykoValue pulled{};
    record->get(live->object, &pulled);
    pulled.type = record->type;
    ScriptField stored = FromValue(record->name, pulled);
    bool replaced = false;
    for (ScriptField& existing : component->fields) {
        if (existing.name == record->name) {
            existing = std::move(stored);
            replaced = true;
            break;
        }
    }
    if (!replaced) {
        component->fields.push_back(std::move(stored));
    }
    return 1;
}
}  // namespace hyko
