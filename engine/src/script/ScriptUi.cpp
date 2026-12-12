#include "hyko/ScriptRuntime.h"

#include "script/ScriptRuntimeImpl.h"

#include "hyko/ActionMap.h"
#include "hyko/AudioEngine.h"
#include "hyko/Localization.h"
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
void ScriptRuntime::Impl::ResetClock() {
    elapsedTime = 0.0f;
    lastDt = 0.0f;
    unscaledDt = 0.0f;
    timeScale = 1.0f;
    fixedAccumulator = 0.0f;
}

void ScriptRuntime::Impl::SetTimeScale(float scale) {
    if (!(scale >= 0.0f)) {
        scale = 0.0f;
    }
    timeScale = scale;
}

namespace {

glm::vec3 TransitionColor(const HykoVec3* color) {
    if (color == nullptr) {
        return glm::vec3(0.0f);
    }
    return glm::vec3(color->x, color->y, color->z);
}

glm::vec2 TransitionDirection(const HykoVec2* direction) {
    if (direction == nullptr) {
        return glm::vec2(1.0f, 0.0f);
    }
    return glm::vec2(direction->x, direction->y);
}

}  // namespace

void ScriptRuntime::Impl::FadeOut(float seconds, const HykoVec3* color) {
    if (services.scene == nullptr) {
        return;
    }
    services.scene->FadeOut(seconds, TransitionColor(color));
}

void ScriptRuntime::Impl::FadeIn(float seconds, const HykoVec3* color) {
    if (services.scene == nullptr) {
        return;
    }
    services.scene->FadeIn(seconds, TransitionColor(color));
}

void ScriptRuntime::Impl::WipeOut(float seconds, const HykoVec2* direction, const HykoVec3* color) {
    if (services.scene == nullptr) {
        return;
    }
    services.scene->WipeOut(seconds, TransitionDirection(direction), TransitionColor(color));
}

void ScriptRuntime::Impl::WipeIn(float seconds, const HykoVec2* direction, const HykoVec3* color) {
    if (services.scene == nullptr) {
        return;
    }
    services.scene->WipeIn(seconds, TransitionDirection(direction), TransitionColor(color));
}

void ScriptRuntime::Impl::FixedTick(float fixedDt) {
    if (!playing || services.scene == nullptr || !(fixedDt > 0.0f)) {
        return;
    }
    const float savedDt = lastDt;
    lastDt = fixedDt;
    const std::size_t count = instances.size();
    ++depth;
    for (std::size_t index = 0; index < count; ++index) {
        if (index >= instances.size()) {
            break;
        }
        LiveInstance& instance = instances[index];
        if (!instance.started || instance.object == nullptr || instance.record == nullptr ||
            instance.record->onFixedUpdate == nullptr) {
            continue;
        }
        if (Pending(instance.entity) || !IsEntityActive(instance.entity)) {
            continue;
        }
        void* object = instance.object;
        auto* onFixedUpdate = instance.record->onFixedUpdate;
        const EntityId entity = instance.entity;
        onFixedUpdate(object, &host, entity, fixedDt);
    }
    --depth;
    lastDt = savedDt;
    Flush();
}

void ScriptRuntime::Impl::WriteLog(int level, const char* message) {
    const std::string text = message != nullptr ? message : "";
    switch (level) {
    case HykoLogTrace:
        Trace("{}", text);
        break;
    case HykoLogWarn:
        Warn("{}", text);
        break;
    case HykoLogError:
        Error("{}", text);
        break;
    default:
        Info("{}", text);
        break;
    }
}


namespace {

bool ValidSlotName(const char* slot) {
    if (slot == nullptr || slot[0] == '\0') {
        return false;
    }
    for (const char* c = slot; *c != '\0'; ++c) {
        if (*c == '/' || *c == '\\') {
            return false;
        }
    }
    return true;
}

}  // namespace

void ScriptRuntime::Impl::SetProgressBool(const char* key, int value) {
    if (key == nullptr || key[0] == '\0') {
        return;
    }
    progress.SetBool(key, value != 0);
}

void ScriptRuntime::Impl::SetProgressInt(const char* key, int value) {
    if (key == nullptr || key[0] == '\0') {
        return;
    }
    progress.SetInt(key, value);
}

void ScriptRuntime::Impl::SetProgressFloat(const char* key, float value) {
    if (key == nullptr || key[0] == '\0') {
        return;
    }
    progress.SetFloat(key, value);
}

void ScriptRuntime::Impl::SetProgressVec2(const char* key, const HykoVec2* value) {
    if (key == nullptr || key[0] == '\0' || value == nullptr) {
        return;
    }
    progress.SetVec2(key, glm::vec2(value->x, value->y));
}

void ScriptRuntime::Impl::SetProgressString(const char* key, const char* value) {
    if (key == nullptr || key[0] == '\0') {
        return;
    }
    const char* text = value != nullptr ? value : "";
    progress.SetString(key, text);
}

int ScriptRuntime::Impl::GetProgressBool(const char* key, int fallback) const {
    if (key == nullptr || key[0] == '\0') {
        return fallback != 0;
    }
    return progress.GetBool(key, fallback != 0) ? 1 : 0;
}

int ScriptRuntime::Impl::GetProgressInt(const char* key, int fallback) const {
    if (key == nullptr || key[0] == '\0') {
        return fallback;
    }
    return progress.GetInt(key, fallback);
}

float ScriptRuntime::Impl::GetProgressFloat(const char* key, float fallback) const {
    if (key == nullptr || key[0] == '\0') {
        return fallback;
    }
    return progress.GetFloat(key, fallback);
}

void ScriptRuntime::Impl::GetProgressVec2(const char* key, HykoVec2* out, const HykoVec2* fallback) const {
    if (key == nullptr || key[0] == '\0' || out == nullptr) {
        return;
    }
    const glm::vec2 fb = fallback != nullptr ? glm::vec2(fallback->x, fallback->y) : glm::vec2(0.0f);
    const glm::vec2 value = progress.GetVec2(key, fb);
    out->x = value.x;
    out->y = value.y;
}

const char* ScriptRuntime::Impl::GetProgressString(const char* key, const char* fallback) {
    const std::string fallbackText = fallback != nullptr ? std::string(fallback) : std::string();
    const std::string keyText = key != nullptr ? std::string(key) : std::string();
    scratch = progress.GetString(keyText, fallbackText);
    return scratch.c_str();
}

int ScriptRuntime::Impl::SaveGame(const char* slot) {
    if (!playing || !services.saveSlotPath || !ValidSlotName(slot)) {
        return 0;
    }
    const std::filesystem::path file = services.saveSlotPath(slot);
    return progress.Save(file) ? 1 : 0;
}

int ScriptRuntime::Impl::LoadGame(const char* slot) {
    if (!playing || !services.saveSlotPath || !ValidSlotName(slot)) {
        return 0;
    }
    const std::filesystem::path file = services.saveSlotPath(slot);
    return progress.Load(file) ? 1 : 0;
}

int ScriptRuntime::Impl::SaveGameBinary(const char* slot) {
    if (!playing || !services.saveSlotPath || !ValidSlotName(slot)) {
        return 0;
    }
    std::filesystem::path file = services.saveSlotPath(slot);
    file.replace_extension(".save");
    return progress.SaveBinary(file) ? 1 : 0;
}

int ScriptRuntime::Impl::LoadGameBinary(const char* slot) {
    if (!playing || !services.saveSlotPath || !ValidSlotName(slot)) {
        return 0;
    }
    std::filesystem::path file = services.saveSlotPath(slot);
    file.replace_extension(".save");
    return progress.LoadBinary(file) ? 1 : 0;
}

int ScriptRuntime::Impl::SetLanguage(const char* language) {
    if (services.localization == nullptr || language == nullptr || language[0] == '\0') {
        return 0;
    }
    if (!services.localization->SetLanguage(language)) {
        return 0;
    }
    if (services.inputOverridesPath) {
        const std::filesystem::path overrides = services.inputOverridesPath();
        if (!overrides.empty()) {
            services.localization->SavePreference(overrides.parent_path() / "locale.json");
        }
    }
    return 1;
}

const char* ScriptRuntime::Impl::Language() {
    if (services.localization == nullptr) {
        scratch.clear();
        return scratch.c_str();
    }
    scratch = services.localization->Language();
    return scratch.c_str();
}

const char* ScriptRuntime::Impl::Localize(const char* id, const char* fallback) {
    const std::string fallbackText = fallback != nullptr ? std::string(fallback) : std::string();
    if (services.localization == nullptr || id == nullptr) {
        scratch = fallbackText;
        return scratch.c_str();
    }
    scratch = services.localization->Get(id, fallbackText);
    return scratch.c_str();
}

void ScriptRuntime::Impl::SetUiDisabled(EntityId id, int disabled) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity == nullptr || !entity->ui) {
        return;
    }
    entity->ui->disabled = disabled != 0;
}

int ScriptRuntime::Impl::UiDisabled(EntityId id) const {
    if (services.scene == nullptr) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    return entity != nullptr && entity->ui && entity->ui->disabled ? 1 : 0;
}

int ScriptRuntime::Impl::UiClicked(EntityId id) const {
    if (services.scene == nullptr) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    return entity != nullptr && entity->ui && entity->ui->clicked ? 1 : 0;
}

void ScriptRuntime::Impl::SetUiText(EntityId id, const char* text) {
    if (services.scene == nullptr) {
        return;
    }
    services.scene->SetUiText(id, text != nullptr ? text : "");
}

void ScriptRuntime::Impl::SetText(EntityId id, const char* text) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->text) {
        entity->text->text = text != nullptr ? text : "";
    }
}

const char* ScriptRuntime::Impl::GetText(EntityId id) {
    scratch.clear();
    if (services.scene != nullptr) {
        const Entity* entity = services.scene->Find(id);
        if (entity != nullptr && entity->text) {
            scratch = entity->text->text;
        }
    }
    return scratch.c_str();
}

void ScriptRuntime::Impl::DebugLine(const HykoVec3* start, const HykoVec3* end, const HykoColor* color, float duration) {
    if (!playing || start == nullptr || end == nullptr) {
        return;
    }
    debugOverlay.Line(OverlayPoint(*start), OverlayPoint(*end), OverlayColor(color), duration);
}

void ScriptRuntime::Impl::DebugRect(
    const HykoVec2* center,
    const HykoVec2* halfExtents,
    float rotationRadians,
    const HykoColor* color,
    float duration) {
    if (!playing || center == nullptr || halfExtents == nullptr) {
        return;
    }
    debugOverlay.Rect(glm::vec2(center->x, center->y), glm::vec2(halfExtents->x, halfExtents->y), rotationRadians, OverlayColor(color), duration);
}

void ScriptRuntime::Impl::DebugCircle(const HykoVec3* center, float radius, const HykoColor* color, float duration) {
    if (!playing || center == nullptr) {
        return;
    }
    debugOverlay.Circle(OverlayPoint(*center), radius, OverlayColor(color), duration);
}

void ScriptRuntime::Impl::DebugBox(
    const HykoVec3* center,
    const HykoVec3* halfExtents,
    const HykoQuat* rotation,
    const HykoColor* color,
    float duration) {
    if (!playing || center == nullptr || halfExtents == nullptr) {
        return;
    }
    glm::quat orient(1.0f, 0.0f, 0.0f, 0.0f);
    if (rotation != nullptr) {
        orient.w = rotation->w;
        orient.x = rotation->x;
        orient.y = rotation->y;
        orient.z = rotation->z;
    }
    debugOverlay.Box(OverlayPoint(*center), OverlayPoint(*halfExtents), orient, OverlayColor(color), duration);
}

void ScriptRuntime::Impl::DebugSphere(const HykoVec3* center, float radius, const HykoColor* color, float duration) {
    if (!playing || center == nullptr) {
        return;
    }
    debugOverlay.Sphere(OverlayPoint(*center), radius, OverlayColor(color), duration);
}

void ScriptRuntime::Impl::SetUiValue(EntityId id, float value) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity == nullptr || !entity->ui) {
        return;
    }
    if (entity->ui->kind == UiWidget::Toggle) {
        entity->ui->checked = value >= 0.5f;
        entity->ui->value = entity->ui->checked ? 1.0f : 0.0f;
        return;
    }
    entity->ui->value = value;
}

const char* ScriptRuntime::Impl::GetUiText(EntityId id) {
    scratch.clear();
    if (services.scene != nullptr) {
        const Entity* entity = services.scene->Find(id);
        if (entity != nullptr && entity->ui) {
            scratch = entity->ui->text;
        }
    }
    return scratch.c_str();
}

float ScriptRuntime::Impl::GetUiValue(EntityId id) const {
    if (services.scene == nullptr) {
        return 0.0f;
    }
    const Entity* entity = services.scene->Find(id);
    if (entity == nullptr || !entity->ui) {
        return 0.0f;
    }
    if (entity->ui->kind == UiWidget::Toggle) {
        return entity->ui->checked ? 1.0f : 0.0f;
    }
    return entity->ui->value;
}

int ScriptRuntime::Impl::UiChecked(EntityId id) const {
    if (services.scene == nullptr) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    return entity != nullptr && entity->ui && entity->ui->checked ? 1 : 0;
}

void ScriptRuntime::Impl::SetUiChecked(EntityId id, int checked) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->ui) {
        entity->ui->checked = checked != 0;
    }
}

void ScriptRuntime::Impl::GetUiScroll(EntityId id, HykoVec2* out) const {
    if (out == nullptr) {
        return;
    }
    out->x = 0.0f;
    out->y = 0.0f;
    if (services.scene == nullptr) {
        return;
    }
    const Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->ui) {
        out->x = entity->ui->scroll.x;
        out->y = entity->ui->scroll.y;
    }
}

void ScriptRuntime::Impl::SetUiScroll(EntityId id, const HykoVec2* value) {
    if (services.scene == nullptr || value == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->ui) {
        entity->ui->scroll = glm::vec2(value->x, value->y);
    }
}

int ScriptRuntime::Impl::UiHovered(EntityId id) const {
    if (services.scene == nullptr) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    return entity != nullptr && entity->ui && entity->ui->hovered ? 1 : 0;
}

int ScriptRuntime::Impl::UiFocused(EntityId id) const {
    if (services.scene == nullptr) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    return entity != nullptr && entity->ui && entity->ui->focused ? 1 : 0;
}

void ScriptRuntime::Impl::SetUiColor(EntityId id, const HykoColor* color) {
    if (services.scene == nullptr || color == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->ui) {
        entity->ui->color = glm::vec4(color->r, color->g, color->b, color->a);
    }
}

void ScriptRuntime::Impl::SetUiFill(EntityId id, const HykoColor* color) {
    if (services.scene == nullptr || color == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->ui) {
        entity->ui->fill = glm::vec4(color->r, color->g, color->b, color->a);
    }
}

void ScriptRuntime::Impl::SetUiVisible(EntityId id, int visible) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->ui) {
        entity->ui->visible = visible != 0;
    }
}

int ScriptRuntime::Impl::UiVisible(EntityId id) const {
    if (services.scene == nullptr) {
        return 0;
    }
    return services.scene->IsUiVisible(id) ? 1 : 0;
}

void ScriptRuntime::Impl::SetUiTextColor(EntityId id, const HykoColor* color) {
    if (services.scene == nullptr || color == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->ui) {
        entity->ui->textColor = glm::vec4(color->r, color->g, color->b, color->a);
    }
}
}  // namespace hyko
