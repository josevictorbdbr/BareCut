#include "ThemeManager.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

#include <algorithm>

namespace {

struct TokenDef {
    const char *name;
    const char *dark;
    const char *light;
};

// Order here is the order shown in the color editor.
const TokenDef kTokens[] = {
    {"bg.app", "#111213", "#E4E6E8"},
    {"bg.panel", "#1A1B1D", "#F6F7F8"},
    {"bg.elevated", "#242629", "#FFFFFF"},
    {"bg.input", "#141516", "#FFFFFF"},
    {"border", "#2A2C2F", "#D3D6DA"},
    {"text.primary", "#E7E8E9", "#1C1E20"},
    {"text.secondary", "#8E9196", "#5E6368"},
    {"accent", "#7AC943", "#4E9A1E"},           // the logo's green
    {"accent.text", "#0E1A07", "#FFFFFF"},      // text on accent buttons
    {"hover", "#2A2D30", "#E9ECE6"},
    {"selection", "#31422A", "#D5EBC3"},
    {"preview.bg", "#000000", "#000000"},
    {"timeline.bg", "#151617", "#EDEFF0"},
    {"timeline.ruler", "#1A1B1D", "#F6F7F8"},
    {"clip.video", "#2C5366", "#A9CBDF"},
    {"clip.audio", "#2D4F33", "#B5D9A8"},
    {"clip.title", "#523F78", "#CDBEEF"},
    {"clip.transition", "#E7E8E9", "#1C1E20"},
    {"clip.selectedOutline", "#B4EB7F", "#2E6A0B"},
    {"waveform", "#8FD16A", "#356F16"},
    {"playhead", "#7AC943", "#4E9A1E"},
    {"marker", "#F0B429", "#C08400"},
    {"danger", "#E5534B", "#C62828"},
};

const TokenDef *findToken(const QString &name)
{
    for (const TokenDef &t : kTokens)
        if (name == QLatin1String(t.name)) return &t;
    return nullptr;
}

} // namespace

ThemeManager *ThemeManager::instance()
{
    static ThemeManager *s = new ThemeManager(qApp);
    return s;
}

ThemeManager::ThemeManager(QObject *parent) : QObject(parent) {}

QStringList ThemeManager::tokens() const
{
    QStringList out;
    for (const TokenDef &t : kTokens) out << t.name;
    return out;
}

QColor ThemeManager::defaultColor(const QString &token) const
{
    const TokenDef *t = findToken(token);
    if (!t) return Qt::magenta;
    return QColor(m_base == Base::Dark ? t->dark : t->light);
}

QColor ThemeManager::color(const QString &token) const
{
    auto it = m_overrides.constFind(token);
    return it != m_overrides.constEnd() ? *it : defaultColor(token);
}

void ThemeManager::setBase(Base b)
{
    m_base = b;
    apply();
}

void ThemeManager::setColor(const QString &token, const QColor &c)
{
    if (c == defaultColor(token)) m_overrides.remove(token);
    else m_overrides.insert(token, c);
    apply();
}

void ThemeManager::resetToken(const QString &token)
{
    m_overrides.remove(token);
    apply();
}

void ThemeManager::resetAll()
{
    m_overrides.clear();
    apply();
}

QString ThemeManager::configPath() const
{
    return QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation) + "/theme.json";
}

static QJsonObject toJson(ThemeManager::Base base, const QHash<QString, QColor> &overrides)
{
    QJsonObject o;
    for (auto it = overrides.cbegin(); it != overrides.cend(); ++it) o[it.key()] = it.value().name();
    return QJsonObject{{"base", base == ThemeManager::Base::Dark ? "dark" : "light"}, {"tokens", o}};
}

void ThemeManager::load()
{
    QString err;
    if (QFile::exists(configPath())) importFile(configPath(), &err);
}

void ThemeManager::save() const
{
    QString err;
    QDir().mkpath(QFileInfo(configPath()).absolutePath());
    exportFile(configPath(), &err);
}

bool ThemeManager::importFile(const QString &path, QString *error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = f.errorString();
        return false;
    }
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    if (root.isEmpty()) {
        if (error) *error = "Invalid theme file.";
        return false;
    }
    m_base = root["base"].toString() == "light" ? Base::Light : Base::Dark;
    m_overrides.clear();
    const QJsonObject t = root["tokens"].toObject();
    for (auto it = t.begin(); it != t.end(); ++it) {
        const QColor c(it.value().toString());
        if (findToken(it.key()) && c.isValid()) m_overrides.insert(it.key(), c);
    }
    apply();
    return true;
}

bool ThemeManager::exportFile(const QString &path, QString *error) const
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        if (error) *error = f.errorString();
        return false;
    }
    f.write(QJsonDocument(toJson(m_base, m_overrides)).toJson());
    return true;
}

void ThemeManager::apply()
{
    qApp->setStyleSheet(styleSheet());
    emit themeChanged();
}

QString ThemeManager::styleSheet() const
{
    QString qss = QStringLiteral(R"(
* { color: @text.primary; font-size: 9pt; }
QWidget { background: transparent; }
QMainWindow { background: @bg.app; }
QDialog { background: @bg.panel; }
QMainWindow::separator { background: @bg.app; width: 6px; height: 6px; }
#Panel { background: @bg.panel; border: 1px solid @border; border-radius: 8px; }
#PanelHeader { color: @text.secondary; font-weight: 600; padding: 2px 2px; }
#MenuStrip { background: @bg.app; }
QMenuBar { background: @bg.app; padding: 2px 4px; }
QMenuBar::item { padding: 5px 10px; background: transparent; border-radius: 4px; }
QMenuBar::item:selected { background: @hover; }
QMenu { background: @bg.elevated; border: 1px solid @border; border-radius: 6px; padding: 4px; }
QMenu::item { padding: 6px 26px 6px 14px; border-radius: 4px; }
QMenu::item:selected { background: @selection; }
QMenu::item:disabled { color: @text.secondary; }
QMenu::separator { height: 1px; background: @border; margin: 4px 6px; }
QToolButton, QPushButton { background: @bg.elevated; border: 1px solid @border; border-radius: 5px; padding: 4px 10px; }
QToolButton:hover, QPushButton:hover { background: @hover; }
QToolButton:pressed, QPushButton:pressed, QToolButton:checked { background: @selection; }
QToolButton:disabled, QPushButton:disabled { color: @text.secondary; }
QToolButton#Icon { background: transparent; border: none; padding: 4px; border-radius: 5px; }
QToolButton#Icon:hover { background: @hover; }
QToolButton#Icon:checked { background: @selection; }
QToolButton#Category { background: transparent; border: none; border-radius: 6px; padding: 6px 4px 4px 4px; color: @text.secondary; }
QToolButton#Category:hover { background: @hover; color: @text.primary; }
QToolButton#Category:checked { color: @accent; background: @bg.elevated; }
QPushButton#Accent, QToolButton#Accent { background: @accent; color: @accent.text; border: none; font-weight: 600; padding: 5px 16px; }
QPushButton#Accent:hover, QToolButton#Accent:hover { background: @clip.selectedOutline; }
QPushButton#Accent:disabled { background: @border; color: @text.secondary; }
QToolButton#Accent { padding: 2px; }
#TitleBar { background: @bg.app; }
QMainWindow { border: 1px solid @border; }
QMenuBar#TitleMenu { background: transparent; }
QLabel#WindowTitle { color: @text.secondary; }
QToolButton#WindowButton, QToolButton#WindowClose { border: none; border-radius: 0; background: transparent; }
QToolButton#WindowButton:hover { background: @hover; }
QToolButton#WindowClose:hover { background: @danger; }
#FullscreenBar { background: @bg.panel; border: 1px solid @border; border-radius: 10px; }
QPushButton:default { border-color: @accent; }
QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox, QPlainTextEdit { background: @bg.input; border: 1px solid @border; border-radius: 5px; padding: 3px 6px; selection-background-color: @selection; }
QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QDoubleSpinBox:focus, QPlainTextEdit:focus { border-color: @accent; }
QComboBox QAbstractItemView { background: @bg.elevated; border: 1px solid @border; selection-background-color: @selection; outline: none; }
QGroupBox { border: none; border-top: 1px solid @border; margin-top: 14px; padding-top: 6px; font-weight: 600; }
QGroupBox::title { subcontrol-origin: margin; left: 0; padding: 0 4px 0 0; color: @text.secondary; }
QCheckBox::indicator { width: 14px; height: 14px; border: 1px solid @border; border-radius: 3px; background: @bg.input; }
QCheckBox::indicator:checked { background: @accent; border-color: @accent; }
QListView, QTreeView, QScrollArea { background: transparent; border: none; }
QListView::item { padding: 4px; border-radius: 6px; }
QListView::item:hover { background: @hover; }
QListView::item:selected { background: @selection; color: @text.primary; }
QScrollBar:horizontal { height: 10px; background: transparent; }
QScrollBar:vertical { width: 10px; background: transparent; }
QScrollBar::handle { background: @border; border-radius: 4px; min-width: 24px; min-height: 24px; margin: 2px; }
QScrollBar::handle:hover { background: @text.secondary; }
QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }
QScrollBar::add-page, QScrollBar::sub-page { background: none; }
QSlider::groove:horizontal { height: 3px; background: @border; border-radius: 1px; }
QSlider::sub-page:horizontal { background: @accent; border-radius: 1px; }
QSlider::handle:horizontal { width: 12px; margin: -5px 0; border-radius: 6px; background: @text.primary; }
QProgressBar { background: @bg.input; border: 1px solid @border; border-radius: 5px; text-align: center; }
QProgressBar::chunk { background: @accent; border-radius: 4px; }
QTabWidget::pane { border: none; }
QTabBar::tab { background: transparent; padding: 6px 12px; color: @text.secondary; border-bottom: 2px solid transparent; }
QTabBar::tab:selected { color: @text.primary; border-bottom-color: @accent; }
QStatusBar { background: @bg.app; color: @text.secondary; }
QStatusBar QLabel { color: @text.secondary; }
QToolTip { background: @bg.elevated; color: @text.primary; border: 1px solid @border; padding: 4px; }
#Hint { color: @text.secondary; }
#EditBar, #LibraryBar, #TransportBar, #CategoryBar { background: transparent; }
#EditBar, #CategoryBar { border-bottom: 1px solid @border; }
#TransportBar { border-top: 1px solid @border; }
#Timecode { font-family: Consolas, monospace; font-size: 10pt; color: @text.primary; }
#EmptyTitle { font-size: 11pt; font-weight: 600; }
)");
    // Longest names first so "bg.app" does not clobber a longer token sharing its prefix.
    QStringList names = tokens();
    std::sort(names.begin(), names.end(), [](const QString &a, const QString &b) { return a.size() > b.size(); });
    for (const QString &t : names) qss.replace("@" + t, color(t).name());
    return qss;
}
