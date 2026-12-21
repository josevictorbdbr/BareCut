#include "Exporter.h"
#include "MltEngine.h"

#include <QCoreApplication>
#include <QDir>
#include <QProcess>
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
        setVideoCodec(*m_consumer, opts);
        m_consumer->set("acodec", opts.acodec.toUtf8().constData());
        m_consumer->set("ab", opts.audioBitrate.toUtf8().constData());
        m_consumer->set("ar", 48000);
        m_consumer->set("channels", 2);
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

// Maps the quality (CRF) and speed (x264 preset names) onto each encoder's own options.
void Exporter::setVideoCodec(Mlt::Consumer &c, const ExportOptions &opts)
{
    const QString &codec = opts.vcodec;
    const int speed = QStringList{"veryfast", "fast", "medium", "slow"}.indexOf(opts.preset); // -1..3
    c.set("vcodec", codec.toUtf8().constData());
    if (codec.endsWith("_nvenc")) {
        static const char *presets[] = {"p2", "p4", "p5", "p7"};
        c.set("preset", presets[qMax(0, speed)]);
        c.set("rc", "vbr");
        c.set("cq", opts.crf + 3);
        c.set("vb", 0);
        c.set("pix_fmt", "yuv420p");
    } else if (codec.endsWith("_qsv")) {
        c.set("preset", opts.preset.toUtf8().constData());
        c.set("global_quality", opts.crf + 3);
        c.set("pix_fmt", "nv12");
    } else if (codec.endsWith("_amf")) {
        c.set("quality", speed <= 0 ? "speed" : speed == 3 ? "quality" : "balanced");
        c.set("rc", "cqp");
        c.set("qp_i", opts.crf + 2);
        c.set("qp_p", opts.crf + 4);
        c.set("pix_fmt", "nv12");
    } else {
        c.set("crf", opts.crf);
        c.set("preset", opts.preset.toUtf8().constData());
        c.set("pix_fmt", "yuv420p");
    }
}

QList<Exporter::Encoder> Exporter::hardwareEncoders()
{
    return {
        {"h264_nvenc", "NVIDIA (NVENC)"},
        {"h264_qsv", "Intel Quick Sync"},
        {"h264_amf", "AMD (AMF)"},
    };
}

// A failing encoder can crash MLT's encode thread, so each test runs in a child process.
QStringList Exporter::workingHardwareEncoders()
{
    QStringList working;
    for (const Encoder &e : hardwareEncoders()) {
        QProcess child;
        child.start(QCoreApplication::applicationFilePath(), {"--test-encoder", e.codec});
        if (!child.waitForFinished(15000)) {
            child.kill();
            child.waitForFinished();
            continue;
        }
        if (child.exitStatus() == QProcess::NormalExit && child.exitCode() == 0) working.append(e.codec);
    }
    return working;
}

bool Exporter::testEncoder(const QString &codec)
{
    const QString path = QDir::temp().filePath(QString("barecut-test-%1.mp4").arg(codec));
    Mlt::Profile profile;
    profile.set_width(320);
    profile.set_height(240);
    profile.set_frame_rate(30, 1);
    profile.set_progressive(1);
    profile.set_explicit(1);
    Mlt::Producer color(profile, "color:black");
    Mlt::Consumer c(profile, "avformat");
    if (!color.is_valid() || !c.is_valid()) return false;
    color.set_in_and_out(0, 4);
    ExportOptions opts;
    opts.vcodec = codec;
    c.set("target", path.toUtf8().constData());
    setVideoCodec(c, opts);
    c.set("an", 1);
    c.set("real_time", -1);
    c.set("terminate_on_pause", 1);
    c.connect(color);
    if (c.start() == 0) {
        for (int i = 0; i < 250 && !c.is_stopped(); ++i) QThread::msleep(20);
        c.stop();
    }
    const bool ok = QFileInfo(path).size() > 0;
    QFile::remove(path);
    return ok;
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
