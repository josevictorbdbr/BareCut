#pragma once

#include "core/Project.h"

#include <QImage>
#include <QObject>
#include <QSize>

#include <framework/mlt.h>
#include <memory>

namespace Mlt {
class Profile;
class Tractor;
class Consumer;
class Event;
}
class TimelineBuilder;

// Real-time preview of the project timeline. Video frames arrive as QImages via frameReady.
class Player : public QObject
{
    Q_OBJECT
public:
    explicit Player(QObject *parent = nullptr);
    ~Player() override;

    bool isValid() const { return m_consumer != nullptr; }
    QString errorString() const { return m_error; }

    // Rebuilds the engine graph from the model, keeping the current position.
    void load(const Project &project);
    // Long side of the preview image in pixels, 0 = project size. Takes effect on the next load().
    void setPreviewSize(int longSide);
    // Video plays from proxies where they exist. Takes effect on the next load().
    void setUseProxies(bool on) { m_useProxies = on; }

    void play();
    void pause();
    void togglePlay() { m_playing ? pause() : play(); }
    void seek(int frame);
    void step(int frames) { pause(); seek(m_position + frames); }

    // Fast path for dragging a clip in the preview: only its transform changes, no rebuild.
    void beginLiveEdit(const Project &project, const QString &clipId);
    void liveTransform(const QString &clipId, const ClipProps &props);
    void endLiveEdit();

    bool isPlaying() const { return m_playing; }
    int position() const { return m_position; }
    int length() const { return m_length; }

signals:
    void frameReady(const QImage &image);
    void positionChanged(int frame);
    void playingChanged(bool playing);

private:
    static void onFrameShow(mlt_properties owner, void *self, mlt_event_data data);
    void handleFrame(int position, const QImage &image);
    void setupProfile(const ProjectSettings &s);
    void refresh();

    std::unique_ptr<Mlt::Profile> m_profile;
    std::unique_ptr<TimelineBuilder> m_builder;
    std::unique_ptr<Mlt::Tractor> m_tractor;
    std::unique_ptr<Mlt::Consumer> m_consumer;
    std::unique_ptr<Mlt::Event> m_event;
    ProjectSettings m_settings;
    QSize m_previewSize;
    QString m_error;
    bool m_playing = false;
    int m_position = 0;
    int m_length = 1;
    int m_longSide = 960;
    bool m_useProxies = true;
};
