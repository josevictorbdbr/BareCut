#pragma once

#include <QDialog>
#include <QStringList>

class Project;
class QLabel;
class QListWidget;
class QPushButton;

// Lists media whose files are gone and lets the user point them at the new location.
class RelinkDialog : public QDialog
{
    Q_OBJECT
public:
    explicit RelinkDialog(Project *project, QWidget *parent = nullptr);
    QStringList relinked() const { return m_relinked; }

private:
    void locateSelected();
    void searchFolder(const QString &dir = {});
    void relink(const QString &id, const QString &path);
    void rebuild();

    Project *m_project;
    QListWidget *m_list;
    QLabel *m_status;
    QPushButton *m_locate;
    QStringList m_relinked;
};
