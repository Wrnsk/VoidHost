#include "core/autostart.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>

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
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("VoidAutoStartTest"));
    QCoreApplication::setApplicationName(QStringLiteral("VoidHostTestAutoStart"));

    check(AutoStart::isSupported(), QStringLiteral("autostart is supported on Windows"));
    if (!AutoStart::isSupported())
        return failures;

    const QString valueName = QStringLiteral("VoidHostAutoStartTest");
    QString error;
    AutoStart::setEnabled(false, nullptr, valueName);
    check(!AutoStart::isEnabled(valueName), QStringLiteral("test registry value starts absent"));

    check(AutoStart::setEnabled(true, &error, valueName),
          QStringLiteral("enable autostart: ") + error);
    check(AutoStart::isEnabled(valueName), QStringLiteral("autostart reports enabled after write"));

    QSettings runKey(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run"),
                     QSettings::NativeFormat);
    const QString registryValue = runKey.value(valueName).toString();
    check(registryValue == AutoStart::commandLine(),
          QStringLiteral("registry value is the quoted path to this executable"));
    check(registryValue.startsWith(QLatin1Char('"')) && registryValue.endsWith(QLatin1Char('"')),
          QStringLiteral("autostart command is quoted for paths with spaces"));

    check(AutoStart::setEnabled(true, &error, valueName),
          QStringLiteral("enabling an existing record is idempotent: ") + error);
    check(AutoStart::isEnabled(valueName), QStringLiteral("autostart remains enabled after rewrite"));

    check(AutoStart::setEnabled(false, &error, valueName),
          QStringLiteral("disable autostart: ") + error);
    check(!AutoStart::isEnabled(valueName), QStringLiteral("autostart reports disabled after removal"));
    check(AutoStart::setEnabled(false, &error, valueName),
          QStringLiteral("disabling an absent record succeeds: ") + error);

    // Fallback used when the registry cannot be written: Startup-folder shortcut.
    const QString startupShortcut = QDir(QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation))
                                        .filePath(QStringLiteral("Startup/") + valueName + QStringLiteral(".lnk"));
    check(!QFileInfo::exists(startupShortcut), QStringLiteral("no test shortcut in Startup folder initially"));
    check(AutoStart::setStartupFolderEntry(true, &error, valueName),
          QStringLiteral("create Startup-folder shortcut: ") + error);
    check(AutoStart::isEnabled(valueName), QStringLiteral("autostart reports enabled via Startup shortcut"));
    check(QFileInfo::exists(startupShortcut) && QFileInfo(startupShortcut).size() > 0,
          QStringLiteral("Startup-folder shortcut file exists"));
    check(runKey.value(valueName).toString().isEmpty(),
          QStringLiteral("Startup-folder fallback does not require a registry value"));
    check(AutoStart::setEnabled(false, &error, valueName),
          QStringLiteral("disable autostart removes Startup-folder shortcut: ") + error);
    check(!AutoStart::isEnabled(valueName) && !QFileInfo::exists(startupShortcut),
          QStringLiteral("autostart is disabled after shortcut removal"));
    AutoStart::setEnabled(false, nullptr, valueName);

    qInfo().noquote() << "Failures:" << failures;
    return failures;
}
