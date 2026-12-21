#include "MltEngine.h"
#include "ProxyMaker.h"

#include <QColor>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QProcessEnvironment>

#include <mlt++/Mlt.h>

#include <algorithm>
#include <clocale>
#include <cmath>

namespace {

// Finds the MLT install prefix (the folder holding lib/ and share/).
QString findMltPrefix()
{
    QStringList candidates;
    candidates << QCoreApplication::applicationDirPath(); // deployed next to the exe
    candidates << QString::fromUtf8(BARECUT_MLT_PREFIX);
    const QString pathVar = qEnvironmentVariable("PATH");
    for (const QString &dir : pathVar.split(QDir::listSeparator(), Qt::SkipEmptyParts)) {
        if (QFileInfo::exists(dir + "/libmlt-7.dll") || QFileInfo::exists(dir + "/libmlt-7.so"))
            candidates << QDir(dir + "/..").absolutePath();
    }
    for (const QString &c : candidates) {
        if (QFileInfo::exists(c + "/lib/mlt-7") || QFileInfo::exists(c + "/lib/mlt"))
            return QDir(c).absolutePath();
    }
    return {};
}

QString firstExisting(const QString &prefix, const QStringList &subdirs)
{
    for (const QString &s : subdirs)
        if (QFileInfo::exists(prefix + "/" + s)) return prefix + "/" + s;
    return {};
}

QString g_compositeService;
QString g_transformFilter;
bool g_avCrop = false; // FFmpeg crop works through timewarp, MLT's loader crop does not

} // namespace

bool MltEngine::init(QString *error)
{
    // MLT parses numbers with the C locale.
    std::setlocale(LC_NUMERIC, "C");

    QByteArray repo = qgetenv("MLT_REPOSITORY");
    if (repo.isEmpty()) {
        const QString prefix = findMltPrefix();
        if (!prefix.isEmpty()) {
            repo = firstExisting(prefix, {"lib/mlt-7", "lib/mlt"}).toUtf8();
            const QString data = firstExisting(prefix, {"share/mlt-7", "share/mlt"});
            if (!data.isEmpty() && qEnvironmentVariableIsEmpty("MLT_DATA")) {
                qputenv("MLT_DATA", data.toUtf8());
                qputenv("MLT_PROFILES_PATH", (data + "/profiles/").toUtf8());
                qputenv("MLT_PRESETS_PATH", (data + "/presets/").toUtf8());
            }
        }
    }

    Mlt::Repository *r = Mlt::Factory::init(repo.isEmpty() ? nullptr : repo.constData());
    if (!r) {
        if (error) *error = "Could not initialize MLT. Is MLT installed (MSYS2 ucrt64) and on PATH?";
        return false;
    }

    // Pick a video compositing transition the install provides.
    Mlt::Profile probe;
    for (const char *svc : {"qtblend", "frei0r.cairoblend", "composite"}) {
        Mlt::Transition t(probe, svc);
        if (t.is_valid()) {
            g_compositeService = svc;
            break;
        }
    }

    for (const char *svc : {"qtblend", "affine"}) {
        Mlt::Filter f(probe, svc);
        if (f.is_valid()) {
            g_transformFilter = svc;
            break;
        }
    }

    g_avCrop = Mlt::Filter(probe, "avfilter.crop").is_valid();

    Mlt::Producer test(probe, "color:black");
    if (!test.is_valid()) {
        if (error) *error = QString("MLT modules not found (repository: %1). Set MLT_REPOSITORY.").arg(QString::fromUtf8(repo));
        return false;
    }
    return true;
}

void MltEngine::close()
{
    Mlt::Factory::close();
}

std::unique_ptr<Mlt::Profile> MltEngine::makeProfile(const ProjectSettings &s)
{
    auto p = std::make_unique<Mlt::Profile>();
    p->set_explicit(1);
    p->set_width(s.width);
    p->set_height(s.height);
    p->set_sample_aspect(1, 1);
    p->set_display_aspect(s.width, s.height);
    p->set_frame_rate(s.fpsNum, s.fpsDen);
    p->set_progressive(1);
    p->set_colorspace(709);
    return p;
}

MltEngine::ProbeResult MltEngine::probe(const ProjectSettings &s, const QString &path, MediaType type, QSize thumbSize)
{
    ProbeResult r;
    auto profile = makeProfile(s);
    Mlt::Producer p(*profile, path.toUtf8().constData());
    if (!p.is_valid()) return r;

    r.durationFrames = std::max(1, p.get_length());
    r.width = p.get_int("meta.media.width");
    r.height = p.get_int("meta.media.height");
    if (r.width <= 0 || r.height <= 0) {
        // Some decoders only report the size per stream.
        r.width = p.get_int("meta.media.0.codec.width");
        r.height = p.get_int("meta.media.0.codec.height");
    }
    const int streams = p.get_int("meta.media.nb_streams");
    for (int i = 0; i < streams; ++i) {
        const QByteArray key = QString("meta.media.%1.stream.type").arg(i).toUtf8();
        if (qstrcmp(p.get(key.constData()), "audio") == 0) r.hasAudio = true;
    }
    if (type == MediaType::Audio) {
        r.hasAudio = true;
        return r;
    }

    // Fit thumbnail to the source aspect within thumbSize.
    int w = thumbSize.width(), h = thumbSize.height();
    if (r.width > 0 && r.height > 0) {
        const double ar = double(r.width) / r.height;
        if (ar > double(w) / h) h = std::max(2, int(w / ar));
        else w = std::max(2, int(h * ar));
    }
    w &= ~1;
    h &= ~1;

    const int frame = type == MediaType::Image ? 0 : std::min(r.durationFrames - 1, int(s.fps()));
    p.seek(frame);
    std::unique_ptr<Mlt::Frame> f(p.get_frame());
    if (!f || !f->is_valid()) return r;
    mlt_image_format fmt = mlt_image_rgba;
    const uint8_t *img = f->get_image(fmt, w, h);
    if (img && w > 0 && h > 0)
        r.thumbnail = QImage(img, w, h, QImage::Format_RGBA8888).copy();
    return r;
}

QVector<quint8> MltEngine::audioPeaks(const ProjectSettings &s, const QString &path)
{
    QVector<quint8> peaks;
    auto profile = makeProfile(s);
    Mlt::Producer p(*profile, path.toUtf8().constData());
    if (!p.is_valid()) return peaks;
    p.set("video_index", -1);
    const int len = p.get_length();
    peaks.reserve(len);
    const double fps = s.fps();
    for (int i = 0; i < len; ++i) {
        std::unique_ptr<Mlt::Frame> f(p.get_frame());
        if (!f) break;
        mlt_audio_format fmt = mlt_audio_s16;
        int freq = 48000, channels = 2;
        int samples = mlt_audio_calculate_frame_samples(float(fps), freq, i);
        const auto *pcm = static_cast<const int16_t *>(f->get_audio(fmt, freq, channels, samples));
        int peak = 0;
        if (pcm)
            for (int n = 0; n < samples * channels; ++n) peak = std::max(peak, std::abs(int(pcm[n])));
        // sqrt makes quiet passages visible
        peaks.append(quint8(std::min(255.0, std::sqrt(peak / 32768.0) * 255.0)));
    }
    return peaks;
}

QImage MltEngine::renderFrame(const Project &project, int frame)
{
    auto profile = makeProfile(project.settings());
    TimelineBuilder builder(*profile);
    std::unique_ptr<Mlt::Tractor> tractor = builder.build(project);
    tractor->seek(frame);
    std::unique_ptr<Mlt::Frame> f(tractor->get_frame());
    if (!f || !f->is_valid()) return {};
    mlt_image_format fmt = mlt_image_rgba;
    int w = profile->width(), h = profile->height();
    const uint8_t *img = f->get_image(fmt, w, h);
    if (!img || w <= 0 || h <= 0) return {};
    return QImage(img, w, h, QImage::Format_RGBA8888).convertToFormat(QImage::Format_RGB32);
}

// ---- TimelineBuilder ----

TimelineBuilder::TimelineBuilder(Mlt::Profile &profile) : m_profile(profile) {}
TimelineBuilder::~TimelineBuilder() = default;

QString TimelineBuilder::sourcePath(const MediaItem &m, TrackKind kind) const
{
    if (m_useProxies && kind == TrackKind::Video && m.type == MediaType::Video && ProxyMaker::hasProxy(m.path))
        return ProxyMaker::proxyPath(m.path);
    return m.path;
}

std::unique_ptr<Mlt::Producer> TimelineBuilder::makeProducer(const MediaItem &m, TrackKind kind, double speed)
{
    if (m.type == MediaType::Image) speed = 1.0;
    const QString path = sourcePath(m, kind);
    std::unique_ptr<Mlt::Producer> p;
    if (qFuzzyCompare(speed, 1.0)) {
        p = std::make_unique<Mlt::Producer>(m_profile, path.toUtf8().constData());
    } else {
        const QString res = QString::number(speed, 'g', 6) + ":" + path;
        p = std::make_unique<Mlt::Producer>(m_profile, "timewarp", res.toUtf8().constData());
    }
    if (!p->is_valid()) return nullptr;
    if (m.type == MediaType::Image) {
        p->set("length", m.durationFrames);
        p->set("ttl", 1);
    }
    // Skip decoding streams the track cannot use.
    if (kind == TrackKind::Audio) p->set("video_index", -1);
    else p->set("audio_index", -1);
    // Timewarp changes the audio's sample rate by the speed; resample it back, or the
    // preview's audio clock runs at the wrong rate and the whole timeline plays too fast.
    if (kind == TrackKind::Audio && !qFuzzyCompare(speed, 1.0)) {
        for (const char *service : {"swresample", "resample"}) {
            Mlt::Filter resample(m_profile, service);
            if (!resample.is_valid()) continue;
            p->attach(resample);
            break;
        }
    }
    return p;
}

Mlt::Producer *TimelineBuilder::sharedProducer(const MediaItem &m, TrackKind kind, double speed)
{
    if (m.type == MediaType::Image) speed = 1.0;
    const QString key = QString("%1|%2|%3").arg(sourcePath(m, kind)).arg(int(kind)).arg(speed, 0, 'g', 6);
    auto it = m_cache.find(key);
    if (it != m_cache.end()) return it->second.get();
    std::unique_ptr<Mlt::Producer> p = makeProducer(m, kind, speed);
    if (!p) return nullptr;
    Mlt::Producer *raw = p.get();
    m_cache.emplace(key, std::move(p));
    return raw;
}

static QByteArray mltColor(const QString &argb)
{
    const QColor c(argb);
    return QString("0x%1%2%3%4").arg(c.red(), 2, 16, QChar('0')).arg(c.green(), 2, 16, QChar('0'))
        .arg(c.blue(), 2, 16, QChar('0')).arg(c.alpha(), 2, 16, QChar('0')).toUtf8();
}

std::unique_ptr<Mlt::Producer> TimelineBuilder::makeTitle(const Clip &c)
{
    const TitleProps &t = c.title;
    auto p = std::make_unique<Mlt::Producer>(m_profile, "color", mltColor(t.fill).constData());
    if (!p->is_valid()) return nullptr;
    p->set("length", c.out + 1 + kHandle);
    const TitleProps::Place &pl = TitleProps::findPlace(t.place);
    Mlt::Filter f(m_profile, "qtext");
    if (!f.is_valid()) return p;
    f.set("argument", t.text.toUtf8().constData());
    f.set("geometry", QString("%1%/%2%:%3%x%4%:100").arg(pl.x * 100).arg(pl.y * 100).arg(pl.w * 100).arg(pl.h * 100)
                          .toUtf8().constData());
    f.set("family", t.family.toUtf8().constData());
    // Size is given at project resolution; the preview profile may be smaller.
    f.set("size", std::max(1, int(std::round(t.size * double(m_profile.height()) / m_projectHeight))));
    f.set("weight", t.bold ? 700 : 400);
    f.set("fgcolour", mltColor(t.color).constData());
    f.set("bgcolour", mltColor(t.box).constData());
    f.set("pad", std::max(1, int(std::round(t.size * 0.3 * m_profile.height() / m_projectHeight))));
    if (t.outline) {
        f.set("olcolour", "0x000000ff");
        f.set("outline", std::max(1, int(std::round(t.size / 24.0 * m_profile.height() / m_projectHeight))));
    }
    f.set("halign", pl.halign);
    f.set("valign", pl.valign);
    p->attach(f);
    return p;
}

static QString fadeKeys(int frames, bool in, const char *from, const char *to)
{
    return in ? QString("0=%1;%2=%3").arg(from).arg(frames - 1).arg(to)
              : QString("0=%1;%2=%3").arg(to).arg(frames - 1).arg(from);
}

static QByteArray num(double v)
{
    return QByteArray::number(v, 'f', 6);
}

void TimelineBuilder::addCrop(Mlt::Service &target, const Clip &c, const MediaItem *m)
{
    const ClipProps &p = c.props;
    if (!(p.cropL > 0 || p.cropR > 0 || p.cropT > 0 || p.cropB > 0)) return;
    // avfilter.crop drops the alpha channel, so images (which may be transparent) use MLT's crop.
    if (g_avCrop && !(m && m->type == MediaType::Image)) {
        // Expressions relative to the input size, so the result is the same at any preview resolution.
        Mlt::Filter f(m_profile, "avfilter.crop");
        f.set("av.w", ("iw*" + num(1.0 - p.cropL - p.cropR)).constData());
        f.set("av.h", ("ih*" + num(1.0 - p.cropT - p.cropB)).constData());
        f.set("av.x", ("iw*" + num(p.cropL)).constData());
        f.set("av.y", ("ih*" + num(p.cropT)).constData());
        target.attach(f);
    } else {
        const int w = m && m->width > 0 ? m->width : m_profile.width();
        const int h = m && m->height > 0 ? m->height : m_profile.height();
        Mlt::Filter f(m_profile, "crop");
        f.set("left", int(w * p.cropL));
        f.set("right", int(w * p.cropR));
        f.set("top", int(h * p.cropT));
        f.set("bottom", int(h * p.cropB));
        target.attach(f);
    }
}

// Rect "x% y% w% h% opacity" of a frame scaled by s around (fx, fy), shifted by (dx, dy) project pixels.
QString TimelineBuilder::rectFor(double s, double fx, double fy, double dx, double dy, double opacity) const
{
    const double k = double(m_profile.width()) / m_projectWidth;
    const double W = m_profile.width(), H = m_profile.height();
    const double w = W * s, h = H * s;
    const double x = fx * W * (1 - s) + dx * k, y = fy * H * (1 - s) + dy * k;
    return QString("%1% %2% %3% %4% %5").arg(100.0 * x / W, 0, 'f', 4).arg(100.0 * y / H, 0, 'f', 4)
        .arg(100.0 * w / W, 0, 'f', 4).arg(100.0 * h / H, 0, 'f', 4).arg(opacity, 0, 'f', 4);
}

void TimelineBuilder::addClipFilters(Mlt::Service &target, const Clip &c, const MediaItem *m, TrackKind kind,
                                     int fadeIn, int fadeOut)
{
    const ClipProps &p = c.props;
    fadeIn = std::min(fadeIn, c.length());
    fadeOut = std::min(fadeOut, c.length());

    if (kind == TrackKind::Audio) {
        if (!qFuzzyCompare(p.volume, 1.0)) {
            Mlt::Filter f(m_profile, "volume");
            f.set("gain", p.volume);
            target.attach(f);
        }
        if (fadeIn > 1) {
            Mlt::Filter f(m_profile, "volume");
            f.set("level", fadeKeys(fadeIn, true, "-60", "0").toUtf8().constData());
            f.set_in_and_out(c.in, c.in + fadeIn - 1);
            target.attach(f);
        }
        if (fadeOut > 1) {
            Mlt::Filter f(m_profile, "volume");
            f.set("level", fadeKeys(fadeOut, false, "-60", "0").toUtf8().constData());
            f.set_in_and_out(c.out - fadeOut + 1, c.out);
            target.attach(f);
        }
        return;
    }

    addCrop(target, c, m);

    const double k = double(m_profile.width()) / m_projectWidth;
    if (p.blur > 0) {
        Mlt::Filter f(m_profile, "avfilter.gblur");
        if (f.is_valid()) {
            f.set("av.sigma", std::max(0.1, p.blur * k));
            target.attach(f);
        }
    }
    if (p.brightness != 0 || p.contrast != 1 || p.saturation != 1) {
        Mlt::Filter f(m_profile, "avfilter.eq");
        if (f.is_valid()) {
            f.set("av.brightness", p.brightness);
            f.set("av.contrast", p.contrast);
            f.set("av.saturation", p.saturation);
            target.attach(f);
        }
    }

    const bool qt = g_transformFilter == "qtblend";
    if (p.hasZoom() && qt) {
        Mlt::Filter f(m_profile, "qtblend");
        const int last = std::max(1, c.length() - 1);
        const QString keys = QString("0=%1;%2=%3").arg(rectFor(p.zoomFrom, p.focusX, p.focusY, 0, 0, 1))
                                 .arg(last).arg(rectFor(p.zoomTo, p.focusX, p.focusY, 0, 0, 1));
        f.set("rect", keys.toUtf8().constData());
        f.set_in_and_out(c.in, c.out);
        target.attach(f);
    }

    const bool transformed = !qFuzzyCompare(p.scale, 1.0) || p.x != 0 || p.y != 0 || !qFuzzyCompare(p.opacity, 1.0)
                             || p.rotation != 0 || p.animated();
    if ((transformed || c.id == m_liveClip) && !g_transformFilter.isEmpty()) {
        Mlt::Filter f(m_profile, g_transformFilter.toUtf8().constData());
        if (!qt) f.set("transition.fill", 1);
        if (qt) f.set("rotate_center", 1);
        // Keyframe positions count from the clip's in point; the open end covers a transition's overlap.
        if (p.animated() || c.id == m_liveClip) f.set_in_and_out(c.in, c.out + kHandle);
        setTransformProps(f, c, p);
        target.attach(f);
        m_transforms[c.id] = {std::make_unique<Mlt::Filter>(f), c};
    }
    // Video fades go to black and to transparent, so they also work on upper tracks.
    if (fadeIn > 1) {
        Mlt::Filter f(m_profile, "brightness");
        const QByteArray keys = fadeKeys(fadeIn, true, "0", "1").toUtf8();
        f.set("level", keys.constData());
        f.set("alpha", keys.constData());
        f.set_in_and_out(c.in, c.in + fadeIn - 1);
        target.attach(f);
    }
    if (fadeOut > 1) {
        Mlt::Filter f(m_profile, "brightness");
        const QByteArray keys = fadeKeys(fadeOut, false, "0", "1").toUtf8();
        f.set("level", keys.constData());
        f.set("alpha", keys.constData());
        f.set_in_and_out(c.out - fadeOut + 1, c.out);
        target.attach(f);
    }
}

// Rect is percent of the frame, so it holds at the preview's reduced size too.
void TimelineBuilder::setTransformProps(Mlt::Filter &f, const Clip &c, const ClipProps &p) const
{
    const bool qt = g_transformFilter == "qtblend";
    const char *rectKey = qt ? "rect" : "transition.rect";
    if (!p.animated()) {
        f.set(rectKey, rectFor(p.scale, 0.5, 0.5, p.x, p.y, p.opacity).toUtf8().constData());
        if (qt) f.set("rotation", p.rotation);
        return;
    }
    QList<int> frames{c.in};
    for (const Keyframe &k : p.keys)
        if (k.frame > c.in && k.frame < c.out) frames << k.frame;
    if (c.out > c.in) frames << c.out;
    QStringList rects, angles;
    for (int fr : frames) {
        const Transform t = p.transformAt(fr);
        rects << QString("%1=%2").arg(fr - c.in).arg(rectFor(t.scale, 0.5, 0.5, t.x, t.y, p.opacity));
        angles << QString("%1=%2").arg(fr - c.in).arg(t.rotation, 0, 'f', 3);
    }
    f.set(rectKey, rects.join(';').toUtf8().constData());
    if (qt) f.set("rotation", angles.join(';').toUtf8().constData());
}

bool TimelineBuilder::setTransform(const QString &clipId, const ClipProps &p)
{
    auto it = m_transforms.find(clipId);
    if (it == m_transforms.end()) return false;
    setTransformProps(*it->second.filter, it->second.clip, p);
    return true;
}

int TimelineBuilder::transitionFrames(const Project &project, const Clip &a, const Clip &b)
{
    if (b.transition == TransitionType::None || b.transitionLen < 2 || a.end() != b.start) return 0;
    int len = std::min(b.transitionLen, b.length() - 1);
    if (b.transition != TransitionType::FadeBlack) // a overlap needs source frames after a's out point
        len = std::min(len, project.maxClipFrames(a) - 1 - a.out);
    return len >= 2 ? len : 0;
}

std::unique_ptr<Mlt::Tractor> TimelineBuilder::build(const Project &project)
{
    m_projectWidth = std::max(1, project.settings().width);
    m_projectHeight = std::max(1, project.settings().height);
    m_private.clear(); // the previous tractor keeps its own references
    m_transforms.clear();
    auto tractor = std::make_unique<Mlt::Tractor>(m_profile);
    const int total = std::max(1, project.duration());

    // Track 0: black/silent background so gaps render cleanly.
    Mlt::Producer bg(m_profile, "color:black");
    bg.set("length", total + 1);
    bg.set_in_and_out(0, total - 1);
    tractor->set_track(bg, 0);

    // MLT stacks tracks bottom-up; the model lists video tracks top-down.
    QList<const Track *> order;
    const QList<Track> &tracks = project.tracks();
    for (int i = tracks.size() - 1; i >= 0; --i)
        if (tracks[i].kind == TrackKind::Video) order << &tracks[i];
    for (const Track &t : tracks)
        if (t.kind == TrackKind::Audio) order << &t;

    std::unique_ptr<Mlt::Field> field(tractor->field());
    int index = 1;
    for (const Track *t : order) {
        Mlt::Playlist pl(m_profile);
        QList<Clip> clips = t->clips;
        std::sort(clips.begin(), clips.end(), [](const Clip &a, const Clip &b) { return a.start < b.start; });

        // Overlap transitions per clip boundary: mixIn[i] is the length mixed into clip i.
        QVector<int> mixIn(clips.size(), 0);
        QVector<int> fadeIn(clips.size()), fadeOut(clips.size());
        for (int i = 0; i < clips.size(); ++i) {
            fadeIn[i] = clips[i].props.fadeIn;
            fadeOut[i] = clips[i].props.fadeOut;
        }
        for (int i = 1; i < clips.size(); ++i) {
            const int len = transitionFrames(project, clips[i - 1], clips[i]);
            if (!len) continue;
            if (clips[i].transition == TransitionType::FadeBlack) {
                fadeOut[i - 1] = std::max(fadeOut[i - 1], len / 2);
                fadeIn[i] = std::max(fadeIn[i], len - len / 2);
            } else {
                mixIn[i] = len;
                fadeOut[i - 1] = 0;
                fadeIn[i] = 0;
            }
        }

        struct PendingMix { int index; int length; TransitionType type; };
        QList<PendingMix> mixes;
        int cursor = 0;
        for (int i = 0; i < clips.size(); ++i) {
            const Clip &c = clips[i];
            const MediaItem *m = c.isTitle ? nullptr : project.findMedia(c.mediaId);
            if (!c.isTitle && !m) continue;
            if (c.isTitle && t->kind != TrackKind::Video) continue;
            const int extra = i + 1 < clips.size() ? mixIn[i + 1] : 0;
            const bool mixed = mixIn[i] > 0 || extra > 0;
            // Filters on a playlist cut are lost when MLT builds a mix, and never see the image of a timewarp
            // producer, so such clips get their own producer and the filters go on it.
            const bool own = c.isTitle || mixed
                             || (t->kind == TrackKind::Video && !qFuzzyCompare(c.props.speed, 1.0));
            Mlt::Producer *p = nullptr;
            if (own) {
                std::unique_ptr<Mlt::Producer> op = c.isTitle ? makeTitle(c) : makeProducer(*m, t->kind, c.props.speed);
                if (!op) continue;
                p = op.get();
                m_private.push_back(std::move(op));
                addClipFilters(*p, c, m, t->kind, fadeIn[i], fadeOut[i]);
            } else {
                p = sharedProducer(*m, t->kind, c.props.speed);
                if (!p) continue;
            }
            if (c.start > cursor) pl.blank(c.start - cursor - 1);
            pl.append(*p, c.in, c.out + extra);
            if (!own) {
                std::unique_ptr<Mlt::Producer> cut(pl.get_clip(pl.count() - 1));
                if (cut) addClipFilters(*cut, c, m, t->kind, fadeIn[i], fadeOut[i]);
            }
            if (extra > 0) mixes.append({pl.count() - 1, extra, clips[i + 1].transition});
            cursor = c.start + c.length();
        }

        // Back to front, so earlier playlist indexes stay valid.
        for (int i = mixes.size() - 1; i >= 0; --i) {
            const PendingMix &mx = mixes[i];
            if (mx.index + 1 >= pl.count()) continue;
            std::unique_ptr<Mlt::Transition> tr;
            if (t->kind == TrackKind::Audio) {
                tr = std::make_unique<Mlt::Transition>(m_profile, "mix");
                tr->set("start", 0.0);
                tr->set("end", 1.0);
            } else if (mx.type == TransitionType::Slide && g_compositeService == "qtblend") {
                tr = std::make_unique<Mlt::Transition>(m_profile, "qtblend");
                tr->set("rect", QString("0=100% 0% 100% 100% 1;%1=0% 0% 100% 100% 1").arg(mx.length - 1).toUtf8().constData());
            } else {
                tr = std::make_unique<Mlt::Transition>(m_profile, "luma"); // no wipe image: a plain dissolve
            }
            pl.mix(mx.index, mx.length, tr->is_valid() ? tr.get() : nullptr);
        }

        // Video tracks never output audio; a clip's sound lives on its linked audio clip.
        int hide = 0;
        if (t->kind == TrackKind::Audio) hide = 1 | (t->muted ? 2 : 0);
        else hide = 2 | (t->hidden ? 1 : 0);
        pl.set("hide", hide);
        tractor->set_track(pl, index);

        if (t->kind == TrackKind::Audio) {
            Mlt::Transition mix(m_profile, "mix");
            mix.set("always_active", 1);
            mix.set("sum", 1);
            field->plant_transition(mix, 0, index);
        } else if (!g_compositeService.isEmpty()) {
            Mlt::Transition comp(m_profile, g_compositeService.toUtf8().constData());
            comp.set("always_active", 1);
            if (g_compositeService == "composite") comp.set("fill", 1);
            field->plant_transition(comp, 0, index);
        }
        ++index;
    }
    return tractor;
}
