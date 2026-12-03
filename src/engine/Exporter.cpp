#include "Exporter.h"
#include "MltEngine.h"

#include <QFile>
#include <QFileInfo>
#include <QThread>

#include <mlt++/Mlt.h>

Exporter::Exporter(QObject *parent) : QObject(parent)
{
    m_timer.setInterval(200);
    connect(&m_timer, &QTimer::timeout, this, &Exporter::poll);
}

Exporter::~Exporter()
{
    if (m_running) cancel();
}

bool Exporter::start(const Project &project, const ExportOptions &opts, QString *error)
{
    if (m_running) return false;
    if (project.duration() <= 0) {
        if (error) *error = "The timeline is empty.";
        return false;
    }

    // A GIF is rendered from a 15 fps copy of the project: half the frames, same timing.
    const Project *source = &project;
    if (opts.gif) {
        m_converted = std::make_unique<Project>();
        m_converted->copyFrom(project);
        m_converted->changeFrameRate(15, 1);
        source = m_converted.get();
    }
    ProjectSettings out = source->settings();
    if (opts.width > 0 && opts.height > 0) {
        out.width = opts.width;
        out.height = opts.height;
    }
    m_profile = MltEngine::makeProfile(out);
    m_builder = std::make_unique<TimelineBuilder>(*m_profile);
    m_tractor = m_builder->build(*source);
    m_length = source->duration();
    m_tractor->set_in_and_out(0, m_length - 1);

    m_consumer = std::make_unique<Mlt::Consumer>(*m_profile, "avformat");
    if (!m_consumer->is_valid()) {
        if (error) *error = "MLT avformat consumer is not available (FFmpeg module missing).";
        cleanup();
        return false;
    }
    m_path = opts.path;
    m_consumer->set("target", opts.path.toUtf8().constData());
    if (opts.gif) {
        m_consumer->set("f", "gif");
        m_consumer->set("vcodec", "gif");
        m_consumer->set("pix_fmt", "rgb8");
        m_consumer->set("an", 1);
    } else {
        m_consumer->set("vcodec", opts.vcodec.toUtf8().constData());
        m_consumer->set("acodec", opts.acodec.toUtf8().constData());
        m_consumer->set("crf", opts.crf);
        m_consumer->set("preset", opts.preset.toUtf8().constData());
        m_consumer->set("ab", opts.audioBitrate.toUtf8().constData());
        m_consumer->set("ar", 48000);
        m_consumer->set("channels", 2);
        m_consumer->set("pix_fmt", "yuv420p");
        m_consumer->set("movflags", "+faststart");
    }
    m_consumer->set("threads", qMax(1, QThread::idealThreadCount() - 1));
    m_consumer->set("real_time", -1); // render every frame, never drop
    m_consumer->set("terminate_on_pause", 1);
    m_consumer->connect(*m_tractor);

    m_tractor->seek(0);
    m_tractor->set_speed(1.0);
    if (m_consumer->start() != 0) {
        if (error) *error = "Could not start the encoder.";
        cleanup();
        return false;
    }
    m_running = true;
    m_timer.start();
    emit progress(0);
    return true;
}

void Exporter::cancel()
{
    if (!m_running) return;
    m_timer.stop();
    m_consumer->stop();
    m_running = false;
    cleanup();
    QFile::remove(m_path);
    emit finished(false, "Export cancelled.");
}

void Exporter::poll()
{
    if (!m_consumer) return;
    const int pos = m_tractor->position();
    emit progress(qBound(0, int(100.0 * pos / m_length), 100));
    if (!m_consumer->is_stopped()) return;

    m_timer.stop();
    m_running = false;
    cleanup();
    const bool ok = QFileInfo(m_path).size() > 0;
    emit progress(100);
    emit finished(ok, ok ? QString("Exported to %1").arg(m_path) : QString("Export failed: no output written."));
}

void Exporter::cleanup()
{
    m_consumer.reset();
    m_tractor.reset();
    m_builder.reset();
    m_profile.reset();
    m_converted.reset();
}
