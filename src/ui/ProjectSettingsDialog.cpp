#include "ProjectSettingsDialog.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include <iterator>

namespace {
struct Preset {
    const char *label;
    int w, h;
};
const Preset kPresets[] = {
    {"Landscape 1080p (1920×1080)", 1920, 1080},
    {"Landscape 720p (1280×720)", 1280, 720},
    {"Landscape 4K (3840×2160)", 3840, 2160},
    {"Vertical 9:16 (1080×1920)", 1080, 1920},
    {"Square 1:1 (1080×1080)", 1080, 1080},
    {"Portrait 4:5 (1080×1350)", 1080, 1350},
};
struct Rate {
    const char *label;
    int num, den;
};
const Rate kRates[] = {
    {"23.976", 24000, 1001}, {"24", 24, 1}, {"25", 25, 1}, {"29.97", 30000, 1001},
    {"30", 30, 1}, {"50", 50, 1}, {"59.94", 60000, 1001}, {"60", 60, 1},
};
} // namespace

ProjectSettingsDialog::ProjectSettingsDialog(const ProjectSettings &current, QWidget *parent, bool creating)
    : QDialog(parent), m_base(current)
{
    setWindowTitle(creating ? "New project" : "Project settings");
    setMinimumWidth(380);
    auto *layout = new QVBoxLayout(this);
    auto *form = new QFormLayout;

    m_name = new QLineEdit(current.name);
    form->addRow("Name", m_name);

    m_preset = new QComboBox;
    for (const Preset &p : kPresets) m_preset->addItem(QString::fromUtf8(p.label));
    m_preset->addItem("Custom");
    form->addRow("Format", m_preset);

    m_width = new QSpinBox;
    m_width->setRange(16, 7680);
    m_width->setSingleStep(2);
    m_width->setValue(current.width);
    m_height = new QSpinBox;
    m_height->setRange(16, 4320);
    m_height->setSingleStep(2);
    m_height->setValue(current.height);
    form->addRow("Width", m_width);
    form->addRow("Height", m_height);

    m_fps = new QComboBox;
    for (const Rate &r : kRates) m_fps->addItem(r.label);
    for (int i = 0; i < int(std::size(kRates)); ++i)
        if (kRates[i].num == current.fpsNum && kRates[i].den == current.fpsDen) m_fps->setCurrentIndex(i);
    form->addRow("Frame rate", m_fps);
    layout->addLayout(form);

    if (!creating) {
        auto *note = new QLabel("Changing the frame rate keeps clip timings in seconds.");
        note->setWordWrap(true);
        layout->addWidget(note);
    }

    auto *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    if (creating) {
        box->button(QDialogButtonBox::Ok)->setText("Create");
        box->button(QDialogButtonBox::Ok)->setObjectName("Accent");
        box->button(QDialogButtonBox::Ok)->setIcon(QIcon());
        m_name->selectAll();
    }
    layout->addWidget(box);
    connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto syncPreset = [this] {
        const QSignalBlocker b(m_preset);
        m_preset->setCurrentIndex(m_preset->count() - 1);
        for (int i = 0; i < int(std::size(kPresets)); ++i)
            if (kPresets[i].w == m_width->value() && kPresets[i].h == m_height->value()) m_preset->setCurrentIndex(i);
    };
    syncPreset();
    connect(m_width, &QSpinBox::valueChanged, this, syncPreset);
    connect(m_height, &QSpinBox::valueChanged, this, syncPreset);
    connect(m_preset, &QComboBox::currentIndexChanged, this, [this](int i) {
        if (i < 0 || i >= int(std::size(kPresets))) return;
        const QSignalBlocker bw(m_width), bh(m_height);
        m_width->setValue(kPresets[i].w);
        m_height->setValue(kPresets[i].h);
    });
}

ProjectSettings ProjectSettingsDialog::result() const
{
    ProjectSettings s = m_base;
    s.name = m_name->text().trimmed().isEmpty() ? m_base.name : m_name->text().trimmed();
    s.width = m_width->value() & ~1; // encoders need even sizes
    s.height = m_height->value() & ~1;
    const Rate &r = kRates[std::max(0, m_fps->currentIndex())];
    s.fpsNum = r.num;
    s.fpsDen = r.den;
    return s;
}
