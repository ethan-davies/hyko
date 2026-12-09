#include "hyko/Application.h"

#include "hyko/Log.h"

#include <glad/gl.h>

#include <chrono>
#include <thread>

namespace hyko {

Application::Application(const WindowProps& props)
    // The sink has to exist before Window's constructor logs the GL version.
    : m_Window((InstallDefaultLogSink(), props))
    , m_Framebuffer(m_Window.FramebufferWidth(), m_Window.FramebufferHeight()) {
    Info(
        "Clear color {:.2f}, {:.2f}, {:.2f}, {:.2f}",
        m_ClearColor[0],
        m_ClearColor[1],
        m_ClearColor[2],
        m_ClearColor[3]);
    m_Window.SetEventBus(&m_Events);
}

void Application::Run() {
    constexpr double kFixedDt = 1.0 / 60.0;
    // Drop time after a stall so one long frame cannot force a huge update burst.
    constexpr double kMaxFrameSeconds = 0.25;

    double previous = Window::GetTime();
    double accumulator = 0.0;

    while (!m_Window.ShouldClose()) {
        const double now = Window::GetTime();
        double frame = now - previous;
        previous = now;
        if (frame > kMaxFrameSeconds) {
            frame = kMaxFrameSeconds;
        }
        accumulator += frame;

        m_Window.PollEvents();
        PumpInput(m_Window.GetInput(), m_Actions, m_Events);

        while (accumulator >= kFixedDt) {
            OnUpdate(static_cast<float>(kFixedDt));
            accumulator -= kFixedDt;
        }

        const float alpha = static_cast<float>(accumulator / kFixedDt);
        const int width = m_Window.FramebufferWidth();
        const int height = m_Window.FramebufferHeight();
        if (width == 0 || height == 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            continue;
        }

        if (width != m_Framebuffer.Width() || height != m_Framebuffer.Height()) {
            m_Framebuffer.Resize(width, height);
        }

        m_Framebuffer.Bind();
        glClearColor(m_ClearColor[0], m_ClearColor[1], m_ClearColor[2], m_ClearColor[3]);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
        OnRender(alpha);
        m_Framebuffer.Unbind();
        m_Framebuffer.BlitToScreen(width, height);
        m_Window.SwapBuffers();
    }

    Info("Shutting down");
}

void Application::Close() {
    m_Window.RequestClose();
}

void Application::SetClearColor(float r, float g, float b, float a) {
    m_ClearColor[0] = r;
    m_ClearColor[1] = g;
    m_ClearColor[2] = b;
    m_ClearColor[3] = a;
}

void Application::OnUpdate(float) {}

void Application::OnRender(float) {}

}  // namespace hyko
