#pragma once

#include <QDialog>
#include <QHash>

class QComboBox;
class QPushButton;

// Appearance settings: base theme plus a color picker for every token. Changes apply live.
class ThemeDialog : public QDialog
{
    Q_OBJECT
public:
    explicit ThemeDialog(QWidget *parent = nullptr);

private:
    void refreshSwatches();

    QComboBox *m_base;
    QHash<QString, QPushButton *> m_buttons;
};
