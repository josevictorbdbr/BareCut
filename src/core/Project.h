#pragma once

#include <QHash>
#include <QImage>
#include <QList>
#include <QObject>
#include <QString>
#include <QVector>

enum class MediaType { Video, Audio, Image };
enum class TrackKind { Video, Audio };

struct MediaItem {
    QString id;
    QString path;           // absolute
    QString name;
    QString bin;            // folder id, empty = root
    MediaType type = MediaType::Video;
    int durationFrames = 0; // 0 while probing
    int width = 0;
    int height = 0;
    bool hasAudio = false;
    bool ready() const { return durationFrames > 0; }
};

// Animation point of a clip. frame is a source frame, in the same space as Clip::in/out,
// so keyframes stay with the picture when the clip is trimmed or split.
struct Keyframe {
    int frame = 0;
    double x = 0, y = 0;      // like ClipProps::x/y
    double scale = 1.0;
    double rotation = 0;      // degrees, clockwise
    bool operator==(const Keyframe &) const = default;
};

struct Transform {
    double x = 0, y = 0, scale = 1.0, rotation = 0;
};

struct ClipProps {
    double speed = 1.0;    // 1.0 = normal
    double volume = 1.0;   // linear gain
    int fadeIn = 0;        // frames
    int fadeOut = 0;       // frames
    double opacity = 1.0;
    double scale = 1.0;
    int x = 0;             // offset from centered position, project pixels
    int y = 0;
    double cropL = 0, cropR = 0, cropT = 0, cropB = 0; // fraction of source size
    // Effects
    double blur = 0;          // radius in project pixels
    double brightness = 0;    // -1..1
    double contrast = 1;      // 0..2
    double saturation = 1;    // 0..3
    double zoomFrom = 1;      // zoom/pan: scale at the clip's first and last frame
    double zoomTo = 1;
    double focusX = 0.5;      // point of the frame that stays in place while zooming
    double focusY = 0.5;
    double rotation = 0;      // degrees, clockwise
    // Animation: when on, position, scale and rotation come from the keyframes.
    bool animate = false;
    QList<Keyframe> keys;     // sorted by frame
    bool operator==(const ClipProps &) const = default;
    bool hasZoom() const { return zoomFrom != 1 || zoomTo != 1; }
    bool animated() const { return animate && !keys.isEmpty(); }
    Transform transformAt(int srcFrame) const;
    // Sets the transform at a source frame: a keyframe when animated, else the static values.
    void setTransformAt(int srcFrame, const Transform &t);
    int keyAt(int srcFrame) const; // index or -1
};

// Text clip drawn by the engine. Colors are #AARRGGBB.
struct TitleProps {
    QString text;
    QString family = "Segoe UI";
    int size = 72;                    // px at the project's height
    bool bold = true;
    bool outline = false;
    QString color = "#ffffffff";
    QString box = "#00000000";        // background right behind the text
    QString fill = "#00000000";       // background of the whole frame
    QString place = "center";         // see TitleProps::places()
    bool operator==(const TitleProps &) const = default;

    struct Place {
        const char *id;
        const char *label;
        double x, y, w, h;            // text area, fraction of the frame
        const char *halign, *valign;
    };
    static const QList<Place> &places();
    static const Place &findPlace(const QString &id);
};

// Transition from the previous adjacent clip on the track into this one.
enum class TransitionType { None, Dissolve, FadeBlack, Slide };
QString transitionName(TransitionType t);
QString transitionId(TransitionType t);
TransitionType transitionFromId(const QString &id);

// Times are integer frames at project fps. in/out are inclusive frames of the clip's
// (speed-adjusted) source, so timeline length is always out - in + 1.
struct Clip {
    QString id;
    QString mediaId;
    int start = 0;
    int in = 0;
    int out = 0;
    QString linkId;        // clips sharing a linkId move/trim/delete together
    ClipProps props;
    bool isTitle = false;  // generated text clip, no media
    TitleProps title;
    TransitionType transition = TransitionType::None;
    int transitionLen = 0; // frames
    int length() const { return out - in + 1; }
    int end() const { return start + length(); } // exclusive
};

struct Track {
    QString id;
    QString name;
    TrackKind kind = TrackKind::Video;
    bool hidden = false;
    bool muted = false;
    QList<Clip> clips;

    int indexOf(const QString &clipId) const;
    bool overlaps(int start, int end, const QString &ignoreId = {}) const;
    bool overlaps(int start, int end, const QStringList &ignoreIds) const;
    int endFrame() const;
};

struct Marker {
    int frame = 0;
    QString label;
};

struct Bin {
    QString id;
    QString name;
};

// Everything a timeline undo step restores.
struct TimelineState {
    QList<Track> tracks;
    QList<Marker> markers;
};

struct ProjectSettings {
    QString name = "Untitled";
    int width = 1920;
    int height = 1080;
    int fpsNum = 30;
    int fpsDen = 1;
    double fps() const { return double(fpsNum) / fpsDen; }
};

class Project : public QObject
{
    Q_OBJECT
public:
    explicit Project(QObject *parent = nullptr);

    void reset();
    void copyFrom(const Project &other); // everything but the file path and thumbnails

    const ProjectSettings &settings() const { return m_settings; }
    void setSettings(const ProjectSettings &s);
    // Changes fps and converts every frame count so timings stay the same in seconds.
    void changeFrameRate(int num, int den);

    const QList<MediaItem> &media() const { return m_media; }
    const MediaItem *findMedia(const QString &id) const;
    QString addMedia(const QString &path, MediaType type);
    void updateMedia(const QString &id, int durationFrames, int width, int height, bool hasAudio, const QImage &thumb);
    void setPeaks(const QString &id, const QVector<quint8> &peaks);
    void setMediaBin(const QString &mediaId, const QString &binId);
    bool removeMedia(const QString &id); // fails if used on the timeline
    // Points the media at a moved or renamed file; clips keep their cuts.
    void relinkMedia(const QString &id, const QString &path);
    QStringList missingMedia() const; // ids whose file is gone
    bool isMediaUsed(const QString &id) const;
    QImage thumbnail(const QString &mediaId) const { return m_thumbs.value(mediaId); }
    const QVector<quint8> *peaks(const QString &mediaId) const;
    // Longest clip-time length available for this media at the given speed.
    int maxClipFrames(const QString &mediaId, double speed) const;
    int maxClipFrames(const Clip &c) const; // titles are unlimited

    const QList<Bin> &bins() const { return m_bins; }
    QString addBin(const QString &name);
    void renameBin(const QString &id, const QString &name);
    void removeBin(const QString &id);

    const QList<Track> &tracks() const { return m_tracks; }
    const QList<Marker> &markers() const { return m_markers; }
    TimelineState state() const { return {m_tracks, m_markers}; }
    void setState(const TimelineState &s);
    void setTracks(const QList<Track> &tracks) { setState({tracks, m_markers}); }
    int duration() const;

    const Clip *findClip(const QString &clipId, int *trackIndex = nullptr) const;
    QStringList linkedGroup(const QString &clipId) const; // clip plus its linked partners

    QString newId(const QString &prefix);

    QString filePath() const { return m_filePath; }
    void setFilePath(const QString &path) { m_filePath = path; }
    bool isModified() const { return m_modified; }
    void setModified(bool m);

    bool save(const QString &path, QString *error);
    // Writes the project without changing its path or modified state (autosave).
    bool writeFile(const QString &path, QString *error) const;
    bool load(const QString &path, QString *error);

    static MediaType guessType(const QString &path, bool *supported = nullptr);
    static QStringList fileFilters();
    static QStringList mediaNameFilters();
    static void renumberTracks(QList<Track> &tracks);

signals:
    void mediaChanged();
    void timelineChanged();
    void settingsChanged();
    void projectReset();
    void modifiedChanged(bool);

private:
    ProjectSettings m_settings;
    QList<MediaItem> m_media;
    QList<Bin> m_bins;
    QHash<QString, QImage> m_thumbs;
    QHash<QString, QVector<quint8>> m_peaks;
    QList<Track> m_tracks;
    QList<Marker> m_markers;
    QString m_filePath;
    int m_nextId = 1;
    bool m_modified = false;
};
