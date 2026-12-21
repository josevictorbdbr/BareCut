#pragma once

#include "core/Project.h"

#include <QDialog>
#include <QStringList>

class QLabel;
class QListWidget;
class QStackedWidget;

// Recently opened or saved projects, newest first.
namespace RecentProjects {
QStringList list();
void add(const QString &path);
void remove(const QString &path);
}

// First screen: pick a recent project, open one, or create a new one.
class StartScreen : public QDialog
{
    Q_OBJECT
public:
    enum class Choice { None, New, Open };

    explicit StartScreen(QWidget *parent = nullptr);
    Choice choice() const { return m_choice; }
    QString path() const { return m_path; }               // Open
    ProjectSettings settings() const { return m_settings; } // New

private:
    void rebuild();
    void createProject();
    void openFile(const QString &path);
    void showMenu(const QPoint &pos);

    QListWidget *m_list;
    QStackedWidget *m_pages; // empty note or the list
    Choice m_choice = Choice::None;
    QString m_path;
    ProjectSettings m_settings;
};
