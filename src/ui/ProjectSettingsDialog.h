#pragma once

#include "core/Project.h"

#include <QDialog>

class QComboBox;
class QLineEdit;
class QSpinBox;

class ProjectSettingsDialog : public QDialog
{
    Q_OBJECT
public:
    // creating: titled "New project" with a Create button.
    ProjectSettingsDialog(const ProjectSettings &current, QWidget *parent = nullptr, bool creating = false);
    ProjectSettings result() const;

private:
    ProjectSettings m_base;
    QLineEdit *m_name;
    QComboBox *m_preset;
    QSpinBox *m_width;
    QSpinBox *m_height;
    QComboBox *m_fps;
};
