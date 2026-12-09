#pragma once

#include "hyko/ActionMap.h"
#include "hyko/EventBus.h"
#include "hyko/Framebuffer.h"
#include "hyko/Window.h"

namespace hyko {

class Application {
public:
    explicit Application(const WindowProps& props = {});
    virtual ~Application() = default;

    Application(const Application&) = delete;
    Application& operator=(const Application&) = delete;

    void Run();
    void Close();
    void SetClearColor(float r, float g, float b, float a);

    Window& GetWindow() { return m_Window; }
    const Window& GetWindow() const { return m_Window; }
    EventBus& Events() { return m_Events; }
    const EventBus& Events() const { return m_Events; }
    ActionMap& Actions() { return m_Actions; }
    const ActionMap& Actions() const { return m_Actions; }

protected:
    virtual void OnUpdate(float dt);
    virtual void OnRender(float alpha);

private:
    // Destroyed after the window, so a callback during teardown still has a bus.
    EventBus m_Events;
    // Declared before the framebuffer so the GL context is current when the
    // framebuffer is created, and still current when it is destroyed.
    Window m_Window;
    Framebuffer m_Framebuffer;
    ActionMap m_Actions;
    float m_ClearColor[4] = {0.16f, 0.18f, 0.22f, 1.0f};
};

}  // namespace hyko
