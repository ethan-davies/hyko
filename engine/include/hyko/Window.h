#pragma once

#include "hyko/Input.h"

#include <memory>
#include <string>

struct GLFWwindow;

namespace hyko {

class EventBus;

struct WindowProps {
    int width = 1280;
    int height = 720;
    std::string title = "Hyko";
};

class Window {
public:
    explicit Window(const WindowProps& props);
    ~Window();

    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    void PollEvents();
    void SetEventBus(EventBus* events);
    void SwapBuffers();
    bool ShouldClose() const;
    void RequestClose();
    void CancelClose();
    void SetTitle(const std::string& title);

    int FramebufferWidth() const;
    int FramebufferHeight() const;

    void SetVSync(bool enabled);
    bool IsVSync() const { return m_VSync; }

    // The GLFW window the editor passes to backends such as ImGui.
    GLFWwindow* NativeHandle() const;

    Input& GetInput();
    const Input& GetInput() const;

    static double GetTime();

    // GLFW close and resize callbacks.
    void OnClose();
    void OnFramebuffer(int width, int height);

private:
    GLFWwindow* m_Handle = nullptr;
    std::unique_ptr<Input> m_Input;
    EventBus* m_Events = nullptr;
    bool m_VSync = true;
};

}  // namespace hyko
