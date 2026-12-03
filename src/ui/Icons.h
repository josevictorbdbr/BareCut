#pragma once

#include <QColor>
#include <QIcon>
#include <QString>

class QAbstractButton;

// Line icons drawn from inline SVG in theme colors.
namespace Icons {

QIcon icon(const QString &name, const QColor &color, const QColor &checkedColor = {});
// Sets the icon on a button and redraws it when the theme changes. With accentWhenChecked the
// icon turns the accent color while the button is checked.
void bind(QAbstractButton *button, const QString &name, bool accentWhenChecked = false, const QString &token = "text.primary");

} // namespace Icons
