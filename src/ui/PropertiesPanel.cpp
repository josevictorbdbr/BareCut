#include "PropertiesPanel.h"

#include "TimelineView.h"
#include "Icons.h"
#include "core/Project.h"
#include "core/Timecode.h"

#include <QCheckBox>
#include <QCoreApplication>
#include <QScrollBar>
#include <QWheelEvent>
#include <QColorDialog>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFontComboBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QToolButton>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QStackedWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <climits>
#include <cmath>

static QColor b_color(QToolButton *b)
{
    return QColor(b->property("argb").toString());
}

static void setSwatch(QToolButton *b, const QString &argb)
{
    b->setProperty("argb", argb);
    QPixmap pm(16, 16);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    // Checkerboard shows transparency.
    p.fillRect(0, 0, 8, 8, Qt::lightGray);
    p.fillRect(8, 8, 8, 8, Qt::lightGray);
    p.fillRect(8, 0, 8, 8, Qt::white);
    p.fillRect(0, 8, 8, 8, Qt::white);
    p.fillRect(pm.rect(), QColor(argb));
    p.setPen(Qt::gray);
    p.drawRect(0, 0, 15, 15);
    b->setIcon(QIcon(pm));
}

PropertiesPanel::PropertiesPanel(Project *project, TimelineView *timeline, QWidget *parent)
    : QWidget(parent), m_project(project), m_timeline(timeline)
{
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto *scroll = m_scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setMinimumWidth(300);
    outer->addWidget(scroll);
    m_stack = new QStackedWidget;
    scroll->setWidget(m_stack);

    // Page 0: project info.
    auto *projectPage = new QWidget;
    auto *pl = new QVBoxLayout(projectPage);
    pl->setContentsMargins(12, 12, 12, 12);
    auto *ptitle = new QLabel("<b>Project</b>");
    m_projectInfo = new QLabel;
    m_projectInfo->setWordWrap(true);
    m_projectInfo->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto *settingsBtn = new QPushButton("Project settings…");
    pl->addWidget(ptitle);
    pl->addWidget(m_projectInfo);
    pl->addWidget(settingsBtn);
    pl->addWidget(new QLabel("<span>Select a clip on the timeline to edit it.</span>"));
    pl->addStretch();
    m_stack->addWidget(projectPage);
    connect(settingsBtn, &QPushButton::clicked, this, &PropertiesPanel::projectSettingsRequested);

    // Page 1: clip properties.
    auto *clipPage = new QWidget;
    auto *cl = new QVBoxLayout(clipPage);
    cl->setContentsMargins(12, 12, 12, 12);
    m_clipTitle = new QLabel;
    m_clipTitle->setWordWrap(true);
    cl->addWidget(m_clipTitle);

    m_titleBox = new QGroupBox("Title");
    auto *tf = new QFormLayout(m_titleBox);
    m_titleText = new QPlainTextEdit;
    m_titleText->setFixedHeight(64);
    tf->addRow("Text", m_titleText);
    m_titleFont = new QFontComboBox;
    m_titleFont->setMinimumContentsLength(8);
    m_titleFont->installEventFilter(this);
    m_titleFont->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    tf->addRow("Font", m_titleFont);
    addSpin(tf, "Size", 8, 400, 2, 0, " px", "titleSize");
    auto *styleRow = new QHBoxLayout;
    m_titleBold = new QCheckBox("Bold");
    m_titleOutline = new QCheckBox("Outline");
    styleRow->addWidget(m_titleBold);
    styleRow->addWidget(m_titleOutline);
    styleRow->addStretch();
    tf->addRow("Style", styleRow);
    tf->addRow("Text color", colorButton("color"));
    tf->addRow("Box", colorButton("box"));
    tf->addRow("Background", colorButton("fill"));
    m_titlePlace = new QComboBox;
    m_titlePlace->installEventFilter(this);
    for (const TitleProps::Place &pl : TitleProps::places()) m_titlePlace->addItem(pl.label, QString(pl.id));
    tf->addRow("Position", m_titlePlace);
    cl->addWidget(m_titleBox);
    connect(m_titleText, &QPlainTextEdit::textChanged, this, [this] {
        const QString text = m_titleText->toPlainText();
        editTitle("text", [text](TitleProps &t) { t.text = text; });
    });
    connect(m_titleFont, &QFontComboBox::currentFontChanged, this, [this](const QFont &f) {
        editTitle("family", [f](TitleProps &t) { t.family = f.family(); });
    });
    connect(m_titleBold, &QCheckBox::toggled, this, [this](bool on) { editTitle("bold", [on](TitleProps &t) { t.bold = on; }); });
    connect(m_titleOutline, &QCheckBox::toggled, this, [this](bool on) { editTitle("outline", [on](TitleProps &t) { t.outline = on; }); });
    connect(m_titlePlace, &QComboBox::currentIndexChanged, this, [this] {
        const QString id = m_titlePlace->currentData().toString();
        editTitle("place", [id](TitleProps &t) { t.place = id; });
    });

    m_videoBox = new QGroupBox("Transform");
    auto *vf = new QFormLayout(m_videoBox);
    addSpin(vf, "Position X", -8000, 8000, 10, 0, " px", "x");
    addSpin(vf, "Position Y", -8000, 8000, 10, 0, " px", "y");
    addSpin(vf, "Scale", 5, 800, 5, 0, " %", "scale");
    addSpin(vf, "Rotation", -3600, 3600, 5, 1, QString::fromUtf8("°"), "rotation");
    addSpin(vf, "Opacity", 0, 100, 5, 0, " %", "opacity");
    m_animate = new QCheckBox("Animate");
    m_animate->setToolTip("Animate position, scale and rotation with keyframes.\n"
                          "With this on, a change made at the playhead adds a keyframe there; "
                          "BareCut fills in the frames between keyframes.");
    vf->addRow("Keyframes", m_animate);
    m_keyRow = new QWidget;
    auto *kr = new QHBoxLayout(m_keyRow);
    kr->setContentsMargins(0, 0, 0, 0);
    kr->setSpacing(2);
    auto keyButton = [&](const QString &icon, const QString &tip) {
        auto *b = new QToolButton;
        b->setObjectName("Icon");
        b->setToolTip(tip);
        b->setFocusPolicy(Qt::NoFocus);
        Icons::bind(b, icon, true);
        kr->addWidget(b);
        return b;
    };
    auto *prevKey = keyButton("prev", "Previous keyframe");
    m_keyBtn = keyButton("keyframe", "Add a keyframe at the playhead, or remove the one there");
    m_keyBtn->setCheckable(true);
    auto *nextKey = keyButton("next", "Next keyframe");
    m_keyInfo = new QLabel;
    m_keyInfo->setObjectName("Hint");
    kr->addSpacing(6);
    kr->addWidget(m_keyInfo, 1);
    vf->addRow("", m_keyRow);
    connect(m_animate, &QCheckBox::clicked, this, &PropertiesPanel::setAnimate);
    connect(m_keyBtn, &QToolButton::clicked, this, &PropertiesPanel::toggleKeyframe);
    connect(prevKey, &QToolButton::clicked, this, [this] { jumpKeyframe(-1); });
    connect(nextKey, &QToolButton::clicked, this, [this] { jumpKeyframe(1); });
    addSpin(vf, "Crop left", 0, 45, 1, 1, " %", "cropL");
    addSpin(vf, "Crop right", 0, 45, 1, 1, " %", "cropR");
    addSpin(vf, "Crop top", 0, 45, 1, 1, " %", "cropT");
    addSpin(vf, "Crop bottom", 0, 45, 1, 1, " %", "cropB");
    auto *fitRow = new QHBoxLayout;
    m_fit = new QPushButton("Fit");
    m_fit->setToolTip("Show the whole clip inside the frame");
    m_fill = new QPushButton("Fill");
    m_fill->setToolTip("Scale the clip to cover the whole frame, cutting off the edges that don't fit");
    fitRow->addWidget(m_fit);
    fitRow->addWidget(m_fill);
    vf->addRow("Frame", fitRow);
    connect(m_fit, &QPushButton::clicked, this, [this] { fitClip(false); });
    connect(m_fill, &QPushButton::clicked, this, [this] { fitClip(true); });
    cl->addWidget(m_videoBox);

    m_effectsBox = new QGroupBox("Effects");
    auto *ef = new QFormLayout(m_effectsBox);
    addSpin(ef, "Zoom at start", 100, 400, 5, 0, " %", "zoomFrom");
    addSpin(ef, "Zoom at end", 100, 400, 5, 0, " %", "zoomTo");
    addSpin(ef, "Zoom focus X", 0, 100, 5, 0, " %", "focusX");
    addSpin(ef, "Zoom focus Y", 0, 100, 5, 0, " %", "focusY");
    addSpin(ef, "Blur", 0, 100, 1, 0, " px", "blur");
    addSpin(ef, "Brightness", -100, 100, 5, 0, " %", "brightness");
    addSpin(ef, "Contrast", 0, 200, 5, 0, " %", "contrast");
    addSpin(ef, "Saturation", 0, 300, 5, 0, " %", "saturation");
    cl->addWidget(m_effectsBox);

    m_transBox = new QGroupBox("Transition from previous clip");
    auto *trf = new QFormLayout(m_transBox);
    m_transType = new QComboBox;
    m_transType->installEventFilter(this);
    for (TransitionType tt : {TransitionType::None, TransitionType::Dissolve, TransitionType::FadeBlack, TransitionType::Slide})
        m_transType->addItem(transitionName(tt), int(tt));
    trf->addRow("Type", m_transType);
    addSpin(trf, "Duration", 0.1, 10, 0.1, 2, " s", "transLen");
    cl->addWidget(m_transBox);
    connect(m_transType, &QComboBox::currentIndexChanged, this, [this] {
        m_timeline->applyTransition(TransitionType(m_transType->currentData().toInt()));
    });

    m_speedBox = new QGroupBox("Speed");
    auto *sf = new QFormLayout(m_speedBox);
    addSpin(sf, "Speed", 10, 1000, 10, 0, " %", "speed");
    cl->addWidget(m_speedBox);

    m_audioBox = new QGroupBox("Audio");
    auto *af = new QFormLayout(m_audioBox);
    addSpin(af, "Volume", 0, 300, 5, 0, " %", "volume");
    cl->addWidget(m_audioBox);

    auto *fadeBox = new QGroupBox("Fades");
    auto *ff = new QFormLayout(fadeBox);
    addSpin(ff, "Fade in", 0, 30, 0.1, 2, " s", "fadeIn");
    addSpin(ff, "Fade out", 0, 30, 0.1, 2, " s", "fadeOut");
    cl->addWidget(fadeBox);

    auto *buttons = new QHBoxLayout;
    m_detach = new QPushButton("Detach audio");
    auto *reset = new QPushButton("Reset");
    buttons->addWidget(m_detach);
    buttons->addWidget(reset);
    cl->addLayout(buttons);
    cl->addStretch();
    m_stack->addWidget(clipPage);

    connect(m_detach, &QPushButton::clicked, m_timeline, &TimelineView::detachAudio);
    connect(reset, &QPushButton::clicked, this, [this] {
        const QString id = m_timeline->selectedClip();
        const QStringList group = m_project->linkedGroup(id);
        QList<Track> tracks = m_project->tracks();
        for (Track &t : tracks)
            for (Clip &c : t.clips)
                if (group.contains(c.id)) {
                    // Speed reset keeps the same source range.
                    const double s = c.props.speed;
                    if (!qFuzzyCompare(s, 1.0)) {
                        c.in = int(std::round(c.in * s));
                        c.out = c.in + int(std::round(c.length() * s)) - 1;
                        int next = INT_MAX;
                        for (const Clip &o : t.clips)
                            if (o.id != c.id && o.start >= c.start) next = std::min(next, o.start);
                        if (next != INT_MAX) c.out = std::min(c.out, c.in + (next - c.start) - 1);
                        c.out = std::min(c.out, m_project->maxClipFrames(c.mediaId, 1.0) - 1);
                    }
                    c.props = ClipProps();
                }
        m_timeline->commit({tracks, m_project->markers()}, "Reset clip properties");
    });

    connect(m_timeline, &TimelineView::selectionChanged, this, &PropertiesPanel::refresh);
    connect(m_project, &Project::timelineChanged, this, &PropertiesPanel::refresh);
    connect(m_project, &Project::settingsChanged, this, &PropertiesPanel::refresh);
    connect(m_project, &Project::mediaChanged, this, &PropertiesPanel::refresh);
    refresh();
}

QToolButton *PropertiesPanel::colorButton(const QString &field)
{
    auto *b = new QToolButton;
    b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    b->setText("Choose…");
    b->setToolTip(field == "color" ? "Text color" : field == "box" ? "Color of the box behind the text (transparent for none)"
                                                                 : "Color of the whole frame (transparent to show the video)");
    m_colors.insert(field, b);
    connect(b, &QToolButton::clicked, this, [this, field] {
        const QColor cur = b_color(m_colors.value(field));
        const QColor c = QColorDialog::getColor(cur, this, "Choose color", QColorDialog::ShowAlphaChannel);
        if (!c.isValid()) return;
        const QString v = c.name(QColor::HexArgb);
        editTitle(field, [field, v](TitleProps &t) {
            if (field == "color") t.color = v;
            else if (field == "box") t.box = v;
            else t.fill = v;
        });
    });
    return b;
}

QDoubleSpinBox *PropertiesPanel::addSpin(QFormLayout *form, const QString &label, double min, double max, double step,
                                         int decimals, const QString &suffix, const QString &field)
{
    auto *s = new QDoubleSpinBox;
    s->setRange(min, max);
    s->setSingleStep(step);
    s->setDecimals(decimals);
    s->setSuffix(suffix);
    s->setKeyboardTracking(false);
    s->setAccelerated(true);
    form->addRow(label, s);
    s->setFocusPolicy(Qt::StrongFocus);
    s->installEventFilter(this);
    m_spins.insert(field, s);
    connect(s, &QDoubleSpinBox::valueChanged, this, [this, field](double v) { apply(field, v); });
    return s;
}

void PropertiesPanel::refresh()
{
    const QString id = m_timeline->selectedClip();
    int ti = -1;
    const Clip *clip = id.isEmpty() ? nullptr : m_project->findClip(id, &ti);
    if (!clip) {
        const ProjectSettings &s = m_project->settings();
        int clips = 0;
        for (const Track &t : m_project->tracks()) clips += t.clips.size();
        m_projectInfo->setText(QString("Name: %1<br>Resolution: %2×%3<br>Frame rate: %4 fps<br>Duration: %5<br>"
                                       "Media: %6 · Clips: %7 · Markers: %8<br>File: %9")
                                   .arg(s.name.toHtmlEscaped())
                                   .arg(s.width)
                                   .arg(s.height)
                                   .arg(s.fps(), 0, 'g', 5)
                                   .arg(Timecode::format(m_project->duration(), s.fps()))
                                   .arg(m_project->media().size())
                                   .arg(clips)
                                   .arg(m_project->markers().size())
                                   .arg(m_project->filePath().isEmpty() ? "not saved"
                                                                        : QFileInfo(m_project->filePath()).fileName().toHtmlEscaped()));
        m_stack->setCurrentIndex(0);
        return;
    }

    // Every selected clip; fields show only what they all have, and a dash where their values differ.
    struct Sel { const Clip *clip; const Track *track; const Clip *audio; };
    QList<Sel> sel;
    for (const QString &sid : m_timeline->selectedClips()) {
        int st = -1;
        const Clip *c = m_project->findClip(sid, &st);
        if (!c) continue;
        const Track *t = &m_project->tracks()[st];
        // Volume lives on the audio clip; for a linked video, use its partner's.
        const Clip *audio = t->kind == TrackKind::Audio ? c : nullptr;
        for (const QString &gid : m_project->linkedGroup(sid)) {
            int gt = -1;
            const Clip *g = m_project->findClip(gid, &gt);
            if (g && m_project->tracks()[gt].kind == TrackKind::Audio && !audio) audio = g;
        }
        sel.append({c, t, audio});
    }
    if (sel.isEmpty()) sel.append({clip, &m_project->tracks()[ti], nullptr});
    const bool multi = sel.size() > 1;
    const double fps = m_project->settings().fps();

    bool allVideo = true, allTitles = true, anyTitle = false, allAudio = true, allSpeed = true, allAdjacent = true;
    for (const Sel &x : sel) {
        const MediaItem *m = m_project->findMedia(x.clip->mediaId);
        allVideo &= x.track->kind == TrackKind::Video;
        allTitles &= x.clip->isTitle;
        anyTitle |= x.clip->isTitle;
        allAudio &= x.audio != nullptr;
        allSpeed &= !x.clip->isTitle && (!m || m->type != MediaType::Image);
        bool adjacent = x.clip->transition != TransitionType::None;
        for (const Clip &o : x.track->clips)
            if (o.end() == x.clip->start) adjacent = true;
        allAdjacent &= adjacent;
    }

    if (multi) {
        m_clipTitle->setText(QString("<b>%1 clips selected</b><br>Changes apply to all of them.").arg(sel.size()));
    } else {
        const MediaItem *media = m_project->findMedia(clip->mediaId);
        const QString clipName = clip->isTitle ? QString("Title") : media ? media->name : QString("Missing media");
        m_clipTitle->setText(QString("<b>%1</b><br>%2 · %3 · %4")
                                 .arg(clipName.toHtmlEscaped(), sel.first().track->name,
                                      Timecode::format(clip->start, fps), Timecode::format(clip->length(), fps)));
    }
    m_videoBox->setVisible(allVideo);
    m_effectsBox->setVisible(allVideo);
    m_titleBox->setVisible(allTitles);
    m_titleText->setEnabled(!multi);
    m_fit->setEnabled(!anyTitle);
    m_fill->setEnabled(!anyTitle);
    m_speedBox->setVisible(allSpeed);
    m_audioBox->setVisible(allAudio);
    m_transBox->setVisible(allAdjacent);
    bool sameTrans = true;
    for (const Sel &x : sel) sameTrans &= x.clip->transition == clip->transition;
    {
        const QSignalBlocker b(m_transType);
        m_transType->setCurrentIndex(sameTrans ? m_transType->findData(int(clip->transition)) : -1);
    }
    m_spins.value("transLen")->setEnabled(sameTrans && clip->transition != TransitionType::None);
    if (allTitles) {
        const TitleProps &t = clip->title;
        const QSignalBlocker b1(m_titleText), b2(m_titleFont), b3(m_titleBold), b4(m_titleOutline), b5(m_titlePlace);
        if (m_titleText->toPlainText() != t.text) m_titleText->setPlainText(multi ? QString() : t.text);
        m_titleFont->setCurrentFont(QFont(t.family));
        m_titleBold->setChecked(t.bold);
        m_titleOutline->setChecked(t.outline);
        m_titlePlace->setCurrentIndex(std::max(0, m_titlePlace->findData(t.place)));
        setSwatch(m_colors.value("color"), t.color);
        setSwatch(m_colors.value("box"), t.box);
        setSwatch(m_colors.value("fill"), t.fill);
    }
    bool linked = false;
    for (const Sel &x : sel) linked |= m_project->linkedGroup(x.clip->id).size() > 1;
    m_detach->setVisible(linked);

    auto valuesOf = [this, fps](const Clip &c, const Clip *audio) {
        const ClipProps &p = c.props;
        const Transform tr = p.transformAt(sourceFrame(c));
        return QHash<QString, double>{
            {"x", std::round(tr.x)}, {"y", std::round(tr.y)}, {"scale", tr.scale * 100}, {"rotation", tr.rotation},
            {"opacity", p.opacity * 100},
            {"cropL", p.cropL * 100}, {"cropR", p.cropR * 100}, {"cropT", p.cropT * 100}, {"cropB", p.cropB * 100},
            {"speed", p.speed * 100}, {"volume", (audio ? audio->props.volume : 1.0) * 100},
            {"fadeIn", p.fadeIn / fps}, {"fadeOut", p.fadeOut / fps},
            {"zoomFrom", p.zoomFrom * 100}, {"zoomTo", p.zoomTo * 100}, {"focusX", p.focusX * 100}, {"focusY", p.focusY * 100},
            {"blur", p.blur}, {"brightness", p.brightness * 100}, {"contrast", p.contrast * 100}, {"saturation", p.saturation * 100},
            {"transLen", c.transitionLen / fps}, {"titleSize", double(c.title.size)},
        };
    };
    const QHash<QString, double> first = valuesOf(*sel.first().clip, sel.first().audio);
    for (auto it = first.begin(); it != first.end(); ++it) {
        bool same = true;
        for (const Sel &x : sel) same &= qFuzzyCompare(1.0 + valuesOf(*x.clip, x.audio).value(it.key()), 1.0 + it.value());
        QDoubleSpinBox *s = m_spins.value(it.key());
        const QSignalBlocker b(s);
        // A dash marks values that differ; typing a value sets it on all clips.
        s->setSpecialValueText(same ? QString() : QString::fromUtf8("—"));
        s->setValue(same ? it.value() : s->minimum());
    }

    // Animation switch: partly checked when the selected clips differ.
    int animated = 0;
    for (const Sel &x : sel) animated += x.clip->props.animate;
    m_animate->setTristate(animated > 0 && animated < sel.size());
    m_animate->setCheckState(animated == 0 ? Qt::Unchecked : animated == sel.size() ? Qt::Checked : Qt::PartiallyChecked);
    m_keyRow->setVisible(!multi && clip->props.animate);
    if (!multi && clip->props.animate) {
        const int key = clip->props.keyAt(sourceFrame(*clip));
        m_keyBtn->setChecked(key >= 0);
        m_keyBtn->setToolTip(key >= 0 ? "Remove the keyframe at the playhead" : "Add a keyframe at the playhead");
        const int n = clip->props.keys.size();
        m_keyInfo->setText(key >= 0 ? QString("Keyframe %1 of %2").arg(key + 1).arg(n)
                                    : QString("%1 keyframe%2").arg(n).arg(n == 1 ? "" : "s"));
    }
    m_stack->setCurrentIndex(1);
}

void PropertiesPanel::playheadMoved()
{
    for (const QString &id : m_timeline->selectedClips())
        if (const Clip *c = m_project->findClip(id); c && c->props.animate) {
            refresh();
            return;
        }
}

int PropertiesPanel::sourceFrame(const Clip &c) const
{
    return std::clamp(c.in + m_timeline->playhead() - c.start, c.in, c.out);
}

void PropertiesPanel::setAnimate(bool on)
{
    const QStringList selected = m_timeline->selectedClips();
    QList<Track> tracks = m_project->tracks();
    for (Track &t : tracks)
        for (Clip &c : t.clips) {
            if (!selected.contains(c.id) || t.kind != TrackKind::Video || c.props.animate == on) continue;
            const int f = sourceFrame(c);
            const Transform tr = c.props.transformAt(f);
            c.props.animate = on;
            c.props.keys.clear();
            // Turning it on starts with one keyframe holding the current look; off keeps the look at the playhead.
            c.props.setTransformAt(f, tr);
        }
    m_timeline->commit({tracks, m_project->markers()}, on ? "Animate clip" : "Stop animating clip");
}

void PropertiesPanel::toggleKeyframe()
{
    int ti = -1;
    const Clip *c = m_project->findClip(m_timeline->selectedClip(), &ti);
    if (!c || !c->props.animate) return;
    QList<Track> tracks = m_project->tracks();
    Clip &e = tracks[ti].clips[tracks[ti].indexOf(c->id)];
    const int f = sourceFrame(e);
    const int key = e.props.keyAt(f);
    if (key >= 0) {
        if (e.props.keys.size() == 1) { // the last keyframe holds the look, so it stays
            refresh();
            return;
        }
        e.props.keys.removeAt(key);
    } else {
        e.props.setTransformAt(f, e.props.transformAt(f));
    }
    m_timeline->commit({tracks, m_project->markers()}, key >= 0 ? "Remove keyframe" : "Add keyframe");
}

void PropertiesPanel::jumpKeyframe(int direction)
{
    const Clip *c = m_project->findClip(m_timeline->selectedClip());
    if (!c || !c->props.animate) return;
    const int f = sourceFrame(*c);
    int target = INT_MIN;
    for (const Keyframe &k : c->props.keys) {
        if (k.frame < c->in || k.frame > c->out) continue;
        if (direction < 0 && k.frame < f) target = k.frame;
        if (direction > 0 && k.frame > f) { target = k.frame; break; }
    }
    if (target != INT_MIN) emit seekRequested(c->start + target - c->in);
}

void PropertiesPanel::apply(const QString &field, double v)
{
    const QString id = m_timeline->selectedClip();
    if (id.isEmpty() || !m_project->findClip(id)) return;
    const QStringList selected = m_timeline->selectedClips();
    QStringList group;
    for (const QString &sid : selected)
        for (const QString &g : m_project->linkedGroup(sid))
            if (!group.contains(g)) group << g;
    if (QDoubleSpinBox *s = m_spins.value(field)) s->setSpecialValueText({});
    const double fps = m_project->settings().fps();
    QList<Track> tracks = m_project->tracks();

    for (Track &t : tracks) {
        for (Clip &c : t.clips) {
            const bool self = selected.contains(c.id);
            if (!group.contains(c.id)) continue;
            ClipProps &p = c.props;
            if ((field == "x" || field == "y" || field == "scale" || field == "rotation") && self) {
                const int f = sourceFrame(c);
                Transform tr = p.transformAt(f);
                if (field == "x") tr.x = v;
                else if (field == "y") tr.y = v;
                else if (field == "scale") tr.scale = v / 100;
                else tr.rotation = v;
                p.setTransformAt(f, tr);
            }
            else if (field == "opacity" && self) p.opacity = v / 100;
            else if (field == "cropL" && self) p.cropL = v / 100;
            else if (field == "cropR" && self) p.cropR = v / 100;
            else if (field == "cropT" && self) p.cropT = v / 100;
            else if (field == "cropB" && self) p.cropB = v / 100;
            else if (field == "zoomFrom" && self) p.zoomFrom = v / 100;
            else if (field == "zoomTo" && self) p.zoomTo = v / 100;
            else if (field == "focusX" && self) p.focusX = v / 100;
            else if (field == "focusY" && self) p.focusY = v / 100;
            else if (field == "blur" && self) p.blur = v;
            else if (field == "brightness" && self) p.brightness = v / 100;
            else if (field == "contrast" && self) p.contrast = v / 100;
            else if (field == "saturation" && self) p.saturation = v / 100;
            else if (field == "titleSize" && self) c.title.size = int(v);
            else if (field == "transLen" && c.transition != TransitionType::None)
                c.transitionLen = std::clamp(int(std::round(v * fps)), 2, std::max(2, c.length() - 1));
            else if (field == "volume" && t.kind == TrackKind::Audio) p.volume = v / 100;
            else if (field == "fadeIn") p.fadeIn = int(std::round(v * fps));
            else if (field == "fadeOut") p.fadeOut = int(std::round(v * fps));
            else if (field == "speed") {
                // in/out are in speed-adjusted frames: rescale them so the same source range plays.
                const double ratio = p.speed / (v / 100);
                p.speed = v / 100;
                c.in = int(std::round(c.in * ratio));
                c.out = c.in + std::max(1, int(std::round(c.length() * ratio))) - 1;
                c.out = std::min(c.out, m_project->maxClipFrames(c.mediaId, p.speed) - 1);
                for (Keyframe &k : p.keys) k.frame = int(std::round(k.frame * ratio));
                int next = INT_MAX;
                for (const Clip &o : t.clips)
                    if (o.id != c.id && o.start >= c.start) next = std::min(next, o.start);
                if (next != INT_MAX) c.out = std::min(c.out, c.in + (next - c.start) - 1);
                c.out = std::max(c.out, c.in);
            }
        }
    }
    m_timeline->commit({tracks, m_project->markers()}, "Change " + field, "prop:" + selected.join(',') + ":" + field);
}

void PropertiesPanel::editTitle(const QString &field, const std::function<void(TitleProps &)> &fn)
{
    const QStringList selected = m_timeline->selectedClips();
    QList<Track> tracks = m_project->tracks();
    bool changed = false;
    for (Track &t : tracks)
        for (Clip &c : t.clips) {
            if (!c.isTitle || !selected.contains(c.id)) continue;
            const TitleProps before = c.title;
            fn(c.title);
            changed |= !(before == c.title);
        }
    if (changed) m_timeline->commit({tracks, m_project->markers()}, "Edit title", "title:" + selected.join(',') + ":" + field);
}

// Fit shows the whole picture; fill scales it to cover the frame (edges are cut off).
void PropertiesPanel::fitClip(bool fill)
{
    const QStringList selected = m_timeline->selectedClips();
    const ProjectSettings &ps = m_project->settings();
    const double frameAspect = double(ps.width) / ps.height;
    QList<Track> tracks = m_project->tracks();
    for (Track &t : tracks)
        for (Clip &c : t.clips) {
            if (c.isTitle || !selected.contains(c.id) || t.kind != TrackKind::Video) continue;
            const MediaItem *m = m_project->findMedia(c.mediaId);
            ClipProps &p = c.props;
            const int f = sourceFrame(c);
            Transform tr = p.transformAt(f);
            tr.x = tr.y = 0;
            tr.scale = 1.0;
            if (fill && m && m->width > 0 && m->height > 0) {
                const double aspect = m->width * (1 - p.cropL - p.cropR) / (m->height * (1 - p.cropT - p.cropB));
                tr.scale = std::max(aspect / frameAspect, frameAspect / aspect);
            }
            p.setTransformAt(f, tr);
        }
    m_timeline->commit({tracks, m_project->markers()}, fill ? "Fill frame" : "Fit to frame");
}

// The mouse wheel scrolls the panel; it only changes a field that has been clicked first.
bool PropertiesPanel::eventFilter(QObject *o, QEvent *e)
{
    if (e->type() == QEvent::Wheel) {
        auto *w = qobject_cast<QWidget *>(o);
        if (w && !w->hasFocus()) {
            QCoreApplication::sendEvent(m_scroll->verticalScrollBar(), e);
            return true;
        }
    }
    return QWidget::eventFilter(o, e);
}
