#include "ExportDialog.h"

#include "core/Project.h"
#include "engine/Exporter.h"

#include <QComboBox>
#include <QFutureWatcher>
#include <QSettings>
#include <QtConcurrent>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QStandardPaths>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

ExportDialog::ExportDialog(Project *project, QWidget *parent)
    : QDialog(parent), m_project(project), m_exporter(new Exporter(this))
{
    setWindowTitle("Export");
    setMinimumWidth(480);
    const ProjectSettings &s = project->settings();

    auto *layout = new QVBoxLayout(this);
    auto *form = new QFormLayout;

    QString base = project->filePath().isEmpty()
                       ? QStandardPaths::writableLocation(QStandardPaths::MoviesLocation) + "/" + s.name
                       : QFileInfo(project->filePath()).absolutePath() + "/" + QFileInfo(project->filePath()).completeBaseName();
    m_path = new QLineEdit(QDir::toNativeSeparators(base + ".mp4"));
    auto *browse = new QToolButton;
    browse->setText("…");
    auto *pathRow = new QHBoxLayout;
    pathRow->addWidget(m_path, 1);
    pathRow->addWidget(browse);
    form->addRow("File", pathRow);

    // Presets: label, width, height (0 = project), gif. GIF width keeps the project's shape.
    m_preset = new QComboBox;
    m_preset->addItem(QString("Project settings (%1×%2)").arg(s.width).arg(s.height), QVariantList{0, 0, false});
    m_preset->addItem(QString::fromUtf8("YouTube 1080p (1920×1080)"), QVariantList{1920, 1080, false});
    m_preset->addItem(QString::fromUtf8("YouTube 4K (3840×2160)"), QVariantList{3840, 2160, false});
    m_preset->addItem(QString::fromUtf8("Shorts / Reels / TikTok (1080×1920)"), QVariantList{1080, 1920, false});
    m_preset->addItem(QString::fromUtf8("Square post (1080×1080)"), QVariantList{1080, 1080, false});
    const int gifW = 640, gifH = (int(640.0 * s.height / s.width) + 1) & ~1;
    m_preset->addItem(QString::fromUtf8("Animated GIF (%1×%2, 15 fps, no sound)").arg(gifW).arg(gifH), QVariantList{gifW, gifH, true});
    form->addRow("Preset", m_preset);
    m_format = new QLabel;
    form->addRow("Format", m_format);
    m_note = new QLabel;
    m_note->setWordWrap(true);
    m_switch = new QPushButton;
    auto *noteBox = new QVBoxLayout;
    noteBox->addWidget(m_note);
    noteBox->addWidget(m_switch, 0, Qt::AlignLeft);
    form->addRow("", noteBox);
    connect(m_switch, &QPushButton::clicked, this, [this] {
        const QVariantList preset = m_preset->currentData().toList();
        ProjectSettings ps = m_project->settings();
        ps.width = preset.value(0).toInt();
        ps.height = preset.value(1).toInt();
        m_project->setSettings(ps);
        // The labels that show the project size are rebuilt.
        m_preset->setItemText(0, QString("Project settings (%1×%2)").arg(ps.width).arg(ps.height));
        const int gw = 640, gh = (int(640.0 * ps.height / ps.width) + 1) & ~1;
        const int gif = m_preset->count() - 1;
        m_preset->setItemText(gif, QString::fromUtf8("Animated GIF (%1×%2, 15 fps, no sound)").arg(gw).arg(gh));
        m_preset->setItemData(gif, QVariantList{gw, gh, true});
        presetChanged();
    });

    m_quality = new QComboBox;
    m_quality->addItem("High (CRF 18)", 18);
    m_quality->addItem("Good (CRF 20)", 20);
    m_quality->addItem("Small file (CRF 24)", 24);
    m_quality->setCurrentIndex(1);
    form->addRow("Quality", m_quality);

    m_speed = new QComboBox;
    m_speed->addItems({"veryfast", "fast", "medium", "slow"});
    m_speed->setCurrentText("medium");
    form->addRow("Encoder speed", m_speed);

    m_encoder = new QComboBox;
    m_encoder->setToolTip("A graphics card encoder is much faster, files are a bit larger at the same quality");
    form->addRow("Encoder", m_encoder);
    // Hardware check runs once per session, in the background.
    static QStringList working;
    static bool checked = false;
    if (checked) {
        fillEncoders(working);
    } else {
        fillEncoders({});
        m_encoder->addItem("Checking graphics card…");
        auto *watcher = new QFutureWatcher<QStringList>(this);
        connect(watcher, &QFutureWatcher<QStringList>::finished, this, [this, watcher] {
            working = watcher->result();
            checked = true;
            fillEncoders(working);
        });
        watcher->setFuture(QtConcurrent::run(&Exporter::workingHardwareEncoders));
    }
    layout->addLayout(form);

    m_progress = new QProgressBar;
    m_progress->setRange(0, 100);
    m_progress->setValue(0);
    layout->addWidget(m_progress);
    m_status = new QLabel(QString("Duration: %1 frames").arg(project->duration()));
    m_status->setWordWrap(true);
    layout->addWidget(m_status);

    auto *buttons = new QHBoxLayout;
    buttons->addStretch();
    m_start = new QPushButton("Export");
    m_start->setDefault(true);
    m_close = new QPushButton("Close");
    buttons->addWidget(m_start);
    buttons->addWidget(m_close);
    layout->addLayout(buttons);

    connect(m_preset, &QComboBox::currentIndexChanged, this, &ExportDialog::presetChanged);
    presetChanged();
    connect(browse, &QToolButton::clicked, this, [this] {
        const bool gif = m_preset->currentData().toList().value(2).toBool();
        const QString p = QFileDialog::getSaveFileName(this, "Export to", m_path->text(), gif ? "GIF image (*.gif)" : "MP4 video (*.mp4)");
        if (!p.isEmpty()) m_path->setText(QDir::toNativeSeparators(p));
    });
    connect(m_start, &QPushButton::clicked, this, &ExportDialog::startExport);
    connect(m_close, &QPushButton::clicked, this, &ExportDialog::reject);
    connect(m_exporter, &Exporter::progress, m_progress, &QProgressBar::setValue);
    connect(m_exporter, &Exporter::finished, this, [this](bool ok, const QString &msg) {
        setRunning(false);
        m_status->setText(msg);
        if (ok) {
            m_close->setText("Close");
            QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(m_path->text()).absolutePath()));
        }
    });
}

void ExportDialog::fillEncoders(const QStringList &working)
{
    m_encoder->clear();
    m_encoder->addItem("Software (x264)", "libx264");
    for (const Exporter::Encoder &e : Exporter::hardwareEncoders())
        if (working.contains(e.codec)) m_encoder->addItem(e.label, e.codec);
    const int saved = m_encoder->findData(QSettings().value("export/encoder").toString());
    m_encoder->setCurrentIndex(qMax(0, saved));
}

void ExportDialog::startExport()
{
    ExportOptions opts;
    const QVariantList preset = m_preset->currentData().toList();
    opts.width = preset.value(0).toInt();
    opts.height = preset.value(1).toInt();
    opts.gif = preset.value(2).toBool();
    const QString ext = opts.gif ? ".gif" : ".mp4";
    opts.path = QDir::fromNativeSeparators(m_path->text().trimmed());
    if (!opts.path.endsWith(ext, Qt::CaseInsensitive)) opts.path += ext;
    opts.crf = m_quality->currentData().toInt();
    opts.preset = m_speed->currentText();
    opts.vcodec = m_encoder->currentData().toString();
    if (opts.vcodec.isEmpty()) opts.vcodec = "libx264";
    QSettings().setValue("export/encoder", opts.vcodec);
    QString err;
    if (!m_exporter->start(*m_project, opts, &err)) {
        m_status->setText(err);
        return;
    }
    m_status->setText("Exporting…");
    setRunning(true);
}

void ExportDialog::presetChanged()
{
    const ProjectSettings &s = m_project->settings();
    const QVariantList preset = m_preset->currentData().toList();
    const int w = preset.value(0).toInt() > 0 ? preset.value(0).toInt() : s.width;
    const int h = preset.value(1).toInt() > 0 ? preset.value(1).toInt() : s.height;
    const bool gif = preset.value(2).toBool();
    m_format->setText(QString("%1 · %2×%3 · %4 fps").arg(gif ? "GIF" : "MP4 · H.264 / AAC").arg(w).arg(h).arg(gif ? 15.0 : s.fps(), 0, 'g', 4));
    m_quality->setEnabled(!gif);
    m_speed->setEnabled(!gif);
    // Swap the extension to match.
    QString path = m_path->text();
    const QString ext = gif ? ".gif" : ".mp4";
    if (!path.endsWith(ext, Qt::CaseInsensitive)) {
        const int dot = path.lastIndexOf('.');
        if (dot > path.lastIndexOf(QDir::separator()) && dot > path.lastIndexOf('/')) path.truncate(dot);
        m_path->setText(path + ext);
    }
    // A different shape needs the project laid out for it first (titles and positions are per shape).
    const bool mismatch = !gif && qAbs(double(w) / h - double(s.width) / s.height) > 0.01;
    m_note->setText(mismatch ? QString("This preset is a different shape than your project (%1×%2). Switch the project to "
                                       "this shape first, then check the layout; Project → Fill the frame with all "
                                       "clips helps.").arg(s.width).arg(s.height)
                             : QString());
    m_switch->setText(QString("Switch project to %1×%2").arg(w).arg(h));
    m_note->setVisible(mismatch);
    m_switch->setVisible(mismatch);
    m_start->setEnabled(!mismatch && !m_exporter->isRunning());
}

void ExportDialog::setRunning(bool running)
{
    m_preset->setEnabled(!running);
    m_start->setEnabled(!running);
    if (!running) presetChanged();
    m_path->setEnabled(!running);
    const bool gif = m_preset->currentData().toList().value(2).toBool();
    m_quality->setEnabled(!running && !gif);
    m_speed->setEnabled(!running && !gif);
    m_encoder->setEnabled(!running && !gif);
    m_close->setText(running ? "Cancel" : "Close");
}

void ExportDialog::reject()
{
    if (m_exporter->isRunning()) {
        m_exporter->cancel();
        return;
    }
    QDialog::reject();
}
