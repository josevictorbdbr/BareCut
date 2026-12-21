#include "StartScreen.h"
#include "ProjectSettingsDialog.h"
#include "theme/ThemeManager.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QLocale>
#include <QMenu>
#include <QPushButton>
#include <QSettings>
#include <QStackedWidget>
#include <QVBoxLayout>

static constexpr int kMaxRecent = 12;
static const char kRecentKey[] = "recent/projects";

QStringList RecentProjects::list()
{
    return QSettings().value(kRecentKey).toStringList();
}

void RecentProjects::add(const QString &path)
{
    QStringList paths = list();
    const QString clean = QFileInfo(path).absoluteFilePath();
    paths.removeAll(clean);
    paths.prepend(clean);
    while (paths.size() > kMaxRecent) paths.removeLast();
    QSettings().setValue(kRecentKey, paths);
}

void RecentProjects::remove(const QString &path)
{
    QStringList paths = list();
    paths.removeAll(path);
    QSettings().setValue(kRecentKey, paths);
}

StartScreen::StartScreen(QWidget *parent) : QDialog(parent)
{
    setWindowTitle("BareCut");
    resize(780, 480);

    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(24, 24, 24, 24);
    layout->setSpacing(24);

    auto *side = new QVBoxLayout;
    side->setSpacing(10);
    auto *logo = new QLabel;
    logo->setPixmap(QPixmap(":/barecut.png").scaled(64, 64, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    auto *title = new QLabel("BareCut");
    title->setStyleSheet("font-size: 20pt; font-weight: 700;");
    auto *version = new QLabel("Version " + QCoreApplication::applicationVersion());
    version->setStyleSheet("color: " + themeColor("text.secondary").name() + ";");
    auto *newBtn = new QPushButton("New project");
    newBtn->setObjectName("Accent");
    newBtn->setDefault(true);
    auto *openBtn = new QPushButton("Open project…");
    side->addWidget(logo);
    side->addWidget(title);
    side->addWidget(version);
    side->addSpacing(16);
    side->addWidget(newBtn);
    side->addWidget(openBtn);
    side->addStretch();
    auto *sideWidget = new QWidget;
    sideWidget->setLayout(side);
    sideWidget->setFixedWidth(200);
    layout->addWidget(sideWidget);

    auto *main = new QVBoxLayout;
    auto *header = new QLabel("Recent projects");
    header->setStyleSheet("font-size: 12pt; font-weight: 600;");
    main->addWidget(header);

    m_pages = new QStackedWidget;
    auto *empty = new QLabel("No recent projects yet.\nCreate a new one or open a .bcut file.");
    empty->setAlignment(Qt::AlignCenter);
    m_pages->addWidget(empty);
    m_list = new QListWidget;
    m_list->setIconSize(QSize(32, 32));
    m_list->setSpacing(2);
    m_list->setContextMenuPolicy(Qt::CustomContextMenu);
    m_pages->addWidget(m_list);
    main->addWidget(m_pages, 1);
    layout->addLayout(main, 1);

    connect(newBtn, &QPushButton::clicked, this, &StartScreen::createProject);
    connect(openBtn, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getOpenFileName(this, "Open project", {}, "BareCut project (*.bcut)");
        if (!path.isEmpty()) openFile(path);
    });
    connect(m_list, &QListWidget::itemActivated, this, [this](QListWidgetItem *it) { openFile(it->data(Qt::UserRole).toString()); });
    connect(m_list, &QWidget::customContextMenuRequested, this, &StartScreen::showMenu);

    rebuild();
}

void StartScreen::rebuild()
{
    m_list->clear();
    const QIcon icon(":/barecut.png");
    for (const QString &path : RecentProjects::list()) {
        const QFileInfo fi(path);
        const bool exists = fi.exists();
        const QString when = exists ? QLocale().toString(fi.lastModified(), QLocale::ShortFormat) : QString("file not found");
        auto *it = new QListWidgetItem(icon, fi.completeBaseName() + "\n" + QDir::toNativeSeparators(fi.absolutePath()) + "  ·  " + when);
        it->setData(Qt::UserRole, path);
        it->setToolTip(QDir::toNativeSeparators(path));
        if (!exists) it->setFlags(it->flags() & ~Qt::ItemIsEnabled);
        m_list->addItem(it);
    }
    m_pages->setCurrentIndex(m_list->count() > 0 ? 1 : 0);
    if (m_list->count() > 0) m_list->setCurrentRow(0);
}

void StartScreen::createProject()
{
    ProjectSettingsDialog dlg(ProjectSettings(), this, true);
    if (dlg.exec() != QDialog::Accepted) return;
    m_settings = dlg.result();
    m_choice = Choice::New;
    accept();
}

void StartScreen::openFile(const QString &path)
{
    if (!QFileInfo::exists(path)) return;
    m_path = path;
    m_choice = Choice::Open;
    accept();
}

void StartScreen::showMenu(const QPoint &pos)
{
    QListWidgetItem *it = m_list->itemAt(pos);
    if (!it) return;
    const QString path = it->data(Qt::UserRole).toString();
    QMenu menu(this);
    menu.addAction("Remove from list", this, [this, path] {
        RecentProjects::remove(path);
        rebuild();
    });
    menu.exec(m_list->viewport()->mapToGlobal(pos));
}
