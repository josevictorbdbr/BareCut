#pragma once

#include "core/Project.h"

#include <QListWidget>
#include <QWidget>

class Project;
class ProxyMaker;
class QComboBox;
class QLineEdit;
class QStackedWidget;

inline constexpr char kMediaMime[] = "application/x-barecut-media";

class MediaList : public QListWidget
{
    Q_OBJECT
public:
    using QListWidget::QListWidget;

signals:
    void filesDropped(const QStringList &paths);

protected:
    QMimeData *mimeData(const QList<QListWidgetItem *> &items) const override;
    QStringList mimeTypes() const override;
    void dragEnterEvent(QDragEnterEvent *e) override;
    void dragMoveEvent(QDragMoveEvent *e) override;
    void dropEvent(QDropEvent *e) override;
};

// Library bar (import, search, type filter) over a grid of imported media.
class MediaBin : public QWidget
{
    Q_OBJECT
public:
    explicit MediaBin(Project *project, QWidget *parent = nullptr);
    void setProxyMaker(ProxyMaker *proxies);

signals:
    void importRequested();
    void filesDropped(const QStringList &paths);
    void mediaActivated(const QString &mediaId);
    void relinkRequested();
    void proxyRemoved(const QString &mediaId);

private:
    void rebuild();
    QString itemLabel(const MediaItem &m) const;
    void updateLabel(const QString &mediaId);
    void rebuildFolders();
    void applyFilter();
    void showMenu(const QPoint &pos);
    QString currentFolder() const; // empty = all media
    QString askFolderName(const QString &title, const QString &initial = {});

    Project *m_project;
    ProxyMaker *m_proxies = nullptr;
    MediaList *m_list;
    QLineEdit *m_search;
    QComboBox *m_filter;
    QComboBox *m_folder;
    QStackedWidget *m_pages; // empty state or the media grid
};
