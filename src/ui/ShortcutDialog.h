#pragma once

#include <QDialog>
#include <QHash>
#include <QKeySequence>
#include <QList>

class QAction;
class QKeySequenceEdit;
class QLabel;
class QTreeWidget;
class QTreeWidgetItem;

namespace Shortcuts {
// Remembers the action's current shortcuts as its defaults, then applies the user's saved ones.
void manage(QAction *action, const QString &group);
QList<QAction *> actions();
}

// Lists every menu action with its keys; changes are saved in the settings.
class ShortcutDialog : public QDialog
{
    Q_OBJECT
public:
    explicit ShortcutDialog(QWidget *parent = nullptr);
    void accept() override;

private:
    void select(QTreeWidgetItem *item);
    void assign(const QKeySequence &key);
    void setKeys(QAction *a, const QList<QKeySequence> &keys);
    QAction *current() const;
    QTreeWidgetItem *itemFor(QAction *a) const;

    QTreeWidget *m_tree;
    QKeySequenceEdit *m_edit;
    QLabel *m_hint;
    QHash<QAction *, QList<QKeySequence>> m_keys; // pending, applied on OK
};
