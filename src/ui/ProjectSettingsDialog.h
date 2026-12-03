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
    ProjectSettingsDialog(const ProjectSettings &current, QWidget *parent = nullptr);
    ProjectSettings result() const;

private:
    ProjectSettings m_base;
    QLineEdit *m_name;
    QComboBox *m_preset;
    QSpinBox *m_width;
    QSpinBox *m_height;
    QComboBox *m_fps;
};
