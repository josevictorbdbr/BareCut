#include "Player.h"
#include "MltEngine.h"

#include <QMetaObject>

#include <mlt++/Mlt.h>

Player::Player(QObject *parent) : QObject(parent) {}

Player::~Player()
{
    if (m_consumer) m_consumer->stop();
    m_event.reset();
    m_consumer.reset();
    m_tractor.reset();
    m_builder.reset();
    m_profile.reset();
}

void Player::setupProfile(const ProjectSettings &s)
{
    if (m_consumer) m_consumer->stop();
    m_event.reset();
    m_consumer.reset();
    m_tractor.reset();
    m_builder.reset();

    m_settings = s;
    // Preview renders through a scaled-down profile so effects lay out like the export.
    const double scale = m_longSide > 0 ? qMin(1.0, double(m_longSide) / qMax(s.width, s.height)) : 1.0;
    m_previewSize = QSize(int(s.width * scale) & ~1, int(s.height * scale) & ~1);
    ProjectSettings preview = s;
    preview.width = m_previewSize.width();
    preview.height = m_previewSize.height();
    m_profile = MltEngine::makeProfile(preview);
    m_builder = std::make_unique<TimelineBuilder>(*m_profile);

    for (const char *svc : {"sdl2_audio", "rtaudio", "sdl_audio"}) {
        auto c = std::make_unique<Mlt::Consumer>(*m_profile, svc);
        if (c->is_valid()) {
            m_consumer = std::move(c);
            break;
        }
    }
    if (!m_consumer) {
        m_error = "No audio/video preview consumer found (sdl2_audio or rtaudio).";
        return;
    }
    m_consumer->set("real_time", 1);
    m_consumer->set("terminate_on_pause", 0);
    m_consumer->set("scrub_audio", 0); // no sound while paused, seeking or rebuilding
    m_consumer->set("mlt_image_format", "rgba");
    m_consumer->set("rescale", "bicubic"); // sharper than the default when shrinking 4K
    m_consumer->set("width", m_previewSize.width());
    m_consumer->set("height", m_previewSize.height());
    m_event.reset(m_consumer->listen("consumer-frame-show", this, (mlt_listener)Player::onFrameShow));
}

void Player::load(const Project &project)
{
    const ProjectSettings &s = project.settings();
    if (!m_profile || m_settings.width == 0 || s.width != m_settings.width || s.height != m_settings.height
        || s.fpsNum != m_settings.fpsNum || s.fpsDen != m_settings.fpsDen)
        setupProfile(s);
    if (!m_consumer) return;

    m_consumer->stop();
    m_builder->setUseProxies(m_useProxies);
    m_tractor = m_builder->build(project);
    m_length = qMax(1, project.duration());
    m_position = qBound(0, m_position, m_length - 1);

    m_consumer->connect(*m_tractor);
    m_tractor->set_speed(m_playing ? 1.0 : 0.0);
    m_tractor->seek(m_position);
    m_consumer->start();
    refresh();
    emit positionChanged(m_position);
}

void Player::setPreviewSize(int longSide)
{
    if (longSide == m_longSide) return;
    m_longSide = longSide;
    m_settings.width = 0; // forces a new profile on the next load
}

void Player::play()
{
    if (!m_tractor) return;
    if (m_position >= m_length - 1) seek(0);
    m_tractor->set_speed(1.0);
    if (m_consumer->is_stopped()) m_consumer->start();
    refresh();
    if (!m_playing) {
        m_playing = true;
        emit playingChanged(true);
    }
}

void Player::pause()
{
    if (!m_tractor) return;
    m_tractor->set_speed(0.0);
    m_tractor->seek(m_position);
    m_consumer->purge();
    refresh();
    if (m_playing) {
        m_playing = false;
        emit playingChanged(false);
    }
}

void Player::seek(int frame)
{
    if (!m_tractor) return;
    m_position = qBound(0, frame, m_length - 1);
    m_tractor->seek(m_position);
    if (m_consumer->is_stopped()) {
        m_consumer->start();
    } else {
        m_consumer->purge();
        refresh();
    }
    emit positionChanged(m_position);
}

void Player::beginLiveEdit(const Project &project, const QString &clipId)
{
    if (!m_builder) return;
    m_builder->setLiveClip(clipId);
    if (!m_builder->hasTransform(clipId)) load(project);
}

void Player::liveTransform(const QString &clipId, const ClipProps &props)
{
    if (!m_builder || !m_tractor || !m_builder->setTransform(clipId, props)) return;
    m_tractor->seek(m_position);
    m_consumer->purge();
    refresh();
}

void Player::endLiveEdit()
{
    if (m_builder) m_builder->setLiveClip({});
}

void Player::refresh()
{
    if (m_consumer) m_consumer->set("refresh", 1);
}

// Runs on the MLT consumer thread.
void Player::onFrameShow(mlt_properties, void *self, mlt_event_data data)
{
    auto *player = static_cast<Player *>(self);
    Mlt::Frame frame(mlt_event_data_to_frame(data));
    if (!frame.is_valid()) return;
    mlt_image_format fmt = mlt_image_rgba;
    int w = player->m_previewSize.width();
    int h = player->m_previewSize.height();
    const uint8_t *img = frame.get_image(fmt, w, h);
    QImage image;
    if (img && w > 0 && h > 0) image = QImage(img, w, h, QImage::Format_RGBA8888).copy();
    const int pos = frame.get_position();
    QMetaObject::invokeMethod(player, [player, pos, image] { player->handleFrame(pos, image); }, Qt::QueuedConnection);
}

void Player::handleFrame(int position, const QImage &image)
{
    if (!image.isNull()) emit frameReady(image);
    if (!m_playing) return; // while paused the position is driven by seek()
    m_position = position;
    emit positionChanged(position);
    if (position >= m_length - 1) pause();
}
