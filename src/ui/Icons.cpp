#include "Icons.h"

#include "theme/ThemeManager.h"

#include <QAbstractButton>
#include <QHash>
#include <QPainter>
#include <QPointer>
#include <QSvgRenderer>

namespace {

// 24×24 stroke icons; "C" is replaced by the color.
const QHash<QString, QString> &shapes()
{
    static const QHash<QString, QString> s = {
        {"import", R"(<path d="M12 3v12"/><path d="M7 10l5 5 5-5"/><path d="M5 21h14"/>)"},
        {"export", R"(<path d="M12 15V3"/><path d="M7 8l5-5 5 5"/><path d="M5 21h14"/>)"},
        {"undo", R"(<path d="M9 14L4 9l5-5"/><path d="M4 9h10a6 6 0 0 1 0 12h-3"/>)"},
        {"redo", R"(<path d="M15 14l5-5-5-5"/><path d="M20 9H10a6 6 0 0 0 0 12h3"/>)"},
        {"split", R"(<circle cx="6" cy="6" r="3"/><circle cx="6" cy="18" r="3"/><path d="M20 4L8.1 15.9"/><path d="M14.5 14.5L20 20"/><path d="M8.1 8.1L12 12"/>)"},
        {"delete", R"(<path d="M3 6h18"/><path d="M8 6V4h8v2"/><path d="M6 6l1 15h10l1-15"/><path d="M10 11v6M14 11v6"/>)"},
        {"ripple", R"(<path d="M2 6h11"/><path d="M8 6V4h0"/><path d="M4 6l1 14h5l1-14"/><path d="M22 13h-7"/><path d="M18 9.5L14.5 13l3.5 3.5"/>)"},
        {"unlink", R"(<path d="M9 17H7a5 5 0 0 1 0-10h2"/><path d="M15 7h2a5 5 0 0 1 3.9 8.1"/><path d="M8 12h3"/><path d="M3 3l18 18"/>)"},
        {"marker", R"(<path d="M6 21V4h11l-2.5 4.5L17 13H6"/>)"},
        {"zoom-in", R"(<circle cx="11" cy="11" r="7"/><path d="M21 21l-4.3-4.3"/><path d="M11 8v6M8 11h6"/>)"},
        {"zoom-out", R"(<circle cx="11" cy="11" r="7"/><path d="M21 21l-4.3-4.3"/><path d="M8 11h6"/>)"},
        {"fit", R"(<path d="M3 12h18"/><path d="M7 8l-4 4 4 4M17 8l4 4-4 4"/>)"},
        {"play", R"(<path d="M7 4.5l12 7.5-12 7.5z" fill="C"/>)"},
        {"pause", R"(<rect x="6" y="4.5" width="4" height="15" rx="1" fill="C"/><rect x="14" y="4.5" width="4" height="15" rx="1" fill="C"/>)"},
        {"start", R"(<path d="M6 5v14"/><path d="M19 5l-10 7 10 7z" fill="C"/>)"},
        {"end", R"(<path d="M18 5v14"/><path d="M5 5l10 7-10 7z" fill="C"/>)"},
        {"prev", R"(<path d="M15 5l-7 7 7 7"/>)"},
        {"next", R"(<path d="M9 5l7 7-7 7"/>)"},
        {"camera", R"(<path d="M3 8h3.5l2-3h7l2 3H21v12H3z"/><circle cx="12" cy="13.5" r="3.5"/>)"},
        {"fullscreen", R"(<path d="M4 9V4h5M15 4h5v5M20 15v5h-5M9 20H4v-5"/>)"},
        {"safe", R"(<rect x="2.5" y="4.5" width="19" height="15" rx="1.5"/><rect x="6.5" y="8" width="11" height="8" stroke-dasharray="2 2"/>)"},
        {"media", R"(<rect x="3" y="4" width="18" height="16" rx="2"/><path d="M7 4v16M17 4v16M3 9h4M3 15h4M17 9h4M17 15h4"/>)"},
        {"title", R"(<path d="M5 7V4.5h14V7"/><path d="M12 4.5V20"/><path d="M9 20h6"/>)"},
        {"transition", R"(<rect x="2.5" y="8" width="11" height="11" rx="1.5"/><rect x="10.5" y="5" width="11" height="11" rx="1.5" fill="C" fill-opacity="0.35"/>)"},
        {"effects", R"(<path d="M10 3l1.9 5.1L17 10l-5.1 1.9L10 17l-1.9-5.1L3 10l5.1-1.9z"/><path d="M18.5 14l.9 2.6 2.6.9-2.6.9-.9 2.6-.9-2.6-2.6-.9 2.6-.9z"/>)"},
        {"folder-plus", R"(<path d="M3 6.5h6l2 2h10V19H3z"/><path d="M12 11v6M9 14h6"/>)"},
        {"eye", R"(<path d="M2 12s3.6-7 10-7 10 7 10 7-3.6 7-10 7S2 12 2 12z"/><circle cx="12" cy="12" r="3"/>)"},
        {"eye-off", R"(<path d="M2 12s3.6-7 10-7 10 7 10 7-3.6 7-10 7S2 12 2 12z"/><path d="M3 3l18 18"/>)"},
        {"volume", R"(<path d="M4 9h4l5-4v14l-5-4H4z"/><path d="M16.5 9a4 4 0 0 1 0 6M19.5 6a8 8 0 0 1 0 12"/>)"},
        {"mute", R"(<path d="M4 9h4l5-4v14l-5-4H4z"/><path d="M17 9.5l5 5M22 9.5l-5 5"/>)"},
        {"settings", R"(<circle cx="12" cy="12" r="3.2"/><path d="M12 2.5v3M12 18.5v3M2.5 12h3M18.5 12h3M5.3 5.3l2.1 2.1M16.6 16.6l2.1 2.1M5.3 18.7l2.1-2.1M16.6 7.4l2.1-2.1"/>)"},
        {"plus", R"(<path d="M12 5v14M5 12h14"/>)"},
        {"keyframe", R"svg(<rect x="7" y="7" width="10" height="10" rx="1.5" transform="rotate(45 12 12)"/>)svg"},
        {"keyframe-on", R"svg(<rect x="7" y="7" width="10" height="10" rx="1.5" transform="rotate(45 12 12)" fill="C"/>)svg"},
        {"minimize", R"(<path d="M6 12h12"/>)"},
        {"maximize", R"(<rect x="6" y="6" width="12" height="12" rx="1"/>)"},
        {"restore", R"(<rect x="5" y="8.5" width="10.5" height="10.5" rx="1"/><path d="M8.5 8.5V5h10.5v10.5h-3.5"/>)"},
        {"close", R"(<path d="M6.5 6.5l11 11M17.5 6.5l-11 11"/>)"},
        {"exit-fullscreen", R"(<path d="M9 4v5H4M20 9h-5V4M15 20v-5h5M4 15h5v5"/>)"},
        {"search", R"(<circle cx="11" cy="11" r="7"/><path d="M21 21l-4.3-4.3"/>)"},
    };
    return s;
}

QPixmap render(const QString &name, const QColor &color, int size)
{
    QString body = shapes().value(name);
    body.replace("\"C\"", "\"" + color.name() + "\"");
    const QString svg = QString(R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="%1" )"
                                R"(stroke-opacity="%2" fill-opacity="%2" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round">%3</svg>)")
                            .arg(color.name()).arg(color.alphaF()).arg(body);
    QSvgRenderer r(svg.toUtf8());
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    r.render(&p);
    return pm;
}

struct Binding {
    QPointer<QAbstractButton> button;
    QString name;
    bool accent;
    QString token;
};

QList<Binding> &bindings()
{
    static QList<Binding> list;
    static bool connected = false;
    if (!connected) {
        connected = true;
        QObject::connect(ThemeManager::instance(), &ThemeManager::themeChanged, [] {
            for (Binding &b : bindings())
                if (b.button) b.button->setIcon(Icons::icon(b.name, themeColor(b.token), b.accent ? themeColor("accent") : QColor()));
        });
    }
    return list;
}

} // namespace

QIcon Icons::icon(const QString &name, const QColor &color, const QColor &checkedColor)
{
    QIcon ic;
    QColor disabled = color;
    disabled.setAlphaF(0.35);
    for (int size : {24, 48}) {
        ic.addPixmap(render(name, color, size), QIcon::Normal, QIcon::Off);
        ic.addPixmap(render(name, disabled, size), QIcon::Disabled, QIcon::Off);
        ic.addPixmap(render(name, checkedColor.isValid() ? checkedColor : color, size), QIcon::Normal, QIcon::On);
    }
    return ic;
}

void Icons::bind(QAbstractButton *button, const QString &name, bool accentWhenChecked, const QString &token)
{
    button->setIcon(icon(name, themeColor(token), accentWhenChecked ? themeColor("accent") : QColor()));
    bindings().append({button, name, accentWhenChecked, token});
}
