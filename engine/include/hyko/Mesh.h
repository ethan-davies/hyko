#pragma once

#include "hyko/AssetDatabase.h"
#include "hyko/Components.h"

#include <glm/gtc/quaternion.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hyko {

struct MeshBounds {
    glm::vec3 min{0.0f};
    glm::vec3 max{0.0f};
};

struct MeshVertex {
    glm::vec3 position{0.0f};
    glm::vec3 normal{0.0f, 1.0f, 0.0f};
    glm::vec2 uv{0.0f};
    // xyz is the tangent. w is the bitangent handedness. Zero xyz means "not yet generated".
    glm::vec4 tangent{0.0f};
    // Skin indices. A zero weight sum means the vertex is not deformed.
    glm::uvec4 joints{0};
    glm::vec4 weights{0.0f};
};

// One glTF skin, capped at kMaxBones. Empty when the mesh is rigid.
inline constexpr int kMaxBones = 128;

enum class SkeletalInterp {
    Step,
    Linear,
    CubicSpline,
};

enum class SkeletalPath {
    Translation,
    Rotation,
    Scale,
};

struct SkeletalKeyframe {
    float time = 0.0f;
    // xyz for translation and scale. xyzw for rotation, stored as x, y, z, w.
    glm::vec4 value{0.0f};
    glm::vec4 inTangent{0.0f};
    glm::vec4 outTangent{0.0f};
};

struct SkeletalChannel {
    int joint = -1;
    SkeletalPath path = SkeletalPath::Translation;
    SkeletalInterp interpolation = SkeletalInterp::Linear;
    std::vector<SkeletalKeyframe> keys;
};

struct SkeletalClip {
    std::string name;
    float duration = 0.0f;
    std::vector<SkeletalChannel> channels;
};

struct SkeletonJoint {
    std::string name;
    int parent = -1;
    glm::vec3 translation{0.0f};
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
    glm::vec3 scale{1.0f};
    glm::mat4 inverseBind{1.0f};
    // World matrix of the nearest ancestor that is not a joint. Unused when `parent` >= 0.
    glm::mat4 ancestorWorld{1.0f};
};

struct Skeleton {
    std::vector<SkeletonJoint> joints;
    std::vector<SkeletalClip> clips;
    // Bind-pose world matrix of the skinned mesh node. The bone palette is expressed
    // in that node's local space so an identity pose leaves vertices where they were loaded.
    glm::mat4 meshBindWorld{1.0f};

    bool empty() const { return joints.empty(); }
    const SkeletalClip* FindClip(std::string_view name) const;
};

struct JointPose {
    glm::vec3 translation{0.0f};
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
    glm::vec3 scale{1.0f};
};

// `time` is clamped to the clip. Unkeyed joints keep their bind pose.
void SampleClip(const Skeleton& skeleton, const SkeletalClip& clip, float time, std::vector<JointPose>& local);
// `toWeight` is the contribution of `to`. 0 keeps `from`, 1 keeps `to`.
void BlendJointPoses(
    std::span<const JointPose> from,
    std::span<const JointPose> to,
    float toWeight,
    std::vector<JointPose>& out);
// Weighted N-way blend. Weights are renormalized when their sum is positive.
void BlendJointPosesWeighted(
    std::span<const std::vector<JointPose>> poses,
    std::span<const float> weights,
    std::vector<JointPose>& out);
// Adds bind-relative deltas from `layer` into `base` for masked joints: base += (layer - bind) * weight * mask.
void AddJointPoseDeltas(
    std::span<const JointPose> bind,
    std::span<const JointPose> layer,
    std::span<const float> maskWeights,
    float weight,
    std::vector<JointPose>& base);
// Override-blend masked joints of `base` toward `layer` by weight * mask.
void OverrideJointPosesMasked(
    std::span<const JointPose> layer,
    std::span<const float> maskWeights,
    float weight,
    std::vector<JointPose>& base);
void BuildBonePalette(const Skeleton& skeleton, std::span<const JointPose> local, std::vector<glm::mat4>& palette);
void BuildJointWorlds(const Skeleton& skeleton, std::span<const JointPose> local, std::vector<glm::mat4>& worlds);
int FindJointIndex(const Skeleton& skeleton, std::string_view name);
void BindPoseLocals(const Skeleton& skeleton, std::vector<JointPose>& local);
void BuildBoneMaskWeights(const Skeleton& skeleton, const BoneMask& mask, std::vector<float>& weights);
// Samples a Clip or blend-tree state into local joint poses.
void SampleAnimatorState(
    const Skeleton& skeleton,
    const AnimatorState& state,
    const AnimatorComponent& animator,
    float time,
    std::vector<JointPose>& local);
// Highest-weight child clip for sprite ApplyClip / duration fallbacks.
std::string DominantClipName(const AnimatorState& state, const AnimatorComponent& animator);
void ComputeBlendTreeWeights1D(
    const AnimatorState& state,
    float parameter,
    std::vector<float>& weights);
void ComputeBlendTreeWeights2D(
    const AnimatorState& state,
    float parameterX,
    float parameterY,
    std::vector<float>& weights);
// Analytical two-bone IK. Mutates mid/tip local rotations.
void SolveTwoBoneIk(
    const Skeleton& skeleton,
    int root,
    int mid,
    int tip,
    const glm::vec3& targetModel,
    const glm::vec3& hintModel,
    float weight,
    std::vector<JointPose>& local);
void SolveLookAtIk(
    const Skeleton& skeleton,
    int bone,
    const glm::vec3& targetModel,
    float weight,
    float maxYawDegrees,
    float maxPitchDegrees,
    std::vector<JointPose>& local);
// Root joint index: first joint with parent < 0, else 0.
int RootJointIndex(const Skeleton& skeleton);
void ExtractRootMotionDelta(
    const JointPose& from,
    const JointPose& to,
    glm::vec3& translation,
    glm::quat& rotation);
void ZeroRootMotionInPose(const Skeleton& skeleton, std::vector<JointPose>& local);
glm::vec3 SkinPosition(
    const glm::vec3& position,
    const glm::uvec4& joints,
    const glm::vec4& weights,
    std::span<const glm::mat4> palette);

// Decoded RGBA, bottom-left origin, matching Texture::Create.
struct MeshImage {
    int width = 0;
    int height = 0;
    std::vector<unsigned char> rgba;
};

enum class MeshMap {
    Albedo = 0,
    Normal,
    MetallicRoughness,
    Occlusion,
    Emissive,
    Count,
};

// CPU geometry. Safe to build without a GL context.
// A rigid glTF file is baked into one mesh with node transforms applied.
// A skinned file keeps vertices in the skinned node's local space and stores
// the skeleton, inverse binds, and clips. The first material's images are kept as defaults.
struct MeshData {
    std::vector<MeshVertex> vertices;
    std::vector<std::uint32_t> indices;
    MeshBounds bounds;
    Skeleton skeleton;
    std::string albedoPath;
    std::optional<MeshImage> embeddedAlbedo;
    std::string normalPath;
    std::optional<MeshImage> embeddedNormal;
    std::string metallicRoughnessPath;
    std::optional<MeshImage> embeddedMetallicRoughness;
    std::string occlusionPath;
    std::optional<MeshImage> embeddedOcclusion;
    std::string emissivePath;
    std::optional<MeshImage> embeddedEmissive;

    static MeshData Primitive(MeshPrimitive kind);
    static MeshBounds PrimitiveBounds(MeshPrimitive kind);
    // Logs and returns nullopt when the file cannot be read or has no triangles.
    static std::optional<MeshData> TryLoad(const std::filesystem::path& path);
    static std::optional<MeshData> TryLoad(const std::filesystem::path& path, const MeshImportSettings& settings);
    void ApplyImportSettings(const MeshImportSettings& settings);

    void RecalculateBounds();
    // Fills vertices whose tangent is still zero. Vertices that already have one are left alone.
    void GenerateTangents();
};

const char* MeshPrimitiveName(MeshPrimitive kind);
bool MeshPrimitiveFromName(std::string_view name, MeshPrimitive& out);

// GPU buffers for a MeshData. Construct only while a GL context is current.
class Mesh {
public:
    explicit Mesh(const MeshData& data);
    ~Mesh();

    Mesh(const Mesh&) = delete;
    Mesh& operator=(const Mesh&) = delete;
    Mesh(Mesh&& other) noexcept;
    Mesh& operator=(Mesh&& other) noexcept;

    // Replaces the vertex buffers. False leaves the previous buffers in place
    // when `data` has no triangles.
    bool Upload(const MeshData& data);
    void Draw() const;

    const MeshBounds& Bounds() const { return m_Bounds; }
    const Skeleton& GetSkeleton() const { return m_Skeleton; }
    const std::string& AlbedoPath() const { return m_AlbedoPath; }
    TextureHandle DefaultMap(MeshMap map) const;
    void SetDefaultMap(MeshMap map, TextureHandle handle);
    TextureHandle DefaultAlbedo() const { return DefaultMap(MeshMap::Albedo); }
    void SetDefaultAlbedo(TextureHandle handle) { SetDefaultMap(MeshMap::Albedo, handle); }
    std::uint32_t IndexCount() const { return m_IndexCount; }
    std::uint32_t VertexCount() const { return m_VertexCount; }

private:
    void Destroy();

    std::uint32_t m_Vao = 0;
    std::uint32_t m_Vbo = 0;
    std::uint32_t m_Ebo = 0;
    std::uint32_t m_IndexCount = 0;
    std::uint32_t m_VertexCount = 0;
    MeshBounds m_Bounds;
    Skeleton m_Skeleton;
    std::string m_AlbedoPath;
    std::array<TextureHandle, static_cast<std::size_t>(MeshMap::Count)> m_Maps{};
};

}  // namespace hyko
