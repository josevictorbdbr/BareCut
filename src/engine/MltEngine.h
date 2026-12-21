#pragma once

#include "core/Project.h"

#include <QImage>
#include <QString>
#include <QVector>

#include <map>
#include <memory>
#include <vector>

namespace Mlt {
class Profile;
class Producer;
class Tractor;
class Service;
class Filter;
}

namespace MltEngine {

// Must be called once after QApplication exists and before any other MLT use.
bool init(QString *error);
void close();

std::unique_ptr<Mlt::Profile> makeProfile(const ProjectSettings &s);

struct ProbeResult {
    int durationFrames = 0;
    int width = 0;
    int height = 0;
    bool hasAudio = false;
    QImage thumbnail;
};

// Thread-safe: creates its own profile. Returns durationFrames == 0 on failure.
ProbeResult probe(const ProjectSettings &s, const QString &path, MediaType type, QSize thumbSize = {160, 90});

// One peak (0..255) per project frame for drawing waveforms. Thread-safe; can take a few seconds.
QVector<quint8> audioPeaks(const ProjectSettings &s, const QString &path);

// Renders one timeline frame at full project resolution.
QImage renderFrame(const Project &project, int frame);

} // namespace MltEngine

// Turns the project model into an MLT tractor. Caches one producer per media item.
class TimelineBuilder
{
public:
    explicit TimelineBuilder(Mlt::Profile &profile);
    ~TimelineBuilder();

    std::unique_ptr<Mlt::Tractor> build(const Project &project);

    // A clip being dragged in the preview: it always gets a transform filter, so its
    // position and size can then change without rebuilding the timeline.
    void setLiveClip(const QString &clipId) { m_liveClip = clipId; }
    // Video tracks read ready proxies instead of the source (preview only).
    void setUseProxies(bool on) { m_useProxies = on; }
    bool hasTransform(const QString &clipId) const { return m_transforms.count(clipId) > 0; }
    bool setTransform(const QString &clipId, const ClipProps &props);

private:
    static constexpr int kHandle = 100000; // frames a title can be extended by

    QString sourcePath(const MediaItem &m, TrackKind kind) const;
    std::unique_ptr<Mlt::Producer> makeProducer(const MediaItem &m, TrackKind kind, double speed);
    Mlt::Producer *sharedProducer(const MediaItem &m, TrackKind kind, double speed);
    std::unique_ptr<Mlt::Producer> makeTitle(const Clip &c);
    void addCrop(Mlt::Service &target, const Clip &c, const MediaItem *m);
    void addClipFilters(Mlt::Service &target, const Clip &c, const MediaItem *m, TrackKind kind, int fadeIn, int fadeOut);
    void setTransformProps(Mlt::Filter &f, const Clip &c, const ClipProps &p) const;
    QString rectFor(double scale, double fx, double fy, double dx, double dy, double opacity) const;
    static int transitionFrames(const Project &project, const Clip &a, const Clip &b);

    Mlt::Profile &m_profile;
    int m_projectWidth = 1920;
    int m_projectHeight = 1080;
    // One shared producer per media, track kind and speed: a producer must not feed two tracks at once.
    std::map<QString, std::unique_ptr<Mlt::Producer>> m_cache;
    // Producers owned by a single clip, rebuilt every time.
    std::vector<std::unique_ptr<Mlt::Producer>> m_private;
    struct LiveTransform {
        std::unique_ptr<Mlt::Filter> filter;
        Clip clip;
    };
    std::map<QString, LiveTransform> m_transforms;
    QString m_liveClip;
    bool m_useProxies = false;
};
