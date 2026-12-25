#include "mainwindow.h"

#include "core/autostart.h"
#include "core/firstrun.h"
#include "core/settingsmanager.h"
#include "core/singleinstance.h"
#include "core/thememanager.h"

#include <QApplication>
#include <QDebug>
#include <QStyleFactory>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);

    QCoreApplication::setOrganizationName(QStringLiteral("Void"));
    QCoreApplication::setApplicationName(QStringLiteral("VoidHost"));
    QCoreApplication::setApplicationVersion(QStringLiteral("0.2.0"));

    SingleInstance singleInstance(QStringLiteral("VoidHost.SingleInstance"));
    const SingleInstance::AcquireResult instanceResult = singleInstance.tryBecomePrimary();
    if (instanceResult == SingleInstance::AcquireResult::AlreadyRunning) {
        if (!singleInstance.notifyExisting())
            qWarning().noquote() << "Could not activate the running VoidHost instance:"
                                 << singleInstance.errorString();
        return 0;
    }
    if (instanceResult == SingleInstance::AcquireResult::Error)
        qWarning().noquote() << "Single instance check failed:" << singleInstance.errorString();

    if (AutoStart::isSupported() && AutoStart::isEnabled()) {
        QString autoStartError;
        if (!AutoStart::setEnabled(true, &autoStartError))
            qWarning().noquote() << "Could not refresh the autostart registry value:" << autoStartError;
    }

    // Fusion gives the same predictable base on all platforms; the QSS theme
    // is built on top of it.
    QApplication::setStyle(QStyleFactory::create(QStringLiteral("Fusion")));

    SettingsManager &settings = SettingsManager::instance();
    ThemeManager &themes = ThemeManager::instance();

    QObject::connect(&settings, &SettingsManager::settingChanged, &themes,
                     [&themes](const QString &key, const QVariant &value) {
                         if (key == SettingsKeys::ThemeName)
                             themes.loadTheme(value.toString());
                     });

    const QString themeId = settings.stringValue(SettingsKeys::ThemeName,
                                                 ThemeManager::defaultThemeId());
    if (!themes.loadTheme(themeId))
        qWarning().noquote() << "Could not load any theme";

    qInfo().noquote() << "Settings file:" << settings.filePath();
    qInfo().noquote() << "User themes dir:" << ThemeManager::userThemesDir();

    FirstRun::installDemoExample();

    MainWindow window;
    QObject::connect(&singleInstance, &SingleInstance::activationRequested, &window, [&window]() {
        QMetaObject::invokeMethod(&window, "showWindowFromTray", Qt::QueuedConnection);
    });
    window.show();
    if (singleInstance.takePendingActivation())
        QMetaObject::invokeMethod(&window, "showWindowFromTray", Qt::QueuedConnection);

    const int exitCode = QApplication::exec();
    settings.sync();
    return exitCode;
}
