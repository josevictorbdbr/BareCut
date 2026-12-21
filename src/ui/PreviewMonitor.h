#pragma once

#include <QImage>
#include <QWidget>

class Player;
class QComboBox;
class QLabel;
class QToolButton;
class QSlider;
class QTimer;

class VideoSurface : public QWidget
{
    Q_OBJECT
public:
    explicit VideoSurface(QWidget *parent = nullptr);
    void setImage(const QImage &img);
    void setProjectSize(QSize size);
    void setZoom(double zoom); // 0 = fit the widget, else project pixels per screen pixel
    void setSafeAreas(bool on);
    // Box of the selected clip in project pixels (before rotation), drawn with handles; an empty rect hides it.
    void setOverlay(const QRectF &projectRect, double rotation = 0);
    int shownLongSide() const; // long side of the picture on screen, in device pixels

signals:
    void keyPressed(int key, Qt::KeyboardModifiers mods);
    void doubleClicked();
    void mouseMoved();
    void resized();
    // Dragging the overlay: offset in project pixels, scale factor and rotation in degrees, all relative to the press.
    void overlayEdited(QPointF offset, double scale, double rotation, bool finished);

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void mouseDoubleClickEvent(QMouseEvent *) override;
    void keyPressEvent(QKeyEvent *) override;

private:
    QRect frameRect() const;
    QRectF overlayWidgetRect() const; // unrotated, includes the drag in progress
    double overlayAngle() const { return m_rotation + m_dragRotation; }
    QPointF toOverlay(const QPointF &pos) const; // widget point in the box's unrotated space
    int handleAt(const QPointF &pos) const; // -1 none, 0..3 corners, 4 rotation
    bool overlayContains(const QPointF &pos) const;

    enum class Drag { None, Pan, Move, Scale, Rotate };
    QRectF m_overlay;
    double m_rotation = 0;
    Drag m_drag = Drag::None;
    QPointF m_dragOffset;   // project pixels
    double m_dragScale = 1.0;
    double m_dragRotation = 0;

    QImage m_image;
    QSize m_projectSize{1920, 1080};
    double m_zoom = 0;
    bool m_safe = false;
    QPoint m_pan;       // offset of the frame center when zoomed in
    QPoint m_dragStart;
    QPoint m_panStart;
};

// Video surface plus transport controls (start, prev frame, play, next frame, end, timecode) and view controls.
class PreviewMonitor : public QWidget
{
    Q_OBJECT
public:
    PreviewMonitor(Player *player, QWidget *parent = nullptr);
    void setFps(double fps) { m_fps = fps; updateTimecode(); }
    void setProjectSize(QSize size);
    void toggleFullscreen();
    VideoSurface *surface() const { return m_surface; }

signals:
    void qualityChanged(int longSide); // 0 = full project size
    void snapshotRequested();

private:
    void updateTimecode();
    void handleKey(int key, Qt::KeyboardModifiers mods);
    void buildFullscreenBar();
    void placeFullscreenBar();
    void wakeFullscreenBar(); // shows the bar and restarts its hide timer
    void updateQuality();

    Player *m_player;
    VideoSurface *m_surface;
    QToolButton *m_playBtn;
    QLabel *m_timecode;
    QComboBox *m_zoom;
    QComboBox *m_quality;
    QTimer *m_qualityTimer;
    int m_longSide = -1; // last size sent with qualityChanged
    double m_fps = 30.0;
    bool m_fullscreen = false;
    // Playback controls floating over the fullscreen picture.
    QWidget *m_fsBar = nullptr;
    QToolButton *m_fsPlay = nullptr;
    QSlider *m_fsSlider = nullptr;
    QLabel *m_fsTime = nullptr;
    QTimer *m_fsHide = nullptr;
};
