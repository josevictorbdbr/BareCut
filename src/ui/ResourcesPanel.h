#pragma once

#include "core/Project.h"

#include <QWidget>

inline constexpr char kResourceMime[] = "application/x-barecut-resource";

// Ready-made titles, transitions and effects. Items are "title:<preset>", "transition:<type>" or
// "effect:<name>"; drag one onto the timeline or double-click to use it at the playhead / on the selected clip.
class ResourcesPanel : public QWidget
{
    Q_OBJECT
public:
    // category: "titles", "transitions" or "effects"
    explicit ResourcesPanel(const QString &category, QWidget *parent = nullptr);

    // Title presets: the text, style and length of a new title clip.
    static TitleProps titlePreset(const QString &id);
    // Sets the effect's starting values on p.
    static void applyEffect(const QString &id, ClipProps &p);

signals:
    void activated(const QString &resource);
};
