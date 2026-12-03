#pragma once

#include "core/Project.h"

#include <QMainWindow>

class Project;
class Player;
class MediaBin;
class PreviewMonitor;
class TimelineView;
class QUndoStack;
class QLabel;
class QSlider;
class QTimer;

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    MainWindow(QWidget *parent = nullptr);
    void openProject(const QString &path);

protected:
    void closeEvent(QCloseEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;

private:
    void buildUi();
    void buildMenus();
    QWidget *buildEditBar();

    void importFiles(const QStringList &paths);
    void probeMedia(const QString &id);
    void computePeaks(const QString &id);
    void editProjectSettings();
    void newProject();
    void openProjectDialog();
    bool save();
    bool saveAs();
    bool maybeSave();
    void exportVideo();
    void setFormat(int width, int height);
    void saveSnapshot();
    void fitAllClips(bool fill);
    void updateOverlay();
    void editFromPreview(QPointF offset, double scale, double rotation, bool finished);
    void scheduleReload();
    void updateTitle();
    void updateInfo();

    Project *m_project;
    QUndoStack *m_undo;
    Player *m_player;
    MediaBin *m_bin;
    PreviewMonitor *m_monitor;
    TimelineView *m_timeline;
    QSlider *m_zoomSlider;
    class QMenuBar *m_menuBar = nullptr;
    QLabel *m_info;
    QTimer *m_reloadTimer;
    // Preview drag of the selected clip: its transform when the drag began.
    bool m_overlayDragging = false;
    Transform m_dragStart;
};
