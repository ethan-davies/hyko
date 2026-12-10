#pragma once

#include "hyko/Display.h"
#include "hyko/Input.h"

#include <filesystem>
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

    // Client area in screen coordinates. This is the size SetResolution changes.
    int Width() const;
    int Height() const;
    void GetPosition(int& x, int& y) const;

    DisplayMode Mode() const { return m_Mode; }
    void SetDisplayMode(DisplayMode mode);
    // Non-positive sizes are ignored. Borderless stays on the monitor;
    // the size is applied when the window returns to windowed mode.
    void SetResolution(int width, int height);
    // Windowed position and size to restore. Applied immediately when already windowed.
    void SetWindowedFrame(int x, int y, int width, int height);

    // Empty path clears the icon. Bytes are read through the asset pack, then the filesystem.
    bool SetIcon(const std::filesystem::path& path);

    void SetCursorVisible(bool visible);
    bool CursorVisible() const { return m_CursorVisible; }
    // Lock hides the cursor and captures relative motion, including raw motion when the OS allows it.
    void SetCursorLocked(bool locked);
    bool CursorLocked() const { return m_CursorLocked; }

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
    void ApplyCursor();
    void RememberWindowed();

    GLFWwindow* m_Handle = nullptr;
    std::unique_ptr<Input> m_Input;
    EventBus* m_Events = nullptr;
    bool m_VSync = true;
    DisplayMode m_Mode = DisplayMode::Windowed;
    int m_WindowedX = 0;
    int m_WindowedY = 0;
    int m_WindowedWidth = 1280;
    int m_WindowedHeight = 720;
    int m_RequestedWidth = 1280;
    int m_RequestedHeight = 720;
    bool m_CursorVisible = true;
    bool m_CursorLocked = false;
};

}  // namespace hyko
