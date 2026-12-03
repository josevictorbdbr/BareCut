#pragma once

#include "core/Project.h"

#include <QUndoCommand>

// Generic undo step: swaps the whole timeline state (tracks + markers). Snapshots are small.
// Commands with the same non-empty mergeKey collapse into one step (e.g. dragging a spin box).
class TimelineCommand : public QUndoCommand
{
public:
    TimelineCommand(Project *project, TimelineState before, TimelineState after, const QString &text,
                    const QString &mergeKey = {})
        : QUndoCommand(text), m_project(project), m_before(std::move(before)), m_after(std::move(after)), m_key(mergeKey) {}

    void undo() override { m_project->setState(m_before); }
    void redo() override { m_project->setState(m_after); }

    int id() const override { return m_key.isEmpty() ? -1 : 1; }
    bool mergeWith(const QUndoCommand *other) override
    {
        auto *o = static_cast<const TimelineCommand *>(other);
        if (o->m_key != m_key) return false;
        m_after = o->m_after;
        return true;
    }

private:
    Project *m_project;
    TimelineState m_before;
    TimelineState m_after;
    QString m_key;
};
