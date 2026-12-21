#pragma once

#include <QObject>
#include <QQueue>
#include <QString>
#include <QTimer>

#include <memory>

namespace Mlt {
class Profile;
class Producer;
class Consumer;
}

// Makes small, quick-to-decode copies of heavy videos for the preview, one at a time.
// A proxy has the same frame rate and frame count as its source, so clips map 1:1.
class ProxyMaker : public QObject
{
    Q_OBJECT
public:
    explicit ProxyMaker(QObject *parent = nullptr);
    ~ProxyMaker() override;

    static QString proxyPath(const QString &mediaPath);
    static bool hasProxy(const QString &mediaPath);
    static void removeProxy(const QString &mediaPath);
    static bool isHeavy(int width, int height) { return width > 1920 || height > 1080; }

    void request(const QString &mediaId, const QString &mediaPath);
    void cancel(const QString &mediaId);
    bool isQueued(const QString &mediaId) const;
    int progress(const QString &mediaId) const; // -1 when not being made

signals:
    void progressChanged(const QString &mediaId, int percent);
    void finished(const QString &mediaId, bool ok);

private:
    struct Job {
        QString id;
        QString path;
    };
    void startNext();
    void poll();
    void stopCurrent();

    QQueue<Job> m_queue;
    Job m_job;
    int m_percent = -1;
    int m_length = 1;
    std::unique_ptr<Mlt::Profile> m_profile;
    std::unique_ptr<Mlt::Producer> m_producer;
    std::unique_ptr<Mlt::Consumer> m_consumer;
    QTimer m_timer;
};
