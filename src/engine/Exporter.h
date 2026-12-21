#pragma once

#include "core/Project.h"

#include <QList>
#include <QObject>
#include <QStringList>
#include <QTimer>

#include <memory>

namespace Mlt {
class Profile;
class Tractor;
class Consumer;
}
class TimelineBuilder;

struct ExportOptions {
    QString path;
    QString vcodec = "libx264"; // or a hardware H.264 encoder, see Exporter::hardwareEncoders()
    QString acodec = "aac";
    int crf = 20;
    QString preset = "medium";
    QString audioBitrate = "192k";
    int width = 0;   // 0 = project size
    int height = 0;
    bool gif = false; // animated GIF, no sound
};

// Renders the timeline to a file on MLT's own worker threads; progress is polled.
class Exporter : public QObject
{
    Q_OBJECT
public:
    explicit Exporter(QObject *parent = nullptr);
    ~Exporter() override;

    bool start(const Project &project, const ExportOptions &opts, QString *error);

    struct Encoder {
        QString codec;
        QString label;
    };
    static QList<Encoder> hardwareEncoders(); // every known one
    // Tries a tiny encode with each; slow (a few seconds), so call it off the UI thread.
    static QStringList workingHardwareEncoders();
    static bool testEncoder(const QString &codec); // runs in the child: barecut --test-encoder <codec>
    void cancel();
    bool isRunning() const { return m_running; }

signals:
    void progress(int percent);
    void finished(bool ok, const QString &message);

private:
    static void setVideoCodec(Mlt::Consumer &c, const ExportOptions &opts);
    void poll();
    void cleanup();

    std::unique_ptr<Project> m_converted;
    std::unique_ptr<Mlt::Profile> m_profile;
    std::unique_ptr<TimelineBuilder> m_builder;
    std::unique_ptr<Mlt::Tractor> m_tractor;
    std::unique_ptr<Mlt::Consumer> m_consumer;
    QTimer m_timer;
    QString m_path;
    int m_length = 1;
    bool m_running = false;
};
