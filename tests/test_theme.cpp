#include "core/settingsmanager.h"
#include "core/thememanager.h"

#include <QApplication>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <QStyleFactory>
#include <QStringList>

static int failures = 0;

static void check(bool condition, const QString &what)
{
    if (condition) {
        qInfo().noquote() << "PASS:" << what;
    } else {
        ++failures;
        qWarning().noquote() << "FAIL:" << what;
    }
}

int main(int argc, char *argv[])
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("VoidTest"));
    QCoreApplication::setApplicationName(QStringLiteral("VoidHostCoreTest"));
    QStandardPaths::setTestModeEnabled(true);
    QApplication::setStyle(QStyleFactory::create(QStringLiteral("Fusion")));

    const QString configDir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    QDir(configDir).removeRecursively();

    SettingsManager &settings = SettingsManager::instance();
    ThemeManager &themes = ThemeManager::instance();

    QObject::connect(&settings, &SettingsManager::settingChanged, &themes,
                     [&themes](const QString &key, const QVariant &value) {
                         if (key == SettingsKeys::ThemeName)
                             themes.loadTheme(value.toString());
                     });

    const QList<ThemeInfo> available = themes.availableThemes();
    QStringList ids;
    for (const ThemeInfo &theme : available)
        ids << theme.id;
    check(available.size() == 4, QStringLiteral("four built-in themes available"));
    check(ids.contains(QStringLiteral("crimson_void")) && ids.contains(QStringLiteral("dark"))
              && ids.contains(QStringLiteral("light")) && ids.contains(QStringLiteral("pure_void")),
          QStringLiteral("all built-in theme ids present"));
    check(!ids.isEmpty() && ids.first() == QStringLiteral("crimson_void"),
          QStringLiteral("default theme is listed first"));

    check(themes.loadTheme(QStringLiteral("crimson_void")), QStringLiteral("load crimson_void"));
    settings.setValue(SettingsKeys::ThemeName, QStringLiteral("light"));
    check(themes.currentThemeId() == QStringLiteral("light"),
          QStringLiteral("settings signal switches the theme"));
    check(themes.color(QStringLiteral("window")) == QColor(QStringLiteral("#f5f5f5")),
          QStringLiteral("light window color applied"));

    const QString userDir = ThemeManager::userThemesDir();
    QDir().mkpath(userDir);
    QFile source(QStringLiteral(":/themes/dark.json"));
    check(source.open(QIODevice::ReadOnly), QStringLiteral("built-in dark theme source opens"));
    QString json = QString::fromUtf8(source.readAll());
    json.replace(QStringLiteral("\"Dark\""), QStringLiteral("\"Custom Test\""));
    json.replace(QStringLiteral("#569cd6"), QStringLiteral("#00ff00"));
    QFile custom(QDir(userDir).filePath(QStringLiteral("custom_test.json")));
    check(custom.open(QIODevice::WriteOnly), QStringLiteral("custom theme file opens for writing"));
    const QByteArray customData = json.toUtf8();
    check(custom.write(customData) == customData.size(), QStringLiteral("custom theme file is written"));
    custom.close();

    check(themes.loadTheme(QStringLiteral("custom_test")), QStringLiteral("load custom user theme"));
    check(themes.color(QStringLiteral("accent")) == QColor(QStringLiteral("#00ff00")),
          QStringLiteral("custom accent color applied"));
    check(themes.availableThemes().size() == 5, QStringLiteral("custom theme listed"));

    QFile bad(QDir(userDir).filePath(QStringLiteral("dark.json")));
    check(bad.open(QIODevice::WriteOnly), QStringLiteral("invalid theme file opens for writing"));
    const QByteArray invalidData = QStringLiteral("{ not valid json").toUtf8();
    check(bad.write(invalidData) == invalidData.size(), QStringLiteral("invalid theme file is written"));
    bad.close();
    check(themes.loadTheme(QStringLiteral("dark")),
          QStringLiteral("invalid user override falls back to built-in"));
    check(themes.currentThemeId() == QStringLiteral("dark"), QStringLiteral("dark theme loaded"));
    check(themes.color(QStringLiteral("window")) == QColor(QStringLiteral("#1e1e1e")),
          QStringLiteral("built-in dark window color applied"));

    check(themes.loadTheme(QStringLiteral("../evil")), QStringLiteral("invalid id falls back"));
    check(themes.currentThemeId() == QStringLiteral("crimson_void"),
          QStringLiteral("fallback theme is the default one"));

    qInfo().noquote() << "Failures:" << failures;
    QDir(configDir).removeRecursively();
    return failures;
}
