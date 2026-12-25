#include "core/autostart.h"

#include <QCoreApplication>
#include <QDebug>
#include <QSettings>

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

    qInfo().noquote() << "Failures:" << failures;
    return failures;
}
