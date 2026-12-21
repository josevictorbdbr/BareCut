#include "ProxyMaker.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QThread>

#include <mlt++/Mlt.h>

static constexpr int kProxyHeight = 540;

ProxyMaker::ProxyMaker(QObject *parent) : QObject(parent)
{
    m_timer.setInterval(250);
    connect(&m_timer, &QTimer::timeout, this, &ProxyMaker::poll);
}

ProxyMaker::~ProxyMaker()
{
    m_queue.clear();
    stopCurrent();
}

// Named after the source path, size and date, so an edited source gets a new proxy.
QString ProxyMaker::proxyPath(const QString &mediaPath)
{
    const QFileInfo fi(mediaPath);
    const QString key = fi.absoluteFilePath() + "|" + QString::number(fi.size()) + "|"
                        + QString::number(fi.lastModified().toMSecsSinceEpoch());
    const QByteArray hash = QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha1).toHex().left(16);
    return QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/proxies/" + fi.completeBaseName()
           + "-" + QString::fromLatin1(hash) + ".mp4";
}

bool ProxyMaker::hasProxy(const QString &mediaPath)
{
    return QFileInfo::exists(mediaPath) && QFileInfo::exists(proxyPath(mediaPath));
}

void ProxyMaker::removeProxy(const QString &mediaPath)
{
    QFile::remove(proxyPath(mediaPath));
}

void ProxyMaker::request(const QString &mediaId, const QString &mediaPath)
{
    if (isQueued(mediaId) || hasProxy(mediaPath)) return;
    m_queue.enqueue({mediaId, mediaPath});
    if (!m_consumer) startNext();
}

void ProxyMaker::cancel(const QString &mediaId)
{
    for (int i = m_queue.size() - 1; i >= 0; --i)
        if (m_queue.at(i).id == mediaId) m_queue.removeAt(i);
    if (m_job.id != mediaId || !m_consumer) return;
    stopCurrent();
    emit finished(mediaId, false);
    startNext();
}

bool ProxyMaker::isQueued(const QString &mediaId) const
{
    if (m_consumer && m_job.id == mediaId) return true;
    for (const Job &j : m_queue)
        if (j.id == mediaId) return true;
    return false;
}

int ProxyMaker::progress(const QString &mediaId) const
{
    if (m_consumer && m_job.id == mediaId) return m_percent;
    return isQueued(mediaId) ? 0 : -1;
}

void ProxyMaker::startNext()
{
    while (!m_queue.isEmpty()) {
        m_job = m_queue.dequeue();
        const QString out = proxyPath(m_job.path);
        QDir().mkpath(QFileInfo(out).absolutePath());

        // Profile from the source keeps its frame rate; only the size shrinks.
        m_profile = std::make_unique<Mlt::Profile>();
        m_producer = std::make_unique<Mlt::Producer>(*m_profile, m_job.path.toUtf8().constData());
        if (!m_producer->is_valid()) {
            stopCurrent();
            emit finished(m_job.id, false);
            continue;
        }
        m_profile->from_producer(*m_producer);
        const double aspect = m_profile->dar() > 0 ? m_profile->dar() : 16.0 / 9.0;
        const int height = qMin(kProxyHeight, m_profile->height());
        m_profile->set_width((int(height * aspect) + 1) & ~1);
        m_profile->set_height(height);
        m_profile->set_sample_aspect(1, 1);
        m_profile->set_progressive(1);
        m_profile->set_explicit(1);
        m_producer = std::make_unique<Mlt::Producer>(*m_profile, m_job.path.toUtf8().constData());
        m_producer->set("audio_index", -1);
        m_length = qMax(1, m_producer->get_length());

        m_consumer = std::make_unique<Mlt::Consumer>(*m_profile, "avformat");
        m_consumer->set("target", (out + ".part").toUtf8().constData());
        m_consumer->set("f", "mp4");
        m_consumer->set("vcodec", "libx264");
        m_consumer->set("preset", "veryfast");
        m_consumer->set("crf", 23);
        m_consumer->set("g", 10); // short GOP: quick seeking while scrubbing
        m_consumer->set("pix_fmt", "yuv420p");
        m_consumer->set("an", 1);
        m_consumer->set("threads", qMax(1, QThread::idealThreadCount() / 2));
        m_consumer->set("real_time", -1);
        m_consumer->set("terminate_on_pause", 1);
        m_consumer->connect(*m_producer);
        if (m_consumer->start() != 0) {
            stopCurrent();
            emit finished(m_job.id, false);
            continue;
        }
        m_percent = 0;
        m_timer.start();
        emit progressChanged(m_job.id, 0);
        return;
    }
}

void ProxyMaker::poll()
{
    if (!m_consumer) return;
    const int percent = qBound(0, int(100.0 * m_producer->position() / m_length), 99);
    if (percent != m_percent) {
        m_percent = percent;
        emit progressChanged(m_job.id, percent);
    }
    if (!m_consumer->is_stopped()) return;

    const QString out = proxyPath(m_job.path);
    m_timer.stop();
    m_consumer.reset();
    m_producer.reset();
    m_profile.reset();
    m_percent = -1;
    QFile::remove(out);
    const bool ok = QFileInfo(out + ".part").size() > 0 && QFile::rename(out + ".part", out);
    if (!ok) QFile::remove(out + ".part");
    emit finished(m_job.id, ok);
    startNext();
}

void ProxyMaker::stopCurrent()
{
    m_timer.stop();
    const bool running = m_consumer != nullptr;
    if (running) m_consumer->stop();
    m_consumer.reset();
    m_producer.reset();
    m_profile.reset();
    m_percent = -1;
    if (running) QFile::remove(proxyPath(m_job.path) + ".part");
}
