#pragma once

#include <QWidget>

class QLabel;
class QMenuBar;
class QToolButton;

// Window title bar drawn by the app (the window has no system frame): logo, menus,
// title, an action area and the minimize/maximize/close buttons. Drag to move,
// double-click to maximize.
class TitleBar : public QWidget
{
    Q_OBJECT
public:
    TitleBar(QWidget *window, QMenuBar *menu, QWidget *actions, QWidget *parent = nullptr);

protected:
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseDoubleClickEvent(QMouseEvent *) override;
    bool eventFilter(QObject *o, QEvent *e) override;

private:
    void toggleMaximized();
    void updateState();
    Qt::Edges topEdges(const QPoint &pos) const;

    QWidget *m_window;
    QLabel *m_title;
    QToolButton *m_max;
};

// Mouse handling for resizing a frameless window from its margins.
Qt::Edges resizeEdges(const QWidget *window, const QPoint &pos, int grip = 6);
Qt::CursorShape resizeCursor(Qt::Edges edges);
