#include "hyko/SceneSerializer.h"

#include "scene/SceneJson.h"
#include "scene/SerializeDetail.h"

#include "hyko/Log.h"
#include "hyko/Mesh.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <unordered_set>
#include <utility>

namespace hyko {
void WriteAudioEntity(json& node, const Entity& entity, const SceneAssetLookup& assets) {
    (void)node;
    (void)entity;
    (void)assets;
    if (entity.audioSource) {
        json audioSource;
        if (!entity.audioSource->soundPath.empty()) {
            audioSource["sound"] = entity.audioSource->soundPath;
        }
        const char* busName = "sfx";
        switch (entity.audioSource->bus) {
        case AudioBus::Master:
            busName = "master";
            break;
        case AudioBus::Music:
            busName = "music";
            break;
        case AudioBus::Sfx:
            busName = "sfx";
            break;
        }
        audioSource["bus"] = busName;
        audioSource["volume"] = entity.audioSource->volume;
        audioSource["pitch"] = entity.audioSource->pitch;
        audioSource["loop"] = entity.audioSource->loop;
        audioSource["playOnStart"] = entity.audioSource->playOnStart;
        audioSource["spatial"] = entity.audioSource->spatial;
        const char* rolloffName = "inverse";
        switch (entity.audioSource->rolloffModel) {
        case AudioRolloff::Inverse:
            rolloffName = "inverse";
            break;
        case AudioRolloff::Linear:
            rolloffName = "linear";
            break;
        case AudioRolloff::Exponential:
            rolloffName = "exponential";
            break;
        }
        audioSource["rolloffModel"] = rolloffName;
        audioSource["minDistance"] = entity.audioSource->minDistance;
        audioSource["maxDistance"] = entity.audioSource->maxDistance;
        audioSource["rolloff"] = entity.audioSource->rolloff;
        node["audioSource"] = std::move(audioSource);
    }
}


void ReadAudioEntity(const json& node, const SceneAssetLookup& assets, int version, Entity& entity) {
    (void)node;
    (void)assets;
    (void)version;
    (void)entity;
    if (node.contains("audioSource") && node.at("audioSource").is_object()) {
        AudioSourceComponent source;
        const json& value = node.at("audioSource");
        source.soundPath = ReadString(value, "sound");
        const std::string busName = ReadString(value, "bus");
        if (busName == "master") {
            source.bus = AudioBus::Master;
        } else if (busName == "music") {
            source.bus = AudioBus::Music;
        } else {
            source.bus = AudioBus::Sfx;
        }
        if (value.contains("volume") && value.at("volume").is_number()) {
            source.volume = value.at("volume").get<float>();
        }
        if (value.contains("pitch") && value.at("pitch").is_number()) {
            source.pitch = value.at("pitch").get<float>();
        }
        if (value.contains("loop") && value.at("loop").is_boolean()) {
            source.loop = value.at("loop").get<bool>();
        }
        if (value.contains("playOnStart") && value.at("playOnStart").is_boolean()) {
            source.playOnStart = value.at("playOnStart").get<bool>();
        }
        if (value.contains("spatial") && value.at("spatial").is_boolean()) {
            source.spatial = value.at("spatial").get<bool>();
        }
        const std::string rolloffName = ReadString(value, "rolloffModel");
        if (rolloffName == "linear") {
            source.rolloffModel = AudioRolloff::Linear;
        } else if (rolloffName == "exponential") {
            source.rolloffModel = AudioRolloff::Exponential;
        } else {
            source.rolloffModel = AudioRolloff::Inverse;
        }
        if (value.contains("minDistance") && value.at("minDistance").is_number()) {
            source.minDistance = value.at("minDistance").get<float>();
        }
        if (value.contains("maxDistance") && value.at("maxDistance").is_number()) {
            source.maxDistance = value.at("maxDistance").get<float>();
        }
        if (value.contains("rolloff") && value.at("rolloff").is_number()) {
            source.rolloff = value.at("rolloff").get<float>();
        }
        if (!source.soundPath.empty() && assets.soundFromId) {
            source.sound = assets.soundFromId(source.soundPath);
            if (source.sound.IsNull()) {
                Warn("Entity '{}' is missing sound '{}'", entity.name, source.soundPath);
            }
        }
        entity.audioSource = std::move(source);
    }
}
}  // namespace hyko
