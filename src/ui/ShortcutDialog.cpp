#include "ShortcutDialog.h"

#include <QAction>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {
const char kDefaults[] = "defaultKeys";
const char kGroup[] = "shortcutGroup";
const char kLabel[] = "shortcutLabel";

QList<QPointer<QAction>> &registry()
{
    static QList<QPointer<QAction>> list;
    return list;
}

QString settingsKey(QAction *a) { return "shortcuts/" + a->objectName(); }

QString cleanText(QString text) { return text.remove('&').remove(QString::fromUtf8("…")).trimmed(); }

QList<QKeySequence> defaults(QAction *a) { return a->property(kDefaults).value<QList<QKeySequence>>(); }

QString keysText(const QList<QKeySequence> &keys)
{
    return QKeySequence::listToString(keys, QKeySequence::NativeText);
}
} // namespace

void Shortcuts::manage(QAction *a, const QString &group)
{
    const QString label = cleanText(a->text());
    if (a->objectName().isEmpty()) {
        QString id = cleanText(group) + "." + label;
        id.replace(QRegularExpression("[^A-Za-z0-9.]+"), "_");
        a->setObjectName(id);
    }
    a->setProperty(kGroup, cleanText(group));
    a->setProperty(kLabel, label);
    a->setProperty(kDefaults, QVariant::fromValue(a->shortcuts()));
    QSettings st;
    if (st.contains(settingsKey(a)))
        a->setShortcuts(QKeySequence::listFromString(st.value(settingsKey(a)).toString(), QKeySequence::PortableText));
    registry().append(a);
}

QList<QAction *> Shortcuts::actions()
{
    QList<QAction *> list;
    for (const QPointer<QAction> &a : registry())
        if (a) list.append(a);
    return list;
}

ShortcutDialog::ShortcutDialog(QWidget *parent) : QDialog(parent)
{
    setWindowTitle("Keyboard shortcuts");
    resize(520, 560);
    auto *layout = new QVBoxLayout(this);

    m_tree = new QTreeWidget;
    m_tree->setHeaderLabels({"Action", "Shortcut"});
    m_tree->setRootIsDecorated(true);
    m_tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    layout->addWidget(m_tree, 1);

    QHash<QString, QTreeWidgetItem *> groups;
    for (QAction *a : Shortcuts::actions()) {
        m_keys.insert(a, a->shortcuts());
        const QString group = a->property(kGroup).toString();
        QTreeWidgetItem *parentItem = groups.value(group);
        if (!parentItem) {
            parentItem = new QTreeWidgetItem(m_tree, {group});
            parentItem->setFlags(Qt::ItemIsEnabled);
            parentItem->setExpanded(true);
            groups.insert(group, parentItem);
        }
        auto *it = new QTreeWidgetItem(parentItem, {a->property(kLabel).toString(), keysText(a->shortcuts())});
        it->setData(0, Qt::UserRole, QVariant::fromValue(static_cast<QObject *>(a)));
    }

    auto *row = new QHBoxLayout;
    m_edit = new QKeySequenceEdit;
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    m_edit->setMaximumSequenceLength(1);
#endif
    auto *clear = new QPushButton("Clear");
    auto *reset = new QPushButton("Reset");
    row->addWidget(new QLabel("Shortcut:"));
    row->addWidget(m_edit, 1);
    row->addWidget(clear);
    row->addWidget(reset);
    layout->addLayout(row);

    m_hint = new QLabel("Select an action, then press the new keys.");
    m_hint->setWordWrap(true);
    layout->addWidget(m_hint);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QPushButton *resetAll = buttons->addButton("Reset all", QDialogButtonBox::ResetRole);
    layout->addWidget(buttons);

    connect(m_tree, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem *it) { select(it); });
    connect(m_edit, &QKeySequenceEdit::editingFinished, this, [this] { assign(m_edit->keySequence()); });
    connect(clear, &QPushButton::clicked, this, [this] {
        if (QAction *a = current()) setKeys(a, {});
        m_edit->clear();
    });
    connect(reset, &QPushButton::clicked, this, [this] {
        if (QAction *a = current()) setKeys(a, defaults(a));
        select(m_tree->currentItem());
    });
    connect(resetAll, &QPushButton::clicked, this, [this] {
        for (QAction *a : m_keys.keys()) setKeys(a, defaults(a));
        select(m_tree->currentItem());
    });
    connect(buttons, &QDialogButtonBox::accepted, this, &ShortcutDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    select(nullptr);
}

QAction *ShortcutDialog::current() const
{
    QTreeWidgetItem *it = m_tree->currentItem();
    return it ? qobject_cast<QAction *>(it->data(0, Qt::UserRole).value<QObject *>()) : nullptr;
}

QTreeWidgetItem *ShortcutDialog::itemFor(QAction *a) const
{
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
        if ((*it)->data(0, Qt::UserRole).value<QObject *>() == a) return *it;
    return nullptr;
}

void ShortcutDialog::select(QTreeWidgetItem *)
{
    QAction *a = current();
    m_edit->setEnabled(a);
    m_edit->setKeySequence(a && !m_keys[a].isEmpty() ? m_keys[a].first() : QKeySequence());
}

void ShortcutDialog::setKeys(QAction *a, const QList<QKeySequence> &keys)
{
    m_keys[a] = keys;
    if (QTreeWidgetItem *it = itemFor(a)) it->setText(1, keysText(keys));
}

void ShortcutDialog::assign(const QKeySequence &key)
{
    QAction *a = current();
    if (!a || key.isEmpty()) return;
    for (auto it = m_keys.begin(); it != m_keys.end(); ++it) {
        if (it.key() == a || !it.value().contains(key)) continue;
        QAction *other = it.key();
        const QString otherName = itemFor(other)->text(0);
        const auto r = QMessageBox::question(this, "Shortcut in use",
                                             QString("%1 is already used by \"%2\". Move it here?").arg(key.toString(QKeySequence::NativeText), otherName));
        if (r != QMessageBox::Yes) {
            select(m_tree->currentItem());
            return;
        }
        QList<QKeySequence> rest = it.value();
        rest.removeAll(key);
        setKeys(other, rest);
        break;
    }
    // The first key is the one being edited; extra keys (like Ctrl+Y for redo) stay.
    QList<QKeySequence> keys = m_keys[a];
    if (keys.isEmpty()) keys.append(key);
    else keys[0] = key;
    setKeys(a, keys);
    m_hint->setText(QString("\"%1\" is now %2.").arg(itemFor(a)->text(0), key.toString(QKeySequence::NativeText)));
}

void ShortcutDialog::accept()
{
    QSettings st;
    for (auto it = m_keys.begin(); it != m_keys.end(); ++it) {
        QAction *a = it.key();
        a->setShortcuts(it.value());
        if (it.value() == defaults(a)) st.remove(settingsKey(a));
        else st.setValue(settingsKey(a), QKeySequence::listToString(it.value(), QKeySequence::PortableText));
    }
    QDialog::accept();
}
