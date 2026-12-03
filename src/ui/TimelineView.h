#pragma once

#include "core/Project.h"

#include <QAbstractScrollArea>

class QUndoStack;

// Custom-painted timeline: ruler with markers, track headers, clips and playhead in one widget.
class TimelineView : public QAbstractScrollArea
{
    Q_OBJECT
public:
    TimelineView(Project *project, QUndoStack *undo, QWidget *parent = nullptr);

    int playhead() const { return m_playhead; }
    void setPlayhead(int frame);

    double zoom() const { return m_zoom; }  // pixels per frame
    void setZoom(double pxPerFrame);
    void zoomIn() { setZoom(m_zoom * 1.25); }
    void zoomOut() { setZoom(m_zoom / 1.25); }
    void zoomToFit();
    static double minZoom() { return 0.02; }
    static double maxZoom() { return 40.0; }

    QString selectedClip() const { return m_selected; } // primary selection
    QStringList selectedClips() const { return m_selection; }
    void selectClip(const QString &id);
    void setSelection(const QStringList &ids, const QString &primary = {});
    void selectAll();

    void splitAtPlayhead();
    void removeGap(int track, int start, int end); // closes empty space on one track
    void deleteSelected(bool ripple = false);
    void detachAudio();
    void appendMedia(const QString &mediaId);
    void addTrack(TrackKind kind);
    void removeTrack(int index);

    // Resources (see ResourcesPanel): frame/track/clip default to the playhead and selection.
    void useResource(const QString &resource, int frame = -1, int track = -1, const QString &clipId = {});
    void addTitle(const QString &preset, int frame = -1, int track = -1);
    void applyTransition(TransitionType type, const QString &clipId = {});
    void applyEffect(const QString &effect, const QString &clipId = {});

    void toggleMarker();
    void jumpToMarker(int direction); // -1 previous, +1 next

    // Applies a change to the timeline as one undo step.
    void commit(const TimelineState &after, const QString &text, const QString &mergeKey = {});

signals:
    void seekRequested(int frame);
    void zoomChanged(double pxPerFrame);
    void selectionChanged(const QString &clipId);
    void message(const QString &text);

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void mouseDoubleClickEvent(QMouseEvent *) override;
    void contextMenuEvent(QContextMenuEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void wheelEvent(QWheelEvent *) override;
    void dragEnterEvent(QDragEnterEvent *) override;
    void dragMoveEvent(QDragMoveEvent *) override;
    void dragLeaveEvent(QDragLeaveEvent *) override;
    void dropEvent(QDropEvent *) override;
    void scrollContentsBy(int, int) override { viewport()->update(); }

private:
    enum class Part { None, Body, LeftEdge, RightEdge };
    enum class Mode { Idle, Scrub, Band, Move, TrimLeft, TrimRight, Key };
    struct Hit {
        int track = -1;
        int clip = -1;
        Part part = Part::None;
    };

    const QList<Track> &tracks() const;
    Hit hitTest(const QPoint &pos) const;
    int frameAt(int x) const;
    int xAt(int frame) const;
    int trackAt(int y) const;
    int trackTop(int index) const;
    int markerAt(const QPoint &pos) const;
    bool gapAt(int track, int frame, int *start, int *end) const;
    QStringList selectionGroups() const; // selected clips plus their linked partners
    void updateScrollRange();
    void commitTracks(const QList<Track> &tracks, const QString &text);
    bool acceptsMedia(const Track &t, MediaType type) const;
    int targetTrackFor(int preferred, MediaType type) const;
    int freeAudioTrack(const QList<Track> &ts, int start, int end) const;
    QList<Clip> clipsForMedia(const MediaItem &m, int start, QList<Track> &ts, int videoTrack, bool *ok);
    void paintRuler(QPainter &p);
    void paintClip(QPainter &p, const Track &t, const Clip &c, int row, bool ghost, bool invalid, bool linkedSel);
    QString resourceTarget(const QString &resource, const QPoint &pos) const;
    // Keyframe squares of animated clips.
    QPoint keyPos(const QRect &clipRect, const Clip &c, int frame) const;
    bool keyHit(const QPoint &pos, QString *clipId, int *index) const;
    void removeKey(const QString &clipId, int index);

    Project *m_project;
    QUndoStack *m_undo;
    int m_playhead = 0;
    double m_zoom = 2.0;
    QString m_selected;
    QStringList m_selection;
    QStringList m_bandBase;  // selection before a Ctrl+box select
    QRect m_band;
    int m_gapTrack = -1;     // selected empty space
    int m_gapStart = 0;
    int m_gapEnd = 0;

    // Drag state. While dragging, m_dragTracks holds the edited copy; the model is untouched until release.
    Mode m_mode = Mode::Idle;
    QList<Track> m_dragTracks;
    bool m_dragValid = true;
    QString m_dragClipId;
    QStringList m_dragGroup; // clip ids that move/trim together
    int m_pressFrame = 0;
    QPoint m_pressPos;
    QList<Track> m_origTracks;
    int m_origTrack = -1;

    // Selected keyframe and the frame it is being dragged to.
    QString m_keyClip;
    int m_keyIndex = -1;
    int m_keyDragFrame = 0;

    // External drop preview.
    int m_dropTrack = -1;
    int m_dropFrame = -1;
    int m_dropLength = 0;
    QString m_dropClip; // clip a dragged transition or effect would go to
};
