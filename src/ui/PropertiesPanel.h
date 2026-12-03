#pragma once

#include <QHash>
#include <QWidget>

#include <functional>

class Project;
class TimelineView;
class QDoubleSpinBox;
class QFormLayout;
class QGroupBox;
class QLabel;
class QPushButton;
class QStackedWidget;
class QPlainTextEdit;
class QFontComboBox;
class QCheckBox;
class QComboBox;
class QToolButton;
struct Clip;
struct TitleProps;

// Right dock: edits the selected clip, or shows project info when nothing is selected.
class PropertiesPanel : public QWidget
{
    Q_OBJECT
public:
    PropertiesPanel(Project *project, TimelineView *timeline, QWidget *parent = nullptr);

    // Animated clips show their values at the playhead.
    void playheadMoved();

signals:
    void projectSettingsRequested();
    void seekRequested(int frame);

protected:
    bool eventFilter(QObject *o, QEvent *e) override;

private:
    void refresh();
    QDoubleSpinBox *addSpin(QFormLayout *form, const QString &label, double min, double max, double step,
                            int decimals, const QString &suffix, const QString &field);
    void apply(const QString &field, double value);
    void editTitle(const QString &field, const std::function<void(TitleProps &)> &fn);
    void fitClip(bool fill);
    void setAnimate(bool on);
    void toggleKeyframe();
    void jumpKeyframe(int direction);
    int sourceFrame(const Clip &c) const; // playhead as a source frame of the clip
    QToolButton *colorButton(const QString &field);

    Project *m_project;
    TimelineView *m_timeline;
    QStackedWidget *m_stack;
    class QScrollArea *m_scroll;
    QLabel *m_projectInfo;
    QLabel *m_clipTitle;
    QGroupBox *m_videoBox;
    QGroupBox *m_speedBox;
    QGroupBox *m_audioBox;
    QGroupBox *m_titleBox;
    QGroupBox *m_effectsBox;
    QGroupBox *m_transBox;
    QPlainTextEdit *m_titleText;
    QFontComboBox *m_titleFont;
    QCheckBox *m_titleBold;
    QCheckBox *m_titleOutline;
    QComboBox *m_titlePlace;
    QComboBox *m_transType;
    QPushButton *m_fit;
    QPushButton *m_fill;
    QHash<QString, QToolButton *> m_colors;
    QPushButton *m_detach;
    QCheckBox *m_animate;
    QWidget *m_keyRow;
    QToolButton *m_keyBtn;
    QLabel *m_keyInfo;
    QHash<QString, QDoubleSpinBox *> m_spins;
};
