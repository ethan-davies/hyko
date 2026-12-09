#include "hyko/Window.h"

#include "hyko/EventBus.h"
#include "hyko/Events.h"
#include "hyko/Log.h"

#include <glad/gl.h>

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

}  // namespace hyko
