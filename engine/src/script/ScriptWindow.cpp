#include "hyko/ScriptRuntime.h"

#include "script/ScriptRuntimeImpl.h"

#include "hyko/Window.h"

namespace hyko {

void ScriptRuntime::Impl::SetDisplayMode(int mode) {
    if (services.window == nullptr) {
        return;
    }
    if (mode < static_cast<int>(DisplayMode::Windowed) || mode > static_cast<int>(DisplayMode::Borderless)) {
        return;
    }
    services.window->SetDisplayMode(static_cast<DisplayMode>(mode));
}

int ScriptRuntime::Impl::DisplayModeValue() const {
    if (services.window == nullptr) {
        return static_cast<int>(DisplayMode::Windowed);
    }
    return static_cast<int>(services.window->Mode());
}

void ScriptRuntime::Impl::SetResolution(int width, int height) {
    if (services.window == nullptr) {
        return;
    }
    services.window->SetResolution(width, height);
}

int ScriptRuntime::Impl::WindowWidth() const {
    if (services.window == nullptr) {
        return 0;
    }
    return services.window->Width();
}

int ScriptRuntime::Impl::WindowHeight() const {
    if (services.window == nullptr) {
        return 0;
    }
    return services.window->Height();
}

int ScriptRuntime::Impl::SetWindowIcon(const char* path) {
    if (services.window == nullptr) {
        return 0;
    }
    if (path == nullptr || path[0] == '\0') {
        return services.window->SetIcon({}) ? 1 : 0;
    }
    return services.window->SetIcon(ResolveAssetPath(path)) ? 1 : 0;
}

void ScriptRuntime::Impl::SetCursorVisible(int visible) {
    if (services.window == nullptr) {
        return;
    }
    services.window->SetCursorVisible(visible != 0);
}

int ScriptRuntime::Impl::CursorVisible() const {
    if (services.window == nullptr) {
        return 1;
    }
    return services.window->CursorVisible() ? 1 : 0;
}

void ScriptRuntime::Impl::SetCursorLocked(int locked) {
    if (services.window == nullptr) {
        return;
    }
    services.window->SetCursorLocked(locked != 0);
}

int ScriptRuntime::Impl::CursorLocked() const {
    if (services.window == nullptr) {
        return 0;
    }
    return services.window->CursorLocked() ? 1 : 0;
}

}  // namespace hyko
