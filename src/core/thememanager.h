#ifndef THEMEMANAGER_H
#define THEMEMANAGER_H

#include <QColor>
#include <QHash>
#include <QList>
#include <QObject>
#include <QString>

class QEvent;
class QWidget;

struct ThemeInfo
{
    QString id;
    QString name;
    QString variant;
    int order = 1000;
    bool userTheme = false;
};

class ThemeManager : public QObject
{
    Q_OBJECT

public:
    static ThemeManager &instance();
    static QString defaultThemeId();
    static QString userThemesDir();

    QList<ThemeInfo> availableThemes() const;
    bool loadTheme(const QString &id);

    QString currentThemeId() const { return m_current.id; }
    QString currentThemeName() const { return m_current.name; }
    bool isDark() const { return m_current.variant != QLatin1String("light"); }

    QColor color(const QString &key) const;
    int size(const QString &key) const;

signals:
    void themeChanged();

private:
    ThemeManager() = default;
    ThemeManager(const ThemeManager &) = delete;
    ThemeManager &operator=(const ThemeManager &) = delete;

    struct Theme
    {
        QString id;
        QString name;
        QString variant;
        int order = 1000;
        QHash<QString, QColor> colors;
        QHash<QString, int> sizes;
        bool userTheme = false;
    };

    static bool isValidThemeId(const QString &id);
    static bool readThemeFile(const QString &path, const QString &id, bool userTheme,
                              Theme *out, QString *error);
    static QList<Theme> discoverThemes();

    void applyFont();
    void applyPalette();
    void applyStyleSheet();
    void applyWindowFrame();
    void applyNativeTitleBar(QWidget *window);

    Theme m_current;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
};

#endif // THEMEMANAGER_H
