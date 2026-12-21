#include "TimelineView.h"
#include "Icons.h"

#include "MediaBin.h"
#include "ResourcesPanel.h"
#include "commands/TimelineCommand.h"
#include "core/Timecode.h"
#include "theme/ThemeManager.h"

#include <QContextMenuEvent>
#include <QKeyEvent>
#include <QInputDialog>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QUndoStack>

#include <QSet>

#include <algorithm>
#include <climits>
#include <cmath>
#include <iterator>

namespace {
constexpr int kHeader = 104;

QRect toggleRect(const QRect &header)
{
    return QRect(header.right() - 34, header.center().y() - 13, 26, 26);
}
constexpr int kRuler = 28;
constexpr int kTrackH = 54;
constexpr int kEdge = 6;      // px grab zone for trim handles
constexpr int kSnapPx = 8;
constexpr int kImageSeconds = 5;

void sortClips(QList<Track> &tracks)
{
    for (Track &t : tracks)
        std::sort(t.clips.begin(), t.clips.end(), [](const Clip &a, const Clip &b) { return a.start < b.start; });
}

bool hasOverlaps(const QList<Track> &tracks)
{
    for (const Track &t : tracks)
        for (int i = 1; i < t.clips.size(); ++i)
            if (t.clips[i].start < t.clips[i - 1].end()) return true;
    return false;
}

// Gives every member of a link group the largest shift any member got, so video and
// its audio always move together. shift maps clip id -> frames to move left.
void applyLinkedShift(QList<Track> &tracks, QHash<QString, int> shift)
{
    QHash<QString, int> groupShift; // link id -> shift
    for (const Track &t : tracks)
        for (const Clip &c : t.clips)
            if (!c.linkId.isEmpty() && shift.value(c.id) > groupShift.value(c.linkId))
                groupShift[c.linkId] = shift.value(c.id);
    for (Track &t : tracks)
        for (Clip &c : t.clips) {
            const int by = c.linkId.isEmpty() ? shift.value(c.id) : groupShift.value(c.linkId);
            c.start -= by;
        }
    sortClips(tracks);
}

const Clip *findIn(const QList<Track> &ts, const QString &id, int *track = nullptr)
{
    for (int t = 0; t < ts.size(); ++t) {
        const int i = ts[t].indexOf(id);
        if (i >= 0) {
            if (track) *track = t;
            return &ts[t].clips[i];
        }
    }
    return nullptr;
}
} // namespace

TimelineView::TimelineView(Project *project, QUndoStack *undo, QWidget *parent)
    : QAbstractScrollArea(parent), m_project(project), m_undo(undo)
{
    setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    setFrameShape(QFrame::NoFrame);
    viewport()->setMouseTracking(true);
    viewport()->setAcceptDrops(true);
    setAcceptDrops(true);
    setFocusPolicy(Qt::ClickFocus);
    setMinimumHeight(kRuler + kTrackH * 2 + 16);

    connect(m_project, &Project::timelineChanged, this, [this] {
        QStringList alive;
        for (const QString &id : m_selection)
            if (m_project->findClip(id)) alive << id;
        if (alive != m_selection) setSelection(alive, alive.contains(m_selected) ? m_selected : QString());
        int gs = 0, ge = 0;
        if (m_gapTrack >= 0 && (!gapAt(m_gapTrack, m_gapStart, &gs, &ge) || gs != m_gapStart || ge != m_gapEnd)) m_gapTrack = -1;
        updateScrollRange();
        viewport()->update();
    });
    connect(m_project, &Project::projectReset, this, [this] {
        selectClip({});
        m_playhead = 0;
        horizontalScrollBar()->setValue(0);
    });
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, viewport(), qOverload<>(&QWidget::update));
    updateScrollRange();
}

const QList<Track> &TimelineView::tracks() const
{
    const bool editing = m_mode == Mode::Move || m_mode == Mode::TrimLeft || m_mode == Mode::TrimRight;
    return editing ? m_dragTracks : m_project->tracks();
}

// ---- Geometry ----

int TimelineView::frameAt(int x) const
{
    return std::max(0, int(std::floor((x - kHeader + horizontalScrollBar()->value()) / m_zoom)));
}

int TimelineView::xAt(int frame) const
{
    return kHeader + int(std::round(frame * m_zoom)) - horizontalScrollBar()->value();
}

int TimelineView::trackTop(int index) const
{
    return kRuler + index * kTrackH - verticalScrollBar()->value();
}

int TimelineView::trackAt(int y) const
{
    if (y < kRuler) return -1;
    const int i = (y - kRuler + verticalScrollBar()->value()) / kTrackH;
    return i < tracks().size() ? i : -1;
}

int TimelineView::markerAt(const QPoint &pos) const
{
    if (pos.y() >= kRuler || pos.x() < kHeader) return -1;
    const QList<Marker> &ms = m_project->markers();
    for (int i = 0; i < ms.size(); ++i)
        if (std::abs(xAt(ms[i].frame) - pos.x()) <= 5) return i;
    return -1;
}

TimelineView::Hit TimelineView::hitTest(const QPoint &pos) const
{
    Hit h;
    h.track = trackAt(pos.y());
    if (h.track < 0 || pos.x() < kHeader) return h;
    const Track &t = tracks()[h.track];
    for (int i = 0; i < t.clips.size(); ++i) {
        const Clip &c = t.clips[i];
        const int x0 = xAt(c.start), x1 = xAt(c.end());
        if (pos.x() < x0 || pos.x() > x1) continue;
        h.clip = i;
        const int edge = std::min(kEdge, (x1 - x0) / 3);
        if (pos.x() <= x0 + edge) h.part = Part::LeftEdge;
        else if (pos.x() >= x1 - edge) h.part = Part::RightEdge;
        else h.part = Part::Body;
        return h;
    }
    return h;
}

void TimelineView::updateScrollRange()
{
    const double fps = m_project->settings().fps();
    const int frames = m_project->duration() + int(fps * 30);
    const int visible = std::max(1, viewport()->width() - kHeader);
    const int content = int(frames * m_zoom);
    horizontalScrollBar()->setRange(0, std::max(0, content - visible));
    horizontalScrollBar()->setPageStep(visible);
    horizontalScrollBar()->setSingleStep(std::max(1, visible / 20));

    const int visibleH = std::max(1, viewport()->height() - kRuler);
    verticalScrollBar()->setRange(0, std::max(0, int(m_project->tracks().size()) * kTrackH - visibleH));
    verticalScrollBar()->setPageStep(visibleH);
    verticalScrollBar()->setSingleStep(kTrackH / 2);
}

void TimelineView::resizeEvent(QResizeEvent *e)
{
    QAbstractScrollArea::resizeEvent(e);
    updateScrollRange();
}

// ---- Public API ----

void TimelineView::setPlayhead(int frame)
{
    if (frame == m_playhead) return;
    m_playhead = frame;
    if (m_mode != Mode::Scrub) {
        const int x = xAt(frame);
        if (x > viewport()->width() - 16 || x < kHeader)
            horizontalScrollBar()->setValue(int(frame * m_zoom) - 40);
    }
    viewport()->update();
}

void TimelineView::setZoom(double pxPerFrame)
{
    pxPerFrame = std::clamp(pxPerFrame, minZoom(), maxZoom());
    if (qFuzzyCompare(pxPerFrame, m_zoom)) return;
    // Keep the playhead at the same screen x when visible, otherwise keep the left edge.
    int anchorX = xAt(m_playhead);
    if (anchorX < kHeader || anchorX > viewport()->width()) anchorX = kHeader;
    const double anchorFrame = (anchorX - kHeader + horizontalScrollBar()->value()) / m_zoom;
    m_zoom = pxPerFrame;
    updateScrollRange();
    horizontalScrollBar()->setValue(int(anchorFrame * m_zoom) - (anchorX - kHeader));
    viewport()->update();
    emit zoomChanged(m_zoom);
}

void TimelineView::zoomToFit()
{
    const double fps = m_project->settings().fps();
    const int frames = std::max(m_project->duration(), int(fps * 5));
    setZoom(double(viewport()->width() - kHeader - 24) / frames);
    horizontalScrollBar()->setValue(0);
}

void TimelineView::selectClip(const QString &id)
{
    setSelection(id.isEmpty() ? QStringList() : QStringList{id}, id);
}

void TimelineView::setSelection(const QStringList &ids, const QString &primary)
{
    const QString p = ids.isEmpty() ? QString() : ids.contains(primary) ? primary : ids.last();
    if (!ids.isEmpty()) m_gapTrack = -1;
    if (ids != QStringList{m_keyClip}) {
        m_keyClip.clear();
        m_keyIndex = -1;
    }
    if (ids == m_selection && p == m_selected) return;
    m_selection = ids;
    m_selected = p;
    viewport()->update();
    emit selectionChanged(p);
}

void TimelineView::selectAll()
{
    QStringList ids;
    for (const Track &t : m_project->tracks())
        for (const Clip &c : t.clips) ids << c.id;
    setSelection(ids, m_selected);
}

QStringList TimelineView::selectionGroups() const
{
    QStringList out;
    for (const QString &id : m_selection)
        for (const QString &g : m_project->linkedGroup(id))
            if (!out.contains(g)) out << g;
    return out;
}

bool TimelineView::gapAt(int track, int frame, int *start, int *end) const
{
    const QList<Track> &ts = m_project->tracks();
    if (track < 0 || track >= ts.size()) return false;
    int prevEnd = 0, nextStart = INT_MAX;
    for (const Clip &c : ts[track].clips) {
        if (frame >= c.start && frame < c.end()) return false;
        if (c.end() <= frame) prevEnd = std::max(prevEnd, c.end());
        if (c.start > frame) nextStart = std::min(nextStart, c.start);
    }
    if (nextStart == INT_MAX) return false; // empty space after the last clip is not a gap
    *start = prevEnd;
    *end = nextStart;
    return true;
}

void TimelineView::removeGap(int track, int start, int end)
{
    QList<Track> after = m_project->tracks();
    if (track < 0 || track >= after.size() || end <= start) return;
    QHash<QString, int> shift;
    for (const Clip &c : after[track].clips)
        if (c.start >= end) shift.insert(c.id, end - start);
    applyLinkedShift(after, shift);
    m_gapTrack = -1;
    if (hasOverlaps(after)) {
        emit message("Can't remove this space: linked audio or video on another track would overlap a clip.");
        viewport()->update();
        return;
    }
    commitTracks(after, "Remove empty space");
}

void TimelineView::commit(const TimelineState &after, const QString &text, const QString &mergeKey)
{
    m_undo->push(new TimelineCommand(m_project, m_project->state(), after, text, mergeKey));
}

void TimelineView::commitTracks(const QList<Track> &tracks, const QString &text)
{
    commit({tracks, m_project->markers()}, text);
}

void TimelineView::splitAtPlayhead()
{
    QList<Track> after = m_project->tracks();
    const QStringList group = selectionGroups();
    QHash<QString, QString> newLinks; // old link id -> link id of the right halves
    bool changed = false;
    for (Track &t : after) {
        for (int i = 0; i < t.clips.size(); ++i) {
            const Clip c = t.clips[i];
            if (!group.isEmpty() && !group.contains(c.id)) continue;
            if (m_playhead <= c.start || m_playhead >= c.end()) continue;
            Clip left = c, right = c;
            left.out = c.in + (m_playhead - c.start) - 1;
            left.props.fadeOut = 0;
            right.id = m_project->newId("c");
            right.start = m_playhead;
            right.in = left.out + 1;
            right.props.fadeIn = 0;
            right.transition = TransitionType::None;
            right.transitionLen = 0;
            if (!c.linkId.isEmpty()) {
                if (!newLinks.contains(c.linkId)) newLinks.insert(c.linkId, m_project->newId("l"));
                right.linkId = newLinks.value(c.linkId);
            }
            t.clips[i] = left;
            t.clips.insert(i + 1, right);
            changed = true;
            break;
        }
    }
    if (changed) commitTracks(after, "Split");
}

void TimelineView::deleteSelected(bool ripple)
{
    // A selected keyframe is deleted before its clip.
    if (!ripple && !m_keyClip.isEmpty() && m_selection == QStringList{m_keyClip}) {
        removeKey(m_keyClip, m_keyIndex);
        return;
    }
    if (m_selection.isEmpty()) {
        if (m_gapTrack >= 0) removeGap(m_gapTrack, m_gapStart, m_gapEnd);
        return;
    }
    const QStringList group = selectionGroups();
    QList<Track> after = m_project->tracks();
    QHash<QString, int> shift; // clip id -> frames to close up
    for (Track &t : after) {
        QList<Clip> removed;
        for (int i = t.clips.size() - 1; i >= 0; --i)
            if (group.contains(t.clips[i].id)) removed << t.clips.takeAt(i);
        for (const Clip &r : removed)
            for (const Clip &c : t.clips)
                if (c.start >= r.end()) shift[c.id] += r.length();
    }
    selectClip({});
    if (ripple) {
        const QList<Track> plain = after;
        applyLinkedShift(after, shift);
        if (hasOverlaps(after)) {
            emit message("Deleted without closing the gap: linked clips on another track would overlap.");
            after = plain;
        }
    }
    commitTracks(after, ripple ? "Ripple delete" : "Delete clip");
}

void TimelineView::detachAudio()
{
    const QStringList group = selectionGroups();
    if (group.size() < 2) return;
    QList<Track> after = m_project->tracks();
    for (Track &t : after)
        for (Clip &c : t.clips)
            if (group.contains(c.id)) c.linkId.clear();
    commitTracks(after, "Detach audio");
}

void TimelineView::addTrack(TrackKind kind)
{
    QList<Track> after = m_project->tracks();
    Track t;
    t.id = m_project->newId(kind == TrackKind::Video ? "v" : "a");
    t.kind = kind;
    if (kind == TrackKind::Video) after.prepend(t); // new video tracks go on top
    else after.append(t);
    Project::renumberTracks(after);
    commitTracks(after, kind == TrackKind::Video ? "Add video track" : "Add audio track");
}

void TimelineView::removeTrack(int index)
{
    QList<Track> after = m_project->tracks();
    if (index < 0 || index >= after.size()) return;
    const TrackKind kind = after[index].kind;
    int sameKind = 0;
    for (const Track &t : after) sameKind += t.kind == kind;
    if (sameKind <= 1) return; // keep at least one track of each kind
    // Unlink partners of clips that go away.
    QSet<QString> links;
    for (const Clip &c : after[index].clips)
        if (!c.linkId.isEmpty()) links.insert(c.linkId);
    after.removeAt(index);
    for (Track &t : after)
        for (Clip &c : t.clips)
            if (links.contains(c.linkId)) c.linkId.clear();
    Project::renumberTracks(after);
    commitTracks(after, "Remove track");
}

void TimelineView::useResource(const QString &resource, int frame, int track, const QString &clipId)
{
    const QString kind = resource.section(':', 0, 0), name = resource.section(':', 1);
    if (kind == "title") addTitle(name, frame, track);
    else if (kind == "transition") applyTransition(transitionFromId(name), clipId);
    else if (kind == "effect") applyEffect(name, clipId);
}

void TimelineView::addTitle(const QString &preset, int frame, int track)
{
    const int len = int(std::round(m_project->settings().fps() * kImageSeconds));
    if (frame < 0) frame = m_playhead;
    QList<Track> after = m_project->tracks();
    int ti = -1;
    if (track >= 0 && track < after.size() && after[track].kind == TrackKind::Video && !after[track].overlaps(frame, frame + len))
        ti = track;
    for (int i = 0; ti < 0 && i < after.size(); ++i) // topmost free video track
        if (after[i].kind == TrackKind::Video && !after[i].overlaps(frame, frame + len)) ti = i;
    // Never cover V1, the main video, unless it is empty here; add a track on top instead.
    int lowest = -1;
    for (int i = 0; i < after.size(); ++i)
        if (after[i].kind == TrackKind::Video) lowest = i;
    if (ti < 0 || (ti == lowest && track != lowest && !after[ti].clips.isEmpty())) {
        Track t;
        t.id = m_project->newId("v");
        t.kind = TrackKind::Video;
        after.prepend(t);
        Project::renumberTracks(after);
        ti = 0;
    }
    Clip c;
    c.id = m_project->newId("c");
    c.start = frame;
    c.in = 0;
    c.out = len - 1;
    c.isTitle = true;
    c.title = ResourcesPanel::titlePreset(preset);
    after[ti].clips.append(c);
    sortClips(after);
    commitTracks(after, "Add title");
    selectClip(c.id);
}

void TimelineView::applyTransition(TransitionType type, const QString &clipId)
{
    const QString id = clipId.isEmpty() ? m_selected : clipId;
    if (id.isEmpty() || !m_project->findClip(id)) {
        emit message("Select the clip that the transition should lead into.");
        return;
    }
    QStringList group = m_project->linkedGroup(id);
    if (clipId.isEmpty())
        for (const QString &g : selectionGroups())
            if (!group.contains(g)) group << g;
    QList<Track> after = m_project->tracks();
    const int len = int(std::round(m_project->settings().fps()));
    bool any = false;
    for (Track &t : after) {
        for (Clip &c : t.clips) {
            if (!group.contains(c.id)) continue;
            bool adjacent = false;
            for (const Clip &o : t.clips)
                if (o.end() == c.start) adjacent = true;
            if (!adjacent && type != TransitionType::None) continue;
            c.transition = type;
            c.transitionLen = type == TransitionType::None ? 0 : std::min(len, c.length() - 1);
            any = true;
        }
    }
    if (!any) {
        emit message("A transition needs another clip right before this one on the same track.");
        return;
    }
    commitTracks(after, type == TransitionType::None ? "Remove transition" : "Add " + transitionName(type).toLower());
    if (!m_selection.contains(id)) selectClip(id);
}

void TimelineView::applyEffect(const QString &effect, const QString &clipId)
{
    if (clipId.isEmpty() && m_selection.size() > 1) {
        QList<Track> after = m_project->tracks();
        bool any = false;
        for (Track &t : after)
            for (Clip &c : t.clips)
                if (t.kind == TrackKind::Video && m_selection.contains(c.id)) {
                    ResourcesPanel::applyEffect(effect, c.props);
                    any = true;
                }
        if (any) commitTracks(after, "Add effect");
        else emit message("Effects work on video and title clips.");
        return;
    }
    QString id = clipId.isEmpty() ? m_selected : clipId;
    int ti = -1;
    if (id.isEmpty() || !m_project->findClip(id, &ti)) {
        emit message("Select a clip to add the effect to.");
        return;
    }
    if (m_project->tracks()[ti].kind == TrackKind::Audio) { // effects are visual: use the linked video
        for (const QString &g : m_project->linkedGroup(id)) {
            int gt = -1;
            if (m_project->findClip(g, &gt) && m_project->tracks()[gt].kind == TrackKind::Video) id = g;
        }
        m_project->findClip(id, &ti);
        if (m_project->tracks()[ti].kind == TrackKind::Audio) {
            emit message("Effects work on video and title clips.");
            return;
        }
    }
    QList<Track> after = m_project->tracks();
    Clip &c = after[ti].clips[after[ti].indexOf(id)];
    ResourcesPanel::applyEffect(effect, c.props);
    commitTracks(after, "Add effect");
    selectClip(id);
}

void TimelineView::toggleMarker()
{
    QList<Marker> markers = m_project->markers();
    for (int i = 0; i < markers.size(); ++i) {
        if (markers[i].frame == m_playhead) {
            markers.removeAt(i);
            commit({m_project->tracks(), markers}, "Remove marker");
            return;
        }
    }
    markers.append({m_playhead, QString("Marker %1").arg(markers.size() + 1)});
    std::sort(markers.begin(), markers.end(), [](const Marker &a, const Marker &b) { return a.frame < b.frame; });
    commit({m_project->tracks(), markers}, "Add marker");
}

void TimelineView::jumpToMarker(int direction)
{
    int best = -1;
    for (const Marker &m : m_project->markers()) {
        if (direction > 0 && m.frame > m_playhead && (best < 0 || m.frame < best)) best = m.frame;
        if (direction < 0 && m.frame < m_playhead && (best < 0 || m.frame > best)) best = m.frame;
    }
    if (best >= 0) emit seekRequested(best);
}

bool TimelineView::acceptsMedia(const Track &t, MediaType type) const
{
    return (type == MediaType::Audio) == (t.kind == TrackKind::Audio);
}

int TimelineView::targetTrackFor(int preferred, MediaType type) const
{
    const QList<Track> &ts = m_project->tracks();
    if (preferred >= 0 && preferred < ts.size() && acceptsMedia(ts[preferred], type)) return preferred;
    if (type == MediaType::Audio) {
        for (int i = 0; i < ts.size(); ++i)
            if (ts[i].kind == TrackKind::Audio) return i;
    } else {
        for (int i = ts.size() - 1; i >= 0; --i) // lowest video track (V1)
            if (ts[i].kind == TrackKind::Video) return i;
    }
    return -1;
}

int TimelineView::freeAudioTrack(const QList<Track> &ts, int start, int end) const
{
    for (int i = 0; i < ts.size(); ++i)
        if (ts[i].kind == TrackKind::Audio && !ts[i].overlaps(start, end)) return i;
    return -1;
}

static int defaultClipLength(const MediaItem &m, double fps)
{
    if (m.type == MediaType::Image) return std::min(m.durationFrames, int(fps * kImageSeconds));
    return m.durationFrames;
}

// Adds a clip for the media (plus a linked audio clip when a video has sound) to ts.
// Moves both to the end of their tracks when the requested spot is taken.
QList<Clip> TimelineView::clipsForMedia(const MediaItem &m, int start, QList<Track> &ts, int track, bool *ok)
{
    *ok = false;
    const int len = defaultClipLength(m, m_project->settings().fps());
    const bool linked = m.type == MediaType::Video && m.hasAudio;
    int audioTrack = linked ? freeAudioTrack(ts, start, start + len) : -1;

    if (ts[track].overlaps(start, start + len) || (linked && audioTrack < 0)) {
        start = ts[track].endFrame();
        if (linked) {
            audioTrack = targetTrackFor(-1, MediaType::Audio);
            start = std::max(start, ts[audioTrack].endFrame());
        }
    }

    QList<Clip> added;
    Clip c{m_project->newId("c"), m.id, start, 0, len - 1, {}, {}};
    if (linked) {
        c.linkId = m_project->newId("l");
        Clip a = c;
        a.id = m_project->newId("c");
        ts[audioTrack].clips.append(a);
        added << a;
    }
    ts[track].clips.prepend(c);
    added.prepend(c);
    sortClips(ts);
    *ok = true;
    return added;
}

void TimelineView::appendMedia(const QString &mediaId)
{
    const MediaItem *m = m_project->findMedia(mediaId);
    if (!m || !m->ready()) return;
    const int ti = targetTrackFor(-1, m->type);
    if (ti < 0) return;
    QList<Track> after = m_project->tracks();
    bool ok = false;
    const QList<Clip> added = clipsForMedia(*m, after[ti].endFrame(), after, ti, &ok);
    if (!ok) return;
    commitTracks(after, "Add clip");
    selectClip(added.first().id);
}

// ---- Keyframes ----

QPoint TimelineView::keyPos(const QRect &clipRect, const Clip &c, int frame) const
{
    return QPoint(xAt(c.start + frame - c.in), clipRect.bottom() - 9);
}

bool TimelineView::keyHit(const QPoint &pos, QString *clipId, int *index) const
{
    const QList<Track> &ts = m_project->tracks();
    for (int ti = 0; ti < ts.size(); ++ti) {
        if (ts[ti].kind != TrackKind::Video) continue;
        for (const Clip &c : ts[ti].clips) {
            if (!c.props.animate) continue;
            const QRect r(xAt(c.start), trackTop(ti) + 3, std::max(2, xAt(c.end()) - xAt(c.start)), kTrackH - 6);
            for (int i = c.props.keys.size() - 1; i >= 0; --i) {
                const int f = c.props.keys[i].frame;
                if (f < c.in || f > c.out) continue;
                const QPoint k = keyPos(r, c, f);
                if (std::abs(pos.x() - k.x()) <= 6 && std::abs(pos.y() - k.y()) <= 6) {
                    *clipId = c.id;
                    *index = i;
                    return true;
                }
            }
        }
    }
    return false;
}

void TimelineView::removeKey(const QString &clipId, int index)
{
    int ti = -1;
    const Clip *c = m_project->findClip(clipId, &ti);
    if (!c || index < 0 || index >= c->props.keys.size()) return;
    if (c->props.keys.size() == 1) {
        emit message("An animated clip keeps at least one keyframe. Turn off Animate in Properties to remove it.");
        return;
    }
    QList<Track> after = m_project->tracks();
    after[ti].clips[after[ti].indexOf(clipId)].props.keys.removeAt(index);
    m_keyClip.clear();
    m_keyIndex = -1;
    commitTracks(after, "Delete keyframe");
}

// ---- Mouse ----

void TimelineView::mousePressEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton) return;
    setFocus();
    const QPoint pos = e->position().toPoint();
    m_pressPos = pos;

    if (pos.y() < kRuler) {
        if (pos.x() >= kHeader) {
            m_mode = Mode::Scrub;
            const int mk = markerAt(pos);
            emit seekRequested(mk >= 0 ? m_project->markers()[mk].frame : frameAt(pos.x()));
        }
        return;
    }

    const int ti = trackAt(pos.y());
    if (ti < 0 && pos.x() < kHeader) return;

    if (pos.x() < kHeader) {
        if (toggleRect(QRect(0, trackTop(ti), kHeader, kTrackH)).adjusted(-3, -3, 3, 3).contains(pos)) {
            QList<Track> after = m_project->tracks();
            Track &t = after[ti];
            if (t.kind == TrackKind::Video) t.hidden = !t.hidden;
            else t.muted = !t.muted;
            commitTracks(after, t.kind == TrackKind::Video ? "Toggle track visibility" : "Toggle track mute");
        }
        return;
    }

    QString keyClip;
    int keyIndex = -1;
    if (keyHit(pos, &keyClip, &keyIndex)) {
        const Clip *kc = m_project->findClip(keyClip);
        selectClip(keyClip);
        m_keyClip = keyClip;
        m_keyIndex = keyIndex;
        m_keyDragFrame = kc->props.keys[keyIndex].frame;
        m_mode = Mode::Key;
        emit seekRequested(kc->start + m_keyDragFrame - kc->in);
        viewport()->update();
        return;
    }
    m_keyClip.clear();
    m_keyIndex = -1;

    const Hit h = hitTest(pos);
    const bool ctrl = e->modifiers() & Qt::ControlModifier;
    const bool shift = e->modifiers() & Qt::ShiftModifier;
    if (h.clip < 0) {
        // Empty space: box select (a plain click seeks and selects the gap there).
        m_mode = Mode::Band;
        m_band = QRect(pos, QSize());
        m_bandBase = (ctrl || shift) ? m_selection : QStringList();
        return;
    }

    const Clip &c = m_project->tracks()[h.track].clips[h.clip];
    if (ctrl) { // toggle this clip
        QStringList sel = m_selection;
        if (sel.contains(c.id)) sel.removeAll(c.id);
        else sel << c.id;
        setSelection(sel, c.id);
        return;
    }
    if (shift) setSelection(m_selection.contains(c.id) ? m_selection : m_selection + QStringList{c.id}, c.id);
    else if (!m_selection.contains(c.id)) selectClip(c.id);
    else setSelection(m_selection, c.id);

    m_origTracks = m_project->tracks();
    m_dragTracks = m_origTracks;
    m_dragClipId = c.id;
    m_origTrack = h.track;
    m_dragValid = true;
    m_pressFrame = frameAt(pos.x());
    m_mode = h.part == Part::LeftEdge ? Mode::TrimLeft : h.part == Part::RightEdge ? Mode::TrimRight : Mode::Move;
    // Linked video and audio always move and trim together; Detach audio separates them.
    if (m_mode == Mode::Move) m_dragGroup = selectionGroups();
    else m_dragGroup = m_project->linkedGroup(c.id);
}

void TimelineView::mouseMoveEvent(QMouseEvent *e)
{
    const QPoint pos = e->position().toPoint();

    if (m_mode == Mode::Idle) {
        const Hit h = hitTest(pos);
        const bool edge = h.part == Part::LeftEdge || h.part == Part::RightEdge;
        QString kc;
        int ki = -1;
        viewport()->setCursor(keyHit(pos, &kc, &ki) ? Qt::PointingHandCursor : edge ? Qt::SizeHorCursor : Qt::ArrowCursor);
        const int mk = markerAt(pos);
        viewport()->setToolTip(mk >= 0 ? m_project->markers()[mk].label : QString());
        return;
    }
    if (m_mode == Mode::Scrub) {
        emit seekRequested(frameAt(std::max(pos.x(), kHeader)));
        return;
    }
    if (m_mode == Mode::Key) {
        // Slide the keyframe within its clip; the playhead follows so the preview shows the pose.
        if (const Clip *c = m_project->findClip(m_keyClip)) {
            m_keyDragFrame = std::clamp(c->in + frameAt(pos.x()) - c->start, c->in, c->out);
            emit seekRequested(c->start + m_keyDragFrame - c->in);
            viewport()->update();
        }
        return;
    }
    if (m_mode == Mode::Band) {
        m_band = QRect(m_pressPos, pos).normalized();
        if (m_band.width() + m_band.height() < 4) return;
        QStringList sel = m_bandBase;
        const QList<Track> &ts = m_project->tracks();
        for (int i = 0; i < ts.size(); ++i) {
            const QRect lane(kHeader, trackTop(i) + 3, viewport()->width(), kTrackH - 6);
            for (const Clip &c : ts[i].clips) {
                const QRect r(xAt(c.start), lane.top(), xAt(c.end()) - xAt(c.start), lane.height());
                if (r.intersects(m_band) && !sel.contains(c.id)) sel << c.id;
            }
        }
        setSelection(sel, m_selected);
        viewport()->update();
        return;
    }

    int delta = int(std::round((pos.x() - m_pressPos.x()) / m_zoom));
    const Clip primary = *findIn(m_origTracks, m_dragClipId);

    // Snap points: timeline start, playhead, markers and edges of clips outside the group.
    QList<int> snaps{0, m_playhead};
    for (const Marker &m : m_project->markers()) snaps << m.frame;
    for (const Track &t : m_origTracks)
        for (const Clip &c : t.clips)
            if (!m_dragGroup.contains(c.id)) snaps << c.start << c.end();
    const int snapFrames = std::max(1, int(kSnapPx / m_zoom));
    auto snap = [&](int f) {
        for (int s : snaps)
            if (std::abs(s - f) <= snapFrames) return s - f;
        return 0;
    };

    // Clamp delta so every clip in the group stays legal.
    int lo = INT_MIN / 2, hi = INT_MAX / 2;
    for (const QString &id : m_dragGroup) {
        const Clip &o = *findIn(m_origTracks, id);
        if (m_mode == Mode::Move) {
            lo = std::max(lo, -o.start);
        } else if (m_mode == Mode::TrimLeft) {
            lo = std::max({lo, -o.in, -o.start});
            hi = std::min(hi, o.out - o.in);
        } else {
            lo = std::max(lo, o.in - o.out);
            hi = std::min(hi, m_project->maxClipFrames(o) - 1 - o.out);
        }
    }

    if (m_mode == Mode::Move) {
        const int s = snap(primary.start + delta);
        delta += s != 0 ? s : snap(primary.end() + delta);
    } else if (m_mode == Mode::TrimLeft) {
        delta += snap(primary.start + delta);
    } else {
        delta += snap(primary.end() + delta);
    }
    delta = std::clamp(delta, lo, std::max(lo, hi));

    // Selected clips of the dragged kind move between tracks together; linked partners keep theirs.
    int trackDelta = 0;
    const TrackKind kind = m_origTracks[m_origTrack].kind;
    if (m_mode == Mode::Move) {
        const int hover = trackAt(pos.y());
        if (hover >= 0 && m_origTracks[hover].kind == kind) trackDelta = hover - m_origTrack;
    }

    m_dragTracks = m_origTracks;
    m_dragValid = true;
    QList<QPair<int, Clip>> moved;
    for (const QString &id : m_dragGroup) {
        int ti = -1;
        Clip c = *findIn(m_origTracks, id, &ti);
        m_dragTracks[ti].clips.removeAt(m_dragTracks[ti].indexOf(id));
        if (m_mode == Mode::Move) {
            c.start += delta;
            if (trackDelta && m_origTracks[ti].kind == kind && (m_selection.contains(id) || id == m_dragClipId)) {
                const int nt = ti + trackDelta;
                if (nt < 0 || nt >= m_origTracks.size() || m_origTracks[nt].kind != kind) m_dragValid = false;
                else ti = nt;
            }
        } else if (m_mode == Mode::TrimLeft) {
            c.in += delta;
            c.start += delta;
        } else {
            c.out += delta;
        }
        moved.append({ti, c});
    }
    for (const auto &[ti, c] : moved) {
        if (m_dragTracks[ti].overlaps(c.start, c.end())) m_dragValid = false;
        m_dragTracks[ti].clips.append(c);
    }
    viewport()->update();
}

void TimelineView::mouseReleaseEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton) return;
    const Mode mode = m_mode;
    m_mode = Mode::Idle;
    const QPoint pos = e->position().toPoint();
    const bool clicked = (pos - m_pressPos).manhattanLength() < 4;

    if (mode == Mode::Key) {
        int ti = -1;
        const Clip *c = m_project->findClip(m_keyClip, &ti);
        if (!c || m_keyIndex < 0 || m_keyIndex >= c->props.keys.size() || c->props.keys[m_keyIndex].frame == m_keyDragFrame) {
            viewport()->update();
            return;
        }
        QList<Track> after = m_project->tracks();
        ClipProps &p = after[ti].clips[after[ti].indexOf(c->id)].props;
        Keyframe k = p.keys.takeAt(m_keyIndex);
        k.frame = m_keyDragFrame;
        p.keys.removeIf([&](const Keyframe &o) { return o.frame == k.frame; }); // dropped onto another: replace it
        int i = 0;
        while (i < p.keys.size() && p.keys[i].frame < k.frame) ++i;
        p.keys.insert(i, k);
        m_keyIndex = i;
        commitTracks(after, "Move keyframe");
        return;
    }

    if (mode == Mode::Band) {
        m_band = QRect();
        if (clicked) {
            if (m_bandBase.isEmpty()) setSelection({});
            const int ti = trackAt(pos.y());
            const int frame = frameAt(pos.x());
            int gs = 0, ge = 0;
            m_gapTrack = gapAt(ti, frame, &gs, &ge) ? ti : -1;
            m_gapStart = gs;
            m_gapEnd = ge;
            emit seekRequested(frame);
        }
        viewport()->update();
        return;
    }
    if (mode == Mode::Move || mode == Mode::TrimLeft || mode == Mode::TrimRight) {
        bool changed = false;
        for (const QString &id : m_dragGroup) {
            int t0 = -1, t1 = -1;
            const Clip *a = findIn(m_origTracks, id, &t0);
            const Clip *b = findIn(m_dragTracks, id, &t1);
            if (a && b && (t0 != t1 || a->start != b->start || a->in != b->in || a->out != b->out)) changed = true;
        }
        if (changed && m_dragValid) {
            QList<Track> after = m_dragTracks;
            sortClips(after);
            commitTracks(after, mode == Mode::Move ? "Move clip" : "Trim clip");
        } else if (!changed && clicked && mode == Mode::Move && !(e->modifiers() & Qt::ShiftModifier)) {
            selectClip(m_dragClipId); // plain click inside a multi-selection keeps just this clip
        }
    }
    m_dragTracks.clear();
    m_origTracks.clear();
    viewport()->update();
}

void TimelineView::keyPressEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Delete || e->key() == Qt::Key_Backspace) {
        deleteSelected(e->modifiers() & Qt::ShiftModifier);
    } else if (e->key() == Qt::Key_Escape) {
        setSelection({});
        m_gapTrack = -1;
        viewport()->update();
    } else if (e->key() == Qt::Key_A && (e->modifiers() & Qt::ControlModifier)) {
        selectAll();
    } else {
        QAbstractScrollArea::keyPressEvent(e);
    }
}

void TimelineView::mouseDoubleClickEvent(QMouseEvent *e)
{
    const QPoint pos = e->position().toPoint();
    const int mk = markerAt(pos);
    if (mk >= 0) {
        bool ok = false;
        const QString label = QInputDialog::getText(this, "Rename marker", "Label", QLineEdit::Normal,
                                                    m_project->markers()[mk].label, &ok);
        if (ok) {
            QList<Marker> markers = m_project->markers();
            markers[mk].label = label;
            commit({m_project->tracks(), markers}, "Rename marker");
        }
        return;
    }
    const Hit h = hitTest(pos);
    if (h.clip >= 0) emit seekRequested(m_project->tracks()[h.track].clips[h.clip].start);
}

void TimelineView::contextMenuEvent(QContextMenuEvent *e)
{
    const QPoint pos = viewport()->mapFrom(this, e->pos());
    QMenu menu(this);

    if (pos.y() < kRuler) {
        const int mk = markerAt(pos);
        if (mk >= 0) {
            menu.addAction("Rename marker…", this, [this, pos] {
                QMouseEvent fake(QEvent::MouseButtonDblClick, QPointF(pos), QPointF(mapToGlobal(pos)), Qt::LeftButton,
                                 Qt::LeftButton, Qt::NoModifier);
                mouseDoubleClickEvent(&fake);
            });
            menu.addAction("Delete marker", this, [this, mk] {
                QList<Marker> markers = m_project->markers();
                markers.removeAt(mk);
                commit({m_project->tracks(), markers}, "Remove marker");
            });
        } else {
            const int frame = frameAt(pos.x());
            menu.addAction("Add marker here", this, [this, frame] {
                emit seekRequested(frame);
                m_playhead = frame;
                toggleMarker();
            });
        }
        menu.exec(e->globalPos());
        return;
    }
    {
        QString kc;
        int ki = -1;
        if (keyHit(pos, &kc, &ki)) {
            selectClip(kc);
            m_keyClip = kc;
            m_keyIndex = ki;
            viewport()->update();
            menu.addAction("Delete keyframe", this, [this, kc, ki] { removeKey(kc, ki); });
            menu.exec(e->globalPos());
            return;
        }
    }

    const int ti = trackAt(pos.y());
    int gs = 0, ge = 0;
    if (pos.x() >= kHeader && ti >= 0 && hitTest(pos).clip < 0 && gapAt(ti, frameAt(pos.x()), &gs, &ge)) {
        m_gapTrack = ti;
        m_gapStart = gs;
        m_gapEnd = ge;
        setSelection({});
        viewport()->update();
        const double secs = (ge - gs) / m_project->settings().fps();
        menu.addAction(QString("Remove empty space (%1 s) on %2").arg(secs, 0, 'f', 1).arg(m_project->tracks()[ti].name), this,
                       [this, ti, gs, ge] { removeGap(ti, gs, ge); });
        menu.addSeparator();
    }
    if (pos.x() < kHeader || ti < 0 || hitTest(pos).clip < 0) {
        menu.addAction("Add video track", this, [this] { addTrack(TrackKind::Video); });
        menu.addAction("Add audio track", this, [this] { addTrack(TrackKind::Audio); });
        if (ti >= 0) {
            menu.addSeparator();
            QAction *rm = menu.addAction(QString("Remove track %1").arg(m_project->tracks()[ti].name), this,
                                         [this, ti] { removeTrack(ti); });
            int same = 0;
            for (const Track &t : m_project->tracks()) same += t.kind == m_project->tracks()[ti].kind;
            rm->setEnabled(same > 1);
        }
        menu.exec(e->globalPos());
        return;
    }

    const Hit h = hitTest(pos);
    if (h.clip < 0) return;
    const QString hid = m_project->tracks()[h.track].clips[h.clip].id;
    if (!m_selection.contains(hid)) selectClip(hid);
    else setSelection(m_selection, hid);
    menu.addAction("Split at playhead", this, &TimelineView::splitAtPlayhead);
    menu.addAction(m_selection.size() > 1 ? QString("Delete %1 clips").arg(m_selection.size()) : QString("Delete"), this,
                   [this] { deleteSelected(false); });
    menu.addAction("Ripple delete", this, [this] { deleteSelected(true); });
    menu.addSeparator();
    QMenu *trans = menu.addMenu("Transition from previous clip");
    for (TransitionType tt : {TransitionType::None, TransitionType::Dissolve, TransitionType::FadeBlack, TransitionType::Slide}) {
        QAction *a = trans->addAction(transitionName(tt), this, [this, tt] { applyTransition(tt); });
        a->setCheckable(true);
        a->setChecked(m_project->findClip(m_selected)->transition == tt);
    }
    if (!(m_project->findClip(m_selected)->props == ClipProps())) {
        menu.addAction("Remove effects", this, [this] {
            int ti = -1;
            if (!m_project->findClip(m_selected, &ti)) return;
            QList<Track> after = m_project->tracks();
            ClipProps &p = after[ti].clips[after[ti].indexOf(m_selected)].props;
            const ClipProps d;
            p.blur = d.blur;
            p.brightness = d.brightness;
            p.contrast = d.contrast;
            p.saturation = d.saturation;
            p.zoomFrom = d.zoomFrom;
            p.zoomTo = d.zoomTo;
            p.focusX = d.focusX;
            p.focusY = d.focusY;
            commitTracks(after, "Remove effects");
        });
    }
    if (selectionGroups().size() > m_selection.size() || m_project->linkedGroup(m_selected).size() > 1) {
        menu.addSeparator();
        menu.addAction("Detach audio", this, &TimelineView::detachAudio);
    }
    menu.exec(e->globalPos());
}

void TimelineView::wheelEvent(QWheelEvent *e)
{
    const int dy = e->angleDelta().y();
    if (e->modifiers() & Qt::ControlModifier) {
        setZoom(m_zoom * (dy > 0 ? 1.2 : 1 / 1.2));
    } else if (e->modifiers() & (Qt::ShiftModifier | Qt::AltModifier)) {
        verticalScrollBar()->setValue(verticalScrollBar()->value() - (dy != 0 ? dy : e->angleDelta().x()) / 4);
    } else {
        const int dx = e->angleDelta().x() != 0 ? e->angleDelta().x() : dy;
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() - dx);
    }
    e->accept();
}

// ---- Drag and drop from the media bin ----

void TimelineView::dragEnterEvent(QDragEnterEvent *e)
{
    if (e->mimeData()->hasFormat(kMediaMime) || e->mimeData()->hasFormat(kResourceMime)) e->acceptProposedAction();
    else e->ignore();
}

// Clip a transition or effect dropped at pos goes to. A transition goes to the clip whose start is nearest.
QString TimelineView::resourceTarget(const QString &resource, const QPoint &pos) const
{
    const Hit h = hitTest(pos);
    if (h.clip < 0) return {};
    const Track &t = m_project->tracks()[h.track];
    const Clip &c = t.clips[h.clip];
    if (resource.startsWith("transition:") && pos.x() > (xAt(c.start) + xAt(c.end())) / 2) {
        for (const Clip &o : t.clips)
            if (o.start == c.end()) return o.id;
    }
    return c.id;
}

void TimelineView::dragMoveEvent(QDragMoveEvent *e)
{
    if (e->mimeData()->hasFormat(kResourceMime)) {
        const QString res = QString::fromUtf8(e->mimeData()->data(kResourceMime));
        const QPoint pos = e->position().toPoint();
        m_dropTrack = -1;
        m_dropClip.clear();
        if (res.startsWith("title:")) {
            const int ti = trackAt(pos.y());
            m_dropTrack = ti >= 0 && m_project->tracks()[ti].kind == TrackKind::Video ? ti : targetTrackFor(-1, MediaType::Video);
            m_dropFrame = frameAt(std::max(pos.x(), kHeader));
            m_dropLength = int(std::round(m_project->settings().fps() * kImageSeconds));
        } else {
            m_dropClip = resourceTarget(res, pos);
        }
        e->acceptProposedAction();
        viewport()->update();
        return;
    }
    const QString id = QString::fromUtf8(e->mimeData()->data(kMediaMime));
    const MediaItem *m = m_project->findMedia(id);
    if (!m || !m->ready()) {
        e->ignore();
        return;
    }
    const QPoint pos = e->position().toPoint();
    m_dropTrack = targetTrackFor(trackAt(pos.y()), m->type);
    m_dropFrame = frameAt(std::max(pos.x(), kHeader));
    m_dropLength = defaultClipLength(*m, m_project->settings().fps());
    e->acceptProposedAction();
    viewport()->update();
}

void TimelineView::dragLeaveEvent(QDragLeaveEvent *)
{
    m_dropTrack = -1;
    m_dropClip.clear();
    viewport()->update();
}

void TimelineView::dropEvent(QDropEvent *e)
{
    if (e->mimeData()->hasFormat(kResourceMime)) {
        const QString res = QString::fromUtf8(e->mimeData()->data(kResourceMime));
        const int ti = m_dropTrack, frame = m_dropFrame;
        const QString target = resourceTarget(res, e->position().toPoint());
        m_dropTrack = -1;
        m_dropClip.clear();
        viewport()->update();
        if (res.startsWith("title:")) useResource(res, frame, ti);
        else if (!target.isEmpty()) useResource(res, -1, -1, target);
        else emit message("Drop transitions and effects onto a clip.");
        e->acceptProposedAction();
        return;
    }
    const QString id = QString::fromUtf8(e->mimeData()->data(kMediaMime));
    const MediaItem *m = m_project->findMedia(id);
    const int ti = m_dropTrack;
    m_dropTrack = -1;
    viewport()->update();
    if (!m || !m->ready() || ti < 0) return;

    QList<Track> after = m_project->tracks();
    bool ok = false;
    const QList<Clip> added = clipsForMedia(*m, m_dropFrame, after, ti, &ok);
    if (!ok) return;
    commitTracks(after, "Add clip");
    selectClip(added.first().id);
    e->acceptProposedAction();
}

// ---- Painting ----

void TimelineView::paintRuler(QPainter &p)
{
    const int w = viewport()->width();
    p.fillRect(QRect(0, 0, w, kRuler), themeColor("timeline.ruler"));

    const double fps = m_project->settings().fps();
    const int f = std::max(1, int(std::round(fps)));
    const int steps[] = {1, 2, 5, 10, f, 2 * f, 5 * f, 10 * f, 15 * f, 30 * f, 60 * f, 120 * f, 300 * f, 600 * f, 1800 * f, 3600 * f};
    int step = steps[std::size(steps) - 1];
    for (int s : steps)
        if (s * m_zoom >= 80) { step = s; break; }
    const int minor = step >= 5 ? step / 5 : step;

    const int first = frameAt(kHeader);
    const int last = frameAt(w) + 1;
    QFont font = p.font();
    font.setPointSizeF(8);
    p.setFont(font);
    for (int fr = (first / minor) * minor; fr <= last; fr += minor) {
        const int x = xAt(fr);
        if (x < kHeader) continue;
        const bool major = fr % step == 0;
        p.setPen(major ? themeColor("text.secondary") : themeColor("border"));
        p.drawLine(x, kRuler - (major ? 10 : 5), x, kRuler - 1);
        if (major) p.drawText(x + 4, 4, 120, kRuler - 8, Qt::AlignLeft | Qt::AlignTop, Timecode::format(fr, fps, step < f));
    }

    // Markers: small flag with its label.
    const QColor mc = themeColor("marker");
    for (const Marker &m : m_project->markers()) {
        const int x = xAt(m.frame);
        if (x < kHeader - 4 || x > w) continue;
        QPainterPath flag;
        flag.moveTo(x - 4, kRuler - 14);
        flag.lineTo(x + 4, kRuler - 14);
        flag.lineTo(x + 4, kRuler - 6);
        flag.lineTo(x, kRuler - 2);
        flag.lineTo(x - 4, kRuler - 6);
        flag.closeSubpath();
        p.fillPath(flag, mc);
        if (m_zoom * 30 > 20) {
            p.setPen(mc);
            p.drawText(x + 7, kRuler - 15, 140, 12, Qt::AlignLeft | Qt::AlignVCenter, m.label);
        }
    }

    p.setPen(themeColor("border"));
    p.drawLine(0, kRuler - 1, w, kRuler - 1);
}

void TimelineView::paintClip(QPainter &p, const Track &t, const Clip &c, int row, bool ghost, bool invalid, bool linkedSel)
{
    const int x0 = xAt(c.start), x1 = xAt(c.end());
    const QRect r(x0, trackTop(row) + 3, std::max(2, x1 - x0), kTrackH - 6);
    if (r.right() < kHeader || r.left() > viewport()->width()) return;

    const bool video = t.kind == TrackKind::Video;
    QColor fill = themeColor(c.isTitle ? "clip.title" : video ? "clip.video" : "clip.audio");
    if (ghost) fill.setAlpha(120);
    p.fillRect(r, fill);

    p.save();
    p.setClipRect(r.adjusted(1, 1, -1, -1).intersected(QRect(kHeader, kRuler, viewport()->width(), viewport()->height())));
    const MediaItem *m = m_project->findMedia(c.mediaId);
    if (video && m && !ghost) {
        const QImage thumb = m_project->thumbnail(m->id);
        if (!thumb.isNull() && r.width() > 24) {
            const QImage s = thumb.scaledToHeight(r.height() - 2, Qt::SmoothTransformation);
            p.setOpacity(0.55);
            for (int x = r.left() + 1; x < r.right() && x < viewport()->width(); x += s.width() + 1)
                if (x + s.width() >= kHeader) p.drawImage(x, r.top() + 1, s);
            p.setOpacity(1.0);
        }
    } else if (!video && m && !ghost) {
        const QVector<quint8> *pk = m_project->peaks(m->id);
        const int mid = r.center().y() + 6;
        const double amp = (r.height() - 16) / 2.0 * std::min(2.0, c.props.volume);
        p.setPen(themeColor("waveform"));
        if (pk && !pk->isEmpty()) {
            const int xs = std::max(r.left(), kHeader), xe = std::min(r.right(), viewport()->width());
            for (int x = xs; x < xe; ++x) {
                // Clip frames are speed-adjusted; peaks are per source frame.
                const double f0 = (c.in + (x - x0) / m_zoom) * c.props.speed;
                const double f1 = (c.in + (x + 1 - x0) / m_zoom) * c.props.speed;
                int peak = 0;
                for (int f = int(f0); f <= int(f1) && f < pk->size(); ++f) peak = std::max(peak, int((*pk)[std::max(0, f)]));
                const int hh = int(peak / 255.0 * amp);
                p.drawLine(x, mid - hh, x, mid + hh);
            }
        } else {
            p.drawLine(r.left(), mid, r.right(), mid);
        }
    }
    // Fade ramps.
    if (!ghost && (c.props.fadeIn > 0 || c.props.fadeOut > 0)) {
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(themeColor("text.primary"), 1));
        if (c.props.fadeIn > 0) p.drawLine(r.left(), r.bottom(), r.left() + int(c.props.fadeIn * m_zoom), r.top());
        if (c.props.fadeOut > 0) p.drawLine(r.right() - int(c.props.fadeOut * m_zoom), r.top(), r.right(), r.bottom());
        p.setRenderHint(QPainter::Antialiasing, false);
    }
    // Transition from the previous clip: shaded band at the start.
    if (!ghost && c.transition != TransitionType::None && c.transitionLen > 0) {
        QColor tc = themeColor("clip.transition");
        tc.setAlpha(110);
        const QRect band(r.left(), r.top(), std::max(4, int(c.transitionLen * m_zoom)), r.height());
        p.fillRect(band, tc);
        p.setPen(QPen(themeColor("text.primary"), 1));
        p.drawLine(band.bottomLeft(), band.topRight());
    }
    if ((m || c.isTitle) && r.width() > 30) {
        p.setPen(themeColor("text.primary"));
        const QRect tr = r.adjusted(6, 3, -6, 0);
        QString name = c.isTitle ? "T  " + c.title.text.section('\n', 0, 0) : m->name;
        ClipProps fx = c.props, plain;
        fx.speed = plain.speed; fx.volume = plain.volume; fx.fadeIn = 0; fx.fadeOut = 0; fx.opacity = plain.opacity;
        fx.scale = plain.scale; fx.x = 0; fx.y = 0; fx.cropL = fx.cropR = fx.cropT = fx.cropB = 0;
        fx.rotation = 0; fx.animate = false; fx.keys.clear();
        if (!(fx == plain)) name += "  fx";
        if (!qFuzzyCompare(c.props.speed, 1.0)) name += QString("  %1%").arg(qRound(c.props.speed * 100));
        if (!c.linkId.isEmpty()) name.prepend(QString::fromUtf8("⚭ "));
        name = p.fontMetrics().elidedText(name, Qt::ElideRight, tr.width());
        QColor plate = fill;
        plate.setAlpha(210);
        p.fillRect(QRect(tr.left() - 3, tr.top() - 1, p.fontMetrics().horizontalAdvance(name) + 6, p.fontMetrics().height() + 2), plate);
        p.drawText(tr, Qt::AlignLeft | Qt::AlignTop, name);
    }
    p.restore();

    if (!c.id.isEmpty() && c.id == m_dropClip) {
        p.setPen(QPen(themeColor("accent"), 3));
        p.drawRect(r.adjusted(1, 1, -1, -1));
    } else if (invalid) {
        p.setPen(QPen(themeColor("danger"), 2, Qt::DashLine));
        p.drawRect(r.adjusted(1, 1, -1, -1));
    } else if (m_selection.contains(c.id)) {
        p.setPen(QPen(themeColor("clip.selectedOutline"), 2));
        p.drawRect(r.adjusted(1, 1, -1, -1));
    } else if (linkedSel) {
        p.setPen(QPen(themeColor("clip.selectedOutline"), 1, Qt::DashLine));
        p.drawRect(r.adjusted(0, 0, -1, -1));
    } else {
        p.setPen(themeColor("border"));
        p.drawRect(r.adjusted(0, 0, -1, -1));
    }
    // Keyframes: squares on a thin line across the animated span, drawn over the clip edges.
    p.save();
    p.setClipRect(QRect(kHeader, kRuler, viewport()->width() - kHeader, viewport()->height() - kRuler));
    if (video && !ghost && c.props.animate && !c.props.keys.isEmpty()) {
        QList<int> frames;
        for (int i = 0; i < c.props.keys.size(); ++i)
            frames << (m_mode == Mode::Key && c.id == m_keyClip && i == m_keyIndex ? m_keyDragFrame : c.props.keys[i].frame);
        int lo = INT_MAX, hi = INT_MIN;
        for (int f : frames)
            if (f >= c.in && f <= c.out) { lo = std::min(lo, f); hi = std::max(hi, f); }
        if (lo <= hi) {
            QColor line = themeColor("accent");
            line.setAlpha(150);
            p.setPen(QPen(line, 2));
            p.drawLine(keyPos(r, c, lo), keyPos(r, c, hi));
        }
        for (int i = 0; i < frames.size(); ++i) {
            if (frames[i] < c.in || frames[i] > c.out) continue;
            const QPoint k = keyPos(r, c, frames[i]);
            const bool sel = c.id == m_keyClip && i == m_keyIndex && m_selection.contains(c.id);
            p.setPen(QPen(themeColor("bg.app"), 1));
            p.setBrush(sel ? QColor(Qt::white) : themeColor("accent"));
            p.drawRect(QRect(k - QPoint(4, 4), QSize(8, 8)));
        }
        p.setBrush(Qt::NoBrush);
    }
    p.restore();
}

void TimelineView::paintEvent(QPaintEvent *)
{
    QPainter p(viewport());
    const int w = viewport()->width();
    const int h = viewport()->height();
    p.fillRect(viewport()->rect(), themeColor("timeline.bg"));

    const QList<Track> &ts = tracks();
    const QStringList selGroup = selectionGroups();
    const bool dragging = m_mode == Mode::Move || m_mode == Mode::TrimLeft || m_mode == Mode::TrimRight;

    // Track lanes and clips.
    p.save();
    p.setClipRect(QRect(kHeader, kRuler, w - kHeader, h - kRuler));
    for (int i = 0; i < ts.size(); ++i) {
        const int y = trackTop(i);
        if (y > h || y + kTrackH < kRuler) continue;
        p.setPen(themeColor("border"));
        p.drawLine(kHeader, y + kTrackH - 1, w, y + kTrackH - 1);
        if (i == m_gapTrack) { // selected empty space
            QColor g = themeColor("accent");
            g.setAlpha(45);
            const QRect gr(xAt(m_gapStart), y + 3, xAt(m_gapEnd) - xAt(m_gapStart), kTrackH - 6);
            p.fillRect(gr, g);
            g.setAlpha(160);
            p.setPen(QPen(g, 1, Qt::DashLine));
            p.drawRect(gr.adjusted(0, 0, -1, -1));
        }
        for (const Clip &c : ts[i].clips) {
            const bool inDrag = dragging && m_dragGroup.contains(c.id);
            paintClip(p, ts[i], c, i, false, inDrag && !m_dragValid, selGroup.contains(c.id));
        }
    }
    if (m_mode == Mode::Band && m_band.width() + m_band.height() >= 4) {
        QColor b = themeColor("accent");
        p.setPen(QPen(b, 1));
        b.setAlpha(35);
        p.setBrush(b);
        p.drawRect(m_band);
        p.setBrush(Qt::NoBrush);
    }
    if (m_dropTrack >= 0 && m_dropTrack < ts.size())
        paintClip(p, ts[m_dropTrack], Clip{"", "", m_dropFrame, 0, m_dropLength - 1, {}, {}}, m_dropTrack, true, false, false);
    p.restore();

    // Track headers.
    p.save();
    p.setClipRect(QRect(0, kRuler, kHeader, h - kRuler));
    for (int i = 0; i < ts.size(); ++i) {
        const Track &t = ts[i];
        const QRect r(0, trackTop(i), kHeader, kTrackH);
        if (r.top() > h || r.bottom() < kRuler) continue;
        p.fillRect(r, themeColor("bg.panel"));
        p.setPen(themeColor("border"));
        p.drawLine(r.right(), r.top(), r.right(), r.bottom());
        p.drawLine(r.left(), r.bottom(), r.right(), r.bottom());
        // Kind color strip, name, and the visibility/mute toggle.
        p.fillRect(QRect(r.left(), r.top() + 6, 3, kTrackH - 12),
                   themeColor(t.kind == TrackKind::Video ? "clip.video" : "clip.audio").lighter(150));
        p.setPen(themeColor("text.primary"));
        QFont f = p.font();
        f.setBold(true);
        p.setFont(f);
        p.drawText(r.adjusted(12, 0, -40, 0), Qt::AlignLeft | Qt::AlignVCenter, t.name);
        f.setBold(false);
        p.setFont(f);
        const bool off = t.kind == TrackKind::Video ? t.hidden : t.muted;
        const QString icon = t.kind == TrackKind::Video ? (off ? "eye-off" : "eye") : (off ? "mute" : "volume");
        const QRect toggle = toggleRect(r);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(off ? themeColor("danger").darker(220) : themeColor("bg.elevated"));
        p.drawRoundedRect(toggle, 5, 5);
        p.setRenderHint(QPainter::Antialiasing, false);
        p.drawPixmap(toggle.center() - QPoint(8, 8),
                     Icons::icon(icon, off ? themeColor("danger") : themeColor("text.secondary")).pixmap(16, 16));
    }
    p.restore();

    p.fillRect(QRect(0, 0, kHeader, kRuler), themeColor("bg.app"));
    p.save();
    p.setClipRect(QRect(kHeader - 5, 0, w - kHeader + 5, kRuler));
    paintRuler(p);
    p.restore();
    p.setPen(themeColor("border"));
    p.drawLine(kHeader - 1, 0, kHeader - 1, kRuler);

    // Playhead.
    const int px = xAt(m_playhead);
    if (px >= kHeader && px <= w) {
        const QColor c = themeColor("playhead");
        p.setPen(QPen(c, 1));
        p.drawLine(px, kRuler - 8, px, h);
        QPainterPath head;
        head.moveTo(px - 6, kRuler - 12);
        head.lineTo(px + 6, kRuler - 12);
        head.lineTo(px, kRuler - 4);
        head.closeSubpath();
        p.setRenderHint(QPainter::Antialiasing);
        p.fillPath(head, c);
    }
}
