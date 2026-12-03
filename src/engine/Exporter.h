#pragma once

#include "core/Project.h"

#include <QObject>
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
    QString vcodec = "libx264";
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
    void cancel();
    bool isRunning() const { return m_running; }

signals:
    void progress(int percent);
    void finished(bool ok, const QString &message);

private:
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
