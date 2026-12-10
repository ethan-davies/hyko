#include "session/History.h"

#include <utility>

namespace {

void WriteColor(float* destination, const glm::vec4& color) {
    destination[0] = color.x;
    destination[1] = color.y;
    destination[2] = color.z;
    destination[3] = color.w;
}

}  // namespace

SnapshotCommand::SnapshotCommand(
    DocumentPointers document,
    hyko::Scene beforeScene,
    glm::vec4 beforeColor,
    hyko::EntityId beforeSelected,
    std::vector<hyko::EntityId> beforeSelection,
    hyko::Scene afterScene,
    glm::vec4 afterColor,
    hyko::EntityId afterSelected,
    std::vector<hyko::EntityId> afterSelection)
    : m_Document(document)
    , m_BeforeScene(std::move(beforeScene))
    , m_AfterScene(std::move(afterScene))
    , m_BeforeColor(beforeColor)
    , m_AfterColor(afterColor)
    , m_BeforeSelected(beforeSelected)
    , m_AfterSelected(afterSelected)
    , m_BeforeSelection(std::move(beforeSelection))
    , m_AfterSelection(std::move(afterSelection)) {}

void SnapshotCommand::Apply(
    const hyko::Scene& scene,
    const glm::vec4& color,
    hyko::EntityId selected,
    const std::vector<hyko::EntityId>& selection) const {
    if (m_Document.scene != nullptr) {
        *m_Document.scene = scene;
    }
    if (m_Document.clearColor != nullptr) {
        WriteColor(m_Document.clearColor, color);
    }
    if (m_Document.selected != nullptr) {
        *m_Document.selected = selected;
    }
    if (m_Document.selection != nullptr) {
        *m_Document.selection = selection;
    }
}

void SnapshotCommand::Do() {
    Apply(m_AfterScene, m_AfterColor, m_AfterSelected, m_AfterSelection);
}

void SnapshotCommand::Undo() {
    Apply(m_BeforeScene, m_BeforeColor, m_BeforeSelected, m_BeforeSelection);
}

void History::Push(std::unique_ptr<Command> command) {
    if (command == nullptr) {
        return;
    }
    if (m_Index < m_Commands.size()) {
        m_Commands.erase(m_Commands.begin() + static_cast<std::ptrdiff_t>(m_Index), m_Commands.end());
        if (m_Saved != kUnsaved && m_Saved > m_Index) {
            m_Saved = kUnsaved;
        }
    }

    command->Do();
    m_Commands.push_back(std::move(command));
    ++m_Index;

    while (m_Commands.size() > kLimit) {
        m_Commands.erase(m_Commands.begin());
        if (m_Index > 0) {
            --m_Index;
        }
        if (m_Saved == kUnsaved) {
            continue;
        }
        if (m_Saved == 0) {
            m_Saved = kUnsaved;
        } else {
            --m_Saved;
        }
    }
}

void History::Undo() {
    if (!CanUndo()) {
        return;
    }
    --m_Index;
    m_Commands[m_Index]->Undo();
}

void History::Redo() {
    if (!CanRedo()) {
        return;
    }
    m_Commands[m_Index]->Do();
    ++m_Index;
}

void History::Clear() {
    m_Commands.clear();
    m_Index = 0;
    m_Saved = 0;
}

void History::MarkSaved() {
    m_Saved = m_Index;
}
