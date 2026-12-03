#include "TitleBar.h"

#include "Icons.h"

#include <QApplication>
#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenuBar>
#include <QMouseEvent>
#include <QToolButton>
#include <QWindow>

Qt::Edges resizeEdges(const QWidget *window, const QPoint &pos, int grip)
{
    if (window->isMaximized() || window->isFullScreen()) return {};
    Qt::Edges e;
    if (pos.x() < grip) e |= Qt::LeftEdge;
    if (pos.x() >= window->width() - grip) e |= Qt::RightEdge;
    if (pos.y() < grip) e |= Qt::TopEdge;
    if (pos.y() >= window->height() - grip) e |= Qt::BottomEdge;
    return e;
}

Qt::CursorShape resizeCursor(Qt::Edges e)
{
    if (e == (Qt::LeftEdge | Qt::TopEdge) || e == (Qt::RightEdge | Qt::BottomEdge)) return Qt::SizeFDiagCursor;
    if (e == (Qt::RightEdge | Qt::TopEdge) || e == (Qt::LeftEdge | Qt::BottomEdge)) return Qt::SizeBDiagCursor;
    if (e & (Qt::LeftEdge | Qt::RightEdge)) return Qt::SizeHorCursor;
    if (e & (Qt::TopEdge | Qt::BottomEdge)) return Qt::SizeVerCursor;
    return Qt::ArrowCursor;
}

TitleBar::TitleBar(QWidget *window, QMenuBar *menu, QWidget *actions, QWidget *parent)
    : QWidget(parent), m_window(window)
{
    setObjectName("TitleBar");
    setAttribute(Qt::WA_StyledBackground);
    setMouseTracking(true);
    setFixedHeight(38);
    auto *h = new QHBoxLayout(this);
    h->setContentsMargins(10, 0, 0, 0);
    h->setSpacing(4);

    auto *logo = new QLabel;
    logo->setPixmap(QApplication::windowIcon().pixmap(20, 20));
    logo->setAttribute(Qt::WA_TransparentForMouseEvents);
    h->addWidget(logo);
    h->addSpacing(2);
    menu->setObjectName("TitleMenu");
    h->addWidget(menu, 0, Qt::AlignVCenter);
    h->addStretch(1);
    m_title = new QLabel;
    m_title->setObjectName("WindowTitle");
    m_title->setAttribute(Qt::WA_TransparentForMouseEvents);
    h->addWidget(m_title);
    h->addStretch(1);
    if (actions) {
        h->addWidget(actions);
        h->addSpacing(8);
    }

    auto button = [&](const QString &icon, const QString &tip, const char *name) {
        auto *b = new QToolButton;
        b->setObjectName(name);
        b->setToolTip(tip);
        b->setFocusPolicy(Qt::NoFocus);
        b->setFixedSize(46, 38);
        b->setIconSize(QSize(16, 16));
        Icons::bind(b, icon);
        h->addWidget(b);
        return b;
    };
    auto *min = button("minimize", "Minimize", "WindowButton");
    m_max = button("maximize", "Maximize", "WindowButton");
    auto *close = button("close", "Close", "WindowClose");
    h->setSpacing(0);
    connect(min, &QToolButton::clicked, m_window, &QWidget::showMinimized);
    connect(m_max, &QToolButton::clicked, this, &TitleBar::toggleMaximized);
    connect(close, &QToolButton::clicked, m_window, &QWidget::close);

    m_title->setText(m_window->windowTitle());
    connect(m_window, &QWidget::windowTitleChanged, m_title, &QLabel::setText);
    m_window->installEventFilter(this);
    updateState();
}

void TitleBar::toggleMaximized()
{
    if (m_window->isMaximized()) m_window->showNormal();
    else m_window->showMaximized();
}

void TitleBar::updateState()
{
    const bool max = m_window->isMaximized();
    Icons::bind(m_max, max ? "restore" : "maximize");
    m_max->setToolTip(max ? "Restore" : "Maximize");
}

bool TitleBar::eventFilter(QObject *o, QEvent *e)
{
    if (o == m_window && e->type() == QEvent::WindowStateChange) updateState();
    if (o == m_window && e->type() == QEvent::ActivationChange)
        m_title->setEnabled(m_window->isActiveWindow());
    return QWidget::eventFilter(o, e);
}

// The top few pixels resize the window; the rest of the empty bar moves it.
Qt::Edges TitleBar::topEdges(const QPoint &pos) const
{
    const QPoint p = mapTo(m_window, pos);
    return resizeEdges(m_window, p) & ~Qt::Edges(Qt::BottomEdge);
}

void TitleBar::mousePressEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton) return;
    QWindow *w = m_window->windowHandle();
    if (!w) return;
    const Qt::Edges edges = topEdges(e->position().toPoint());
    if (edges) w->startSystemResize(edges);
    else w->startSystemMove();
}

void TitleBar::mouseMoveEvent(QMouseEvent *e)
{
    if (!e->buttons()) setCursor(resizeCursor(topEdges(e->position().toPoint())));
}

void TitleBar::mouseDoubleClickEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton) toggleMaximized();
}
