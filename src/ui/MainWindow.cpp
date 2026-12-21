#include "MainWindow.h"

#include "ExportDialog.h"
#include "Icons.h"
#include "TitleBar.h"
#include "MediaBin.h"
#include "ProjectSettingsDialog.h"
#include "PropertiesPanel.h"
#include "PreviewMonitor.h"
#include "RelinkDialog.h"
#include "ShortcutDialog.h"
#include "StartScreen.h"
#include "ResourcesPanel.h"
#include "TimelineView.h"
#include "core/Autosave.h"
#include "core/Project.h"
#include "core/Timecode.h"
#include "engine/MltEngine.h"
#include "engine/Player.h"
#include "engine/ProxyMaker.h"
#include "theme/ThemeDialog.h"
#include "theme/ThemeManager.h"

#include <QActionGroup>
#include <QMenuBar>
#include <QMouseEvent>
#include <QWindow>
#include <QButtonGroup>
#include <QPushButton>
#include <QStackedWidget>
#include <QApplication>
#include <QCloseEvent>
#include <QDockWidget>
#include <QFileDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMenuBar>
#include <QMessageBox>
#include <QSettings>
#include <QSlider>
#include <QSplitter>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTimer>
#include <QToolButton>
#include <QUndoStack>
#include <QVBoxLayout>
#include <QtConcurrent>

#include <cmath>

// Zoom slider works on a log scale so both ends feel even.
static int zoomToSlider(double z)
{
    return int(1000 * std::log(z / TimelineView::minZoom()) / std::log(TimelineView::maxZoom() / TimelineView::minZoom()));
}
static double sliderToZoom(int v)
{
    return TimelineView::minZoom() * std::pow(TimelineView::maxZoom() / TimelineView::minZoom(), v / 1000.0);
}

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent)
{
    m_project = new Project(this);
    m_undo = new QUndoStack(this);
    m_autosave = new Autosave(m_project, this);
    m_autosave->setInterval(QSettings().value("autosave/interval", 60).toInt());
    m_player = new Player(this);
    m_player->setUseProxies(QSettings().value("proxy/use", true).toBool());
    m_proxies = new ProxyMaker(this);
    m_reloadTimer = new QTimer(this);
    m_reloadTimer->setSingleShot(true);
    m_reloadTimer->setInterval(30);
    connect(m_reloadTimer, &QTimer::timeout, this, [this] {
        m_player->load(*m_project);
        updateInfo();
    });

    buildUi();
    buildMenus();

    connect(m_project, &Project::timelineChanged, this, &MainWindow::scheduleReload);
    connect(m_project, &Project::settingsChanged, this, [this] {
        const ProjectSettings &s = m_project->settings();
        m_monitor->setProjectSize(QSize(s.width, s.height));
        m_monitor->setFps(s.fps());
        scheduleReload();
    });
    connect(m_project, &Project::modifiedChanged, this, &MainWindow::updateTitle);
    connect(m_project, &Project::projectReset, m_undo, &QUndoStack::clear);
    connect(m_undo, &QUndoStack::cleanChanged, this, [this](bool clean) {
        if (clean) m_project->setModified(false);
    });

    connect(m_player, &Player::positionChanged, m_timeline, &TimelineView::setPlayhead);
    connect(m_player, &Player::positionChanged, this, &MainWindow::updateOverlay);
    connect(m_player, &Player::playingChanged, this, &MainWindow::updateOverlay);
    connect(m_timeline, &TimelineView::selectionChanged, this, &MainWindow::updateOverlay);
    connect(m_project, &Project::timelineChanged, this, &MainWindow::updateOverlay);
    connect(m_monitor->surface(), &VideoSurface::overlayEdited, this, &MainWindow::editFromPreview);
    connect(m_timeline, &TimelineView::seekRequested, this, [this](int f) {
        if (m_player->isPlaying()) m_player->pause();
        m_player->seek(f);
    });

    m_player->load(*m_project);
    if (!m_player->isValid())
        statusBar()->showMessage("Preview unavailable: " + m_player->errorString());

    QSettings st;
    restoreGeometry(st.value("window/geometry").toByteArray());
    restoreState(st.value("window/state3").toByteArray());
    updateTitle();
    updateInfo();
}

// Rounded card that holds one area of the window.
static QWidget *panel(QWidget *content, const QString &header = {}, QWidget *headerRight = nullptr)
{
    auto *card = new QWidget;
    card->setObjectName("Panel");
    card->setAttribute(Qt::WA_StyledBackground);
    auto *v = new QVBoxLayout(card);
    v->setContentsMargins(1, header.isEmpty() ? 1 : 6, 1, 1);
    v->setSpacing(0);
    if (!header.isEmpty()) {
        auto *row = new QHBoxLayout;
        row->setContentsMargins(10, 2, 6, 4);
        auto *label = new QLabel(header);
        label->setObjectName("PanelHeader");
        row->addWidget(label);
        row->addStretch();
        if (headerRight) row->addWidget(headerRight);
        v->addLayout(row);
    }
    v->addWidget(content, 1);
    return card;
}

static QDockWidget *makeDock(QMainWindow *w, const QString &name, QWidget *content, Qt::DockWidgetArea area)
{
    auto *dock = new QDockWidget(w);
    dock->setObjectName(name);
    dock->setWidget(content);
    dock->setTitleBarWidget(new QWidget); // panels carry their own headers
    dock->setFeatures(QDockWidget::NoDockWidgetFeatures);
    w->addDockWidget(area, dock);
    return dock;
}

void MainWindow::buildUi()
{
    setDockNestingEnabled(true);
    setCorner(Qt::BottomLeftCorner, Qt::BottomDockWidgetArea);
    setCorner(Qt::BottomRightCorner, Qt::BottomDockWidgetArea);
    setWindowFlag(Qt::FramelessWindowHint);
    setMouseTracking(true);
    setContentsMargins(6, 0, 6, 6); // also the grip for resizing

    m_monitor = new PreviewMonitor(m_player);
    setCentralWidget(panel(m_monitor));

    // Library: media and the ready-made resources, picked with the category bar.
    m_bin = new MediaBin(m_project);
    auto *library = new QWidget;
    auto *lv = new QVBoxLayout(library);
    lv->setContentsMargins(0, 0, 0, 0);
    lv->setSpacing(0);
    auto *cats = new QWidget;
    cats->setObjectName("CategoryBar");
    auto *cl = new QHBoxLayout(cats);
    cl->setContentsMargins(6, 6, 6, 6);
    cl->setSpacing(2);
    auto *pages = new QStackedWidget;
    auto *group = new QButtonGroup(this);
    struct Cat { const char *icon, *label, *tip; QWidget *page; };
    auto *titles = new ResourcesPanel("titles");
    auto *transitions = new ResourcesPanel("transitions");
    auto *effects = new ResourcesPanel("effects");
    for (const Cat &c : {Cat{"media", "Media", "Imported media", m_bin}, Cat{"title", "Titles", "Text titles", titles},
                         Cat{"transition", "Transitions", "Transitions between clips", transitions},
                         Cat{"effects", "Effects", "Effects for clips", effects}}) {
        auto *b = new QToolButton;
        b->setObjectName("Category");
        b->setText(c.label);
        b->setToolTip(c.tip);
        b->setCheckable(true);
        b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        b->setIconSize(QSize(22, 22));
        b->setMinimumWidth(72);
        b->setFocusPolicy(Qt::NoFocus);
        Icons::bind(b, c.icon, true, "text.secondary");
        group->addButton(b, pages->count());
        pages->addWidget(c.page);
        cl->addWidget(b);
    }
    cl->addStretch();
    group->button(0)->setChecked(true);
    connect(group, &QButtonGroup::idClicked, pages, &QStackedWidget::setCurrentIndex);
    lv->addWidget(cats);
    lv->addWidget(pages, 1);
    auto *libDock = makeDock(this, "LibraryDock", panel(library), Qt::LeftDockWidgetArea);
    for (ResourcesPanel *r : {titles, transitions, effects})
        connect(r, &ResourcesPanel::activated, this, [this](const QString &res) { m_timeline->useResource(res); });

    // Timeline with its edit bar.
    auto *timelinePanel = new QWidget;
    auto *tl = new QVBoxLayout(timelinePanel);
    tl->setContentsMargins(0, 0, 0, 0);
    tl->setSpacing(0);
    m_timeline = new TimelineView(m_project, m_undo);
    tl->addWidget(buildEditBar());
    tl->addWidget(m_timeline, 1);
    auto *tlDock = makeDock(this, "TimelineDock", panel(timelinePanel), Qt::BottomDockWidgetArea);

    auto *props = new PropertiesPanel(m_project, m_timeline);
    auto *settingsBtn = new QToolButton;
    settingsBtn->setObjectName("Icon");
    settingsBtn->setToolTip("Project settings (Ctrl+Shift+,)");
    Icons::bind(settingsBtn, "settings");
    connect(settingsBtn, &QToolButton::clicked, this, &MainWindow::editProjectSettings);
    auto *propsDock = makeDock(this, "PropertiesDock", panel(props, "PROPERTIES", settingsBtn), Qt::RightDockWidgetArea);
    connect(props, &PropertiesPanel::projectSettingsRequested, this, &MainWindow::editProjectSettings);
    connect(props, &PropertiesPanel::seekRequested, this, [this](int f) {
        m_player->pause();
        m_player->seek(f);
    });
    // Queued: the timeline takes the new playhead first.
    connect(m_player, &Player::positionChanged, props, &PropertiesPanel::playheadMoved, Qt::QueuedConnection);
    resizeDocks({libDock, propsDock}, {470, 320}, Qt::Horizontal);
    resizeDocks({tlDock}, {320}, Qt::Vertical);

    // Export lives top right, like the main action of the app.
    auto *exportBtn = new QPushButton("Export");
    exportBtn->setObjectName("Accent");
    exportBtn->setToolTip("Export video (Ctrl+E)");
    exportBtn->setIcon(Icons::icon("export", themeColor("accent.text")));
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, exportBtn,
            [exportBtn] { exportBtn->setIcon(Icons::icon("export", themeColor("accent.text"))); });
    connect(exportBtn, &QPushButton::clicked, this, &MainWindow::exportVideo);
    // The window draws its own title bar: logo, menus, title, Export and the window buttons.
    m_menuBar = new QMenuBar;
    setMenuWidget(new TitleBar(this, m_menuBar, exportBtn));

    m_info = new QLabel;
    statusBar()->addPermanentWidget(m_info);
    statusBar()->setSizeGripEnabled(false);

    connect(m_bin, &MediaBin::importRequested, this, [this] {
        const QStringList files = QFileDialog::getOpenFileNames(this, "Import media", {}, Project::fileFilters().join(";;"));
        importFiles(files);
    });
    connect(m_bin, &MediaBin::filesDropped, this, &MainWindow::importFiles);
    connect(m_bin, &MediaBin::mediaActivated, m_timeline, &TimelineView::appendMedia);
    connect(m_bin, &MediaBin::relinkRequested, this, &MainWindow::relinkMissing);
    m_bin->setProxyMaker(m_proxies);
    connect(m_bin, &MediaBin::proxyRemoved, this, &MainWindow::scheduleReload);
    connect(m_proxies, &ProxyMaker::finished, this, [this](const QString &id, bool ok) {
        const MediaItem *m = m_project->findMedia(id);
        if (ok) scheduleReload();
        else if (m && QFileInfo::exists(m->path)) statusBar()->showMessage("Could not make a proxy for " + m->name, 6000);
    });
    connect(m_timeline, &TimelineView::message, this, [this](const QString &t) { statusBar()->showMessage(t, 6000); });
    connect(m_monitor, &PreviewMonitor::qualityChanged, this, [this](int longSide) {
        m_player->setPreviewSize(longSide);
        m_player->load(*m_project);
    });
    connect(m_monitor, &PreviewMonitor::snapshotRequested, this, &MainWindow::saveSnapshot);

    resize(1440, 900);
}

QWidget *MainWindow::buildEditBar()
{
    auto *bar = new QWidget;
    bar->setObjectName("EditBar");
    auto *h = new QHBoxLayout(bar);
    h->setContentsMargins(8, 4, 8, 4);
    h->setSpacing(2);

    auto button = [&](const QString &icon, const QString &tip, auto slot) {
        auto *b = new QToolButton;
        b->setObjectName("Icon");
        b->setToolTip(tip);
        b->setIconSize(QSize(18, 18));
        b->setFocusPolicy(Qt::NoFocus);
        Icons::bind(b, icon);
        connect(b, &QToolButton::clicked, this, slot);
        h->addWidget(b);
        return b;
    };
    auto divider = [&] {
        auto *line = new QFrame;
        line->setFrameShape(QFrame::VLine);
        line->setFixedHeight(18);
        line->setStyleSheet(QString("color: %1;").arg(themeColor("border").name()));
        h->addSpacing(6);
        h->addWidget(line);
        h->addSpacing(6);
    };

    auto *undoBtn = button("undo", "Undo (Ctrl+Z)", [this] { m_undo->undo(); });
    auto *redoBtn = button("redo", "Redo (Ctrl+Shift+Z)", [this] { m_undo->redo(); });
    connect(m_undo, &QUndoStack::canUndoChanged, undoBtn, &QWidget::setEnabled);
    connect(m_undo, &QUndoStack::canRedoChanged, redoBtn, &QWidget::setEnabled);
    undoBtn->setEnabled(false);
    redoBtn->setEnabled(false);
    divider();
    button("split", "Split at playhead (S)", [this] { m_timeline->splitAtPlayhead(); });
    button("delete", "Delete selection (Del)", [this] { m_timeline->deleteSelected(false); });
    button("ripple", "Ripple delete: remove and close the gap (Shift+Del)", [this] { m_timeline->deleteSelected(true); });
    button("unlink", "Detach audio from video", [this] { m_timeline->detachAudio(); });
    divider();
    button("marker", "Add or remove a marker at the playhead (M)", [this] { m_timeline->toggleMarker(); });
    h->addStretch();

    button("zoom-out", "Zoom out (Ctrl+-)", [this] { m_timeline->zoomOut(); });
    m_zoomSlider = new QSlider(Qt::Horizontal);
    m_zoomSlider->setRange(0, 1000);
    m_zoomSlider->setFixedWidth(140);
    m_zoomSlider->setFocusPolicy(Qt::NoFocus);
    m_zoomSlider->setValue(zoomToSlider(m_timeline->zoom()));
    h->addWidget(m_zoomSlider);
    button("zoom-in", "Zoom in (Ctrl+=)", [this] { m_timeline->zoomIn(); });
    button("fit", "Zoom to fit (Shift+Z)", [this] { m_timeline->zoomToFit(); });

    connect(m_zoomSlider, &QSlider::valueChanged, this, [this](int v) { m_timeline->setZoom(sliderToZoom(v)); });
    connect(m_timeline, &TimelineView::zoomChanged, this, [this](double z) {
        QSignalBlocker b(m_zoomSlider);
        m_zoomSlider->setValue(zoomToSlider(z));
    });
    return bar;
}

void MainWindow::buildMenus()
{
    auto add = [this](QMenu *menu, const QString &text, const QKeySequence &key, auto slot) {
        QAction *a = menu->addAction(text);
        if (!key.isEmpty()) a->setShortcut(key);
        a->setShortcutContext(Qt::WindowShortcut);
        connect(a, &QAction::triggered, this, slot);
        Shortcuts::manage(a, menu->title());
        return a;
    };

    QMenu *file = m_menuBar->addMenu("&File");
    add(file, "New project", QKeySequence::New, [this] { newProject(); });
    add(file, "Open…", QKeySequence::Open, [this] { openProjectDialog(); });
    QMenu *recent = file->addMenu("Open recent");
    connect(recent, &QMenu::aboutToShow, this, [this, recent] {
        recent->clear();
        for (const QString &path : RecentProjects::list()) {
            QAction *a = recent->addAction(QDir::toNativeSeparators(path));
            a->setEnabled(QFileInfo::exists(path));
            connect(a, &QAction::triggered, this, [this, path] {
                if (maybeSave()) openProject(path);
            });
        }
        if (recent->isEmpty()) recent->addAction("No recent projects")->setEnabled(false);
    });
    add(file, "Save", QKeySequence::Save, [this] { save(); });
    add(file, "Save as…", QKeySequence("Ctrl+Shift+S"), [this] { saveAs(); });
    file->addSeparator();
    add(file, "Import media…", QKeySequence("Ctrl+I"), [this] {
        importFiles(QFileDialog::getOpenFileNames(this, "Import media", {}, Project::fileFilters().join(";;")));
    });
    add(file, "Relink missing media…", {}, [this] { relinkMissing(); });
    add(file, "Export video…", QKeySequence("Ctrl+E"), [this] { exportVideo(); });
    file->addSeparator();
    add(file, "Quit", QKeySequence("Ctrl+Q"), [this] { close(); });

    QMenu *edit = m_menuBar->addMenu("&Edit");
    QAction *undo = m_undo->createUndoAction(this, "Undo");
    undo->setShortcut(QKeySequence::Undo);
    QAction *redo = m_undo->createRedoAction(this, "Redo");
    redo->setShortcuts({QKeySequence("Ctrl+Shift+Z"), QKeySequence("Ctrl+Y")});
    undo->setObjectName("Edit.Undo");
    redo->setObjectName("Edit.Redo");
    Shortcuts::manage(undo, edit->title());
    Shortcuts::manage(redo, edit->title());
    edit->addAction(undo);
    edit->addAction(redo);
    edit->addSeparator();
    add(edit, "Split at playhead", QKeySequence("S"), [this] { m_timeline->splitAtPlayhead(); });
    add(edit, "Delete clip", QKeySequence::Delete, [this] { m_timeline->deleteSelected(false); });
    add(edit, "Ripple delete", QKeySequence("Shift+Del"), [this] { m_timeline->deleteSelected(true); });
    add(edit, "Detach audio", {}, [this] { m_timeline->detachAudio(); });

    QMenu *play = m_menuBar->addMenu("&Playback");
    add(play, "Play / pause", QKeySequence("Space"), [this] { m_player->togglePlay(); });
    add(play, "Previous frame", QKeySequence("Left"), [this] { m_player->step(-1); });
    add(play, "Next frame", QKeySequence("Right"), [this] { m_player->step(1); });
    add(play, "Back 1 second", QKeySequence("Shift+Left"), [this] { m_player->step(-qRound(m_project->settings().fps())); });
    add(play, "Forward 1 second", QKeySequence("Shift+Right"), [this] { m_player->step(qRound(m_project->settings().fps())); });
    add(play, "Go to start", QKeySequence("Home"), [this] { m_player->pause(); m_player->seek(0); });
    add(play, "Go to end", QKeySequence("End"), [this] { m_player->pause(); m_player->seek(m_player->length() - 1); });
    play->addSeparator();
    QAction *useProxies = add(play, "Use proxies in preview", {}, [this](bool on) {
        QSettings().setValue("proxy/use", on);
        m_player->setUseProxies(on);
        scheduleReload();
    });
    useProxies->setCheckable(true);
    useProxies->setChecked(QSettings().value("proxy/use", true).toBool());
    QAction *autoProxies = add(play, "Make proxies for videos above 1080p", {}, [](bool on) { QSettings().setValue("proxy/auto", on); });
    autoProxies->setCheckable(true);
    autoProxies->setChecked(QSettings().value("proxy/auto", true).toBool());

    QMenu *timeline = m_menuBar->addMenu("&Timeline");
    add(timeline, "Zoom in", QKeySequence("Ctrl+="), [this] { m_timeline->zoomIn(); });
    add(timeline, "Zoom out", QKeySequence("Ctrl+-"), [this] { m_timeline->zoomOut(); });
    add(timeline, "Zoom to fit", QKeySequence("Shift+Z"), [this] { m_timeline->zoomToFit(); });
    timeline->addSeparator();
    add(timeline, "Add / remove marker", QKeySequence("M"), [this] { m_timeline->toggleMarker(); });
    add(timeline, "Previous marker", QKeySequence("Alt+Left"), [this] { m_timeline->jumpToMarker(-1); });
    add(timeline, "Next marker", QKeySequence("Alt+Right"), [this] { m_timeline->jumpToMarker(1); });
    timeline->addSeparator();
    add(timeline, "Add video track", {}, [this] { m_timeline->addTrack(TrackKind::Video); });
    add(timeline, "Add audio track", {}, [this] { m_timeline->addTrack(TrackKind::Audio); });

    QMenu *project = m_menuBar->addMenu("P&roject");
    add(project, "Project settings…", QKeySequence("Ctrl+Shift+,"), [this] { editProjectSettings(); });
    add(project, "Fit all clips to the frame", {}, [this] { fitAllClips(false); });
    add(project, "Fill the frame with all clips", {}, [this] { fitAllClips(true); });
    QMenu *format = project->addMenu("Format");
    auto *formats = new QActionGroup(this);
    struct Fmt { const char *label; int w, h; };
    for (const Fmt &f : {Fmt{"Landscape 16:9 (1920×1080)", 1920, 1080}, Fmt{"Vertical 9:16 (1080×1920)", 1080, 1920},
                         Fmt{"Square 1:1 (1080×1080)", 1080, 1080}, Fmt{"Landscape 4K (3840×2160)", 3840, 2160}}) {
        QAction *a = format->addAction(QString::fromUtf8(f.label));
        a->setCheckable(true);
        a->setChecked(f.w == 1920 && f.h == 1080);
        formats->addAction(a);
        const int w = f.w, h = f.h;
        connect(a, &QAction::triggered, this, [this, w, h] { setFormat(w, h); });
    }
    connect(m_project, &Project::settingsChanged, this, [this, formats] {
        const ProjectSettings &s = m_project->settings();
        for (QAction *a : formats->actions())
            a->setChecked(a->text().contains(QString("%1×%2").arg(s.width).arg(s.height)));
    });

    QMenu *view = m_menuBar->addMenu("&View");
    add(view, "Dark theme", {}, [] { ThemeManager::instance()->setBase(ThemeManager::Base::Dark); ThemeManager::instance()->save(); });
    add(view, "Light theme", {}, [] { ThemeManager::instance()->setBase(ThemeManager::Base::Light); ThemeManager::instance()->save(); });
    add(view, "Edit colors…", {}, [this] { ThemeDialog(this).exec(); });
    add(view, "Keyboard shortcuts…", {}, [this] { ShortcutDialog(this).exec(); });
    QMenu *sizeMenu = view->addMenu("Interface size");
    auto *sizes = new QActionGroup(this);
    const double scale = QSettings().value("ui/scale", 1.0).toDouble();
    for (int percent : {80, 90, 100, 110, 125, 150, 175}) {
        QAction *a = sizeMenu->addAction(QString("%1%").arg(percent));
        a->setCheckable(true);
        a->setChecked(qRound(scale * 100) == percent);
        sizes->addAction(a);
        connect(a, &QAction::triggered, this, [this, percent] {
            QSettings().setValue("ui/scale", percent / 100.0);
            QMessageBox::information(this, "Interface size", "The new size is used the next time BareCut starts.");
        });
    }
    view->addSeparator();
    add(view, "Reset layout", {}, [this] {
        QSettings().remove("window/state3");
        QMessageBox::information(this, "Reset layout", "The default layout is restored on the next start.");
    });

    add(view, "Fullscreen preview", QKeySequence("F11"), [this] { m_monitor->toggleFullscreen(); });
    add(view, "Save snapshot…", QKeySequence("Ctrl+Shift+P"), [this] { saveSnapshot(); });

    QMenu *help = m_menuBar->addMenu("&Help");
    add(help, "About BareCut", {}, [this] {
        QMessageBox::about(this, "About BareCut",
                           QString("<b>BareCut %1</b><br>A lightweight video editor for project showcases.<br><br>"
                                   "Licensed under GPL-3.0-or-later. Built with Qt and MLT.")
                               .arg(BARECUT_VERSION));
    });
}

// ---- Media ----

void MainWindow::importFiles(const QStringList &paths)
{
    QStringList skipped;
    for (const QString &p : paths) {
        bool supported = false;
        const MediaType type = Project::guessType(p, &supported);
        if (!supported) {
            skipped << QFileInfo(p).fileName();
            continue;
        }
        probeMedia(m_project->addMedia(p, type));
    }
    if (!skipped.isEmpty()) statusBar()->showMessage("Skipped unsupported files: " + skipped.join(", "), 6000);
}

void MainWindow::probeMedia(const QString &id)
{
    const MediaItem *m = m_project->findMedia(id);
    if (!m) return;
    const ProjectSettings settings = m_project->settings();
    const QString path = m->path;
    const MediaType type = m->type;
    auto *watcher = new QFutureWatcher<MltEngine::ProbeResult>(this);
    connect(watcher, &QFutureWatcher<MltEngine::ProbeResult>::finished, this, [this, watcher, id, path, type] {
        const MltEngine::ProbeResult r = watcher->result();
        watcher->deleteLater();
        if (r.durationFrames <= 0) {
            statusBar()->showMessage("Could not read " + QFileInfo(path).fileName(), 6000);
            return;
        }
        m_project->updateMedia(id, r.durationFrames, r.width, r.height, r.hasAudio, r.thumbnail);
        if (type == MediaType::Video && ProxyMaker::isHeavy(r.width, r.height) && QSettings().value("proxy/auto", true).toBool())
            m_proxies->request(id, path);
        if (r.hasAudio) computePeaks(id);
    });
    watcher->setFuture(QtConcurrent::run([settings, path, type] { return MltEngine::probe(settings, path, type); }));
}

void MainWindow::computePeaks(const QString &id)
{
    const MediaItem *m = m_project->findMedia(id);
    if (!m) return;
    const ProjectSettings settings = m_project->settings();
    const QString path = m->path;
    auto *watcher = new QFutureWatcher<QVector<quint8>>(this);
    connect(watcher, &QFutureWatcher<QVector<quint8>>::finished, this, [this, watcher, id] {
        if (m_project->findMedia(id)) m_project->setPeaks(id, watcher->result());
        watcher->deleteLater();
    });
    watcher->setFuture(QtConcurrent::run([settings, path] { return MltEngine::audioPeaks(settings, path); }));
}

void MainWindow::editProjectSettings()
{
    ProjectSettingsDialog dlg(m_project->settings(), this);
    if (dlg.exec() != QDialog::Accepted) return;
    const ProjectSettings next = dlg.result();
    const ProjectSettings &cur = m_project->settings();
    m_player->pause();
    if (next.fpsNum != cur.fpsNum || next.fpsDen != cur.fpsDen) {
        // Undo snapshots hold frame numbers at the old rate, so they can't be replayed.
        m_undo->clear();
        m_project->changeFrameRate(next.fpsNum, next.fpsDen);
        for (const MediaItem &m : m_project->media()) probeMedia(m.id);
    }
    m_project->setSettings(next);
}

// ---- Project files ----

void MainWindow::newProject()
{
    if (!maybeSave()) return;
    ProjectSettingsDialog dlg(ProjectSettings(), this, true);
    if (dlg.exec() != QDialog::Accepted) return;
    startNewProject(dlg.result());
}

void MainWindow::startNewProject(const ProjectSettings &settings)
{
    m_player->pause();
    m_project->reset();
    m_project->setSettings(settings);
    m_project->setModified(false);
    updateTitle();
}

bool MainWindow::showStartScreen()
{
    for (;;) {
        StartScreen start(this);
        if (start.exec() != QDialog::Accepted) return false;
        if (start.choice() == StartScreen::Choice::New) {
            startNewProject(start.settings());
            return true;
        }
        if (openProject(start.path())) return true;
    }
}

void MainWindow::openProjectDialog()
{
    if (!maybeSave()) return;
    const QString path = QFileDialog::getOpenFileName(this, "Open project", {}, "BareCut project (*.bcut)");
    if (!path.isEmpty()) openProject(path);
}

bool MainWindow::openProject(const QString &path)
{
    m_player->pause();
    QString err;
    if (!m_project->load(path, &err)) {
        QMessageBox::warning(this, "Open project", err);
        return false;
    }
    RecentProjects::add(path);
    afterLoad();
    return true;
}

void MainWindow::afterLoad()
{
    const QStringList missing = m_project->missingMedia();
    for (const MediaItem &m : m_project->media())
        if (!missing.contains(m.id)) probeMedia(m.id); // refresh thumbnails
    if (!missing.isEmpty()) QTimer::singleShot(0, this, &MainWindow::relinkMissing);
    m_timeline->zoomToFit();
}

void MainWindow::relinkMissing()
{
    RelinkDialog dlg(m_project, this);
    dlg.exec();
    for (const QString &id : dlg.relinked()) probeMedia(id);
}

bool MainWindow::offerRecovery()
{
    const QList<Recovery> list = Autosave::findRecoveries();
    if (list.isEmpty()) return false;
    const Recovery &r = list.first();
    QMessageBox box(QMessageBox::Warning, "Recover project",
                    QString("BareCut did not close properly. \"%1\" has unsaved changes from %2.\n\nRecover them?")
                        .arg(r.name, QLocale().toString(r.time, QLocale::ShortFormat)),
                    QMessageBox::NoButton, this);
    QPushButton *recover = box.addButton("Recover", QMessageBox::AcceptRole);
    box.addButton("Discard", QMessageBox::DestructiveRole);
    box.setDefaultButton(recover);
    box.exec();
    if (box.clickedButton() != recover) {
        Autosave::discard(r);
        return false;
    }
    QString err;
    if (!m_project->load(r.file, &err)) {
        QMessageBox::warning(this, "Recover project", err);
        return false;
    }
    Autosave::discard(r);
    m_project->setFilePath(r.original);
    m_project->setModified(true);
    m_undo->resetClean(); // undoing never gets back to the saved file
    m_autosave->saveNow();
    afterLoad();
    updateTitle();
    return true;
}

bool MainWindow::save()
{
    if (m_project->filePath().isEmpty()) return saveAs();
    QString err;
    if (!m_project->save(m_project->filePath(), &err)) {
        QMessageBox::warning(this, "Save project", err);
        return false;
    }
    m_undo->setClean();
    updateTitle();
    RecentProjects::add(m_project->filePath());
    statusBar()->showMessage("Saved", 2000);
    return true;
}

bool MainWindow::saveAs()
{
    QString path = QFileDialog::getSaveFileName(this, "Save project", m_project->settings().name + ".bcut", "BareCut project (*.bcut)");
    if (path.isEmpty()) return false;
    if (!path.endsWith(".bcut", Qt::CaseInsensitive)) path += ".bcut";
    ProjectSettings s = m_project->settings();
    s.name = QFileInfo(path).completeBaseName();
    m_project->setSettings(s);
    QString err;
    if (!m_project->save(path, &err)) {
        QMessageBox::warning(this, "Save project", err);
        return false;
    }
    m_undo->setClean();
    updateTitle();
    RecentProjects::add(path);
    return true;
}

bool MainWindow::maybeSave()
{
    if (!m_project->isModified()) return true;
    const auto r = QMessageBox::question(this, "Unsaved changes", "Save changes to the current project?",
                                         QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    if (r == QMessageBox::Save) return save();
    return r == QMessageBox::Discard;
}

void MainWindow::exportVideo()
{
    m_player->pause();
    ExportDialog(m_project, this).exec();
}

void MainWindow::setFormat(int width, int height)
{
    ProjectSettings s = m_project->settings();
    if (s.width == width && s.height == height) return;
    s.width = width;
    s.height = height;
    m_project->setSettings(s);
}

void MainWindow::saveSnapshot()
{
    m_player->pause();
    const int frame = m_player->position();
    const double fps = m_project->settings().fps();
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    const QString name = QString("%1 %2.png").arg(m_project->settings().name, Timecode::format(frame, fps).replace(':', '-'));
    const QString path = QFileDialog::getSaveFileName(this, "Save snapshot", dir + "/" + name, "PNG image (*.png)");
    if (path.isEmpty()) return;
    const QImage img = MltEngine::renderFrame(*m_project, frame);
    if (img.isNull() || !img.save(path)) {
        QMessageBox::warning(this, "Save snapshot", "Could not save the image.");
        return;
    }
    statusBar()->showMessage("Snapshot saved: " + path, 4000);
}

// Fit shows every whole clip; fill covers the frame with each one. Titles are left alone.
void MainWindow::fitAllClips(bool fill)
{
    const ProjectSettings &s = m_project->settings();
    const double frameAspect = double(s.width) / s.height;
    QList<Track> tracks = m_project->tracks();
    for (Track &t : tracks) {
        if (t.kind != TrackKind::Video) continue;
        for (Clip &c : t.clips) {
            const MediaItem *m = m_project->findMedia(c.mediaId);
            if (c.isTitle || !m) continue;
            ClipProps &p = c.props;
            p.x = p.y = 0;
            p.scale = 1.0;
            p.rotation = 0;
            p.animate = false;
            p.keys.clear();
            if (fill && m->width > 0 && m->height > 0) {
                const double aspect = m->width * (1 - p.cropL - p.cropR) / (m->height * (1 - p.cropT - p.cropB));
                p.scale = std::max(aspect / frameAspect, frameAspect / aspect);
            }
        }
    }
    m_timeline->commit({tracks, m_project->markers()}, fill ? "Fill frame with all clips" : "Fit all clips");
}

// Box of the selected clip in the preview, in project pixels; empty when it isn't on screen.
void MainWindow::updateOverlay()
{
    QRectF r;
    double rotation = 0;
    int ti = -1;
    const Clip *c = m_project->findClip(m_timeline->selectedClip(), &ti);
    const int pos = m_player->position();
    if (c && !m_player->isPlaying() && m_timeline->selectedClips().size() == 1 && m_project->tracks()[ti].kind == TrackKind::Video
        && !m_project->tracks()[ti].hidden && pos >= c->start && pos < c->end()) {
        const ProjectSettings &s = m_project->settings();
        const double W = s.width, H = s.height;
        double bw = W, bh = H;
        const MediaItem *m = m_project->findMedia(c->mediaId);
        const ClipProps &p = c->props;
        if (!c->isTitle && m && m->width > 0 && m->height > 0) {
            // The picture is fitted inside the frame, keeping its (cropped) shape.
            const double a = m->width * (1 - p.cropL - p.cropR) / (m->height * (1 - p.cropT - p.cropB));
            if (a > W / H) bh = W / a;
            else bw = H * a;
        }
        const Transform t = p.transformAt(c->in + pos - c->start);
        r = QRectF(0, 0, bw * t.scale, bh * t.scale);
        r.moveCenter(QPointF(W / 2 + t.x, H / 2 + t.y));
        rotation = t.rotation;
    }
    m_monitor->surface()->setOverlay(r, rotation);
}

void MainWindow::editFromPreview(QPointF offset, double scale, double rotation, bool finished)
{
    int ti = -1;
    const QString id = m_timeline->selectedClip();
    const Clip *c = m_project->findClip(id, &ti);
    if (!c) return;
    const int frame = std::clamp(c->in + m_player->position() - c->start, c->in, c->out);
    if (!m_overlayDragging) {
        m_overlayDragging = true;
        m_dragStart = c->props.transformAt(frame);
        m_player->beginLiveEdit(*m_project, id);
    }
    Transform t = m_dragStart;
    t.x += offset.x();
    t.y += offset.y();
    t.scale = std::clamp(t.scale * scale, 0.05, 8.0);
    t.rotation += rotation;
    ClipProps p = c->props;
    // On an animated clip this adds or moves the keyframe at the playhead.
    p.setTransformAt(frame, t);
    if (!finished) {
        // Only the preview follows the mouse; the edit is committed once, on release.
        m_player->liveTransform(id, p);
        return;
    }
    m_overlayDragging = false;
    m_player->endLiveEdit();
    if (p == c->props) return;
    QList<Track> tracks = m_project->tracks();
    tracks[ti].clips[tracks[ti].indexOf(id)].props = p;
    const QString what = rotation != 0 ? "Rotate" : scale != 1.0 ? "Resize" : "Move";
    m_timeline->commit({tracks, m_project->markers()}, what + " in preview");
}

void MainWindow::scheduleReload()
{
    m_reloadTimer->start();
}

void MainWindow::updateTitle()
{
    const QString name = m_project->filePath().isEmpty() ? m_project->settings().name : QFileInfo(m_project->filePath()).fileName();
    setWindowTitle(QString("%1%2 — BareCut").arg(name, m_project->isModified() ? " *" : ""));
}

void MainWindow::updateInfo()
{
    const ProjectSettings &s = m_project->settings();
    m_info->setText(QString("%1  ·  %2×%3  ·  %4 fps  ·  %5")
                        .arg(s.name)
                        .arg(s.width)
                        .arg(s.height)
                        .arg(s.fps(), 0, 'g', 4)
                        .arg(Timecode::format(m_project->duration(), s.fps())));
    updateTitle();
}

// The window has no system frame, so its margins resize it.
void MainWindow::mousePressEvent(QMouseEvent *e)
{
    const Qt::Edges edges = resizeEdges(this, e->position().toPoint());
    if (e->button() == Qt::LeftButton && edges && windowHandle()) windowHandle()->startSystemResize(edges);
    else QMainWindow::mousePressEvent(e);
}

void MainWindow::mouseMoveEvent(QMouseEvent *e)
{
    if (!e->buttons()) setCursor(resizeCursor(resizeEdges(this, e->position().toPoint())));
    QMainWindow::mouseMoveEvent(e);
}

void MainWindow::closeEvent(QCloseEvent *e)
{
    if (!maybeSave()) {
        e->ignore();
        return;
    }
    m_player->pause();
    QSettings st;
    st.setValue("window/geometry", saveGeometry());
    st.setValue("window/state3", saveState());
    e->accept();
}
