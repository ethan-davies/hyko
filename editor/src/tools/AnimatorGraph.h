#pragma once

#include "hyko/EntityId.h"

namespace hyko {
class ResourceManager;
class Scene;
}

class AnimatorGraph {
public:
    struct Context {
        hyko::Scene* scene = nullptr;
        hyko::ResourceManager* resources = nullptr;
        bool playing = false;
        hyko::EntityId selected = hyko::kNullEntity;
        hyko::EntityId playSelected = hyko::kNullEntity;
    };

    void Draw(const Context& context);

    void Show() { m_Open = true; }
    void SetOpen(bool open) { m_Open = open; }
    bool IsOpen() const { return m_Open; }

private:
    bool m_Open = false;
    hyko::EntityId m_Override = hyko::kNullEntity;
    hyko::EntityId m_LastPreferred = hyko::kNullEntity;
    hyko::EntityId m_Watched = hyko::kNullEntity;
    float m_PanX = 0.0f;
    float m_PanY = 0.0f;
    float m_Zoom = 1.0f;
    int m_State = -1;
    int m_Edge = -1;
    bool m_Dragging = false;
    bool m_Linking = false;
    bool m_Panning = false;
    int m_LinkFrom = -1;
    int m_MenuState = -1;
    int m_MenuEdge = -1;
    float m_MenuX = 0.0f;
    float m_MenuY = 0.0f;
};
