#include "ResourcesPanel.h"

#include "theme/ThemeManager.h"

#include <QLabel>
#include <QListWidget>
#include <QMimeData>
#include <QPainter>
#include <QVBoxLayout>

namespace {

class ResourceList : public QListWidget
{
public:
    ResourceList()
    {
        setViewMode(QListView::IconMode);
        setIconSize(QSize(96, 54));
        setGridSize(QSize(118, 92));
        setResizeMode(QListView::Adjust);
        setMovement(QListView::Static);
        setWordWrap(true);
        setDragEnabled(true);
        setDragDropMode(QAbstractItemView::DragOnly);
        setSelectionMode(QAbstractItemView::SingleSelection);
    }

protected:
    QStringList mimeTypes() const override { return {kResourceMime}; }
    QMimeData *mimeData(const QList<QListWidgetItem *> &items) const override
    {
        if (items.isEmpty()) return nullptr;
        auto *d = new QMimeData;
        d->setData(kResourceMime, items.first()->data(Qt::UserRole).toString().toUtf8());
        return d;
    }
};

// Small picture of what the resource does.
QIcon previewIcon(const QString &id)
{
    QPixmap pm(192, 108);
    pm.fill(QColor("#2b2b33"));
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    const QRect r = pm.rect();
    const QString kind = id.section(':', 0, 0), name = id.section(':', 1);
    auto stripes = [&](QRect area, qreal opacity) {
        const QColor cols[] = {"#c94f4f", "#4fa35a", "#d8c14a", "#4f6fc9", "#b24fc9"};
        p.setOpacity(opacity);
        for (int i = 0; i < 5; ++i)
            p.fillRect(QRect(area.left() + i * area.width() / 5, area.top(), area.width() / 5 + 1, area.height()), cols[i]);
        p.setOpacity(1);
    };
    if (kind == "title") {
        const TitleProps t = ResourcesPanel::titlePreset(name);
        if (QColor(t.fill).alpha() > 0) p.fillRect(r, QColor(t.fill));
        else stripes(r, 0.45);
        const TitleProps::Place &pl = TitleProps::findPlace(t.place);
        const QRect area(int(pl.x * 192), int(pl.y * 108), int(pl.w * 192), int(pl.h * 108));
        QFont f("Segoe UI", 1);
        f.setPixelSize(std::max(9, t.size / 5));
        f.setBold(t.bold);
        p.setFont(f);
        const QString text = t.text.section('\n', 0, 0);
        Qt::Alignment al = pl.halign == QLatin1String("left") ? Qt::AlignLeft : pl.halign == QLatin1String("right") ? Qt::AlignRight : Qt::AlignHCenter;
        al |= pl.valign == QLatin1String("top") ? Qt::AlignTop : pl.valign == QLatin1String("bottom") ? Qt::AlignBottom : Qt::AlignVCenter;
        QRect br = p.fontMetrics().boundingRect(area, int(al), text).adjusted(-4, -2, 4, 2);
        if (QColor(t.box).alpha() > 0) p.fillRect(br, QColor(t.box));
        p.setPen(QColor(t.color));
        p.drawText(area, int(al), text);
    } else if (kind == "transition") {
        stripes(r, 1);
        if (name == "dissolve") {
            QLinearGradient g(0, 0, 192, 0);
            g.setColorAt(0.2, QColor(30, 30, 40, 0));
            g.setColorAt(0.8, QColor(30, 30, 40, 255));
            p.fillRect(r, g);
        } else if (name == "fadeblack") {
            QLinearGradient g(0, 0, 192, 0);
            g.setColorAt(0, QColor(0, 0, 0, 0));
            g.setColorAt(0.5, QColor(0, 0, 0, 255));
            g.setColorAt(1, QColor(0, 0, 0, 0));
            p.fillRect(r, g);
        } else {
            p.fillRect(QRect(96, 0, 96, 108), QColor("#1e1e26"));
            p.setPen(QPen(Qt::white, 4));
            p.drawLine(150, 54, 110, 54);
            p.drawLine(110, 54, 124, 42);
            p.drawLine(110, 54, 124, 66);
        }
    } else {
        stripes(r, 1);
        if (name == "blur") {
            p.setOpacity(0.6);
            p.fillRect(r, QColor("#9aa0b0"));
        } else if (name == "bw") {
            p.end();
            pm = QPixmap::fromImage(pm.toImage().convertToFormat(QImage::Format_Grayscale8));
            p.begin(&pm);
        } else if (name == "color") {
            p.fillRect(r, QColor(255, 255, 255, 70));
        } else if (name == "zoom") {
            p.setPen(QPen(Qt::white, 3));
            p.drawRect(QRect(110, 18, 64, 36));
            p.drawLine(70, 80, 110, 54);
        }
    }
    p.setOpacity(1);
    p.setPen(QColor(255, 255, 255, 40));
    p.drawRect(r.adjusted(0, 0, -1, -1));
    return QIcon(pm);
}

} // namespace

TitleProps ResourcesPanel::titlePreset(const QString &id)
{
    TitleProps t;
    if (id == "card") {
        t.text = "Project name";
        t.size = 110;
        t.fill = "#ff16161e";
    } else if (id == "lower") {
        t.text = "Your name · Role";
        t.size = 52;
        t.box = "#e0202a44";
        t.place = "lower";
    } else if (id == "callout") {
        t.text = "New feature!";
        t.size = 46;
        t.color = "#ff111111";
        t.box = "#ffffd43b";
        t.place = "top-right";
    } else if (id == "caption") {
        t.text = "Caption text";
        t.size = 48;
        t.bold = false;
        t.box = "#b0000000";
        t.place = "bottom";
    } else { // plain text
        t.text = "Text";
        t.size = 80;
        t.outline = true;
    }
    return t;
}

void ResourcesPanel::applyEffect(const QString &id, ClipProps &p)
{
    if (id == "blur") p.blur = 8;
    else if (id == "bw") p.saturation = 0;
    else if (id == "color") {
        p.brightness = 0.05;
        p.contrast = 1.15;
        p.saturation = 1.2;
    } else if (id == "zoom") {
        p.zoomFrom = 1;
        p.zoomTo = 1.5;
    }
}

ResourcesPanel::ResourcesPanel(const QString &category, QWidget *parent) : QWidget(parent)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(8, 8, 8, 8);
    struct Item { const char *id, *label, *tip; };
    auto fill = [&](const QString &hint, std::initializer_list<Item> items) {
        auto *label = new QLabel(hint);
        label->setWordWrap(true);
        label->setObjectName("Hint");
        v->addWidget(label);
        auto *list = new ResourceList;
        for (const Item &it : items) {
            auto *w = new QListWidgetItem(previewIcon(it.id), it.label);
            w->setData(Qt::UserRole, QString(it.id));
            w->setToolTip(it.tip);
            list->addItem(w);
        }
        v->addWidget(list, 1);
        connect(list, &QListWidget::itemDoubleClicked, this,
                [this](QListWidgetItem *i) { emit activated(i->data(Qt::UserRole).toString()); });
    };

    if (category == "titles")
        fill("Drag onto a video track, or double-click to add at the playhead.",
             {{"title:card", "Title card", "Full-screen title with a solid background"},
              {"title:lower", "Lower third", "Name and role bar at the bottom left"},
              {"title:callout", "Callout", "Highlighted label to point out a feature"},
              {"title:caption", "Caption", "Subtitle-style text at the bottom"},
              {"title:text", "Plain text", "Outlined text over the video"}});
    else if (category == "transitions")
        fill("Drag onto the start of a clip that follows another, or double-click to add to the selected clip.",
             {{"transition:dissolve", "Cross-dissolve", "Blend smoothly into the next clip"},
              {"transition:fadeblack", "Fade to black", "Fade out to black, then fade in"},
              {"transition:slide", "Slide", "The next clip slides in from the right"}});
    else
        fill("Drag onto a clip, or double-click to add to the selected clips. Adjust it in Properties.",
             {{"effect:zoom", "Zoom / pan", "Slowly push in on part of the screen"},
              {"effect:blur", "Blur", "Blur the clip, for example to hide private data"},
              {"effect:color", "Color adjust", "Brightness, contrast and saturation"},
              {"effect:bw", "Black & white", "Remove the color"}});
}
