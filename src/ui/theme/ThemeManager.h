#pragma once

#include <QColor>
#include <QHash>
#include <QObject>
#include <QStringList>

// Single source of UI colors. QSS and custom-painted widgets both read tokens from here.
class ThemeManager : public QObject
{
    Q_OBJECT
public:
    enum class Base { Dark, Light };

    static ThemeManager *instance();

    QColor color(const QString &token) const;
    QStringList tokens() const;
    QColor defaultColor(const QString &token) const;

    Base base() const { return m_base; }
    void setBase(Base b);              // keeps overrides
    void setColor(const QString &token, const QColor &c);
    void resetToken(const QString &token);
    void resetAll();

    void load();
    void save() const;
    void apply();

    bool importFile(const QString &path, QString *error);
    bool exportFile(const QString &path, QString *error) const;

signals:
    void themeChanged();

private:
    explicit ThemeManager(QObject *parent = nullptr);
    QString styleSheet() const;
    QString configPath() const;

    Base m_base = Base::Dark;
    QHash<QString, QColor> m_overrides;
};

inline QColor themeColor(const QString &token) { return ThemeManager::instance()->color(token); }
