#include "MediaBin.h"

#include "core/Project.h"
#include "core/Timecode.h"
#include "Icons.h"
#include "engine/ProxyMaker.h"
#include "theme/ThemeManager.h"

#include <QLabel>
#include <QComboBox>
#include <QDragEnterEvent>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QFileInfo>
#include <QMenu>
#include <QMessageBox>
#include <QLineEdit>
#include <QMimeData>
#include <QPainter>
#include <QPushButton>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>

static constexpr int kIdRole = Qt::UserRole;
static constexpr int kTypeRole = Qt::UserRole + 1;
static const QSize kThumb(128, 72);

QStringList MediaList::mimeTypes() const
{
    return {kMediaMime, "text/uri-list"};
}

QMimeData *MediaList::mimeData(const QList<QListWidgetItem *> &items) const
{
    if (items.isEmpty()) return nullptr;
    auto *mime = new QMimeData;
    mime->setData(kMediaMime, items.first()->data(kIdRole).toString().toUtf8());
    return mime;
}

void MediaList::dragEnterEvent(QDragEnterEvent *e)
{
    if (e->mimeData()->hasUrls()) e->acceptProposedAction();
    else QListWidget::dragEnterEvent(e);
}

void MediaList::dragMoveEvent(QDragMoveEvent *e)
{
    if (e->mimeData()->hasUrls()) e->acceptProposedAction();
    else QListWidget::dragMoveEvent(e);
}

void MediaList::dropEvent(QDropEvent *e)
{
    if (!e->mimeData()->hasUrls()) return;
    QStringList paths;
    for (const QUrl &u : e->mimeData()->urls())
        if (u.isLocalFile()) paths << u.toLocalFile();
    emit filesDropped(paths);
    e->acceptProposedAction();
}

// Letterboxes a thumbnail into a fixed tile, or draws a placeholder glyph.
static QIcon tileIcon(const QImage &thumb, MediaType type, bool ready, bool missing)
{
    QPixmap pm(kThumb);
    pm.fill(themeColor("bg.elevated"));
    QPainter p(&pm);
    if (missing) {
        p.setPen(themeColor("text.secondary"));
        p.drawText(pm.rect(), Qt::AlignCenter, "Missing file");
    } else if (!thumb.isNull()) {
        const QImage s = thumb.scaled(kThumb, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        p.drawImage((kThumb.width() - s.width()) / 2, (kThumb.height() - s.height()) / 2, s);
    } else {
        p.setPen(themeColor("text.secondary"));
        QFont f = p.font();
        f.setPointSize(type == MediaType::Audio ? 22 : 10);
        p.setFont(f);
        const QString glyph = !ready ? "Loading…" : type == MediaType::Audio ? QString::fromUtf8("♪") : "No preview";
        p.drawText(pm.rect(), Qt::AlignCenter, glyph);
    }
    p.setPen(themeColor("border"));
    p.drawRect(pm.rect().adjusted(0, 0, -1, -1));
    return QIcon(pm);
}

MediaBin::MediaBin(Project *project, QWidget *parent) : QWidget(parent), m_project(project)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    auto *bar = new QWidget;
    bar->setObjectName("LibraryBar");
    auto *barLayout = new QHBoxLayout(bar);
    barLayout->setContentsMargins(8, 8, 8, 4);
    auto *importBtn = new QToolButton;
    importBtn->setObjectName("Accent");
    importBtn->setText("Import");
    importBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    importBtn->setIcon(Icons::icon("import", themeColor("accent.text")));
    importBtn->setToolTip("Import video, audio and image files (Ctrl+I)");
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, importBtn,
            [importBtn] { importBtn->setIcon(Icons::icon("import", themeColor("accent.text"))); });
    m_search = new QLineEdit;
    m_search->setPlaceholderText("Search");
    m_search->setClearButtonEnabled(true);
    m_search->addAction(Icons::icon("search", themeColor("text.secondary")), QLineEdit::LeadingPosition);
    m_filter = new QComboBox;
    m_filter->addItems({"All", "Video", "Audio", "Images"});
    m_filter->setToolTip("Show only one kind of media");
    barLayout->addWidget(importBtn);
    barLayout->addWidget(m_search, 1);
    barLayout->addWidget(m_filter);
    layout->addWidget(bar);

    auto *folderBar = new QWidget;
    folderBar->setObjectName("LibraryBar");
    auto *fl = new QHBoxLayout(folderBar);
    fl->setContentsMargins(8, 0, 8, 6);
    m_folder = new QComboBox;
    m_folder->setToolTip("Folder");
    auto *newFolder = new QToolButton;
    newFolder->setObjectName("Icon");
    newFolder->setToolTip("New folder");
    Icons::bind(newFolder, "folder-plus");
    fl->addWidget(m_folder, 1);
    fl->addWidget(newFolder);
    layout->addWidget(folderBar);
    connect(newFolder, &QToolButton::clicked, this, [this] {
        const QString name = askFolderName("New folder");
        if (name.isEmpty()) return;
        const QString id = m_project->addBin(name);
        m_folder->setCurrentIndex(m_folder->findData(id));
    });
    connect(m_folder, &QComboBox::currentIndexChanged, this, &MediaBin::applyFilter);

    // Empty state: one big import button.
    auto *empty = new QWidget;
    auto *ev = new QVBoxLayout(empty);
    ev->addStretch();
    auto *bigIcon = new QLabel;
    bigIcon->setAlignment(Qt::AlignCenter);
    auto paintBig = [bigIcon] { bigIcon->setPixmap(Icons::icon("media", themeColor("accent")).pixmap(56, 56)); };
    paintBig();
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, bigIcon, paintBig);
    auto *emptyTitle = new QLabel("No media yet");
    emptyTitle->setObjectName("EmptyTitle");
    emptyTitle->setAlignment(Qt::AlignCenter);
    auto *emptyHint = new QLabel("Import videos, audio and images to start.");
    emptyHint->setObjectName("Hint");
    emptyHint->setAlignment(Qt::AlignCenter);
    auto *bigImport = new QPushButton("Import media");
    bigImport->setObjectName("Accent");
    ev->addWidget(bigIcon);
    ev->addWidget(emptyTitle);
    ev->addWidget(emptyHint);
    ev->addSpacing(8);
    ev->addWidget(bigImport, 0, Qt::AlignCenter);
    ev->addStretch();
    connect(bigImport, &QPushButton::clicked, this, &MediaBin::importRequested);

    m_list = new MediaList;
    m_list->setViewMode(QListView::IconMode);
    m_list->setIconSize(kThumb);
    m_list->setGridSize(QSize(kThumb.width() + 16, kThumb.height() + 48));
    m_list->setResizeMode(QListView::Adjust);
    m_list->setMovement(QListView::Static);
    m_list->setWordWrap(false);
    m_list->setTextElideMode(Qt::ElideMiddle);
    m_list->setUniformItemSizes(true);
    m_list->setDragEnabled(true);
    m_list->setAcceptDrops(true);
    m_list->setDragDropMode(QAbstractItemView::DragDrop);
    m_list->setSelectionMode(QAbstractItemView::SingleSelection);
    m_list->setContextMenuPolicy(Qt::CustomContextMenu);
    m_pages = new QStackedWidget;
    m_pages->addWidget(empty);
    m_pages->addWidget(m_list);
    layout->addWidget(m_pages, 1);
    connect(m_list, &QWidget::customContextMenuRequested, this, &MediaBin::showMenu);

    connect(importBtn, &QToolButton::clicked, this, &MediaBin::importRequested);
    connect(m_list, &MediaList::filesDropped, this, &MediaBin::filesDropped);
    connect(m_list, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *it) {
        emit mediaActivated(it->data(kIdRole).toString());
    });
    connect(m_search, &QLineEdit::textChanged, this, &MediaBin::applyFilter);
    connect(m_filter, &QComboBox::currentIndexChanged, this, &MediaBin::applyFilter);
    connect(m_project, &Project::mediaChanged, this, &MediaBin::rebuild);
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this, &MediaBin::rebuild);
    rebuild();
}

QString MediaBin::currentFolder() const
{
    return m_folder->currentData().toString();
}

QString MediaBin::askFolderName(const QString &title, const QString &initial)
{
    bool ok = false;
    const QString name = QInputDialog::getText(this, title, "Folder name", QLineEdit::Normal, initial, &ok).trimmed();
    return ok ? name : QString();
}

void MediaBin::rebuildFolders()
{
    const QString current = currentFolder();
    const QSignalBlocker b(m_folder);
    m_folder->clear();
    m_folder->addItem("All media", QString());
    for (const Bin &bin : m_project->bins()) m_folder->addItem(bin.name, bin.id);
    const int i = m_folder->findData(current);
    m_folder->setCurrentIndex(i >= 0 ? i : 0);
}

void MediaBin::showMenu(const QPoint &pos)
{
    QMenu menu(this);
    QListWidgetItem *it = m_list->itemAt(pos);
    if (it) {
        const QString id = it->data(kIdRole).toString();
        if (m_project->missingMedia().contains(id))
            menu.addAction("Relink…", this, &MediaBin::relinkRequested);
        menu.addAction("Add to timeline", this, [this, id] { emit mediaActivated(id); });
        const MediaItem *m = m_project->findMedia(id);
        if (m_proxies && m && m->type == MediaType::Video && QFileInfo::exists(m->path)) {
            const QString path = m->path;
            if (m_proxies->isQueued(id))
                menu.addAction("Cancel proxy", this, [this, id] { m_proxies->cancel(id); });
            else if (ProxyMaker::hasProxy(path))
                menu.addAction("Delete proxy", this, [this, id, path] {
                    ProxyMaker::removeProxy(path);
                    updateLabel(id);
                    emit proxyRemoved(id);
                });
            else
                menu.addAction("Create proxy", this, [this, id, path] { m_proxies->request(id, path); updateLabel(id); });
        }
        QMenu *move = menu.addMenu("Move to folder");
        move->addAction("No folder", this, [this, id] { m_project->setMediaBin(id, {}); });
        for (const Bin &b : m_project->bins()) {
            const QString bid = b.id;
            move->addAction(b.name, this, [this, id, bid] { m_project->setMediaBin(id, bid); });
        }
        move->addSeparator();
        move->addAction("New folder…", this, [this, id] {
            const QString name = askFolderName("New folder");
            if (!name.isEmpty()) m_project->setMediaBin(id, m_project->addBin(name));
        });
        menu.addSeparator();
        QAction *rm = menu.addAction("Remove from project", this, [this, id] { m_project->removeMedia(id); });
        rm->setEnabled(!m_project->isMediaUsed(id));
        if (!rm->isEnabled()) rm->setText("Remove from project (used on timeline)");
    } else {
        menu.addAction("Import…", this, &MediaBin::importRequested);
        menu.addAction("New folder…", this, [this] {
            const QString name = askFolderName("New folder");
            if (!name.isEmpty()) m_project->addBin(name);
        });
    }
    const QString folder = currentFolder();
    if (!folder.isEmpty()) {
        menu.addSeparator();
        menu.addAction("Rename this folder…", this, [this, folder] {
            const QString name = askFolderName("Rename folder", m_folder->currentText());
            if (!name.isEmpty()) m_project->renameBin(folder, name);
        });
        menu.addAction("Delete this folder (keeps media)", this, [this, folder] { m_project->removeBin(folder); });
    }
    menu.exec(m_list->viewport()->mapToGlobal(pos));
}

void MediaBin::rebuild()
{
    rebuildFolders();
    const QString current = m_list->currentItem() ? m_list->currentItem()->data(kIdRole).toString() : QString();
    m_list->clear();
    for (const MediaItem &m : m_project->media()) {
        auto *it = new QListWidgetItem(tileIcon(m_project->thumbnail(m.id), m.type, m.ready(), !QFileInfo::exists(m.path)), itemLabel(m));
        it->setData(kIdRole, m.id);
        it->setData(kTypeRole, int(m.type));
        it->setData(kTypeRole + 1, m.bin);
        it->setToolTip(m.path);
        if (!m.ready()) it->setFlags(it->flags() & ~Qt::ItemIsDragEnabled);
        m_list->addItem(it);
        if (m.id == current) m_list->setCurrentItem(it);
    }
    m_pages->setCurrentIndex(m_project->media().isEmpty() ? 0 : 1);
    applyFilter();
}

QString MediaBin::itemLabel(const MediaItem &m) const
{
    QString label = m.name;
    if (m.ready() && m.type != MediaType::Image) label += "\n" + Timecode::format(m.durationFrames, m_project->settings().fps(), false);
    if (m.type != MediaType::Video || !m_proxies) return label;
    const int percent = m_proxies->progress(m.id);
    if (percent >= 0) label += QString(" · proxy %1%").arg(percent);
    else if (ProxyMaker::hasProxy(m.path)) label += " · proxy";
    return label;
}

void MediaBin::updateLabel(const QString &mediaId)
{
    const MediaItem *m = m_project->findMedia(mediaId);
    if (!m) return;
    for (int i = 0; i < m_list->count(); ++i)
        if (m_list->item(i)->data(kIdRole).toString() == mediaId) m_list->item(i)->setText(itemLabel(*m));
}

void MediaBin::setProxyMaker(ProxyMaker *proxies)
{
    m_proxies = proxies;
    connect(proxies, &ProxyMaker::progressChanged, this, &MediaBin::updateLabel);
    connect(proxies, &ProxyMaker::finished, this, &MediaBin::updateLabel);
    rebuild();
}

void MediaBin::applyFilter()
{
    const QString q = m_search->text().trimmed();
    const int f = m_filter->currentIndex();
    for (int i = 0; i < m_list->count(); ++i) {
        QListWidgetItem *it = m_list->item(i);
        const auto type = MediaType(it->data(kTypeRole).toInt());
        bool show = q.isEmpty() || it->text().contains(q, Qt::CaseInsensitive);
        if (f == 1) show &= type == MediaType::Video;
        if (f == 2) show &= type == MediaType::Audio;
        if (f == 3) show &= type == MediaType::Image;
        const QString folder = currentFolder();
        if (!folder.isEmpty()) show &= it->data(kTypeRole + 1).toString() == folder;
        it->setHidden(!show);
    }
}
