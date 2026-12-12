#pragma once

#include "scene/SceneJson.h"

namespace hyko {

void WriteSpriteEntity(json& node, const Entity& entity, const SceneAssetLookup& assets);
void ReadSpriteEntity(const json& node, const SceneAssetLookup& assets, int version, Entity& entity);
void WritePhysics2DEntity(json& node, const Entity& entity, const SceneAssetLookup& assets);
void ReadPhysics2DEntity(const json& node, const SceneAssetLookup& assets, int version, Entity& entity);
void WritePhysics3DEntity(json& node, const Entity& entity, const SceneAssetLookup& assets);
void ReadPhysics3DEntity(const json& node, const SceneAssetLookup& assets, int version, Entity& entity);
void WriteUiEntity(json& node, const Entity& entity, const SceneAssetLookup& assets);
void ReadUiEntity(const json& node, const SceneAssetLookup& assets, int version, Entity& entity);
void WriteRenderEntity(json& node, const Entity& entity, const SceneAssetLookup& assets);
void ReadRenderEntity(const json& node, const SceneAssetLookup& assets, int version, Entity& entity);
void WriteAudioEntity(json& node, const Entity& entity, const SceneAssetLookup& assets);
void ReadAudioEntity(const json& node, const SceneAssetLookup& assets, int version, Entity& entity);
void WriteNavigationEntity(json& node, const Entity& entity, const SceneAssetLookup& assets);
void ReadNavigationEntity(const json& node, const SceneAssetLookup& assets, int version, Entity& entity);
const char* BodyTypeName(BodyType type);
BodyType ReadBodyType(const json& value);
RigidbodyComponent ReadRigidbody(const json& node);
const char* ParamTypeName(AnimatorParamType type);
AnimatorParamType ReadParamType(const json& value);
const char* CompareName(AnimatorCompare op);
AnimatorCompare ReadCompare(const json& value);
json WriteAnimator(const AnimatorComponent& animator);
AnimatorComponent ReadAnimator(const json& node);
const char* ScriptTypeName(ScriptFieldType type);
bool ScriptTypeFromName(const std::string& name, ScriptFieldType& out);
json WriteScripts(const Entity& entity);
void ReadScripts(const json& node, Entity& entity);
const char* WidgetName(UiWidget kind);
UiWidget ReadWidget(const json& value);
const char* TextAlignName(TextAlign align);
TextAlign ReadTextAlign(const json& value);
json WriteUi(const UiComponent& widget);
UiComponent ReadUi(const json& node, const SceneAssetLookup& assets, const std::string& entityName);
void WriteBlend(json& node, BlendMode blend);
json WriteUniform(const ShaderUniform& uniform);
void WriteUniforms(json& node, const std::vector<ShaderUniform>& uniforms);
void WriteShaderPaths(json& node, const std::string& vertex, const std::string& fragment);
void ReadBlend(const json& node, BlendMode& blend);
void ReadUniforms( const json& node, const SceneAssetLookup& assets, const std::string& entityName, std::vector<ShaderUniform>& uniforms);
void ReadShaderBinding( const json& node, const SceneAssetLookup& assets, const std::string& entityName, ShaderBinding& binding);
void MigrateAssetIdsInJson(json& node, const SceneAssetLookup& assets);

}  // namespace hyko
