#include "Project.h"

#include <climits>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

#include <algorithm>
#include <cmath>

static const QStringList kVideoExt = {"mp4", "mov", "mkv", "webm", "avi", "m4v", "wmv", "flv", "mpg", "mpeg", "ts", "mts", "m2ts", "gif"};
static const QStringList kAudioExt = {"mp3", "wav", "aac", "m4a", "flac", "ogg", "opus", "wma"};
static const QStringList kImageExt = {"png", "jpg", "jpeg", "bmp", "webp", "tif", "tiff"};

int Track::indexOf(const QString &clipId) const
{
    for (int i = 0; i < clips.size(); ++i)
        if (clips[i].id == clipId) return i;
    return -1;
}

bool Track::overlaps(int start, int end, const QString &ignoreId) const
{
    return overlaps(start, end, QStringList{ignoreId});
}

bool Track::overlaps(int start, int end, const QStringList &ignoreIds) const
{
    for (const Clip &c : clips) {
        if (ignoreIds.contains(c.id)) continue;
        if (start < c.end() && c.start < end) return true;
    }
    return false;
}

int Track::endFrame() const
{
    int e = 0;
    for (const Clip &c : clips) e = qMax(e, c.end());
    return e;
}

Project::Project(QObject *parent) : QObject(parent)
{
    reset();
}

void Project::reset()
{
    m_settings = ProjectSettings();
    m_media.clear();
    m_bins.clear();
    m_thumbs.clear();
    m_peaks.clear();
    m_markers.clear();
    m_filePath.clear();
    m_nextId = 1;
    m_tracks = {
        {"v2", "V2", TrackKind::Video, false, false, {}},
        {"v1", "V1", TrackKind::Video, false, false, {}},
        {"a1", "A1", TrackKind::Audio, false, false, {}},
        {"a2", "A2", TrackKind::Audio, false, false, {}},
    };
    m_modified = false;
    emit projectReset();
    emit settingsChanged();
    emit mediaChanged();
    emit timelineChanged();
    emit modifiedChanged(false);
}

void Project::setSettings(const ProjectSettings &s)
{
    m_settings = s;
    setModified(true);
    emit settingsChanged();
}

Transform ClipProps::transformAt(int f) const
{
    if (!animated()) return {double(x), double(y), scale, rotation};
    auto of = [](const Keyframe &k) { return Transform{k.x, k.y, k.scale, k.rotation}; };
    if (f <= keys.first().frame) return of(keys.first());
    if (f >= keys.last().frame) return of(keys.last());
    for (int i = 1; i < keys.size(); ++i) {
        const Keyframe &a = keys[i - 1], &b = keys[i];
        if (f > b.frame) continue;
        const double t = double(f - a.frame) / std::max(1, b.frame - a.frame);
        auto mix = [t](double u, double v) { return u + (v - u) * t; };
        return {mix(a.x, b.x), mix(a.y, b.y), mix(a.scale, b.scale), mix(a.rotation, b.rotation)};
    }
    return of(keys.last());
}

void ClipProps::setTransformAt(int f, const Transform &t)
{
    if (!animate) {
        x = int(std::round(t.x));
        y = int(std::round(t.y));
        scale = t.scale;
        rotation = t.rotation;
        return;
    }
    const Keyframe k{f, t.x, t.y, t.scale, t.rotation};
    int i = 0;
    while (i < keys.size() && keys[i].frame < f) ++i;
    if (i < keys.size() && keys[i].frame == f) keys[i] = k;
    else keys.insert(i, k);
}

int ClipProps::keyAt(int f) const
{
    for (int i = 0; i < keys.size(); ++i)
        if (keys[i].frame == f) return i;
    return -1;
}

void Project::changeFrameRate(int num, int den)
{
    const double ratio = (double(num) / den) / m_settings.fps();
    if (qFuzzyCompare(ratio, 1.0)) return;
    auto conv = [ratio](int f) { return int(std::llround(f * ratio)); };
    for (Track &t : m_tracks) {
        for (Clip &c : t.clips) {
            const int len = qMax(1, conv(c.length()));
            c.start = conv(c.start);
            c.in = conv(c.in);
            c.out = c.in + len - 1;
            c.props.fadeIn = conv(c.props.fadeIn);
            c.props.fadeOut = conv(c.props.fadeOut);
            for (Keyframe &k : c.props.keys) k.frame = conv(k.frame);
            c.transitionLen = conv(c.transitionLen);
        }
    }
    for (Marker &m : m_markers) m.frame = conv(m.frame);
    for (MediaItem &m : m_media) m.durationFrames = conv(m.durationFrames);
    m_peaks.clear(); // recomputed per frame by the caller
    m_settings.fpsNum = num;
    m_settings.fpsDen = den;
    setModified(true);
    emit settingsChanged();
    emit mediaChanged();
    emit timelineChanged();
}

void Project::copyFrom(const Project &o)
{
    m_settings = o.m_settings;
    m_media = o.m_media;
    m_bins = o.m_bins;
    m_tracks = o.m_tracks;
    m_markers = o.m_markers;
    m_nextId = o.m_nextId;
}

const MediaItem *Project::findMedia(const QString &id) const
{
    for (const MediaItem &m : m_media)
        if (m.id == id) return &m;
    return nullptr;
}

QString Project::addMedia(const QString &path, MediaType type)
{
    const QString abs = QFileInfo(path).absoluteFilePath();
    for (const MediaItem &m : m_media)
        if (m.path == abs) return m.id;
    MediaItem m;
    m.id = newId("m");
    m.path = abs;
    m.name = QFileInfo(abs).fileName();
    m.type = type;
    m_media.append(m);
    setModified(true);
    emit mediaChanged();
    return m.id;
}

void Project::updateMedia(const QString &id, int durationFrames, int width, int height, bool hasAudio, const QImage &thumb)
{
    for (MediaItem &m : m_media) {
        if (m.id != id) continue;
        m.durationFrames = durationFrames;
        m.width = width;
        m.height = height;
        m.hasAudio = hasAudio;
        if (!thumb.isNull()) m_thumbs.insert(id, thumb);
        emit mediaChanged();
        emit timelineChanged(); // clips repaint with thumbnails
        return;
    }
}

void Project::relinkMedia(const QString &id, const QString &path)
{
    for (MediaItem &m : m_media) {
        if (m.id != id) continue;
        m.path = QFileInfo(path).absoluteFilePath();
        m.name = QFileInfo(path).fileName();
        m_thumbs.remove(id);
        m_peaks.remove(id);
        setModified(true);
        emit mediaChanged();
        emit timelineChanged();
        return;
    }
}

QStringList Project::missingMedia() const
{
    QStringList ids;
    for (const MediaItem &m : m_media)
        if (!QFileInfo::exists(m.path)) ids.append(m.id);
    return ids;
}

void Project::setPeaks(const QString &id, const QVector<quint8> &peaks)
{
    m_peaks.insert(id, peaks);
    emit timelineChanged();
}

const QVector<quint8> *Project::peaks(const QString &mediaId) const
{
    auto it = m_peaks.constFind(mediaId);
    return it == m_peaks.constEnd() ? nullptr : &*it;
}

int Project::maxClipFrames(const QString &mediaId, double speed) const
{
    const MediaItem *m = findMedia(mediaId);
    if (!m) return 1;
    if (m->type == MediaType::Image) return m->durationFrames;
    return qMax(1, int(std::floor(m->durationFrames / speed)));
}

int Project::maxClipFrames(const Clip &c) const
{
    return c.isTitle ? INT_MAX / 4 : maxClipFrames(c.mediaId, c.props.speed);
}

const QList<TitleProps::Place> &TitleProps::places()
{
    static const QList<Place> list = {
        {"center", "Center", 0.05, 0.05, 0.90, 0.90, "center", "middle"},
        {"lower", "Lower third", 0.05, 0.70, 0.90, 0.22, "left", "middle"},
        {"top", "Top", 0.05, 0.05, 0.90, 0.22, "center", "top"},
        {"bottom", "Bottom", 0.05, 0.73, 0.90, 0.22, "center", "bottom"},
        {"top-left", "Top left", 0.04, 0.05, 0.60, 0.25, "left", "top"},
        {"top-right", "Top right", 0.36, 0.05, 0.60, 0.25, "right", "top"},
    };
    return list;
}

const TitleProps::Place &TitleProps::findPlace(const QString &id)
{
    for (const Place &p : places())
        if (id == QLatin1String(p.id)) return p;
    return places().first();
}

QString transitionName(TransitionType t)
{
    switch (t) {
    case TransitionType::Dissolve: return "Cross-dissolve";
    case TransitionType::FadeBlack: return "Fade to black";
    case TransitionType::Slide: return "Slide";
    default: return "None";
    }
}

QString transitionId(TransitionType t)
{
    switch (t) {
    case TransitionType::Dissolve: return "dissolve";
    case TransitionType::FadeBlack: return "fadeblack";
    case TransitionType::Slide: return "slide";
    default: return {};
    }
}

TransitionType transitionFromId(const QString &id)
{
    if (id == "dissolve") return TransitionType::Dissolve;
    if (id == "fadeblack") return TransitionType::FadeBlack;
    if (id == "slide") return TransitionType::Slide;
    return TransitionType::None;
}

void Project::setMediaBin(const QString &mediaId, const QString &binId)
{
    for (MediaItem &m : m_media) {
        if (m.id != mediaId) continue;
        m.bin = binId;
        setModified(true);
        emit mediaChanged();
        return;
    }
}

bool Project::isMediaUsed(const QString &id) const
{
    for (const Track &t : m_tracks)
        for (const Clip &c : t.clips)
            if (c.mediaId == id) return true;
    return false;
}

bool Project::removeMedia(const QString &id)
{
    if (isMediaUsed(id)) return false;
    for (int i = 0; i < m_media.size(); ++i) {
        if (m_media[i].id != id) continue;
        m_media.removeAt(i);
        m_thumbs.remove(id);
        m_peaks.remove(id);
        setModified(true);
        emit mediaChanged();
        return true;
    }
    return false;
}

QString Project::addBin(const QString &name)
{
    Bin b{newId("b"), name};
    m_bins.append(b);
    setModified(true);
    emit mediaChanged();
    return b.id;
}

void Project::renameBin(const QString &id, const QString &name)
{
    for (Bin &b : m_bins)
        if (b.id == id) b.name = name;
    setModified(true);
    emit mediaChanged();
}

void Project::removeBin(const QString &id)
{
    for (int i = 0; i < m_bins.size(); ++i)
        if (m_bins[i].id == id) m_bins.removeAt(i--);
    for (MediaItem &m : m_media)
        if (m.bin == id) m.bin.clear();
    setModified(true);
    emit mediaChanged();
}

void Project::setState(const TimelineState &s)
{
    m_tracks = s.tracks;
    m_markers = s.markers;
    setModified(true);
    emit timelineChanged();
}

int Project::duration() const
{
    int d = 0;
    for (const Track &t : m_tracks) d = qMax(d, t.endFrame());
    return d;
}

const Clip *Project::findClip(const QString &clipId, int *trackIndex) const
{
    for (int t = 0; t < m_tracks.size(); ++t) {
        const int i = m_tracks[t].indexOf(clipId);
        if (i >= 0) {
            if (trackIndex) *trackIndex = t;
            return &m_tracks[t].clips[i];
        }
    }
    return nullptr;
}

QStringList Project::linkedGroup(const QString &clipId) const
{
    const Clip *c = findClip(clipId);
    if (!c) return {};
    if (c->linkId.isEmpty()) return {clipId};
    QStringList out;
    for (const Track &t : m_tracks)
        for (const Clip &o : t.clips)
            if (o.linkId == c->linkId) out << o.id;
    return out;
}

QString Project::newId(const QString &prefix)
{
    return prefix + QString::number(m_nextId++);
}

void Project::setModified(bool m)
{
    if (m_modified == m) return;
    m_modified = m;
    emit modifiedChanged(m);
}

void Project::renumberTracks(QList<Track> &tracks)
{
    int videos = 0;
    for (const Track &t : tracks) videos += t.kind == TrackKind::Video;
    int v = videos, a = 1;
    for (Track &t : tracks) t.name = t.kind == TrackKind::Video ? QString("V%1").arg(v--) : QString("A%1").arg(a++);
}

MediaType Project::guessType(const QString &path, bool *supported)
{
    const QString ext = QFileInfo(path).suffix().toLower();
    if (supported) *supported = kVideoExt.contains(ext) || kAudioExt.contains(ext) || kImageExt.contains(ext);
    if (kAudioExt.contains(ext)) return MediaType::Audio;
    if (kImageExt.contains(ext)) return MediaType::Image;
    return MediaType::Video;
}

QStringList Project::mediaNameFilters()
{
    QStringList out;
    for (const QStringList *l : {&kVideoExt, &kAudioExt, &kImageExt})
        for (const QString &e : *l) out << "*." + e;
    return out;
}

QStringList Project::fileFilters()
{
    auto glob = [](const QStringList &exts) {
        QStringList out;
        for (const QString &e : exts) out << "*." + e;
        return out.join(' ');
    };
    return {
        QString("Media (%1 %2 %3)").arg(glob(kVideoExt), glob(kAudioExt), glob(kImageExt)),
        QString("Video (%1)").arg(glob(kVideoExt)),
        QString("Audio (%1)").arg(glob(kAudioExt)),
        QString("Images (%1)").arg(glob(kImageExt)),
        "All files (*)",
    };
}

// ---- Serialization (.bcut, plain JSON) ----

static QString typeName(MediaType t)
{
    switch (t) {
    case MediaType::Audio: return "audio";
    case MediaType::Image: return "image";
    default: return "video";
    }
}

static MediaType typeFromName(const QString &s)
{
    if (s == "audio") return MediaType::Audio;
    if (s == "image") return MediaType::Image;
    return MediaType::Video;
}

// Only non-default properties are written to keep files readable.
static QJsonObject propsToJson(const ClipProps &p)
{
    const ClipProps d;
    QJsonObject o;
    if (p.speed != d.speed) o["speed"] = p.speed;
    if (p.volume != d.volume) o["volume"] = p.volume;
    if (p.fadeIn) o["fadeIn"] = p.fadeIn;
    if (p.fadeOut) o["fadeOut"] = p.fadeOut;
    if (p.opacity != d.opacity) o["opacity"] = p.opacity;
    if (p.scale != d.scale) o["scale"] = p.scale;
    if (p.x) o["x"] = p.x;
    if (p.y) o["y"] = p.y;
    if (p.cropL || p.cropR || p.cropT || p.cropB) o["crop"] = QJsonArray{p.cropL, p.cropR, p.cropT, p.cropB};
    if (p.blur) o["blur"] = p.blur;
    if (p.brightness != d.brightness) o["brightness"] = p.brightness;
    if (p.contrast != d.contrast) o["contrast"] = p.contrast;
    if (p.saturation != d.saturation) o["saturation"] = p.saturation;
    if (p.hasZoom()) o["zoom"] = QJsonArray{p.zoomFrom, p.zoomTo, p.focusX, p.focusY};
    if (p.rotation) o["rotation"] = p.rotation;
    if (p.animate) {
        o["animate"] = true;
        QJsonArray keys;
        for (const Keyframe &k : p.keys) keys.append(QJsonArray{k.frame, k.x, k.y, k.scale, k.rotation});
        o["keys"] = keys;
    }
    return o;
}

static ClipProps propsFromJson(const QJsonObject &o)
{
    ClipProps p;
    p.speed = o["speed"].toDouble(1.0);
    p.volume = o["volume"].toDouble(1.0);
    p.fadeIn = o["fadeIn"].toInt();
    p.fadeOut = o["fadeOut"].toInt();
    p.opacity = o["opacity"].toDouble(1.0);
    p.scale = o["scale"].toDouble(1.0);
    p.x = o["x"].toInt();
    p.y = o["y"].toInt();
    const QJsonArray crop = o["crop"].toArray();
    if (crop.size() == 4) {
        p.cropL = crop[0].toDouble();
        p.cropR = crop[1].toDouble();
        p.cropT = crop[2].toDouble();
        p.cropB = crop[3].toDouble();
    }
    p.blur = o["blur"].toDouble();
    p.brightness = o["brightness"].toDouble();
    p.contrast = o["contrast"].toDouble(1.0);
    p.saturation = o["saturation"].toDouble(1.0);
    const QJsonArray zoom = o["zoom"].toArray();
    if (zoom.size() == 4) {
        p.zoomFrom = zoom[0].toDouble(1.0);
        p.zoomTo = zoom[1].toDouble(1.0);
        p.focusX = zoom[2].toDouble(0.5);
        p.focusY = zoom[3].toDouble(0.5);
    }
    p.rotation = o["rotation"].toDouble();
    p.animate = o["animate"].toBool();
    for (const QJsonValue &v : o["keys"].toArray()) {
        const QJsonArray a = v.toArray();
        if (a.size() == 5) p.keys.append({a[0].toInt(), a[1].toDouble(), a[2].toDouble(), a[3].toDouble(1.0), a[4].toDouble()});
    }
    std::sort(p.keys.begin(), p.keys.end(), [](const Keyframe &a, const Keyframe &b) { return a.frame < b.frame; });
    return p;
}

static QJsonObject titleToJson(const TitleProps &t)
{
    return {{"text", t.text}, {"family", t.family}, {"size", t.size}, {"bold", t.bold}, {"outline", t.outline},
            {"color", t.color}, {"box", t.box}, {"fill", t.fill}, {"place", t.place}};
}

static TitleProps titleFromJson(const QJsonObject &o)
{
    TitleProps t;
    t.text = o["text"].toString();
    t.family = o["family"].toString(t.family);
    t.size = o["size"].toInt(t.size);
    t.bold = o["bold"].toBool(t.bold);
    t.outline = o["outline"].toBool();
    t.color = o["color"].toString(t.color);
    t.box = o["box"].toString(t.box);
    t.fill = o["fill"].toString(t.fill);
    t.place = o["place"].toString(t.place);
    return t;
}

bool Project::save(const QString &path, QString *error)
{
    if (!writeFile(path, error)) return false;
    m_filePath = QFileInfo(path).absoluteFilePath();
    setModified(false);
    return true;
}

bool Project::writeFile(const QString &path, QString *error) const
{
    const QDir dir = QFileInfo(path).absoluteDir();
    QJsonObject root;
    root["format"] = "barecut-project";
    root["schemaVersion"] = 2;
    root["app"] = QString("BareCut %1").arg(BARECUT_VERSION);

    QJsonObject s;
    s["name"] = m_settings.name;
    s["width"] = m_settings.width;
    s["height"] = m_settings.height;
    s["fps"] = QJsonObject{{"num", m_settings.fpsNum}, {"den", m_settings.fpsDen}};
    root["settings"] = s;

    QJsonArray media;
    for (const MediaItem &m : m_media) {
        QJsonObject o{
            {"id", m.id},
            {"path", dir.relativeFilePath(m.path)},
            {"absPath", m.path},
            {"type", typeName(m.type)},
            {"durationFrames", m.durationFrames},
            {"width", m.width},
            {"height", m.height},
            {"hasAudio", m.hasAudio},
        };
        if (!m.bin.isEmpty()) o["bin"] = m.bin;
        media.append(o);
    }
    root["media"] = media;

    QJsonArray bins;
    for (const Bin &b : m_bins) bins.append(QJsonObject{{"id", b.id}, {"name", b.name}});
    root["bins"] = bins;

    QJsonArray tracks;
    for (const Track &t : m_tracks) {
        QJsonArray clips;
        for (const Clip &c : t.clips) {
            QJsonObject o{{"id", c.id}, {"media", c.mediaId}, {"start", c.start}, {"in", c.in}, {"out", c.out}};
            if (!c.linkId.isEmpty()) o["link"] = c.linkId;
            const QJsonObject props = propsToJson(c.props);
            if (!props.isEmpty()) o["props"] = props;
            if (c.isTitle) o["title"] = titleToJson(c.title);
            if (c.transition != TransitionType::None)
                o["transition"] = QJsonObject{{"type", transitionId(c.transition)}, {"length", c.transitionLen}};
            clips.append(o);
        }
        tracks.append(QJsonObject{
            {"id", t.id},
            {"kind", t.kind == TrackKind::Video ? "video" : "audio"},
            {"name", t.name},
            {"hidden", t.hidden},
            {"muted", t.muted},
            {"clips", clips},
        });
    }
    root["tracks"] = tracks;

    QJsonArray markers;
    for (const Marker &m : m_markers) markers.append(QJsonObject{{"frame", m.frame}, {"label", m.label}});
    root["markers"] = markers;
    root["nextId"] = m_nextId;

    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        if (error) *error = f.errorString();
        return false;
    }
    f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    if (!f.commit()) {
        if (error) *error = f.errorString();
        return false;
    }
    return true;
}

bool Project::load(const QString &path, QString *error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = f.errorString();
        return false;
    }
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
    if (doc.isNull() || doc.object().value("format").toString() != "barecut-project") {
        if (error) *error = pe.error != QJsonParseError::NoError ? pe.errorString() : "Not a BareCut project file.";
        return false;
    }
    const QJsonObject root = doc.object();
    const QDir dir = QFileInfo(path).absoluteDir();

    ProjectSettings s;
    const QJsonObject js = root["settings"].toObject();
    s.name = js["name"].toString(s.name);
    s.width = js["width"].toInt(s.width);
    s.height = js["height"].toInt(s.height);
    s.fpsNum = js["fps"].toObject()["num"].toInt(30);
    s.fpsDen = js["fps"].toObject()["den"].toInt(1);

    QList<MediaItem> media;
    for (const QJsonValue &v : root["media"].toArray()) {
        const QJsonObject o = v.toObject();
        MediaItem m;
        m.id = o["id"].toString();
        const QString rel = dir.absoluteFilePath(o["path"].toString());
        m.path = QFileInfo::exists(rel) ? QFileInfo(rel).absoluteFilePath() : o["absPath"].toString();
        m.name = QFileInfo(m.path).fileName();
        m.type = typeFromName(o["type"].toString());
        m.durationFrames = o["durationFrames"].toInt();
        m.width = o["width"].toInt();
        m.height = o["height"].toInt();
        m.hasAudio = o["hasAudio"].toBool(m.type != MediaType::Image);
        m.bin = o["bin"].toString();
        media.append(m);
    }

    QList<Bin> bins;
    for (const QJsonValue &v : root["bins"].toArray())
        bins.append({v.toObject()["id"].toString(), v.toObject()["name"].toString()});

    QList<Track> tracks;
    for (const QJsonValue &v : root["tracks"].toArray()) {
        const QJsonObject o = v.toObject();
        Track t;
        t.id = o["id"].toString();
        t.name = o["name"].toString();
        t.kind = o["kind"].toString() == "audio" ? TrackKind::Audio : TrackKind::Video;
        t.hidden = o["hidden"].toBool();
        t.muted = o["muted"].toBool();
        for (const QJsonValue &cv : o["clips"].toArray()) {
            const QJsonObject co = cv.toObject();
            Clip c;
            c.id = co["id"].toString();
            c.mediaId = co["media"].toString();
            c.start = co["start"].toInt();
            c.in = co["in"].toInt();
            c.out = co["out"].toInt();
            c.linkId = co["link"].toString();
            c.props = propsFromJson(co["props"].toObject());
            if (co.contains("title")) {
                c.isTitle = true;
                c.title = titleFromJson(co["title"].toObject());
            }
            const QJsonObject tr = co["transition"].toObject();
            c.transition = transitionFromId(tr["type"].toString());
            c.transitionLen = tr["length"].toInt();
            t.clips.append(c);
        }
        tracks.append(t);
    }

    QList<Marker> markers;
    for (const QJsonValue &v : root["markers"].toArray())
        markers.append({v.toObject()["frame"].toInt(), v.toObject()["label"].toString()});

    reset();
    m_settings = s;
    m_media = media;
    m_bins = bins;
    m_tracks = tracks;
    m_markers = markers;
    m_nextId = root["nextId"].toInt(1000);
    m_filePath = QFileInfo(path).absoluteFilePath();
    m_modified = false;
    emit settingsChanged();
    emit mediaChanged();
    emit timelineChanged();
    emit modifiedChanged(false);
    return true;
}
