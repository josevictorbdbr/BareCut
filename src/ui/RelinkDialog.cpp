#include "RelinkDialog.h"
#include "core/Project.h"

#include <QDialogButtonBox>
#include <QDirIterator>
#include <QFileDialog>
#include <QFileInfo>
#include <QHash>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

RelinkDialog::RelinkDialog(Project *project, QWidget *parent) : QDialog(parent), m_project(project)
{
    setWindowTitle("Missing media");
    setMinimumSize(520, 320);

    auto *layout = new QVBoxLayout(this);
    m_status = new QLabel;
    m_status->setWordWrap(true);
    layout->addWidget(m_status);

    m_list = new QListWidget;
    m_list->setSelectionMode(QAbstractItemView::SingleSelection);
    layout->addWidget(m_list, 1);

    auto *buttons = new QDialogButtonBox;
    m_locate = buttons->addButton("Locate file…", QDialogButtonBox::ActionRole);
    QPushButton *search = buttons->addButton("Search folder…", QDialogButtonBox::ActionRole);
    QPushButton *close = buttons->addButton(QDialogButtonBox::Close);
    layout->addWidget(buttons);

    connect(m_locate, &QPushButton::clicked, this, &RelinkDialog::locateSelected);
    connect(search, &QPushButton::clicked, this, [this] { searchFolder(); });
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_list, &QListWidget::itemDoubleClicked, this, &RelinkDialog::locateSelected);
    connect(m_list, &QListWidget::currentRowChanged, this, [this](int row) { m_locate->setEnabled(row >= 0); });

    rebuild();
}

void RelinkDialog::rebuild()
{
    m_list->clear();
    for (const QString &id : m_project->missingMedia()) {
        const MediaItem *m = m_project->findMedia(id);
        auto *it = new QListWidgetItem(m->name + "\n" + QFileInfo(m->path).absolutePath());
        it->setData(Qt::UserRole, id);
        m_list->addItem(it);
    }
    const int n = m_list->count();
    if (n == 0) m_status->setText("All media files are found.");
    else m_status->setText(QString("%1 media file%2 could not be found. Locate one and the others in the same folder are found too.")
                               .arg(n).arg(n == 1 ? "" : "s"));
    m_list->setCurrentRow(n > 0 ? 0 : -1);
    m_locate->setEnabled(n > 0);
}

void RelinkDialog::relink(const QString &id, const QString &path)
{
    m_project->relinkMedia(id, path);
    if (!m_relinked.contains(id)) m_relinked.append(id);
}

void RelinkDialog::locateSelected()
{
    QListWidgetItem *it = m_list->currentItem();
    if (!it) return;
    const QString id = it->data(Qt::UserRole).toString();
    const MediaItem *m = m_project->findMedia(id);
    const QString path = QFileDialog::getOpenFileName(this, "Locate " + m->name, {}, Project::fileFilters().join(";;"));
    if (path.isEmpty()) return;
    if (Project::guessType(path) != m->type) {
        QMessageBox::warning(this, "Locate file", "That file is not the same kind of media as " + m->name + ".");
        return;
    }
    relink(id, path);
    searchFolder(QFileInfo(path).absolutePath());
}

// Finds missing files by name in a folder and its subfolders.
void RelinkDialog::searchFolder(const QString &dir)
{
    const QString root = dir.isEmpty() ? QFileDialog::getExistingDirectory(this, "Search folder") : dir;
    if (root.isEmpty()) return;

    QHash<QString, QString> wanted; // lower-case file name -> media id
    for (const QString &id : m_project->missingMedia())
        wanted.insert(m_project->findMedia(id)->name.toLower(), id);

    int found = 0;
    QDirIterator walk(root, QDir::Files, QDirIterator::Subdirectories);
    while (!wanted.isEmpty() && walk.hasNext()) {
        walk.next();
        const QString key = walk.fileName().toLower();
        if (!wanted.contains(key)) continue;
        relink(wanted.take(key), walk.filePath());
        ++found;
    }
    rebuild();
    if (!dir.isEmpty()) return; // silent when following a located file
    if (found == 0) QMessageBox::information(this, "Search folder", "No missing files were found in that folder.");
}
