#pragma once

#include <QDialog>

class Exporter;
class Project;
class QComboBox;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QSpinBox;
class QLabel;

class ExportDialog : public QDialog
{
    Q_OBJECT
public:
    ExportDialog(Project *project, QWidget *parent = nullptr);

private:
    void startExport();
    void setRunning(bool running);
    void presetChanged();
    void fillEncoders(const QStringList &working);
    void reject() override;

    Project *m_project;
    Exporter *m_exporter;
    QLineEdit *m_path;
    QComboBox *m_preset;
    QLabel *m_format;
    QLabel *m_note;
    QPushButton *m_switch;
    QComboBox *m_quality;
    QComboBox *m_speed;
    QComboBox *m_encoder;
    QProgressBar *m_progress;
    QLabel *m_status;
    QPushButton *m_start;
    QPushButton *m_close;
};
