#include "hyko/Scene.h"
#include "hyko/SceneSerializer.h"
#include "hyko/Shading.h"

#include <glm/vec4.hpp>

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace {

int g_Failures = 0;

void Expect(bool condition, const char* expression) {
    if (condition) {
        return;
    }
    std::cerr << "FAIL " << expression << '\n';
    ++g_Failures;
}

#define CHECK(condition) Expect(static_cast<bool>(condition), #condition)

bool Near(float a, float b, float epsilon = 1.0e-4f) {
    return std::abs(a - b) <= epsilon;
}

bool WriteText(const std::filesystem::path& path, const std::string& text) {
    std::ofstream out(path, std::ios::binary);
    if (!out) {
        return false;
    }
    out << text;
    return static_cast<bool>(out);
}

void CheckBlendFactors() {
    // Matches GL_ONE, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, and GL_DST_COLOR.
    constexpr std::uint32_t kOne = 1;
    constexpr std::uint32_t kSrcAlpha = 0x0302;
    constexpr std::uint32_t kOneMinusSrcAlpha = 0x0303;
    constexpr std::uint32_t kDstColor = 0x0306;

    const hyko::BlendFactors alpha = hyko::FactorsFor(hyko::BlendMode::Alpha);
    CHECK(alpha.srcRgb == kSrcAlpha);
    CHECK(alpha.dstRgb == kOneMinusSrcAlpha);
    CHECK(alpha.srcA == kSrcAlpha);
    CHECK(alpha.dstA == kOneMinusSrcAlpha);

    const hyko::BlendFactors additive = hyko::FactorsFor(hyko::BlendMode::Additive);
    CHECK(additive.srcRgb == kSrcAlpha);
    CHECK(additive.dstRgb == kOne);
    CHECK(additive.srcA == kOne);
    CHECK(additive.dstA == kOneMinusSrcAlpha);

    const hyko::BlendFactors multiply = hyko::FactorsFor(hyko::BlendMode::Multiply);
    CHECK(multiply.srcRgb == kDstColor);
    CHECK(multiply.dstRgb == kOneMinusSrcAlpha);
    CHECK(multiply.srcA == kSrcAlpha);
    CHECK(multiply.dstA == kOneMinusSrcAlpha);

    CHECK(hyko::BlendModeFromName("additive") == hyko::BlendMode::Additive);
    CHECK(hyko::BlendModeFromName("Multiply") == hyko::BlendMode::Multiply);
    CHECK(hyko::BlendModeFromName("nope") == hyko::BlendMode::Alpha);
    CHECK(std::string(hyko::BlendModeName(hyko::BlendMode::Additive)) == "additive");
    CHECK(hyko::IsEngineUniform("u_ViewProjection"));
    CHECK(hyko::IsEngineUniform("u_PointLightColors[0]"));
    CHECK(!hyko::IsEngineUniform("u_FlashAmount"));
}

void CheckRoundTrip() {
    hyko::Scene scene;
    const hyko::EntityId spriteId = scene.CreateEntity("Sprite");
    const hyko::EntityId shapeId = scene.CreateEntity("Shape");
    const hyko::EntityId mapId = scene.CreateEntity("Map");
    const hyko::EntityId uiId = scene.CreateEntity("Ui");
    const hyko::EntityId particleId = scene.CreateEntity("Particles");
    CHECK(scene.AddComponent(spriteId, hyko::ComponentType::Sprite));
    CHECK(scene.AddComponent(shapeId, hyko::ComponentType::Shape));
    CHECK(scene.AddComponent(mapId, hyko::ComponentType::Tilemap));
    CHECK(scene.AddComponent(uiId, hyko::ComponentType::Ui));
    CHECK(scene.AddComponent(particleId, hyko::ComponentType::ParticleEmitter));

    hyko::Entity* sprite = scene.Find(spriteId);
    hyko::Entity* shape = scene.Find(shapeId);
    hyko::Entity* map = scene.Find(mapId);
    hyko::Entity* ui = scene.Find(uiId);
    hyko::Entity* particles = scene.Find(particleId);
    CHECK(sprite != nullptr && sprite->sprite);
    CHECK(shape != nullptr && shape->shape);
    CHECK(map != nullptr && map->tilemap);
    CHECK(ui != nullptr && ui->ui);
    CHECK(particles != nullptr && particles->particles);
    if (sprite == nullptr || shape == nullptr || map == nullptr || ui == nullptr || particles == nullptr) {
        return;
    }

    sprite->sprite->shape = hyko::ShapeKind::Star;
    sprite->sprite->blend = hyko::BlendMode::Additive;
    sprite->sprite->shader.vertexPath = "shaders/sprite.vert";
    sprite->sprite->shader.fragmentPath = "shaders/flash.frag";
    hyko::ShaderUniform amount;
    amount.name = "u_FlashAmount";
    amount.type = hyko::ShaderUniformType::Float;
    amount.value.x = 0.35f;
    hyko::ShaderUniform color;
    color.name = "u_FlashColor";
    color.type = hyko::ShaderUniformType::Vec4;
    color.value = glm::vec4(1.0f, 0.2f, 0.1f, 1.0f);
    hyko::ShaderUniform palette;
    palette.name = "u_Palette";
    palette.type = hyko::ShaderUniformType::Texture;
    palette.texturePath = "textures/palette.png";
    sprite->sprite->shader.uniforms = {amount, color, palette};

    shape->shape->blend = hyko::BlendMode::Multiply;
    shape->shape->shader.fragmentPath = "shaders/outline.frag";
    map->tilemap->blend = hyko::BlendMode::Additive;
    ui->ui->blend = hyko::BlendMode::Additive;
    ui->ui->shader.vertexPath = "shaders/sprite.vert";
    ui->ui->shader.fragmentPath = "shaders/water.frag";
    particles->particles->blend = hyko::BlendMode::Multiply;

    const std::filesystem::path path = std::filesystem::temp_directory_path() / "hyko-shading-roundtrip.hyko";
    CHECK(hyko::SaveScene(scene, path, {}, glm::vec4(0.0f)));

    hyko::Scene loaded;
    glm::vec4 clear(0.0f);
    CHECK(hyko::LoadScene(loaded, path, {}, clear));
    const hyko::Entity* savedSprite = loaded.Find(spriteId);
    const hyko::Entity* savedShape = loaded.Find(shapeId);
    const hyko::Entity* savedMap = loaded.Find(mapId);
    const hyko::Entity* savedUi = loaded.Find(uiId);
    const hyko::Entity* savedParticles = loaded.Find(particleId);
    CHECK(savedSprite != nullptr && savedSprite->sprite);
    CHECK(savedShape != nullptr && savedShape->sprite && !savedShape->shape);
    CHECK(savedMap != nullptr && savedMap->tilemap);
    CHECK(savedUi != nullptr && savedUi->ui);
    CHECK(savedParticles != nullptr && savedParticles->particles);
    if (savedSprite != nullptr && savedSprite->sprite) {
        CHECK(savedSprite->sprite->shape == hyko::ShapeKind::Star);
        CHECK(savedSprite->sprite->blend == hyko::BlendMode::Additive);
        CHECK(savedSprite->sprite->shader.vertexPath == "shaders/sprite.vert");
        CHECK(savedSprite->sprite->shader.fragmentPath == "shaders/flash.frag");
        CHECK(savedSprite->sprite->shader.shader.IsNull());
        CHECK(savedSprite->sprite->shader.uniforms.size() == 3);
        if (savedSprite->sprite->shader.uniforms.size() == 3) {
            const hyko::ShaderUniform& savedAmount = savedSprite->sprite->shader.uniforms[0];
            const hyko::ShaderUniform& savedColor = savedSprite->sprite->shader.uniforms[1];
            const hyko::ShaderUniform& savedPalette = savedSprite->sprite->shader.uniforms[2];
            CHECK(savedAmount.name == "u_FlashAmount");
            CHECK(savedAmount.type == hyko::ShaderUniformType::Float);
            CHECK(Near(savedAmount.value.x, 0.35f));
            CHECK(savedColor.name == "u_FlashColor");
            CHECK(savedColor.type == hyko::ShaderUniformType::Vec4);
            CHECK(Near(savedColor.value.y, 0.2f));
            CHECK(savedPalette.name == "u_Palette");
            CHECK(savedPalette.type == hyko::ShaderUniformType::Texture);
            CHECK(savedPalette.texturePath == "textures/palette.png");
            CHECK(savedPalette.texture.IsNull());
        }
    }
    if (savedShape != nullptr && savedShape->sprite) {
        CHECK(savedShape->sprite->blend == hyko::BlendMode::Multiply);
        CHECK(savedShape->sprite->shader.fragmentPath == "shaders/outline.frag");
        CHECK(savedShape->sprite->shader.vertexPath.empty());
    }
    if (savedMap != nullptr && savedMap->tilemap) {
        CHECK(savedMap->tilemap->blend == hyko::BlendMode::Additive);
    }
    if (savedUi != nullptr && savedUi->ui) {
        CHECK(savedUi->ui->blend == hyko::BlendMode::Additive);
        CHECK(savedUi->ui->shader.fragmentPath == "shaders/water.frag");
    }
    if (savedParticles != nullptr && savedParticles->particles) {
        CHECK(savedParticles->particles->blend == hyko::BlendMode::Multiply);
    }
    std::filesystem::remove(path);

    const std::filesystem::path legacyPath = std::filesystem::temp_directory_path() / "hyko-shading-legacy.hyko";
    const char* legacy = R"({
  "version": 3,
  "nextId": 2,
  "clearColor": [0.0, 0.0, 0.0, 1.0],
  "entities": [{
    "id": 1,
    "name": "Old",
    "sprite": {"tint": [1.0, 1.0, 1.0, 1.0], "sortingLayer": "Default", "order": 0},
    "shape": {"kind": "square", "color": [1.0, 1.0, 1.0, 1.0]},
    "ui": {"kind": "panel", "text": ""},
    "particles": {"spawnRate": 1.0}
  }]
})";
    CHECK(WriteText(legacyPath, legacy));
    hyko::Scene oldScene;
    glm::vec4 oldColor(0.0f);
    CHECK(hyko::LoadScene(oldScene, legacyPath, {}, oldColor));
    const hyko::Entity* old = oldScene.Find(1);
    CHECK(old != nullptr);
    if (old != nullptr) {
        CHECK(old->sprite && old->sprite->blend == hyko::BlendMode::Alpha);
        CHECK(old->sprite && old->sprite->shader.vertexPath.empty());
        CHECK(old->sprite && old->sprite->shader.uniforms.empty());
        CHECK(old->shape && old->shape->blend == hyko::BlendMode::Alpha);
        CHECK(old->ui && old->ui->blend == hyko::BlendMode::Alpha);
        CHECK(old->particles && old->particles->blend == hyko::BlendMode::Alpha);
    }
    std::filesystem::remove(legacyPath);
}

}  // namespace

int main() {
    CheckBlendFactors();
    CheckRoundTrip();
    if (g_Failures != 0) {
        std::cerr << g_Failures << " checks failed\n";
        return 1;
    }
    std::cout << "shading ok\n";
    return 0;
}
