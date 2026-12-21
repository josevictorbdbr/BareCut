#include "PreviewMonitor.h"

#include "core/Timecode.h"
#include "engine/Player.h"
#include "Icons.h"
#include "theme/ThemeManager.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QLineF>
#include <QLabel>
#include <QPainter>
#include <QToolButton>
#include <QTransform>
#include <QProxyStyle>
#include <QSlider>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <QVBoxLayout>

static constexpr int kRotateGap = 22; // px from the box's top edge to the rotation handle

VideoSurface::VideoSurface(QWidget *parent) : QWidget(parent)
{
    setFocusPolicy(Qt::ClickFocus);
    setMouseTracking(true);
}

void VideoSurface::setImage(const QImage &img)
{
    m_image = img;
    update();
}

void VideoSurface::setProjectSize(QSize size)
{
    m_projectSize = size;
    update();
}

void VideoSurface::setZoom(double zoom)
{
    m_zoom = zoom;
    m_pan = {};
    setCursor(zoom > 0 ? Qt::OpenHandCursor : Qt::ArrowCursor);
    update();
}

void VideoSurface::setSafeAreas(bool on)
{
    m_safe = on;
    update();
}

QRect VideoSurface::frameRect() const
{
    const double aspect = double(m_projectSize.width()) / std::max(1, m_projectSize.height());
    QSize frame;
    if (m_zoom > 0) {
        frame = QSize(int(m_projectSize.width() * m_zoom / devicePixelRatioF()), int(m_projectSize.height() * m_zoom / devicePixelRatioF()));
    } else {
        frame = QSize(width(), int(width() / aspect));
        if (frame.height() > height()) frame = QSize(int(height() * aspect), height());
    }
    return QRect(QPoint((width() - frame.width()) / 2, (height() - frame.height()) / 2) + m_pan, frame);
}

void VideoSurface::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), themeColor("bg.app"));
    const QRect target = frameRect();
    p.fillRect(target, themeColor("preview.bg"));
    if (!m_image.isNull()) {
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.drawImage(target, m_image);
    }
    const QRectF ov = overlayWidgetRect();
    if (!ov.isEmpty()) {
        p.save();
        p.setRenderHint(QPainter::Antialiasing);
        p.translate(ov.center());
        p.rotate(overlayAngle());
        const QRectF box = ov.translated(-ov.center());
        const QColor a = themeColor("accent");
        p.setPen(QPen(a, 1.5));
        p.setBrush(Qt::NoBrush);
        p.drawRect(box);
        // Rotation handle above the top edge.
        const QPointF knob(0, box.top() - kRotateGap);
        p.drawLine(QPointF(0, box.top()), knob);
        p.setBrush(a);
        p.setPen(QPen(themeColor("bg.app"), 1));
        p.drawEllipse(knob, 5, 5);
        for (const QPointF &c : {box.topLeft(), box.topRight(), box.bottomRight(), box.bottomLeft()})
            p.drawRect(QRectF(c - QPointF(4, 4), QSizeF(8, 8)));
        p.restore();
    }
    if (m_safe) {
        // Action safe (90 %) and title safe (80 %) areas, plus the center.
        p.setPen(QPen(QColor(255, 255, 255, 150), 1, Qt::DashLine));
        for (double f : {0.9, 0.8}) {
            const QSizeF sz(target.width() * f, target.height() * f);
            p.drawRect(QRectF(QPointF(target.center()) - QPointF(sz.width() / 2, sz.height() / 2), sz));
        }
        const QPoint c = target.center();
        p.setPen(QPen(QColor(255, 255, 255, 150), 1));
        p.drawLine(c - QPoint(10, 0), c + QPoint(10, 0));
        p.drawLine(c - QPoint(0, 10), c + QPoint(0, 10));
    }
}

int VideoSurface::shownLongSide() const
{
    const QRect r = frameRect();
    return int(std::max(r.width(), r.height()) * devicePixelRatioF());
}

void VideoSurface::resizeEvent(QResizeEvent *)
{
    emit resized();
}

void VideoSurface::setOverlay(const QRectF &projectRect, double rotation)
{
    if (m_drag == Drag::Move || m_drag == Drag::Scale || m_drag == Drag::Rotate) return; // keep the box under the mouse
    m_overlay = projectRect;
    m_rotation = rotation;
    update();
}

QRectF VideoSurface::overlayWidgetRect() const
{
    if (m_overlay.isEmpty() || isWindow()) return {}; // no handles in fullscreen
    const QRect f = frameRect();
    const double k = double(f.width()) / m_projectSize.width();
    QRectF r = m_overlay;
    const QPointF c = r.center() + m_dragOffset;
    r.setSize(r.size() * m_dragScale);
    r.moveCenter(c);
    return QRectF(f.left() + r.left() * k, f.top() + r.top() * k, r.width() * k, r.height() * k);
}

QPointF VideoSurface::toOverlay(const QPointF &pos) const
{
    const QRectF r = overlayWidgetRect();
    QTransform t;
    t.translate(r.center().x(), r.center().y());
    t.rotate(-overlayAngle());
    t.translate(-r.center().x(), -r.center().y());
    return t.map(pos);
}

int VideoSurface::handleAt(const QPointF &pos) const
{
    const QRectF r = overlayWidgetRect();
    if (r.isEmpty()) return -1;
    const QPointF l = toOverlay(pos);
    if (QLineF(l, QPointF(r.center().x(), r.top() - kRotateGap)).length() <= 8) return 4;
    const QPointF corners[] = {r.topLeft(), r.topRight(), r.bottomRight(), r.bottomLeft()};
    for (int i = 0; i < 4; ++i)
        if (std::abs(l.x() - corners[i].x()) <= 7 && std::abs(l.y() - corners[i].y()) <= 7) return i;
    return -1;
}

bool VideoSurface::overlayContains(const QPointF &pos) const
{
    const QRectF r = overlayWidgetRect();
    return !r.isEmpty() && r.contains(toOverlay(pos));
}

void VideoSurface::mousePressEvent(QMouseEvent *e)
{
    m_dragStart = e->position().toPoint();
    m_panStart = m_pan;
    m_dragOffset = {};
    m_dragScale = 1.0;
    m_dragRotation = 0;
    if (e->button() != Qt::LeftButton) return;
    const int h = handleAt(e->position());
    if (h == 4) m_drag = Drag::Rotate;
    else if (h >= 0) m_drag = Drag::Scale;
    else if (overlayContains(e->position())) m_drag = Drag::Move;
    else m_drag = m_zoom > 0 ? Drag::Pan : Drag::None;
}

void VideoSurface::mouseMoveEvent(QMouseEvent *e)
{
    const QPointF pos = e->position();
    emit mouseMoved();
    if (!(e->buttons() & Qt::LeftButton)) {
        const int h = handleAt(pos);
        if (h == 4) setCursor(Qt::CrossCursor);
        else if (h == 0 || h == 2) setCursor(Qt::SizeFDiagCursor);
        else if (h == 1 || h == 3) setCursor(Qt::SizeBDiagCursor);
        else if (overlayContains(pos)) setCursor(Qt::SizeAllCursor);
        else setCursor(m_zoom > 0 ? Qt::OpenHandCursor : Qt::ArrowCursor);
        return;
    }
    const QRect f = frameRect();
    const double k = double(f.width()) / m_projectSize.width();
    const QPointF center(f.left() + m_overlay.center().x() * k, f.top() + m_overlay.center().y() * k);
    if (m_drag == Drag::Pan) {
        m_pan = m_panStart + e->position().toPoint() - m_dragStart;
    } else if (m_drag == Drag::Move) {
        m_dragOffset = (pos - QPointF(m_dragStart)) / k;
        emit overlayEdited(m_dragOffset, 1.0, 0, false);
    } else if (m_drag == Drag::Scale) {
        // Uniform scale around the box center.
        const double d0 = QLineF(center, QPointF(m_dragStart)).length();
        if (d0 > 2) m_dragScale = std::max(0.05, QLineF(center, pos).length() / d0);
        emit overlayEdited({}, m_dragScale, 0, false);
    } else if (m_drag == Drag::Rotate) {
        const double a0 = QLineF(center, QPointF(m_dragStart)).angle(), a1 = QLineF(center, pos).angle();
        double delta = std::remainder(a0 - a1, 360.0); // QLineF angles run counter-clockwise
        if (e->modifiers() & Qt::ShiftModifier) delta = std::round((m_rotation + delta) / 15) * 15 - m_rotation;
        m_dragRotation = delta;
        emit overlayEdited({}, 1.0, m_dragRotation, false);
    }
    update();
}

void VideoSurface::mouseReleaseEvent(QMouseEvent *)
{
    const Drag d = m_drag;
    m_drag = Drag::None;
    if (d == Drag::Move || d == Drag::Scale || d == Drag::Rotate) {
        // Bake the drag into the box; the next setOverlay() brings the model's value.
        QRectF r = m_overlay;
        const QPointF c = r.center() + m_dragOffset;
        r.setSize(r.size() * m_dragScale);
        r.moveCenter(c);
        emit overlayEdited(m_dragOffset, m_dragScale, m_dragRotation, true);
        m_overlay = r;
        m_rotation += m_dragRotation;
        m_dragOffset = {};
        m_dragScale = 1.0;
        m_dragRotation = 0;
        update();
    }
}

void VideoSurface::mouseDoubleClickEvent(QMouseEvent *)
{
    emit doubleClicked();
}

void VideoSurface::keyPressEvent(QKeyEvent *e)
{
    emit keyPressed(e->key(), e->modifiers());
}

static QToolButton *iconButton(const QString &icon, const QString &tip)
{
    auto *b = new QToolButton;
    b->setObjectName("Icon");
    Icons::bind(b, icon, true);
    b->setIconSize(QSize(18, 18));
    b->setToolTip(tip);
    b->setFocusPolicy(Qt::NoFocus);
    return b;
}

// Play turns into pause while playing (checked).
static QIcon playIcon()
{
    QIcon ic = Icons::icon("play", themeColor("accent.text"));
    const QIcon pause = Icons::icon("pause", themeColor("accent.text"));
    for (int size : {24, 48}) ic.addPixmap(pause.pixmap(size, size), QIcon::Normal, QIcon::On);
    return ic;
}

PreviewMonitor::PreviewMonitor(Player *player, QWidget *parent) : QWidget(parent), m_player(player)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    m_surface = new VideoSurface;
    m_surface->setMinimumSize(320, 180);
    layout->addWidget(m_surface, 1);

    auto *bar = new QWidget;
    bar->setObjectName("TransportBar");
    auto *h = new QHBoxLayout(bar);
    h->setContentsMargins(8, 6, 8, 6);
    auto *startBtn = iconButton("start", "Go to start (Home)");
    auto *prevBtn = iconButton("prev", "Previous frame (Left)");
    m_playBtn = new QToolButton;
    m_playBtn->setObjectName("Accent");
    m_playBtn->setCheckable(true);
    m_playBtn->setIcon(playIcon());
    m_playBtn->setIconSize(QSize(18, 18));
    m_playBtn->setFixedSize(40, 32);
    m_playBtn->setToolTip("Play / pause (Space)");
    m_playBtn->setFocusPolicy(Qt::NoFocus);
    auto *nextBtn = iconButton("next", "Next frame (Right)");
    auto *endBtn = iconButton("end", "Go to end (End)");
    m_timecode = new QLabel;
    m_timecode->setObjectName("Timecode");

    m_zoom = new QComboBox;
    m_zoom->setToolTip("Preview zoom. When zoomed in, drag the picture to look around.");
    m_zoom->addItem("Fit", 0.0);
    for (int z : {25, 50, 100, 200}) m_zoom->addItem(QString("%1%").arg(z), z / 100.0);
    m_zoom->setFocusPolicy(Qt::NoFocus);
    m_quality = new QComboBox;
    m_quality->setToolTip("Preview quality. Normal matches the preview's size on screen, Draft is smoother on slow computers; export always uses full quality.");
    m_quality->addItem("Draft", 480);
    m_quality->addItem("Normal", -1); // follows the size on screen
    m_quality->addItem("Full", 0);
    m_quality->setCurrentIndex(1);
    m_quality->setFocusPolicy(Qt::NoFocus);
    auto *safeBtn = iconButton("safe", "Safe areas: show title-safe and action-safe guides");
    safeBtn->setCheckable(true);
    auto *shotBtn = iconButton("camera", "Snapshot: save the current frame as a full-resolution PNG");
    auto *fullBtn = iconButton("fullscreen", "Fullscreen preview (F11, Esc to leave)");

    h->addWidget(m_zoom);
    h->addWidget(m_quality);
    h->addStretch();
    for (QToolButton *b : {startBtn, prevBtn, m_playBtn, nextBtn, endBtn}) h->addWidget(b);
    h->addSpacing(16);
    h->addWidget(m_timecode);
    h->addStretch();
    h->addWidget(safeBtn);
    h->addWidget(shotBtn);
    h->addWidget(fullBtn);
    layout->addWidget(bar);

    connect(startBtn, &QToolButton::clicked, this, [this] { m_player->pause(); m_player->seek(0); });
    connect(prevBtn, &QToolButton::clicked, this, [this] { m_player->step(-1); });
    connect(m_playBtn, &QToolButton::clicked, this, [this] {
        m_player->togglePlay();
        m_playBtn->setChecked(m_player->isPlaying());
    });
    connect(nextBtn, &QToolButton::clicked, this, [this] { m_player->step(1); });
    connect(endBtn, &QToolButton::clicked, this, [this] { m_player->pause(); m_player->seek(m_player->length() - 1); });
    connect(m_zoom, &QComboBox::currentIndexChanged, this, [this] { m_surface->setZoom(m_zoom->currentData().toDouble()); });
    m_qualityTimer = new QTimer(this);
    m_qualityTimer->setSingleShot(true);
    m_qualityTimer->setInterval(300); // wait until a resize settles
    connect(m_qualityTimer, &QTimer::timeout, this, &PreviewMonitor::updateQuality);
    connect(m_quality, &QComboBox::currentIndexChanged, this, &PreviewMonitor::updateQuality);
    connect(m_surface, &VideoSurface::resized, m_qualityTimer, qOverload<>(&QTimer::start));
    connect(m_zoom, &QComboBox::currentIndexChanged, m_qualityTimer, qOverload<>(&QTimer::start));
    connect(safeBtn, &QToolButton::toggled, m_surface, &VideoSurface::setSafeAreas);
    connect(shotBtn, &QToolButton::clicked, this, &PreviewMonitor::snapshotRequested);
    connect(fullBtn, &QToolButton::clicked, this, &PreviewMonitor::toggleFullscreen);
    connect(m_surface, &VideoSurface::doubleClicked, this, &PreviewMonitor::toggleFullscreen);
    connect(m_surface, &VideoSurface::keyPressed, this, &PreviewMonitor::handleKey);

    connect(m_player, &Player::frameReady, m_surface, &VideoSurface::setImage);
    connect(m_player, &Player::positionChanged, this, &PreviewMonitor::updateTimecode);
    connect(m_player, &Player::playingChanged, m_playBtn, &QToolButton::setChecked);
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this, [this] {
        m_playBtn->setIcon(playIcon());
        m_surface->update();
    });
    buildFullscreenBar();
    updateTimecode();
}

// Lets a click anywhere on the time bar jump there, instead of paging.
class JumpSliderStyle : public QProxyStyle
{
public:
    using QProxyStyle::QProxyStyle;
    int styleHint(StyleHint hint, const QStyleOption *o, const QWidget *w, QStyleHintReturn *r) const override
    {
        if (hint == SH_Slider_AbsoluteSetButtons) return Qt::LeftButton;
        return QProxyStyle::styleHint(hint, o, w, r);
    }
};

void PreviewMonitor::buildFullscreenBar()
{
    m_fsBar = new QWidget(m_surface);
    m_fsBar->setObjectName("FullscreenBar");
    m_fsBar->setAttribute(Qt::WA_StyledBackground);
    m_fsBar->hide();
    auto *h = new QHBoxLayout(m_fsBar);
    h->setContentsMargins(12, 8, 12, 8);
    h->setSpacing(10);
    m_fsPlay = new QToolButton;
    m_fsPlay->setObjectName("Accent");
    m_fsPlay->setCheckable(true);
    m_fsPlay->setIcon(playIcon());
    m_fsPlay->setIconSize(QSize(18, 18));
    m_fsPlay->setFixedSize(40, 32);
    m_fsPlay->setToolTip("Play / pause (Space)");
    m_fsPlay->setFocusPolicy(Qt::NoFocus);
    m_fsSlider = new QSlider(Qt::Horizontal);
    m_fsSlider->setStyle(new JumpSliderStyle(m_fsSlider->style()));
    m_fsSlider->setFocusPolicy(Qt::NoFocus);
    m_fsTime = new QLabel;
    m_fsTime->setObjectName("Timecode");
    auto *exitBtn = iconButton("exit-fullscreen", "Leave fullscreen (Esc)");
    h->addWidget(m_fsPlay);
    h->addWidget(m_fsSlider, 1);
    h->addWidget(m_fsTime);
    h->addWidget(exitBtn);

    m_fsHide = new QTimer(this);
    m_fsHide->setSingleShot(true);
    m_fsHide->setInterval(2500);
    connect(m_fsHide, &QTimer::timeout, this, [this] {
        // Stays while the mouse is on it or the time bar is being dragged.
        if (m_fsBar->underMouse() || m_fsSlider->isSliderDown()) {
            m_fsHide->start();
            return;
        }
        m_fsBar->hide();
        m_surface->setCursor(Qt::BlankCursor);
    });
    connect(m_fsPlay, &QToolButton::clicked, this, [this] {
        m_player->togglePlay();
        m_fsPlay->setChecked(m_player->isPlaying());
    });
    connect(m_player, &Player::playingChanged, m_fsPlay, &QToolButton::setChecked);
    connect(exitBtn, &QToolButton::clicked, this, &PreviewMonitor::toggleFullscreen);
    connect(m_fsSlider, &QSlider::valueChanged, this, [this](int v) {
        if (m_fsSlider->isSliderDown() || m_fsSlider->property("jump").toBool()) m_player->seek(v);
    });
    connect(m_fsSlider, &QSlider::actionTriggered, this, [this] { m_fsSlider->setProperty("jump", true); });
    connect(m_fsSlider, &QSlider::sliderReleased, this, [this] { m_fsSlider->setProperty("jump", false); });
    connect(m_fsSlider, &QSlider::sliderPressed, this, [this] { m_player->seek(m_fsSlider->value()); });
    connect(m_player, &Player::positionChanged, this, [this](int pos) {
        if (!m_fsBar->isVisible() || m_fsSlider->isSliderDown()) return;
        const QSignalBlocker b(m_fsSlider);
        m_fsSlider->setRange(0, std::max(0, m_player->length() - 1));
        m_fsSlider->setValue(pos);
    });
    connect(m_surface, &VideoSurface::mouseMoved, this, [this] {
        if (m_fullscreen) wakeFullscreenBar();
    });
    connect(m_surface, &VideoSurface::resized, this, &PreviewMonitor::placeFullscreenBar);
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this, [this] { m_fsPlay->setIcon(playIcon()); });
}

void PreviewMonitor::placeFullscreenBar()
{
    const int w = std::min(960, m_surface->width() - 80);
    m_fsBar->setGeometry((m_surface->width() - w) / 2, m_surface->height() - 52 - 32, w, 52);
}

void PreviewMonitor::wakeFullscreenBar()
{
    {
        const QSignalBlocker b(m_fsSlider);
        m_fsSlider->setRange(0, std::max(0, m_player->length() - 1));
        m_fsSlider->setValue(m_player->position());
    }
    m_fsPlay->setChecked(m_player->isPlaying());
    placeFullscreenBar();
    m_fsBar->show();
    m_fsBar->raise();
    m_surface->setCursor(Qt::ArrowCursor);
    m_fsHide->start();
}

void PreviewMonitor::setProjectSize(QSize size)
{
    m_surface->setProjectSize(size);
    m_qualityTimer->start();
}

// Normal renders the preview at the size it is shown, in steps so small resizes don't rebuild it.
void PreviewMonitor::updateQuality()
{
    int longSide = m_quality->currentData().toInt();
    if (longSide < 0) {
        constexpr int step = 240;
        longSide = std::max(480, (m_surface->shownLongSide() + step - 1) / step * step);
    }
    if (longSide == m_longSide) return;
    m_longSide = longSide;
    emit qualityChanged(longSide);
}

void PreviewMonitor::toggleFullscreen()
{
    m_fullscreen = !m_fullscreen;
    if (m_fullscreen) {
        m_surface->setParent(nullptr);
        m_surface->showFullScreen();
        m_surface->setFocus();
        wakeFullscreenBar();
    } else {
        m_fsHide->stop();
        m_fsBar->hide();
        m_surface->setWindowState(Qt::WindowNoState);
        static_cast<QVBoxLayout *>(layout())->insertWidget(0, m_surface, 1);
        m_surface->show();
        m_surface->setCursor(Qt::ArrowCursor);
    }
}

// Keys while the surface has focus, mainly for fullscreen where the window's shortcuts don't reach.
void PreviewMonitor::handleKey(int key, Qt::KeyboardModifiers mods)
{
    const int second = qRound(m_fps);
    switch (key) {
    case Qt::Key_Escape: if (m_fullscreen) toggleFullscreen(); break;
    case Qt::Key_F11: toggleFullscreen(); break;
    case Qt::Key_Space: m_player->togglePlay(); break;
    case Qt::Key_Left: m_player->step(mods & Qt::ShiftModifier ? -second : -1); break;
    case Qt::Key_Right: m_player->step(mods & Qt::ShiftModifier ? second : 1); break;
    case Qt::Key_Home: m_player->pause(); m_player->seek(0); break;
    case Qt::Key_End: m_player->pause(); m_player->seek(m_player->length() - 1); break;
    default: break;
    }
}

void PreviewMonitor::updateTimecode()
{
    const QString text = Timecode::format(m_player->position(), m_fps) + "  /  " + Timecode::format(m_player->length(), m_fps);
    m_timecode->setText(text);
    if (m_fsTime) m_fsTime->setText(text);
}
