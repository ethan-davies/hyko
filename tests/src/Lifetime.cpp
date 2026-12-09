#include "hyko/AssetPath.h"
#include "hyko/ResourceManager.h"
#include "hyko/Scene.h"
#include "hyko/SpriteAsset.h"
#include "hyko/Texture.h"
#include "hyko/Window.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>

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

void CheckEntities() {
    hyko::Scene scene;
    const hyko::EntityId first = scene.CreateEntity("First");
    const hyko::EntityId second = scene.CreateEntity("Second");
    CHECK(scene.AddComponent(second, hyko::ComponentType::Sprite));

    scene.DestroyEntity(first);

    CHECK(scene.Find(first) == nullptr);
    const hyko::Entity* survivor = scene.Find(second);
    CHECK(survivor != nullptr);
    CHECK(survivor->name == "Second");
    CHECK(survivor->sprite.has_value());

    const hyko::EntityId third = scene.CreateEntity("Third");
    CHECK(third != first);
    CHECK(scene.Find(first) == nullptr);
    CHECK(scene.Find(second) != nullptr);
    CHECK(scene.Find(second)->name == "Second");
}

void CheckTexture(hyko::ResourceManager& resources, const std::filesystem::path& path) {
    const hyko::TextureHandle first = resources.LoadTexture(path);
    const hyko::TextureHandle second = resources.LoadTexture(path);
    CHECK(!first.IsNull());
    CHECK(first == second);

    hyko::Texture* firstTexture = resources.Get(first);
    hyko::Texture* secondTexture = resources.Get(second);
    CHECK(firstTexture != nullptr);
    CHECK(firstTexture == secondTexture);

    resources.Unload(first);
    CHECK(resources.Get(first) == nullptr);
    CHECK(resources.Get(second) == nullptr);

    const hyko::TextureHandle reloaded = resources.LoadTexture(path);
    CHECK(!reloaded.IsNull());
    CHECK(reloaded != first);
    CHECK(reloaded.generation != first.generation);
    CHECK(resources.Get(reloaded) != nullptr);
    CHECK(resources.Get(first) == nullptr);
}

void CheckSprite(hyko::ResourceManager& resources, const std::filesystem::path& path) {
    const hyko::SpriteHandle first = resources.LoadSprite(path);
    const hyko::SpriteHandle second = resources.LoadSprite(path);
    CHECK(!first.IsNull());
    CHECK(first == second);

    hyko::SpriteAsset* sprite = resources.Get(first);
    CHECK(sprite != nullptr);
    sprite->SetPixel(0, 0, 0, 10, 20, 30, 40);

    hyko::SpriteAsset* other = resources.Get(second);
    CHECK(other == sprite);
    std::uint8_t red = 0;
    std::uint8_t green = 0;
    std::uint8_t blue = 0;
    std::uint8_t alpha = 0;
    CHECK(other->GetPixel(0, 0, 0, red, green, blue, alpha));
    CHECK(red == 10 && green == 20 && blue == 30 && alpha == 40);

    resources.Unload(first);
    CHECK(resources.Get(first) == nullptr);
    CHECK(resources.Get(second) == nullptr);
}

}  // namespace

int main() {
    CheckEntities();

    // Minimal valid 1x1 RGBA PNG.
    static constexpr unsigned char kPng1x1[] = {
        0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0x00, 0x00, 0x00, 0x0D,
        0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01,
        0x08, 0x06, 0x00, 0x00, 0x00, 0x1F, 0x15, 0xC4, 0x89, 0x00, 0x00, 0x00,
        0x0D, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9C, 0x63, 0xF8, 0xCF, 0xC0, 0xF0,
        0x1F, 0x00, 0x05, 0x00, 0x01, 0xFF, 0x89, 0x99, 0x3D, 0x1D, 0x00, 0x00,
        0x00, 0x00, 0x49, 0x45, 0x4E, 0x44, 0xAE, 0x42, 0x60, 0x82,
    };
    const std::filesystem::path tempPng = std::filesystem::temp_directory_path() / "hyko_lifetime_test.png";
    {
        std::ofstream out(tempPng, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(kPng1x1), sizeof(kPng1x1));
    }

    // Textures allocate GL names, so the window has to outlive the manager.
    hyko::Window window(hyko::WindowProps{64, 64, "lifetime"});
    {
        hyko::ResourceManager resources;
        CheckTexture(resources, tempPng);
        CheckSprite(resources, tempPng);
    }

    std::error_code removeError;
    std::filesystem::remove(tempPng, removeError);

    if (g_Failures != 0) {
        std::cerr << g_Failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "ok\n";
    return 0;
}
