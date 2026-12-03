#include "ThemeDialog.h"
#include "ThemeManager.h"

#include <QColorDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QToolButton>
#include <QVBoxLayout>

ThemeDialog::ThemeDialog(QWidget *parent) : QDialog(parent)
{
    setWindowTitle("Appearance");
    resize(420, 560);
    auto *tm = ThemeManager::instance();

    auto *layout = new QVBoxLayout(this);

    auto *top = new QHBoxLayout;
    top->addWidget(new QLabel("Base theme"));
    m_base = new QComboBox;
    m_base->addItems({"Dark", "Light"});
    m_base->setCurrentIndex(tm->base() == ThemeManager::Base::Dark ? 0 : 1);
    top->addWidget(m_base, 1);
    layout->addLayout(top);

    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    auto *inner = new QWidget;
    auto *form = new QFormLayout(inner);
    for (const QString &token : tm->tokens()) {
        auto *row = new QHBoxLayout;
        auto *btn = new QPushButton;
        btn->setFixedWidth(120);
        auto *reset = new QToolButton;
        reset->setText("Reset");
        row->addWidget(btn);
        row->addWidget(reset);
        row->addStretch();
        form->addRow(token, row);
        m_buttons.insert(token, btn);

        connect(btn, &QPushButton::clicked, this, [this, token] {
            const QColor c = QColorDialog::getColor(themeColor(token), this, token);
            if (!c.isValid()) return;
            ThemeManager::instance()->setColor(token, c);
            refreshSwatches();
        });
        connect(reset, &QToolButton::clicked, this, [this, token] {
            ThemeManager::instance()->resetToken(token);
            refreshSwatches();
        });
    }
    scroll->setWidget(inner);
    layout->addWidget(scroll, 1);

    auto *bottom = new QHBoxLayout;
    auto *resetAll = new QPushButton("Reset all");
    auto *importBtn = new QPushButton("Import…");
    auto *exportBtn = new QPushButton("Export…");
    bottom->addWidget(resetAll);
    bottom->addStretch();
    bottom->addWidget(importBtn);
    bottom->addWidget(exportBtn);
    layout->addLayout(bottom);

    auto *box = new QDialogButtonBox(QDialogButtonBox::Close);
    layout->addWidget(box);

    connect(box, &QDialogButtonBox::rejected, this, &QDialog::accept);
    connect(m_base, &QComboBox::currentIndexChanged, this, [this](int i) {
        ThemeManager::instance()->setBase(i == 0 ? ThemeManager::Base::Dark : ThemeManager::Base::Light);
        refreshSwatches();
    });
    connect(resetAll, &QPushButton::clicked, this, [this] {
        ThemeManager::instance()->resetAll();
        refreshSwatches();
    });
    connect(importBtn, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getOpenFileName(this, "Import theme", {}, "Theme (*.json)");
        if (path.isEmpty()) return;
        QString err;
        if (!ThemeManager::instance()->importFile(path, &err)) QMessageBox::warning(this, "Import theme", err);
        m_base->blockSignals(true);
        m_base->setCurrentIndex(ThemeManager::instance()->base() == ThemeManager::Base::Dark ? 0 : 1);
        m_base->blockSignals(false);
        refreshSwatches();
    });
    connect(exportBtn, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getSaveFileName(this, "Export theme", "barecut-theme.json", "Theme (*.json)");
        QString err;
        if (!path.isEmpty() && !ThemeManager::instance()->exportFile(path, &err)) QMessageBox::warning(this, "Export theme", err);
    });
    connect(this, &QDialog::finished, this, [] { ThemeManager::instance()->save(); });

    refreshSwatches();
}

void ThemeDialog::refreshSwatches()
{
    for (auto it = m_buttons.begin(); it != m_buttons.end(); ++it) {
        const QColor c = themeColor(it.key());
        const QColor fg = c.lightness() > 128 ? Qt::black : Qt::white;
        it.value()->setText(c.name().toUpper());
        it.value()->setStyleSheet(QString("background:%1; color:%2; border:1px solid %3;")
                                      .arg(c.name(), fg.name(), themeColor("border").name()));
    }
}
