#include "hyko/AssetPath.h"
#include "hyko/Font.h"

#include <glm/vec2.hpp>

#include <iostream>
#include <memory>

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

void CheckMeasure() {
    const std::unique_ptr<hyko::Font> font = hyko::Font::TryLoad(hyko::AssetPath("fonts/Roboto-Regular.ttf"));
    CHECK(font != nullptr);
    if (font == nullptr) {
        return;
    }

    CHECK(font->Measure("", 32.0f) == glm::vec2(0.0f));
    const glm::vec2 hello = font->Measure("Hello", 32.0f);
    const glm::vec2 hi = font->Measure("Hi", 32.0f);
    CHECK(hello.x > hi.x);
    CHECK(hello.y > 0.0f);

    const glm::vec2 left = font->Measure("Hyko", 18.0f, hyko::TextAlign::Left);
    const glm::vec2 center = font->Measure("Hyko", 18.0f, hyko::TextAlign::Center);
    CHECK(left == center);
    CHECK(left.x > 0.0f);
}

}  // namespace

int main() {
    CheckMeasure();

    if (g_Failures != 0) {
        std::cerr << g_Failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "ok\n";
    return 0;
}
