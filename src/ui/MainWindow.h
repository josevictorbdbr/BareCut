#pragma once

#include "core/Project.h"

#include <QMainWindow>

class Project;
class Player;
class ProxyMaker;
class MediaBin;
class PreviewMonitor;
class TimelineView;
class QUndoStack;
class Autosave;
class QLabel;
class QSlider;
class QTimer;

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    MainWindow(QWidget *parent = nullptr);
    bool openProject(const QString &path);
    // Offers to restore the newest autosave of a crashed session; true if restored.
    bool offerRecovery();
    // Start screen before the window shows; false if the user closed it.
    bool showStartScreen();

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
    void startNewProject(const ProjectSettings &settings);
    void openProjectDialog();
    bool save();
    bool saveAs();
    bool maybeSave();
    void afterLoad();
    void relinkMissing();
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
    Autosave *m_autosave;
    Player *m_player;
    ProxyMaker *m_proxies;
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
