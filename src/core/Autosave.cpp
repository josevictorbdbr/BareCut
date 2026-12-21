#include "Autosave.h"
#include "Project.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QStandardPaths>
#include <QTimer>
#include <QUuid>

#include <algorithm>

Autosave::Autosave(Project *project, QObject *parent)
    : QObject(parent), m_project(project), m_timer(new QTimer(this))
{
    m_id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QDir().mkpath(folder());
    m_lock = new QLockFile(folder() + "/" + m_id + ".lock");
    m_lock->setStaleLockTime(0); // never stale while the process lives
    m_lock->tryLock(0);

    setInterval(60);
    connect(m_timer, &QTimer::timeout, this, [this] {
        if (m_pending) saveNow();
    });
    m_timer->start();

    connect(project, &Project::timelineChanged, this, &Autosave::markPending);
    connect(project, &Project::mediaChanged, this, &Autosave::markPending);
    connect(project, &Project::settingsChanged, this, &Autosave::markPending);
    connect(project, &Project::modifiedChanged, this, [this](bool modified) {
        if (!modified) clear();
    });
}

Autosave::~Autosave()
{
    clear();
    m_lock->unlock();
    QFile::remove(folder() + "/" + m_id + ".lock");
    delete m_lock;
}

void Autosave::setInterval(int seconds)
{
    m_timer->setInterval(std::max(5, seconds) * 1000);
}

void Autosave::markPending()
{
    if (m_project->isModified()) m_pending = true;
}

void Autosave::saveNow()
{
    m_pending = false;
    if (!m_project->isModified()) return;
    const QString base = folder() + "/" + m_id;
    if (!m_project->writeFile(base + ".bcut", nullptr)) return;

    const QJsonObject info{
        {"original", m_project->filePath()},
        {"name", m_project->settings().name},
        {"time", QDateTime::currentDateTime().toString(Qt::ISODate)},
    };
    QFile f(base + ".json");
    if (f.open(QIODevice::WriteOnly)) f.write(QJsonDocument(info).toJson());
}

void Autosave::clear()
{
    m_pending = false;
    QFile::remove(folder() + "/" + m_id + ".bcut");
    QFile::remove(folder() + "/" + m_id + ".json");
}

QList<Recovery> Autosave::findRecoveries()
{
    QList<Recovery> list;
    const QDir dir(folder());
    auto isLive = [&](const QString &base) {
        QLockFile lock(base + ".lock");
        lock.setStaleLockTime(0);
        if (!lock.tryLock(0)) return true;
        lock.unlock();
        return false;
    };
    // Locks of crashed sessions that never had changes
    for (const QFileInfo &fi : dir.entryInfoList({"*.lock"}, QDir::Files)) {
        const QString base = dir.filePath(fi.completeBaseName());
        if (!QFile::exists(base + ".bcut") && !isLive(base)) QFile::remove(fi.absoluteFilePath());
    }
    for (const QFileInfo &fi : dir.entryInfoList({"*.bcut"}, QDir::Files)) {
        const QString base = dir.filePath(fi.completeBaseName());
        if (isLive(base)) continue;

        Recovery r;
        r.file = fi.absoluteFilePath();
        r.time = fi.lastModified();
        QFile f(base + ".json");
        if (f.open(QIODevice::ReadOnly)) {
            const QJsonObject info = QJsonDocument::fromJson(f.readAll()).object();
            r.original = info["original"].toString();
            r.name = info["name"].toString();
            r.time = QDateTime::fromString(info["time"].toString(), Qt::ISODate);
        }
        if (r.name.isEmpty()) r.name = "Untitled";
        list.append(r);
    }
    std::sort(list.begin(), list.end(), [](const Recovery &a, const Recovery &b) { return a.time > b.time; });
    return list;
}

void Autosave::discard(const Recovery &r)
{
    const QString base = QFileInfo(r.file).absolutePath() + "/" + QFileInfo(r.file).completeBaseName();
    QFile::remove(base + ".bcut");
    QFile::remove(base + ".json");
    QFile::remove(base + ".lock");
}

QString Autosave::folder()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/recovery";
}
