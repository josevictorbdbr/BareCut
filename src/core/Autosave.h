#pragma once

#include <QDateTime>
#include <QList>
#include <QObject>
#include <QString>

class Project;
class QLockFile;
class QTimer;

// Copy of a project left behind by a session that did not close normally.
struct Recovery {
    QString file;       // autosaved .bcut
    QString original;   // project path it belongs to, empty if never saved
    QString name;
    QDateTime time;
};

// Writes the unsaved project to the app's recovery folder every interval.
// Each running session holds a lock; files whose lock is free belong to a crashed session.
class Autosave : public QObject
{
    Q_OBJECT
public:
    explicit Autosave(Project *project, QObject *parent = nullptr);
    ~Autosave() override;

    void setInterval(int seconds);
    void saveNow();
    void clear(); // project saved, closed or discarded

    static QList<Recovery> findRecoveries();
    static void discard(const Recovery &r);

private:
    static QString folder();
    void markPending();

    Project *m_project;
    QTimer *m_timer;
    QLockFile *m_lock;
    QString m_id;
    bool m_pending = false;
};
