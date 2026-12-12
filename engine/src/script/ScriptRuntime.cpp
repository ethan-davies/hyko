#include "hyko/ScriptRuntime.h"

#include "script/ScriptRuntimeImpl.h"

#include "hyko/ActionMap.h"
#include "hyko/AudioEngine.h"
#include "hyko/Log.h"
#include "hyko/Navigation2D.h"
#include "hyko/Navigation3D.h"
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
namespace {
static_assert(static_cast<int>(ScriptFieldType::Bool) == HykoFieldBool);
static_assert(static_cast<int>(ScriptFieldType::Int) == HykoFieldInt);
static_assert(static_cast<int>(ScriptFieldType::Float) == HykoFieldFloat);
static_assert(static_cast<int>(ScriptFieldType::Vec2) == HykoFieldVec2);
static_assert(static_cast<int>(ScriptFieldType::String) == HykoFieldString);
static_assert(static_cast<int>(ScriptFieldType::Entity) == HykoFieldEntity);
static_assert(static_cast<int>(ScriptFieldType::Vec3) == HykoFieldVec3);
static_assert(static_cast<int>(ScriptFieldType::Color) == HykoFieldColor);
static_assert(static_cast<int>(ScriptFieldType::Asset) == HykoFieldAsset);
static_assert(static_cast<int>(ScriptFieldType::Enum) == HykoFieldEnum);
static_assert(static_cast<int>(ScriptFieldType::Vector) == HykoFieldVector);

static_assert(static_cast<int>(ComponentType::Transform) == HykoComponentTransform);
static_assert(static_cast<int>(ComponentType::Sprite) == HykoComponentSprite);
static_assert(static_cast<int>(ComponentType::Tilemap) == HykoComponentTilemap);
static_assert(static_cast<int>(ComponentType::BoxCollider) == HykoComponentBoxCollider);
static_assert(static_cast<int>(ComponentType::Rigidbody) == HykoComponentRigidbody);
static_assert(static_cast<int>(ComponentType::Animator) == HykoComponentAnimator);
static_assert(static_cast<int>(ComponentType::Ui) == HykoComponentUi);
static_assert(static_cast<int>(ComponentType::Camera) == HykoComponentCamera);
static_assert(static_cast<int>(ComponentType::ParticleEmitter) == HykoComponentParticleEmitter);
static_assert(static_cast<int>(ComponentType::Shape) == HykoComponentShape);
}  // namespace

void ScriptRuntime::Impl::BuildHost() {
    host = {};
    host.user = this;
    host.log = [](void* user, int level, const char* message) {
        static_cast<Impl*>(user)->WriteLog(level, message);
    };
    host.createEntity = [](void* user, const char* name, EntityId parent) {
        return static_cast<Impl*>(user)->CreateEntity(name, parent);
    };
    host.destroyEntity = [](void* user, EntityId id) { static_cast<Impl*>(user)->DestroyEntity(id); };
    host.findEntity = [](void* user, const char* name) { return static_cast<Impl*>(user)->FindEntity(name); };
    host.entityName = [](void* user, EntityId id) { return static_cast<Impl*>(user)->EntityName(id); };
    host.setEntityName = [](void* user, EntityId id, const char* name) {
        static_cast<Impl*>(user)->SetEntityName(id, name);
    };
    host.getPosition = [](void* user, EntityId id, HykoVec2* out) {
        return static_cast<Impl*>(user)->GetPosition(id, out);
    };
    host.setPosition = [](void* user, EntityId id, const HykoVec2* value) {
        static_cast<Impl*>(user)->SetPosition(id, value);
    };
    host.getRotation = [](void* user, EntityId id, float* out) {
        return static_cast<Impl*>(user)->GetRotation(id, out);
    };
    host.setRotation = [](void* user, EntityId id, float radians) { static_cast<Impl*>(user)->SetRotation(id, radians); };
    host.getScale = [](void* user, EntityId id, HykoVec2* out) { return static_cast<Impl*>(user)->GetScale(id, out); };
    host.setScale = [](void* user, EntityId id, const HykoVec2* value) { static_cast<Impl*>(user)->SetScale(id, value); };
    host.getWorldPosition = [](void* user, EntityId id, HykoVec2* out) {
        return static_cast<Impl*>(user)->GetWorldPosition(id, out);
    };
    host.spritePath = [](void* user, EntityId id) { return static_cast<Impl*>(user)->SpritePath(id); };
    host.setSpritePath = [](void* user, EntityId id, const char* path) { static_cast<Impl*>(user)->SetSpritePath(id, path); };
    host.isActionHeld = [](void* user, const char* name) { return static_cast<Impl*>(user)->ActionHeld(name); };
    host.isActionPressed = [](void* user, const char* name) { return static_cast<Impl*>(user)->ActionPressed(name); };
    host.isActionReleased = [](void* user, const char* name) { return static_cast<Impl*>(user)->ActionReleased(name); };
    host.actionValue = [](void* user, const char* name) { return static_cast<Impl*>(user)->ActionValue(name); };
    host.pointer = [](void* user, HykoPointer* out) { static_cast<Impl*>(user)->ReadPointer(out); };
    host.instantiate = [](void* user, const char* path, const HykoVec2* position) {
        return static_cast<Impl*>(user)->Instantiate(path, position);
    };
    host.loadScene = [](void* user, const char* id) { return static_cast<Impl*>(user)->LoadScene(id); };
    host.loadSceneAsync = [](void* user, const char* id) { return static_cast<Impl*>(user)->LoadSceneAsync(id); };
    host.sceneLoadProgress = [](void* user) { return static_cast<Impl*>(user)->SceneLoadProgress(); };
    host.sceneLoadStatus = [](void* user) { return static_cast<Impl*>(user)->SceneLoadStatus(); };
    host.dontDestroy = [](void* user, EntityId id) { static_cast<Impl*>(user)->DontDestroy(id); };
    host.loadSceneAdditive = [](void* user, const char* id) { return static_cast<Impl*>(user)->LoadSceneAdditive(id); };
    host.unloadScene = [](void* user, const char* id) { return static_cast<Impl*>(user)->UnloadScene(id); };
    host.loadedSceneCount = [](void* user) { return static_cast<Impl*>(user)->LoadedSceneCount(); };
    host.loadedSceneAt = [](void* user, int index) { return static_cast<Impl*>(user)->LoadedSceneAt(index); };
    host.isSceneLoaded = [](void* user, const char* id) { return static_cast<Impl*>(user)->IsSceneLoaded(id); };
    host.isPersistent = [](void* user, EntityId id) { return static_cast<Impl*>(user)->IsPersistent(id); };
    host.loadDataAsset = [](void* user, const char* id, const char* expectedType, void* object, const HykoFieldDesc* fields, int fieldCount) {
        return static_cast<Impl*>(user)->LoadDataAsset(id, expectedType, object, fields, fieldCount);
    };
    host.setProgressBool = [](void* user, const char* key, int value) { static_cast<Impl*>(user)->SetProgressBool(key, value); };
    host.setProgressInt = [](void* user, const char* key, int value) { static_cast<Impl*>(user)->SetProgressInt(key, value); };
    host.setProgressFloat = [](void* user, const char* key, float value) { static_cast<Impl*>(user)->SetProgressFloat(key, value); };
    host.setProgressVec2 = [](void* user, const char* key, const HykoVec2* value) { static_cast<Impl*>(user)->SetProgressVec2(key, value); };
    host.setProgressString = [](void* user, const char* key, const char* value) { static_cast<Impl*>(user)->SetProgressString(key, value); };
    host.getProgressBool = [](void* user, const char* key, int fallback) { return static_cast<Impl*>(user)->GetProgressBool(key, fallback); };
    host.getProgressInt = [](void* user, const char* key, int fallback) { return static_cast<Impl*>(user)->GetProgressInt(key, fallback); };
    host.getProgressFloat = [](void* user, const char* key, float fallback) { return static_cast<Impl*>(user)->GetProgressFloat(key, fallback); };
    host.getProgressVec2 = [](void* user, const char* key, HykoVec2* out, const HykoVec2* fallback) {
        static_cast<Impl*>(user)->GetProgressVec2(key, out, fallback);
    };
    host.getProgressString = [](void* user, const char* key, const char* fallback) { return static_cast<Impl*>(user)->GetProgressString(key, fallback); };
    host.saveGame = [](void* user, const char* slot) { return static_cast<Impl*>(user)->SaveGame(slot); };
    host.loadGame = [](void* user, const char* slot) { return static_cast<Impl*>(user)->LoadGame(slot); };
    host.playSound = [](void* user, const char* path, float volume) { static_cast<Impl*>(user)->PlaySound(path, volume); };
    host.setBool = [](void* user, EntityId id, const char* name, int value) {
        static_cast<Impl*>(user)->SetBool(id, name, value);
    };
    host.setFloat = [](void* user, EntityId id, const char* name, float value) {
        static_cast<Impl*>(user)->SetFloat(id, name, value);
    };
    host.setTrigger = [](void* user, EntityId id, const char* name) { static_cast<Impl*>(user)->SetTrigger(id, name); };
    host.getBool = [](void* user, EntityId id, const char* name) { return static_cast<Impl*>(user)->GetBool(id, name); };
    host.getFloat = [](void* user, EntityId id, const char* name) { return static_cast<Impl*>(user)->GetFloat(id, name); };
    host.animatorState = [](void* user, EntityId id) { return static_cast<Impl*>(user)->AnimatorState(id); };
    host.setApplyRootMotion = [](void* user, EntityId id, int enabled) {
        static_cast<Impl*>(user)->SetApplyRootMotion(id, enabled);
    };
    host.getApplyRootMotion = [](void* user, EntityId id) {
        return static_cast<Impl*>(user)->GetApplyRootMotion(id);
    };
    host.rootMotionDelta = [](void* user, EntityId id, HykoVec3* out) {
        return static_cast<Impl*>(user)->RootMotionDelta(id, out);
    };
    host.rootMotionRotation = [](void* user, EntityId id, HykoQuat* out) {
        return static_cast<Impl*>(user)->RootMotionRotation(id, out);
    };
    host.setTwoBoneIkTarget = [](void* user, EntityId id, EntityId targetEntity, const HykoVec3* targetPosition, float weight) {
        static_cast<Impl*>(user)->SetTwoBoneIkTarget(id, targetEntity, targetPosition, weight);
    };
    host.setLookAtIkTarget = [](void* user, EntityId id, EntityId targetEntity, const HykoVec3* targetPosition, float weight) {
        static_cast<Impl*>(user)->SetLookAtIkTarget(id, targetEntity, targetPosition, weight);
    };
    host.setVelocity = [](void* user, EntityId id, const HykoVec2* value) { static_cast<Impl*>(user)->SetVelocity(id, value); };
    host.getVelocity = [](void* user, EntityId id, HykoVec2* out) { return static_cast<Impl*>(user)->GetVelocity(id, out); };
    host.raycast = [](void* user, const HykoVec2* origin, const HykoVec2* translation, HykoRayHit* out) {
        static_cast<Impl*>(user)->Raycast(origin, translation, out);
    };
    host.setGravity2D = [](void* user, const HykoVec2* gravity) {
        static_cast<Impl*>(user)->SetGravity2D(gravity);
    };
    host.addCameraShake = [](void* user, EntityId camera, float trauma) {
        static_cast<Impl*>(user)->AddCameraShake(camera, trauma);
    };
    host.setCameraFollowTarget = [](void* user, EntityId camera, EntityId target) {
        static_cast<Impl*>(user)->SetCameraFollowTarget(camera, target);
    };
    host.setCameraBounds = [](void* user, EntityId camera, const HykoVec2* min, const HykoVec2* max, int enabled) {
        static_cast<Impl*>(user)->SetCameraBounds(camera, min, max, enabled);
    };
    host.setCameraPixelPerfect = [](void* user, EntityId camera, int enabled, float pixelsPerUnit) {
        static_cast<Impl*>(user)->SetCameraPixelPerfect(camera, enabled, pixelsPerUnit);
    };
    host.setLight2DColor = [](void* user, EntityId id, const HykoVec3* color) {
        static_cast<Impl*>(user)->SetLight2DColor(id, color);
    };
    host.setLight2DIntensity = [](void* user, EntityId id, float intensity) {
        static_cast<Impl*>(user)->SetLight2DIntensity(id, intensity);
    };
    host.setLight2DRadius = [](void* user, EntityId id, float radius) {
        static_cast<Impl*>(user)->SetLight2DRadius(id, radius);
    };
    host.setAmbientLight2D = [](void* user, const HykoVec3* color, float intensity, int enabled) {
        static_cast<Impl*>(user)->SetAmbientLight2D(color, intensity, enabled);
    };
    host.getGravity2D = [](void* user, HykoVec2* out) {
        return static_cast<Impl*>(user)->GetGravity2D(out);
    };
    host.raycastMasked2D = [](void* user, const HykoVec2* origin, const HykoVec2* translation, std::uint64_t maskBits, HykoRayHit* out) {
        static_cast<Impl*>(user)->RaycastMasked2D(origin, translation, maskBits, out);
    };
    host.raycastAll2D = [](void* user, const HykoVec2* origin, const HykoVec2* translation, std::uint64_t maskBits, HykoRayHit* out, int capacity) {
        return static_cast<Impl*>(user)->RaycastAll2D(origin, translation, maskBits, out, capacity);
    };
    host.overlapCircle2D = [](void* user, const HykoVec2* center, float radius, std::uint64_t maskBits, EntityId* out, int capacity) {
        return static_cast<Impl*>(user)->OverlapCircle2D(center, radius, maskBits, out, capacity);
    };
    host.overlapBox2D = [](void* user, const HykoVec2* center, const HykoVec2* halfExtents, float angleRadians, std::uint64_t maskBits, EntityId* out, int capacity) {
        return static_cast<Impl*>(user)->OverlapBox2D(center, halfExtents, angleRadians, maskBits, out, capacity);
    };
    host.uiClicked = [](void* user, EntityId id) { return static_cast<Impl*>(user)->UiClicked(id); };
    host.setUiText = [](void* user, EntityId id, const char* text) { static_cast<Impl*>(user)->SetUiText(id, text); };
    host.setUiValue = [](void* user, EntityId id, float value) { static_cast<Impl*>(user)->SetUiValue(id, value); };
    host.time = [](void* user) { return static_cast<Impl*>(user)->Time(); };
    host.deltaTime = [](void* user) { return static_cast<Impl*>(user)->DeltaTime(); };
    host.timeScale = [](void* user) { return static_cast<Impl*>(user)->TimeScale(); };
    host.setTimeScale = [](void* user, float scale) { static_cast<Impl*>(user)->SetTimeScale(scale); };
    host.unscaledDeltaTime = [](void* user) { return static_cast<Impl*>(user)->UnscaledDeltaTime(); };
    host.entityExists = [](void* user, EntityId id) { return static_cast<Impl*>(user)->EntityExists(id); };
    host.getParent = [](void* user, EntityId id) { return static_cast<Impl*>(user)->GetParent(id); };
    host.setParent = [](void* user, EntityId id, EntityId parent) { return static_cast<Impl*>(user)->SetParent(id, parent); };
    host.childCount = [](void* user, EntityId id) { return static_cast<Impl*>(user)->ChildCount(id); };
    host.childAt = [](void* user, EntityId id, int index) { return static_cast<Impl*>(user)->ChildAt(id, index); };
    host.findEntitiesCount = [](void* user, const char* name) { return static_cast<Impl*>(user)->FindEntitiesCount(name); };
    host.findEntitiesAt = [](void* user, const char* name, int index) {
        return static_cast<Impl*>(user)->FindEntitiesAt(name, index);
    };
    host.getWorldRotation = [](void* user, EntityId id, float* out) {
        return static_cast<Impl*>(user)->GetWorldRotation(id, out);
    };
    host.getWorldScale = [](void* user, EntityId id, HykoVec2* out) {
        return static_cast<Impl*>(user)->GetWorldScale(id, out);
    };
    host.hasComponent = [](void* user, EntityId id, int type) { return static_cast<Impl*>(user)->HasComponent(id, type); };
    host.addComponent = [](void* user, EntityId id, int type) { return static_cast<Impl*>(user)->AddComponent(id, type); };
    host.removeComponent = [](void* user, EntityId id, int type) {
        return static_cast<Impl*>(user)->RemoveComponent(id, type);
    };
    host.hasBehavior = [](void* user, EntityId id, const char* name) {
        return static_cast<Impl*>(user)->HasBehaviorOn(id, name);
    };
    host.addBehavior = [](void* user, EntityId id, const char* name) {
        return static_cast<Impl*>(user)->AddBehaviorOn(id, name);
    };
    host.removeBehavior = [](void* user, EntityId id, const char* name) {
        return static_cast<Impl*>(user)->RemoveBehaviorOn(id, name);
    };
    host.getSpriteTint = [](void* user, EntityId id, HykoColor* out) {
        return static_cast<Impl*>(user)->GetSpriteTint(id, out);
    };
    host.setSpriteTint = [](void* user, EntityId id, const HykoColor* color) {
        static_cast<Impl*>(user)->SetSpriteTint(id, color);
    };
    host.getSpriteFrame = [](void* user, EntityId id) { return static_cast<Impl*>(user)->GetSpriteFrame(id); };
    host.setSpriteFrame = [](void* user, EntityId id, int frame) { static_cast<Impl*>(user)->SetSpriteFrame(id, frame); };
    host.getSpriteAnimation = [](void* user, EntityId id) { return static_cast<Impl*>(user)->GetSpriteAnimation(id); };
    host.setSpriteAnimation = [](void* user, EntityId id, const char* clip) {
        static_cast<Impl*>(user)->SetSpriteAnimation(id, clip);
    };
    host.getSpriteFlipX = [](void* user, EntityId id) { return static_cast<Impl*>(user)->GetSpriteFlipX(id); };
    host.setSpriteFlipX = [](void* user, EntityId id, int flip) { static_cast<Impl*>(user)->SetSpriteFlipX(id, flip); };
    host.getSpriteFlipY = [](void* user, EntityId id) { return static_cast<Impl*>(user)->GetSpriteFlipY(id); };
    host.setSpriteFlipY = [](void* user, EntityId id, int flip) { static_cast<Impl*>(user)->SetSpriteFlipY(id, flip); };
    host.getSortingLayer = [](void* user, EntityId id) { return static_cast<Impl*>(user)->GetSortingLayer(id); };
    host.setSortingLayer = [](void* user, EntityId id, const char* layer) {
        static_cast<Impl*>(user)->SetSortingLayer(id, layer);
    };
    host.getOrderInLayer = [](void* user, EntityId id) { return static_cast<Impl*>(user)->GetOrderInLayer(id); };
    host.setOrderInLayer = [](void* user, EntityId id, int order) { static_cast<Impl*>(user)->SetOrderInLayer(id, order); };
    host.applyForce = [](void* user, EntityId id, const HykoVec2* force) { static_cast<Impl*>(user)->ApplyForce(id, force); };
    host.applyImpulse = [](void* user, EntityId id, const HykoVec2* impulse) {
        static_cast<Impl*>(user)->ApplyImpulse(id, impulse);
    };
    host.getGravityScale = [](void* user, EntityId id) { return static_cast<Impl*>(user)->GetGravityScale(id); };
    host.setGravityScale = [](void* user, EntityId id, float scale) {
        static_cast<Impl*>(user)->SetGravityScale(id, scale);
    };
    host.getAngularVelocity = [](void* user, EntityId id) { return static_cast<Impl*>(user)->GetAngularVelocity(id); };
    host.setAngularVelocity = [](void* user, EntityId id, float omega) {
        static_cast<Impl*>(user)->SetAngularVelocity(id, omega);
    };
    host.primaryCamera = [](void* user) { return static_cast<Impl*>(user)->PrimaryCamera(); };
    host.setPrimaryCamera = [](void* user, EntityId id) { static_cast<Impl*>(user)->SetPrimaryCamera(id); };
    host.getCameraSize = [](void* user, EntityId id) { return static_cast<Impl*>(user)->GetCameraSize(id); };
    host.setCameraSize = [](void* user, EntityId id, float size) { static_cast<Impl*>(user)->SetCameraSize(id, size); };
    host.tileAt = [](void* user, EntityId id, int x, int y) { return static_cast<Impl*>(user)->TileAt(id, x, y); };
    host.setTile = [](void* user, EntityId id, int x, int y, int frame) {
        static_cast<Impl*>(user)->SetTile(id, x, y, frame);
    };
    host.getParticleRate = [](void* user, EntityId id) { return static_cast<Impl*>(user)->GetParticleRate(id); };
    host.setParticleRate = [](void* user, EntityId id, float rate) { static_cast<Impl*>(user)->SetParticleRate(id, rate); };
    host.particleCount = [](void* user, EntityId id) { return static_cast<Impl*>(user)->ParticleCount(id); };
    host.setParticleColors = [](void* user, EntityId id, const HykoColor* start, const HykoColor* end) {
        static_cast<Impl*>(user)->SetParticleColors(id, start, end);
    };
    host.getUiText = [](void* user, EntityId id) { return static_cast<Impl*>(user)->GetUiText(id); };
    host.getUiValue = [](void* user, EntityId id) { return static_cast<Impl*>(user)->GetUiValue(id); };
    host.uiHovered = [](void* user, EntityId id) { return static_cast<Impl*>(user)->UiHovered(id); };
    host.uiFocused = [](void* user, EntityId id) { return static_cast<Impl*>(user)->UiFocused(id); };
    host.setUiColor = [](void* user, EntityId id, const HykoColor* color) { static_cast<Impl*>(user)->SetUiColor(id, color); };
    host.setUiFill = [](void* user, EntityId id, const HykoColor* color) { static_cast<Impl*>(user)->SetUiFill(id, color); };
    host.setUiVisible = [](void* user, EntityId id, int visible) { static_cast<Impl*>(user)->SetUiVisible(id, visible); };
    host.uiVisible = [](void* user, EntityId id) { return static_cast<const Impl*>(user)->UiVisible(id); };
    host.setUiTextColor = [](void* user, EntityId id, const HykoColor* color) { static_cast<Impl*>(user)->SetUiTextColor(id, color); };
    host.emitEvent = [](void* user, const char* name, const char* payload) {
        static_cast<Impl*>(user)->EmitEvent(name, payload);
    };
    host.setActive = [](void* user, EntityId id, int active) { static_cast<Impl*>(user)->SetActive(id, active); };
    host.isActiveSelf = [](void* user, EntityId id) { return static_cast<const Impl*>(user)->IsActiveSelf(id); };
    host.isActive = [](void* user, EntityId id) { return static_cast<const Impl*>(user)->IsActive(id); };
    host.entityTag = [](void* user, EntityId id) { return static_cast<Impl*>(user)->EntityTag(id); };
    host.setEntityTag = [](void* user, EntityId id, const char* tag) { static_cast<Impl*>(user)->SetEntityTag(id, tag); };
    host.hasTag = [](void* user, EntityId id, const char* tag) { return static_cast<const Impl*>(user)->HasTag(id, tag); };
    host.findByTagCount = [](void* user, const char* tag) { return static_cast<const Impl*>(user)->FindByTagCount(tag); };
    host.findByTagAt = [](void* user, const char* tag, int index) {
        return static_cast<const Impl*>(user)->FindByTagAt(tag, index);
    };
    host.playMusic = [](void* user, const char* path, float volume, int loop) {
        return static_cast<Impl*>(user)->PlayMusic(path, volume, loop);
    };
    host.crossfadeMusic = [](void* user, const char* path, float seconds, float volume) {
        return static_cast<Impl*>(user)->CrossfadeMusic(path, seconds, volume);
    };
    host.fadeOutVoice = [](void* user, std::uint64_t voice, float seconds) {
        static_cast<Impl*>(user)->FadeOutVoice(voice, seconds);
    };
    host.stopVoice = [](void* user, std::uint64_t voice) { static_cast<Impl*>(user)->StopVoice(voice); };
    host.pauseVoice = [](void* user, std::uint64_t voice) { static_cast<Impl*>(user)->PauseVoice(voice); };
    host.resumeVoice = [](void* user, std::uint64_t voice) { static_cast<Impl*>(user)->ResumeVoice(voice); };
    host.setVoiceVolume = [](void* user, std::uint64_t voice, float volume) {
        static_cast<Impl*>(user)->SetVoiceVolume(voice, volume);
    };
    host.setVoicePitch = [](void* user, std::uint64_t voice, float pitch) {
        static_cast<Impl*>(user)->SetVoicePitch(voice, pitch);
    };
    host.setVoicePan = [](void* user, std::uint64_t voice, float pan) { static_cast<Impl*>(user)->SetVoicePan(voice, pan); };
    host.setVoiceLooping = [](void* user, std::uint64_t voice, int loop) {
        static_cast<Impl*>(user)->SetVoiceLooping(voice, loop);
    };
    host.setAudioBusVolume = [](void* user, int bus, float volume) {
        static_cast<Impl*>(user)->SetAudioBusVolume(bus, volume);
    };
    host.audioBusVolume = [](void* user, int bus) { return static_cast<const Impl*>(user)->AudioBusVolume(bus); };
    host.setAudioBusMuted = [](void* user, int bus, int muted) { static_cast<Impl*>(user)->SetAudioBusMuted(bus, muted); };
    host.audioBusMuted = [](void* user, int bus) { return static_cast<const Impl*>(user)->AudioBusMuted(bus); };
    host.saveAudioSettings = [](void* user) { return static_cast<Impl*>(user)->SaveAudioSettings(); };
    host.loadAudioSettings = [](void* user) { return static_cast<Impl*>(user)->LoadAudioSettings(); };
    host.getPosition3D = [](void* user, EntityId id, HykoVec3* out) {
        return static_cast<const Impl*>(user)->GetPosition3D(id, out);
    };
    host.setPosition3D = [](void* user, EntityId id, const HykoVec3* value) {
        static_cast<Impl*>(user)->SetPosition3D(id, value);
    };
    host.getRotation3D = [](void* user, EntityId id, HykoQuat* out) {
        return static_cast<const Impl*>(user)->GetRotation3D(id, out);
    };
    host.setRotation3D = [](void* user, EntityId id, const HykoQuat* value) {
        static_cast<Impl*>(user)->SetRotation3D(id, value);
    };
    host.getScale3D = [](void* user, EntityId id, HykoVec3* out) {
        return static_cast<const Impl*>(user)->GetScale3D(id, out);
    };
    host.setScale3D = [](void* user, EntityId id, const HykoVec3* value) {
        static_cast<Impl*>(user)->SetScale3D(id, value);
    };
    host.getWorldPosition3D = [](void* user, EntityId id, HykoVec3* out) {
        return static_cast<const Impl*>(user)->GetWorldPosition3D(id, out);
    };
    host.getWorldRotation3D = [](void* user, EntityId id, HykoQuat* out) {
        return static_cast<const Impl*>(user)->GetWorldRotation3D(id, out);
    };
    host.getWorldScale3D = [](void* user, EntityId id, HykoVec3* out) {
        return static_cast<const Impl*>(user)->GetWorldScale3D(id, out);
    };
    host.setVelocity3D = [](void* user, EntityId id, const HykoVec3* value) {
        static_cast<Impl*>(user)->SetVelocity3D(id, value);
    };
    host.getVelocity3D = [](void* user, EntityId id, HykoVec3* out) {
        return static_cast<const Impl*>(user)->GetVelocity3D(id, out);
    };
    host.applyForce3D = [](void* user, EntityId id, const HykoVec3* force) {
        static_cast<Impl*>(user)->ApplyForce3D(id, force);
    };
    host.applyImpulse3D = [](void* user, EntityId id, const HykoVec3* impulse) {
        static_cast<Impl*>(user)->ApplyImpulse3D(id, impulse);
    };
    host.getGravityScale3D = [](void* user, EntityId id) { return static_cast<const Impl*>(user)->GetGravityScale3D(id); };
    host.setGravityScale3D = [](void* user, EntityId id, float scale) {
        static_cast<Impl*>(user)->SetGravityScale3D(id, scale);
    };
    host.getAngularVelocity3D = [](void* user, EntityId id, HykoVec3* out) {
        return static_cast<const Impl*>(user)->GetAngularVelocity3D(id, out);
    };
    host.setAngularVelocity3D = [](void* user, EntityId id, const HykoVec3* omega) {
        static_cast<Impl*>(user)->SetAngularVelocity3D(id, omega);
    };
    host.raycast3D = [](void* user, const HykoVec3* origin, const HykoVec3* translation, HykoRayHit3D* out) {
        static_cast<const Impl*>(user)->Raycast3D(origin, translation, 0xFFFFFFFFu, out);
    };
    host.setGravity3D = [](void* user, const HykoVec3* gravity) { static_cast<Impl*>(user)->SetGravity3D(gravity); };
    host.getGravity3D = [](void* user, HykoVec3* out) { return static_cast<const Impl*>(user)->GetGravity3D(out); };
    host.raycastMasked3D = [](void* user, const HykoVec3* origin, const HykoVec3* translation, std::uint32_t maskBits, HykoRayHit3D* out) {
        static_cast<const Impl*>(user)->Raycast3D(origin, translation, maskBits, out);
    };
    host.raycastAll3D = [](void* user, const HykoVec3* origin, const HykoVec3* translation, std::uint32_t maskBits, HykoRayHit3D* out, int capacity) {
        return static_cast<const Impl*>(user)->RaycastAll3D(origin, translation, maskBits, out, capacity);
    };
    host.sphereCast3D = [](void* user, const HykoVec3* origin, float radius, const HykoVec3* translation, std::uint32_t maskBits, HykoRayHit3D* out) {
        static_cast<const Impl*>(user)->SphereCast3D(origin, radius, translation, maskBits, out);
    };
    host.overlapSphere3D = [](void* user, const HykoVec3* center, float radius, std::uint32_t maskBits, EntityId* out, int capacity) {
        return static_cast<const Impl*>(user)->OverlapSphere3D(center, radius, maskBits, out, capacity);
    };
    host.overlapBox3D = [](void* user, const HykoVec3* center, const HykoVec3* halfExtents, const HykoQuat* rotation, std::uint32_t maskBits, EntityId* out, int capacity) {
        return static_cast<const Impl*>(user)->OverlapBox3D(center, halfExtents, rotation, maskBits, out, capacity);
    };
    host.setCharacterVelocity3D = [](void* user, EntityId id, const HykoVec3* velocity) {
        static_cast<Impl*>(user)->SetCharacterVelocity3D(id, velocity);
    };
    host.characterGrounded3D = [](void* user, EntityId id) { return static_cast<const Impl*>(user)->CharacterGrounded3D(id); };
    host.characterGroundNormal3D = [](void* user, EntityId id, HykoVec3* out) {
        return static_cast<const Impl*>(user)->CharacterGroundNormal3D(id, out);
    };
    host.fadeOut = [](void* user, float seconds, const HykoVec3* color) {
        static_cast<Impl*>(user)->FadeOut(seconds, color);
    };
    host.fadeIn = [](void* user, float seconds, const HykoVec3* color) {
        static_cast<Impl*>(user)->FadeIn(seconds, color);
    };
    host.wipeOut = [](void* user, float seconds, const HykoVec2* direction, const HykoVec3* color) {
        static_cast<Impl*>(user)->WipeOut(seconds, direction, color);
    };
    host.wipeIn = [](void* user, float seconds, const HykoVec2* direction, const HykoVec3* color) {
        static_cast<Impl*>(user)->WipeIn(seconds, direction, color);
    };
    host.playParticles = [](void* user, EntityId id) { static_cast<Impl*>(user)->PlayParticles(id); };
    host.stopParticles = [](void* user, EntityId id) { static_cast<Impl*>(user)->StopParticles(id); };
    host.burstParticles = [](void* user, EntityId id, int count) { static_cast<Impl*>(user)->BurstParticles(id, count); };
    host.setText = [](void* user, EntityId id, const char* text) { static_cast<Impl*>(user)->SetText(id, text); };
    host.getText = [](void* user, EntityId id) { return static_cast<Impl*>(user)->GetText(id); };
    host.debugLine = [](void* user, const HykoVec3* start, const HykoVec3* end, const HykoColor* color, float duration) {
        static_cast<Impl*>(user)->DebugLine(start, end, color, duration);
    };
    host.debugRect = [](void* user, const HykoVec2* center, const HykoVec2* halfExtents, float rotationRadians, const HykoColor* color, float duration) {
        static_cast<Impl*>(user)->DebugRect(center, halfExtents, rotationRadians, color, duration);
    };
    host.debugCircle = [](void* user, const HykoVec3* center, float radius, const HykoColor* color, float duration) {
        static_cast<Impl*>(user)->DebugCircle(center, radius, color, duration);
    };
    host.debugBox = [](void* user, const HykoVec3* center, const HykoVec3* halfExtents, const HykoQuat* rotation, const HykoColor* color, float duration) {
        static_cast<Impl*>(user)->DebugBox(center, halfExtents, rotation, color, duration);
    };
    host.debugSphere = [](void* user, const HykoVec3* center, float radius, const HykoColor* color, float duration) {
        static_cast<Impl*>(user)->DebugSphere(center, radius, color, duration);
    };
    host.getScriptField = [](void* user, EntityId id, const char* behavior, const char* field, HykoValue* out) {
        return static_cast<Impl*>(user)->GetScriptField(id, behavior, field, out);
    };
    host.setScriptField = [](void* user, EntityId id, const char* behavior, const char* field, const HykoValue* value) {
        return static_cast<Impl*>(user)->SetScriptField(id, behavior, field, value);
    };
    host.uiChecked = [](void* user, EntityId id) { return static_cast<Impl*>(user)->UiChecked(id); };
    host.setUiChecked = [](void* user, EntityId id, int checked) { static_cast<Impl*>(user)->SetUiChecked(id, checked); };
    host.getUiScroll = [](void* user, EntityId id, HykoVec2* out) { static_cast<Impl*>(user)->GetUiScroll(id, out); };
    host.setUiScroll = [](void* user, EntityId id, const HykoVec2* value) { static_cast<Impl*>(user)->SetUiScroll(id, value); };
    host.setDisplayMode = [](void* user, int mode) { static_cast<Impl*>(user)->SetDisplayMode(mode); };
    host.displayMode = [](void* user) { return static_cast<Impl*>(user)->DisplayModeValue(); };
    host.setResolution = [](void* user, int width, int height) { static_cast<Impl*>(user)->SetResolution(width, height); };
    host.windowWidth = [](void* user) { return static_cast<Impl*>(user)->WindowWidth(); };
    host.windowHeight = [](void* user) { return static_cast<Impl*>(user)->WindowHeight(); };
    host.setWindowIcon = [](void* user, const char* path) { return static_cast<Impl*>(user)->SetWindowIcon(path); };
    host.setCursorVisible = [](void* user, int visible) { static_cast<Impl*>(user)->SetCursorVisible(visible); };
    host.cursorVisible = [](void* user) { return static_cast<Impl*>(user)->CursorVisible(); };
    host.setCursorLocked = [](void* user, int locked) { static_cast<Impl*>(user)->SetCursorLocked(locked); };
    host.cursorLocked = [](void* user) { return static_cast<Impl*>(user)->CursorLocked(); };
    host.clearActionBindings = [](void* user, const char* name) {
        return static_cast<Impl*>(user)->ClearActionBindings(name);
    };
    host.bindActionKey = [](void* user, const char* name, int key, float scale) {
        return static_cast<Impl*>(user)->BindActionKey(name, key, scale);
    };
    host.bindActionPadButton = [](void* user, const char* name, int button, int padSlot, float scale) {
        return static_cast<Impl*>(user)->BindActionPadButton(name, button, padSlot, scale);
    };
    host.bindActionPadAxis = [](void* user, const char* name, int axis, int padSlot, float scale, float deadzone) {
        return static_cast<Impl*>(user)->BindActionPadAxis(name, axis, padSlot, scale, deadzone);
    };
    host.saveInputOverrides = [](void* user) { return static_cast<Impl*>(user)->SaveInputOverrides(); };
    host.loadInputOverrides = [](void* user) { return static_cast<Impl*>(user)->LoadInputOverrides(); };
    host.beginRebind = [](void* user, const char* name) { static_cast<Impl*>(user)->BeginRebind(name); };
    host.pollRebind = [](void* user) { return static_cast<Impl*>(user)->PollRebind(); };
    host.cancelRebind = [](void* user) { static_cast<Impl*>(user)->CancelRebind(); };
    host.setGamepadRumble = [](void* user, int slot, float lowFreq, float highFreq, float durationSec) {
        static_cast<Impl*>(user)->SetGamepadRumble(slot, lowFreq, highFreq, durationSec);
    };
    host.setLanguage = [](void* user, const char* language) { return static_cast<Impl*>(user)->SetLanguage(language); };
    host.language = [](void* user) { return static_cast<Impl*>(user)->Language(); };
    host.localize = [](void* user, const char* id, const char* fallback) {
        return static_cast<Impl*>(user)->Localize(id, fallback);
    };
    host.setUiDisabled = [](void* user, EntityId id, int disabled) {
        static_cast<Impl*>(user)->SetUiDisabled(id, disabled);
    };
    host.uiDisabled = [](void* user, EntityId id) { return static_cast<Impl*>(user)->UiDisabled(id); };
    host.saveGameBinary = [](void* user, const char* slot) { return static_cast<Impl*>(user)->SaveGameBinary(slot); };
    host.loadGameBinary = [](void* user, const char* slot) { return static_cast<Impl*>(user)->LoadGameBinary(slot); };
    host.findPath2D = [](void* user, const HykoVec2* start, const HykoVec2* goal, int allowDiagonal, HykoVec2* out, int capacity) {
        return static_cast<Impl*>(user)->FindPath2D(start, goal, allowDiagonal, out, capacity);
    };
    host.setNavDestination2D = [](void* user, EntityId id, const HykoVec2* goal) {
        return static_cast<Impl*>(user)->SetNavDestination2D(id, goal);
    };
    host.clearNavDestination2D = [](void* user, EntityId id) { static_cast<Impl*>(user)->ClearNavDestination2D(id); };
    host.navAgentHasPath2D = [](void* user, EntityId id) { return static_cast<Impl*>(user)->NavAgentHasPath2D(id); };
    host.findPath3D = [](void* user, const HykoVec3* start, const HykoVec3* goal, HykoVec3* out, int capacity) {
        return static_cast<Impl*>(user)->FindPath3D(start, goal, out, capacity);
    };
    host.setNavDestination3D = [](void* user, EntityId id, const HykoVec3* goal) {
        return static_cast<Impl*>(user)->SetNavDestination3D(id, goal);
    };
    host.clearNavDestination3D = [](void* user, EntityId id) { static_cast<Impl*>(user)->ClearNavDestination3D(id); };
    host.navAgentHasPath3D = [](void* user, EntityId id) { return static_cast<Impl*>(user)->NavAgentHasPath3D(id); };
    host.bakeNavMesh3D = [](void* user) { return static_cast<Impl*>(user)->BakeNavMesh3D(); };
}


ScriptRuntime::ScriptRuntime()
    : m_Impl(std::make_unique<Impl>()) {}

ScriptRuntime::~ScriptRuntime() {
    if (m_Impl != nullptr) {
        m_Impl->DestroyAll();
        m_Impl->playing = false;
        m_Impl->EraseLibraryRecords();
        m_Impl->behaviors.clear();
        m_Impl->CloseLibrary();
    }
}

void ScriptRuntime::Bind(Services services) {
    m_Impl->services = std::move(services);
}

void ScriptRuntime::Register(const HykoBehaviorDesc& desc) {
    m_Impl->AddRecord(desc, false);
}

bool ScriptRuntime::Load(const std::filesystem::path& libraryPath) {
    const bool resume = m_Impl->playing;
    if (resume) {
        m_Impl->PullAll();
        m_Impl->DestroyLibraryInstances();
    }
    if (!m_Impl->OpenLibrary(libraryPath)) {
        if (resume) {
            m_Impl->CreateMissing();
            m_Impl->Flush();
        }
        return false;
    }
    if (resume) {
        m_Impl->CreateMissing();
        m_Impl->Flush();
    }
    return true;
}

void ScriptRuntime::Unload() {
    if (m_Impl->playing) {
        m_Impl->PullAll();
        m_Impl->DestroyLibraryInstances();
    }
    m_Impl->EraseLibraryRecords();
    m_Impl->CloseLibrary();
    m_Impl->missing.clear();
}

bool ScriptRuntime::IsPlaying() const {
    return m_Impl->playing;
}

void ScriptRuntime::Start() {
    m_Impl->playing = true;
    m_Impl->ResetClock();
    m_Impl->overlaps.clear();
    m_Impl->pendingDestroy.clear();
    m_Impl->pendingEvents.clear();
    m_Impl->debugOverlay.Clear();
    m_Impl->CreateMissing();
    m_Impl->Flush();
}

void ScriptRuntime::Tick(float dt) {
    if (!m_Impl->playing || m_Impl->services.scene == nullptr) {
        return;
    }
    m_Impl->debugOverlay.Expire(dt);
    m_Impl->lastDt = dt;
    m_Impl->elapsedTime += dt;
    const std::size_t count = m_Impl->instances.size();
    ++m_Impl->depth;
    for (std::size_t index = 0; index < count; ++index) {
        if (index >= m_Impl->instances.size()) {
            break;
        }
        LiveInstance& instance = m_Impl->instances[index];
        if (!instance.started || instance.object == nullptr || instance.record == nullptr || instance.record->onUpdate == nullptr) {
            continue;
        }
        if (m_Impl->Pending(instance.entity) || !m_Impl->IsEntityActive(instance.entity)) {
            continue;
        }
        void* object = instance.object;
        auto* onUpdate = instance.record->onUpdate;
        const EntityId entity = instance.entity;
        onUpdate(object, &m_Impl->host, entity, dt);
    }
    --m_Impl->depth;
    m_Impl->Flush();
    UpdateNavigation2D(*m_Impl->services.scene, dt);
    if (m_Impl->navigation3D) {
        m_Impl->navigation3D->Update(*m_Impl->services.scene, dt);
    }
    if (m_Impl->services.physics == nullptr) {
        m_Impl->DispatchCollisions();
    }
    m_Impl->Flush();
}

void ScriptRuntime::DispatchPhysics() {
    if (!m_Impl->playing) {
        return;
    }
    m_Impl->DispatchPhysicsContacts();
    m_Impl->Flush();
}

void ScriptRuntime::DispatchAnimationEvents() {
    if (!m_Impl->playing || m_Impl->services.scene == nullptr) {
        return;
    }
    m_Impl->DispatchAnimationEvents();
    m_Impl->Flush();
}

void ScriptRuntime::Stop() {
    m_Impl->DestroyAll();
    m_Impl->overlaps.clear();
    m_Impl->pendingEvents.clear();
    m_Impl->debugOverlay.Clear();
    m_Impl->ResetClock();
    m_Impl->playing = false;
}

const DebugDraw& ScriptRuntime::DebugOverlay() const {
    return m_Impl->debugOverlay;
}

Navigation3D& ScriptRuntime::Navigation() {
    return *m_Impl->navigation3D;
}

const Navigation3D& ScriptRuntime::Navigation() const {
    return *m_Impl->navigation3D;
}

void ScriptRuntime::Impl::FixedStepBridge(void* user, float fixedDt) {
    static_cast<Impl*>(user)->FixedTick(fixedDt);
}

float ScriptRuntime::ScaleDelta(float unscaledDt) {
    if (!(unscaledDt >= 0.0f)) {
        unscaledDt = 0.0f;
    }
    m_Impl->unscaledDt = unscaledDt;
    return unscaledDt * m_Impl->timeScale;
}

float ScriptRuntime::TimeScale() const {
    return m_Impl->timeScale;
}

void ScriptRuntime::SetTimeScale(float scale) {
    m_Impl->SetTimeScale(scale);
}

void ScriptRuntime::StepFixed(float scaledDt, EventBus* events) {
    if (!m_Impl->playing || m_Impl->services.scene == nullptr) {
        return;
    }
    if (!(scaledDt >= 0.0f)) {
        scaledDt = 0.0f;
    }
    PhysicsWorld* physics = m_Impl->services.physics;
    PhysicsWorld3D* physics3D = m_Impl->services.physics3D;
    if (physics != nullptr) {
        physics->Step(*m_Impl->services.scene, scaledDt, events, &Impl::FixedStepBridge, m_Impl.get());
        DispatchPhysics();
    }
    if (physics3D != nullptr) {
        if (physics != nullptr) {
            physics3D->Step(*m_Impl->services.scene, scaledDt, events);
        } else {
            physics3D->Step(*m_Impl->services.scene, scaledDt, events, &Impl::FixedStepBridge, m_Impl.get());
        }
        m_Impl->DispatchPhysics3DContacts();
        m_Impl->Flush();
    }
    if (physics != nullptr || physics3D != nullptr) {
        return;
    }

    m_Impl->fixedAccumulator += scaledDt;
    int steps = 0;
    while (m_Impl->fixedAccumulator >= PhysicsWorld::kFixedDeltaTime && steps < PhysicsWorld::kMaxFixedSteps) {
        m_Impl->FixedTick(PhysicsWorld::kFixedDeltaTime);
        m_Impl->fixedAccumulator -= PhysicsWorld::kFixedDeltaTime;
        ++steps;
    }
    if (steps == PhysicsWorld::kMaxFixedSteps && m_Impl->fixedAccumulator > PhysicsWorld::kFixedDeltaTime) {
        m_Impl->fixedAccumulator = PhysicsWorld::kFixedDeltaTime;
    }
}

std::size_t ScriptRuntime::ApplySceneSwitches(std::size_t maxLoads, glm::vec4& clearColor) {
    if (m_Impl == nullptr) {
        return 0;
    }
    return m_Impl->ApplySceneSwitches(maxLoads, clearColor);
}

bool ScriptRuntime::LoadSceneAsync(const char* id) {
    return m_Impl != nullptr && m_Impl->LoadSceneAsync(id) != 0;
}

bool ScriptRuntime::PumpAsyncSceneLoad(glm::vec4& clearColor) {
    return m_Impl != nullptr && m_Impl->PumpAsyncSceneLoad(clearColor);
}

float ScriptRuntime::SceneLoadProgress() const {
    return m_Impl != nullptr ? m_Impl->SceneLoadProgress() : 0.0f;
}

const char* ScriptRuntime::SceneLoadStatus() const {
    return m_Impl != nullptr ? m_Impl->SceneLoadStatus() : "";
}

const std::vector<std::string>& ScriptRuntime::BehaviorNames() const {
    return m_Impl->names;
}

bool ScriptRuntime::HasBehavior(std::string_view name) const {
    return m_Impl->FindRecord(name) != nullptr;
}

bool ScriptRuntime::FillDefaults(ScriptComponent& component) const {
    const BehaviorRecord* record = m_Impl->FindRecord(component.behavior);
    if (record == nullptr || record->create == nullptr || record->destroy == nullptr) {
        return false;
    }
    void* object = record->create();
    if (object == nullptr) {
        return false;
    }
    std::vector<ScriptField> fields;
    for (const FieldRecord& field : record->fields) {
        if (field.get == nullptr) {
            continue;
        }
        HykoValue value{};
        field.get(object, &value);
        value.type = field.type;
        fields.push_back(FromValue(field.name, value));
    }
    record->destroy(object);
    component.fields = std::move(fields);
    return true;
}

void ScriptRuntime::MergeFields(ScriptComponent& component) const {
    ScriptComponent defaults;
    defaults.behavior = component.behavior;
    if (!FillDefaults(defaults)) {
        return;
    }
    std::vector<ScriptField> merged;
    merged.reserve(defaults.fields.size());
    for (const ScriptField& field : defaults.fields) {
        const ScriptField* existing = nullptr;
        for (const ScriptField& candidate : component.fields) {
            if (candidate.name == field.name) {
                existing = &candidate;
                break;
            }
        }
        const bool sameShape = existing != nullptr && existing->type == field.type &&
            (field.type != ScriptFieldType::Vector || existing->elementType == field.elementType) &&
            (field.type != ScriptFieldType::Asset || existing->assetKind == field.assetKind);
        if (sameShape) {
            ScriptField kept = *existing;
            if (kept.type == ScriptFieldType::Enum ||
                (kept.type == ScriptFieldType::Vector && kept.elementType == static_cast<int>(ScriptFieldType::Enum))) {
                kept.enumNames = field.enumNames;
            }
            merged.push_back(std::move(kept));
        } else {
            merged.push_back(field);
        }
    }
    if (merged != component.fields) {
        component.fields = std::move(merged);
    }
}

void ScriptRuntime::RegisterDataAsset(const HykoDataAssetDesc& desc) {
    m_Impl->AddDataAssetRecord(desc, false);
}

const std::vector<std::string>& ScriptRuntime::DataAssetNames() const {
    return m_Impl->dataAssetNames;
}

bool ScriptRuntime::HasDataAsset(std::string_view name) const {
    return m_Impl->FindDataAssetRecord(name) != nullptr;
}

bool ScriptRuntime::FillDataAssetDefaults(std::string_view type, std::vector<ScriptField>& fields) const {
    const DataAssetRecord* record = m_Impl->FindDataAssetRecord(type);
    if (record == nullptr || record->create == nullptr || record->destroy == nullptr) {
        return false;
    }
    void* object = record->create();
    if (object == nullptr) {
        return false;
    }
    fields.clear();
    fields.reserve(record->fields.size());
    for (const FieldRecord& field : record->fields) {
        if (field.get == nullptr) {
            continue;
        }
        HykoValue value{};
        field.get(object, &value);
        value.type = field.type;
        fields.push_back(FromValue(field.name, value));
    }
    record->destroy(object);
    return true;
}

void ScriptRuntime::MergeDataAssetFields(std::string_view type, std::vector<ScriptField>& fields) const {
    std::vector<ScriptField> defaults;
    if (!FillDataAssetDefaults(type, defaults)) {
        return;
    }
    std::vector<ScriptField> merged;
    merged.reserve(defaults.size());
    for (const ScriptField& field : defaults) {
        const ScriptField* existing = nullptr;
        for (const ScriptField& candidate : fields) {
            if (candidate.name == field.name) {
                existing = &candidate;
                break;
            }
        }
        const bool sameShape = existing != nullptr && existing->type == field.type &&
            (field.type != ScriptFieldType::Vector || existing->elementType == field.elementType) &&
            (field.type != ScriptFieldType::Asset || existing->assetKind == field.assetKind);
        if (sameShape) {
            ScriptField kept = *existing;
            if (kept.type == ScriptFieldType::Enum ||
                (kept.type == ScriptFieldType::Vector && kept.elementType == static_cast<int>(ScriptFieldType::Enum))) {
                kept.enumNames = field.enumNames;
            }
            merged.push_back(std::move(kept));
        } else {
            merged.push_back(field);
        }
    }
    if (merged != fields) {
        fields = std::move(merged);
    }
}

void ScriptRuntime::PushFields(EntityId id) {
    if (m_Impl->services.scene == nullptr) {
        return;
    }
    const Entity* entity = m_Impl->services.scene->Find(id);
    if (entity == nullptr) {
        return;
    }
    for (const LiveInstance& instance : m_Impl->instances) {
        if (instance.entity != id) {
            continue;
        }
        const ScriptComponent* component = FindScript(*entity, instance.behavior);
        if (component != nullptr) {
            m_Impl->Apply(instance, *component);
        }
    }
}

void ScriptRuntime::PullFields(EntityId id) {
    for (LiveInstance& instance : m_Impl->instances) {
        if (instance.entity == id) {
            m_Impl->PullInstance(instance);
        }
    }
}

void ScriptRuntime::RemoveInstance(EntityId id, std::string_view behavior) {
    std::vector<LiveInstance> doomed;
    for (auto it = m_Impl->instances.begin(); it != m_Impl->instances.end();) {
        if (it->entity == id && it->behavior == behavior) {
            doomed.push_back(*it);
            it = m_Impl->instances.erase(it);
        } else {
            ++it;
        }
    }
    m_Impl->Release(std::move(doomed), true);
    if (m_Impl->depth == 0) {
        m_Impl->Flush();
    }
}
}  // namespace hyko
