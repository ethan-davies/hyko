#include "hyko/Window.h"

#include "hyko/AssetPack.h"
#include "hyko/EventBus.h"
#include "hyko/Events.h"
#include "hyko/Log.h"

#include <glad/gl.h>

#include "stb_image.h"

#include <cstdint>
#include <vector>

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <stdexcept>
#include <unordered_map>

namespace hyko {

namespace {

void GlfwErrorCallback(int code, const char* description) {
    Error("GLFW error {}: {}", code, description != nullptr ? description : "");
}

#ifdef HYKO_DEBUG
void GLAPIENTRY GlDebugCallback(
    GLenum source,
    GLenum type,
    GLuint id,
    GLenum severity,
    GLsizei length,
    const GLchar* message,
    const void* userParam) {
    (void)source;
    (void)type;
    (void)id;
    (void)length;
    (void)userParam;

    const char* text = message != nullptr ? message : "";
    if (severity == GL_DEBUG_SEVERITY_HIGH) {
        Error("GL: {}", text);
        return;
    }
    if (severity == GL_DEBUG_SEVERITY_MEDIUM || severity == GL_DEBUG_SEVERITY_LOW) {
        Warn("GL: {}", text);
        return;
    }
    Trace("GL: {}", text);
}
#endif

GLADapiproc LoadGl(const char* name) {
    return reinterpret_cast<GLADapiproc>(glfwGetProcAddress(name));
}

// ImGui does not chain close or framebuffer callbacks, so the window owns them.
std::unordered_map<GLFWwindow*, Window*> g_WindowByHandle;

void CloseCallback(GLFWwindow* window) {
    const auto it = g_WindowByHandle.find(window);
    if (it == g_WindowByHandle.end() || it->second == nullptr) {
        return;
    }
    it->second->OnClose();
}

void FramebufferCallback(GLFWwindow* window, int width, int height) {
    const auto it = g_WindowByHandle.find(window);
    if (it == g_WindowByHandle.end() || it->second == nullptr) {
        return;
    }
    it->second->OnFramebuffer(width, height);
}

void EnableDebugOutput() {
#ifdef HYKO_DEBUG
    if (GLAD_GL_KHR_debug == 0) {
        Warn("OpenGL debug output is unavailable");
        return;
    }
    glEnable(GL_DEBUG_OUTPUT);
    glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
    glDebugMessageCallback(GlDebugCallback, nullptr);
    glDebugMessageControl(
        GL_DONT_CARE,
        GL_DONT_CARE,
        GL_DEBUG_SEVERITY_NOTIFICATION,
        0,
        nullptr,
        GL_FALSE);
#endif
}

}  // namespace

Window::Window(const WindowProps& props) {
    glfwSetErrorCallback(GlfwErrorCallback);
    if (glfwInit() != GLFW_TRUE) {
        throw std::runtime_error("Failed to initialize GLFW");
    }

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
#ifdef HYKO_DEBUG
    glfwWindowHint(GLFW_OPENGL_DEBUG_CONTEXT, GLFW_TRUE);
#endif

    m_Handle = glfwCreateWindow(props.width, props.height, props.title.c_str(), nullptr, nullptr);
    if (m_Handle == nullptr) {
        glfwTerminate();
        throw std::runtime_error("Failed to create window");
    }

    glfwMakeContextCurrent(m_Handle);
    glfwSwapInterval(1);

    if (gladLoadGL(LoadGl) == 0) {
        glfwDestroyWindow(m_Handle);
        m_Handle = nullptr;
        glfwTerminate();
        throw std::runtime_error("Failed to load OpenGL");
    }

    EnableDebugOutput();
    g_WindowByHandle[m_Handle] = this;
    glfwSetWindowCloseCallback(m_Handle, CloseCallback);
    glfwSetFramebufferSizeCallback(m_Handle, FramebufferCallback);
    m_Input = std::make_unique<Input>(m_Handle);
    glfwGetWindowPos(m_Handle, &m_WindowedX, &m_WindowedY);
    glfwGetWindowSize(m_Handle, &m_WindowedWidth, &m_WindowedHeight);
    if (m_WindowedWidth <= 0) {
        m_WindowedWidth = props.width;
    }
    if (m_WindowedHeight <= 0) {
        m_WindowedHeight = props.height;
    }
    m_RequestedWidth = m_WindowedWidth;
    m_RequestedHeight = m_WindowedHeight;
    ApplyCursor();

    const auto* version = reinterpret_cast<const char*>(glGetString(GL_VERSION));
    Info("OpenGL {}", version != nullptr ? version : "unknown");
    Info("Window opened ({}x{} framebuffer)", FramebufferWidth(), FramebufferHeight());
}

Window::~Window() {
    m_Input.reset();
    if (m_Handle != nullptr) {
        g_WindowByHandle.erase(m_Handle);
        const GLFWwindowclosefun close = glfwSetWindowCloseCallback(m_Handle, nullptr);
        if (close != nullptr && close != CloseCallback) {
            glfwSetWindowCloseCallback(m_Handle, close);
        }
        const GLFWframebuffersizefun framebuffer = glfwSetFramebufferSizeCallback(m_Handle, nullptr);
        if (framebuffer != nullptr && framebuffer != FramebufferCallback) {
            glfwSetFramebufferSizeCallback(m_Handle, framebuffer);
        }
        glfwDestroyWindow(m_Handle);
        m_Handle = nullptr;
    }
    glfwTerminate();
}

void Window::SetEventBus(EventBus* events) {
    m_Events = events;
    if (m_Input != nullptr) {
        m_Input->SetEventBus(events);
    }
}

void Window::OnClose() {
    if (m_Events != nullptr) {
        m_Events->Enqueue(WindowCloseEvent{});
    }
}

void Window::OnFramebuffer(int width, int height) {
    if (m_Events != nullptr) {
        m_Events->Enqueue(WindowResizeEvent{width, height});
    }
}

void Window::PollEvents() {
    glfwPollEvents();
}

void Window::SwapBuffers() {
    glfwSwapBuffers(m_Handle);
}

bool Window::ShouldClose() const {
    return glfwWindowShouldClose(m_Handle) == GLFW_TRUE;
}

void Window::RequestClose() {
    glfwSetWindowShouldClose(m_Handle, GLFW_TRUE);
}

void Window::CancelClose() {
    glfwSetWindowShouldClose(m_Handle, GLFW_FALSE);
}

void Window::SetTitle(const std::string& title) {
    glfwSetWindowTitle(m_Handle, title.c_str());
}

int Window::FramebufferWidth() const {
    int width = 0;
    int height = 0;
    glfwGetFramebufferSize(m_Handle, &width, &height);
    return width;
}

int Window::FramebufferHeight() const {
    int width = 0;
    int height = 0;
    glfwGetFramebufferSize(m_Handle, &width, &height);
    return height;
}

void Window::SetVSync(bool enabled) {
    m_VSync = enabled;
    glfwSwapInterval(enabled ? 1 : 0);
}

GLFWwindow* Window::NativeHandle() const {
    return m_Handle;
}

Input& Window::GetInput() {
    return *m_Input;
}

const Input& Window::GetInput() const {
    return *m_Input;
}

double Window::GetTime() {
    return glfwGetTime();
}

namespace {

GLFWmonitor* MonitorForWindow(GLFWwindow* window) {
    if (window == nullptr) {
        return glfwGetPrimaryMonitor();
    }
    if (GLFWmonitor* current = glfwGetWindowMonitor(window)) {
        return current;
    }
    int windowX = 0;
    int windowY = 0;
    int windowWidth = 0;
    int windowHeight = 0;
    glfwGetWindowPos(window, &windowX, &windowY);
    glfwGetWindowSize(window, &windowWidth, &windowHeight);
    const int centerX = windowX + windowWidth / 2;
    const int centerY = windowY + windowHeight / 2;
    int count = 0;
    GLFWmonitor** monitors = glfwGetMonitors(&count);
    GLFWmonitor* fallback = glfwGetPrimaryMonitor();
    if (monitors == nullptr || count <= 0) {
        return fallback;
    }
    for (int index = 0; index < count; ++index) {
        int monitorX = 0;
        int monitorY = 0;
        glfwGetMonitorPos(monitors[index], &monitorX, &monitorY);
        const GLFWvidmode* mode = glfwGetVideoMode(monitors[index]);
        if (mode == nullptr) {
            continue;
        }
        if (centerX >= monitorX && centerX < monitorX + mode->width && centerY >= monitorY &&
            centerY < monitorY + mode->height) {
            return monitors[index];
        }
    }
    return fallback;
}

}  // namespace

void Window::RememberWindowed() {
    if (m_Handle == nullptr || m_Mode != DisplayMode::Windowed) {
        return;
    }
    glfwGetWindowPos(m_Handle, &m_WindowedX, &m_WindowedY);
    glfwGetWindowSize(m_Handle, &m_WindowedWidth, &m_WindowedHeight);
    if (m_WindowedWidth <= 0) {
        m_WindowedWidth = m_RequestedWidth;
    }
    if (m_WindowedHeight <= 0) {
        m_WindowedHeight = m_RequestedHeight;
    }
}

void Window::ApplyCursor() {
    if (m_Handle == nullptr) {
        return;
    }
    int mode = GLFW_CURSOR_NORMAL;
    if (m_CursorLocked) {
        mode = GLFW_CURSOR_DISABLED;
    } else if (!m_CursorVisible) {
        mode = GLFW_CURSOR_HIDDEN;
    }
    glfwSetInputMode(m_Handle, GLFW_CURSOR, mode);
    if (glfwRawMouseMotionSupported() == GLFW_TRUE) {
        glfwSetInputMode(m_Handle, GLFW_RAW_MOUSE_MOTION, m_CursorLocked ? GLFW_TRUE : GLFW_FALSE);
    }
}

int Window::Width() const {
    int width = 0;
    int height = 0;
    if (m_Handle != nullptr) {
        glfwGetWindowSize(m_Handle, &width, &height);
    }
    return width;
}

int Window::Height() const {
    int width = 0;
    int height = 0;
    if (m_Handle != nullptr) {
        glfwGetWindowSize(m_Handle, &width, &height);
    }
    return height;
}

void Window::GetPosition(int& x, int& y) const {
    x = 0;
    y = 0;
    if (m_Handle != nullptr) {
        glfwGetWindowPos(m_Handle, &x, &y);
    }
}

void Window::SetWindowedFrame(int x, int y, int width, int height) {
    if (m_Handle == nullptr || width <= 0 || height <= 0) {
        return;
    }
    m_WindowedX = x;
    m_WindowedY = y;
    m_WindowedWidth = width;
    m_WindowedHeight = height;
    if (m_Mode != DisplayMode::Windowed) {
        return;
    }
    m_RequestedWidth = width;
    m_RequestedHeight = height;
    glfwSetWindowPos(m_Handle, x, y);
    glfwSetWindowSize(m_Handle, width, height);
}

void Window::SetResolution(int width, int height) {
    if (m_Handle == nullptr || width <= 0 || height <= 0) {
        return;
    }
    m_RequestedWidth = width;
    m_RequestedHeight = height;
    if (m_Mode == DisplayMode::Borderless) {
        m_WindowedWidth = width;
        m_WindowedHeight = height;
        return;
    }
    if (m_Mode == DisplayMode::Windowed) {
        m_WindowedWidth = width;
        m_WindowedHeight = height;
        glfwSetWindowSize(m_Handle, width, height);
        return;
    }
    GLFWmonitor* monitor = glfwGetWindowMonitor(m_Handle);
    if (monitor == nullptr) {
        monitor = MonitorForWindow(m_Handle);
    }
    if (monitor == nullptr) {
        return;
    }
    const GLFWvidmode* video = glfwGetVideoMode(monitor);
    const int refresh = video != nullptr ? video->refreshRate : GLFW_DONT_CARE;
    glfwSetWindowMonitor(m_Handle, monitor, 0, 0, width, height, refresh);
}

void Window::SetDisplayMode(DisplayMode mode) {
    if (m_Handle == nullptr || mode == m_Mode) {
        return;
    }
    if (m_Mode == DisplayMode::Windowed) {
        RememberWindowed();
    }

    if (mode == DisplayMode::Windowed) {
        glfwSetWindowMonitor(m_Handle, nullptr, m_WindowedX, m_WindowedY, m_WindowedWidth, m_WindowedHeight, 0);
        glfwSetWindowAttrib(m_Handle, GLFW_DECORATED, GLFW_TRUE);
        m_Mode = DisplayMode::Windowed;
        m_RequestedWidth = m_WindowedWidth;
        m_RequestedHeight = m_WindowedHeight;
        return;
    }

    GLFWmonitor* monitor = MonitorForWindow(m_Handle);
    const GLFWvidmode* video = monitor != nullptr ? glfwGetVideoMode(monitor) : nullptr;
    if (monitor == nullptr || video == nullptr) {
        return;
    }

    if (mode == DisplayMode::Fullscreen) {
        const int width = m_RequestedWidth > 0 ? m_RequestedWidth : video->width;
        const int height = m_RequestedHeight > 0 ? m_RequestedHeight : video->height;
        glfwSetWindowMonitor(m_Handle, monitor, 0, 0, width, height, video->refreshRate);
        m_Mode = DisplayMode::Fullscreen;
        return;
    }

    // Leave an exclusive mode first so the query below sees the desktop resolution.
    if (glfwGetWindowMonitor(m_Handle) != nullptr) {
        glfwSetWindowMonitor(m_Handle, nullptr, m_WindowedX, m_WindowedY, m_WindowedWidth, m_WindowedHeight, 0);
        monitor = MonitorForWindow(m_Handle);
        video = monitor != nullptr ? glfwGetVideoMode(monitor) : nullptr;
        if (monitor == nullptr || video == nullptr) {
            m_Mode = DisplayMode::Windowed;
            glfwSetWindowAttrib(m_Handle, GLFW_DECORATED, GLFW_TRUE);
            return;
        }
    }
    int monitorX = 0;
    int monitorY = 0;
    glfwGetMonitorPos(monitor, &monitorX, &monitorY);
    glfwSetWindowAttrib(m_Handle, GLFW_DECORATED, GLFW_FALSE);
    glfwSetWindowPos(m_Handle, monitorX, monitorY);
    glfwSetWindowSize(m_Handle, video->width, video->height);
    m_Mode = DisplayMode::Borderless;
}

bool Window::SetIcon(const std::filesystem::path& path) {
    if (m_Handle == nullptr) {
        return false;
    }
    if (path.empty()) {
        glfwSetWindowIcon(m_Handle, 0, nullptr);
        return true;
    }
    std::vector<std::uint8_t> bytes;
    if (!ReadFileBytes(path, bytes) || bytes.empty()) {
        return false;
    }
    int width = 0;
    int height = 0;
    int channels = 0;
    unsigned char* pixels = stbi_load_from_memory(
        bytes.data(),
        static_cast<int>(bytes.size()),
        &width,
        &height,
        &channels,
        4);
    if (pixels == nullptr || width <= 0 || height <= 0) {
        if (pixels != nullptr) {
            stbi_image_free(pixels);
        }
        return false;
    }
    GLFWimage image{};
    image.width = width;
    image.height = height;
    image.pixels = pixels;
    glfwSetWindowIcon(m_Handle, 1, &image);
    stbi_image_free(pixels);
    return true;
}

void Window::SetCursorVisible(bool visible) {
    m_CursorVisible = visible;
    ApplyCursor();
}

void Window::SetCursorLocked(bool locked) {
    m_CursorLocked = locked;
    ApplyCursor();
}

}  // namespace hyko
