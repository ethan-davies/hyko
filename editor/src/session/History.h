#pragma once

#include "hyko/Scene.h"

#include <glm/vec4.hpp>

#include <cstddef>
#include <memory>
#include <vector>

// One editor edit. Do() applies it, Undo() puts the previous state back.
class Command {
public:
    virtual ~Command() = default;
    virtual void Do() = 0;
    virtual void Undo() = 0;
};

// The live document the command writes into. The editor owns these.
struct DocumentPointers {
    hyko::Scene* scene = nullptr;
    float* clearColor = nullptr;
    hyko::EntityId* selected = nullptr;
    std::vector<hyko::EntityId>* selection = nullptr;
};

// Stores the document before and after one gesture (a drag, a stroke, or a click).
class SnapshotCommand : public Command {
public:
    SnapshotCommand(
        DocumentPointers document,
        hyko::Scene beforeScene,
        glm::vec4 beforeColor,
        hyko::EntityId beforeSelected,
        std::vector<hyko::EntityId> beforeSelection,
        hyko::Scene afterScene,
        glm::vec4 afterColor,
        hyko::EntityId afterSelected,
        std::vector<hyko::EntityId> afterSelection);

    void Do() override;
    void Undo() override;

private:
    void Apply(
        const hyko::Scene& scene,
        const glm::vec4& color,
        hyko::EntityId selected,
        const std::vector<hyko::EntityId>& selection) const;

    DocumentPointers m_Document;
    hyko::Scene m_BeforeScene;
    hyko::Scene m_AfterScene;
    glm::vec4 m_BeforeColor{41.0f / 255.0f, 41.0f / 255.0f, 41.0f / 255.0f, 1.0f};
    glm::vec4 m_AfterColor{41.0f / 255.0f, 41.0f / 255.0f, 41.0f / 255.0f, 1.0f};
    hyko::EntityId m_BeforeSelected = hyko::kNullEntity;
    hyko::EntityId m_AfterSelected = hyko::kNullEntity;
    std::vector<hyko::EntityId> m_BeforeSelection;
    std::vector<hyko::EntityId> m_AfterSelection;
};

class History {
public:
    static constexpr std::size_t kLimit = 64;
    static constexpr std::size_t kUnsaved = static_cast<std::size_t>(-1);

    bool CanUndo() const { return m_Index > 0; }
    bool CanRedo() const { return m_Index < m_Commands.size(); }
    bool Dirty() const { return m_Index != m_Saved; }

    void Push(std::unique_ptr<Command> command);
    void Undo();
    void Redo();
    void Clear();
    void MarkSaved();

private:
    std::vector<std::unique_ptr<Command>> m_Commands;
    std::size_t m_Index = 0;
    std::size_t m_Saved = 0;
};
