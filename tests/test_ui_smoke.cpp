#include "hostwizard.h"
#include "mainwindow.h"
#include "settingsdialog.h"
#include "core/autostart.h"
#include "core/hostconfig.h"
#include "core/hostprocess.h"
#include "core/settingsmanager.h"
#include "core/thememanager.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QDebug>
#include <QDialogButtonBox>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QFrame>
#include <QGroupBox>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QStandardPaths>
#include <QStyleFactory>
#include <QSystemTrayIcon>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

#include <functional>

static int failures = 0;

static void check(bool condition, const QString &what)
{
    if (condition)
        qInfo().noquote() << "PASS:" << what;
    else {
        ++failures;
        qWarning().noquote() << "FAIL:" << what;
    }
}

static bool writeFile(const QString &path, const QByteArray &data)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    return file.write(data) == data.size();
}

static bool waitFor(const std::function<bool()> &predicate, int timeoutMs = 8000)
{
    if (predicate())
        return true;
    QEventLoop loop;
    QTimer poll;
    poll.setInterval(10);
    QObject::connect(&poll, &QTimer::timeout, &loop, [&]() {
        if (predicate())
            loop.quit();
    });
    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    poll.start();
    timeout.start(timeoutMs);
    loop.exec();
    return predicate();
}

static void spin(int ms)
{
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("VoidTest"));
    QCoreApplication::setApplicationName(QStringLiteral("VoidHostUiPreview"));
    QStandardPaths::setTestModeEnabled(true);
    check(AutoStart::setEnabled(false), QStringLiteral("test autostart registry value is cleared before UI test"));
    QApplication::setStyle(QStyleFactory::create(QStringLiteral("Fusion")));

    const QString mainShot = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QStringLiteral("main.png");
    const QString themeId = argc > 2 ? QString::fromLocal8Bit(argv[2]) : QStringLiteral("crimson_void");
    const QString brokenShot = argc > 3 ? QString::fromLocal8Bit(argv[3]) : QStringLiteral("broken.png");
    const QString wizardShot = argc > 4 ? QString::fromLocal8Bit(argv[4]) : QStringLiteral("wizard.png");
    const QString logsShot = argc > 5 ? QString::fromLocal8Bit(argv[5]) : QString();
    const QString settingsShot = argc > 6 ? QString::fromLocal8Bit(argv[6]) : QString();

    ThemeManager::instance().loadTheme(themeId);

    QTemporaryDir temp;
    const QString configDir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    QDir(configDir).removeRecursively();
    QDir().mkpath(configDir);

    quint16 freePort = 0;
    {
        QTcpServer probe;
        if (probe.listen(QHostAddress::LocalHost, 0)) {
            freePort = probe.serverPort();
            probe.close();
        }
    }
    check(freePort > 0, QStringLiteral("free port found"));

    const QString goodDir = QDir(temp.path()).filePath(QStringLiteral("VoidCRM"));
    const QString badDir = QDir(temp.path()).filePath(QStringLiteral("BrokenService"));
    QDir().mkpath(goodDir);
    QDir().mkpath(badDir);

    QJsonObject goodHost;
    goodHost.insert(QStringLiteral("schemaVersion"), 1);
    goodHost.insert(QStringLiteral("name"), QStringLiteral("VoidCRM"));
    goodHost.insert(QStringLiteral("command"), QStringLiteral("powershell"));
    QJsonArray goodArgs;
    goodArgs.append(QStringLiteral("-NoProfile"));
    goodArgs.append(QStringLiteral("-Command"));
    goodArgs.append(QStringLiteral("$l = [System.Net.Sockets.TcpListener]::new([System.Net.IPAddress]::Loopback, %1); $l.Start(); Start-Sleep -Seconds 60").arg(freePort));
    goodHost.insert(QStringLiteral("args"), goodArgs);
    goodHost.insert(QStringLiteral("port"), static_cast<int>(freePort));
    goodHost.insert(QStringLiteral("autoStart"), false);
    goodHost.insert(QStringLiteral("env"), QJsonObject());
    check(writeFile(QDir(goodDir).filePath(QStringLiteral("host.json")), QJsonDocument(goodHost).toJson()),
          QStringLiteral("good host.json written"));
    check(writeFile(QDir(badDir).filePath(QStringLiteral("host.json")),
                    QByteArrayLiteral("{\"name\":\"Broken\"}")),
          QStringLiteral("broken host.json written"));

    QJsonObject registry;
    registry.insert(QStringLiteral("schemaVersion"), 1);
    QJsonArray hosts;
    hosts.append(QDir::cleanPath(goodDir));
    hosts.append(QDir::cleanPath(badDir));
    registry.insert(QStringLiteral("hosts"), hosts);
    check(writeFile(QDir(configDir).filePath(QStringLiteral("hosts.json")),
                    QJsonDocument(registry).toJson()),
          QStringLiteral("test hosts registry written"));

    MainWindow window;
    window.setAttribute(Qt::WA_DontShowOnScreen, true);
    window.resize(1200, 760);
    window.show();
    spin(100);

    auto *hostList = window.findChild<QListWidget *>(QStringLiteral("HostList"));
    auto *stateLabel = window.findChild<QLabel *>(QStringLiteral("HostState"));
    auto *errorLabel = window.findChild<QLabel *>(QStringLiteral("ErrorText"));
    auto *logConsole = window.findChild<QPlainTextEdit *>(QStringLiteral("LogConsole"));
    auto *process = window.findChild<HostProcess *>();
    check(hostList != nullptr, QStringLiteral("host list is present"));
    check(stateLabel != nullptr, QStringLiteral("state label is present"));
    check(errorLabel != nullptr, QStringLiteral("error label is present"));
    check(logConsole != nullptr, QStringLiteral("log console is present"));
    check(process != nullptr, QStringLiteral("host process exists for the valid host"));
    check(hostList && hostList->count() == 2, QStringLiteral("both registry hosts are listed"));
    check(hostList && hostList->item(0)->text().contains(QStringLiteral("Остановлен")),
          QStringLiteral("initial state is shown in the list"));
    check(stateLabel && stateLabel->text() == QStringLiteral("Остановлен"),
          QStringLiteral("initial state is shown in details"));

    QPushButton *editButton = nullptr;
    for (QPushButton *button : window.findChildren<QPushButton *>()) {
        if (button->text() == QStringLiteral("Редактировать"))
            editButton = button;
    }
    check(editButton != nullptr, QStringLiteral("edit host button is present"));
    check(editButton && editButton->isEnabled(), QStringLiteral("edit host button is enabled for a stopped host"));

    auto *logPanel = window.findChild<QFrame *>(QStringLiteral("LogPanel"));
    check(logPanel && !logPanel->isVisible(), QStringLiteral("logs panel is hidden by default"));
    QAction *showLogsAction = nullptr;
    for (QAction *action : window.findChildren<QAction *>()) {
        if (action->text() == QStringLiteral("Показывать логи"))
            showLogsAction = action;
    }
    check(showLogsAction != nullptr && showLogsAction->isCheckable(),
          QStringLiteral("view menu has a checkable logs action"));
    SettingsManager::instance().setValue(SettingsKeys::ShowLogs, true);
    spin(50);
    check(logPanel && logPanel->isVisible(), QStringLiteral("logs panel shows after enabling the setting"));
    check(showLogsAction && showLogsAction->isChecked(),
          QStringLiteral("logs action follows the setting"));
    {
        MainWindow logsOnStart;
        logsOnStart.setAttribute(Qt::WA_DontShowOnScreen, true);
        logsOnStart.resize(1200, 760);
        logsOnStart.show();
        spin(100);
        auto *startupLogPanel = logsOnStart.findChild<QFrame *>(QStringLiteral("LogPanel"));
        check(startupLogPanel && startupLogPanel->isVisible(),
              QStringLiteral("logs panel is visible on a new window when ShowLogs is enabled"));
        logsOnStart.close();
        spin(30);
    }
    check(logPanel && logPanel->isVisible(), QStringLiteral("original window still has logs panel visible"));

    if (showLogsAction)
        showLogsAction->trigger();
    spin(50);
    check(logPanel && !logPanel->isVisible(), QStringLiteral("logs action hides the panel"));
    check(!SettingsManager::instance().boolValue(SettingsKeys::ShowLogs, false),
          QStringLiteral("logs action persists the hidden state"));

    const bool trayAvailable = QSystemTrayIcon::isSystemTrayAvailable();
    if (trayAvailable) {
        auto *tray = window.findChild<QSystemTrayIcon *>();
        auto *trayHostsMenu = window.findChild<QMenu *>(QStringLiteral("TrayHostsMenu"));
        check(tray != nullptr, QStringLiteral("tray icon exists"));
        check(trayHostsMenu != nullptr, QStringLiteral("tray hosts menu exists"));
        if (tray) {
            check(tray->isVisible(), QStringLiteral("tray icon is visible by default"));
            window.close();
            spin(50);
            check(!window.isVisible(), QStringLiteral("close-to-tray hides the window"));
            check(tray->isVisible(), QStringLiteral("tray icon stays visible after close"));
            check(QMetaObject::invokeMethod(&window, "showWindowFromTray", Qt::DirectConnection),
                  QStringLiteral("show-from-tray slot invoked"));
            spin(50);
            check(window.isVisible(), QStringLiteral("window restores from tray"));
            SettingsManager::instance().setValue(SettingsKeys::TrayShowIcon, false);
            spin(50);
            check(!tray->isVisible(), QStringLiteral("tray icon hides when disabled in settings"));
            SettingsManager::instance().setValue(SettingsKeys::TrayShowIcon, true);
            spin(50);
            check(tray->isVisible(), QStringLiteral("tray icon returns when enabled"));
            check(QMetaObject::invokeMethod(&window, "onTrayMenuAboutToShow", Qt::DirectConnection),
                  QStringLiteral("tray hosts menu builder invoked"));
            if (trayHostsMenu) {
                bool hasStartAction = false;
                for (QAction *action : trayHostsMenu->actions()) {
                    if (action->text().contains(QStringLiteral("Запустить")))
                        hasStartAction = true;
                }
                check(hasStartAction, QStringLiteral("tray hosts menu offers a start action"));
            }
        }
    } else {
        qInfo().noquote() << "System tray is not available; tray checks skipped";
    }

    if (process) {
        check(QMetaObject::invokeMethod(&window, "startSelectedHost", Qt::DirectConnection),
              QStringLiteral("start slot invoked"));
        check(waitFor([&]() { return process->state() == HostProcess::State::Running; }, 15000),
              QStringLiteral("host starts from the UI"));
        spin(250);
        check(stateLabel && stateLabel->text() == QStringLiteral("Работает"),
              QStringLiteral("details show Running after start"));
        check(editButton && !editButton->isEnabled(), QStringLiteral("edit host button is disabled while host is running"));
        check(hostList && hostList->item(0)->text().contains(QStringLiteral("Работает")),
              QStringLiteral("list shows Running after start"));
        check(logConsole && logConsole->toPlainText().contains(QStringLiteral("Процесс запущен")),
              QStringLiteral("system log line is visible in the console"));
        check(logConsole && logConsole->toPlainText().contains(QStringLiteral("] Процесс запущен")),
              QStringLiteral("log lines carry a timestamp prefix"));
        auto *logFilter = window.findChild<QLineEdit *>(QStringLiteral("LogFilter"));
        auto *logCopyButton = window.findChild<QPushButton *>(QStringLiteral("LogCopyButton"));
        auto *logSaveButton = window.findChild<QPushButton *>(QStringLiteral("LogSaveButton"));
        check(logFilter != nullptr, QStringLiteral("log filter field exists"));
        check(logFilter && logFilter->placeholderText().contains(QStringLiteral("Поиск")),
              QStringLiteral("log search field placeholder says Search"));
        check(logCopyButton != nullptr, QStringLiteral("log copy button exists"));
        check(logSaveButton != nullptr, QStringLiteral("log save button exists"));
        if (logFilter) {
            logFilter->setText(QStringLiteral("Процесс запущен"));
            spin(50);
            check(logConsole->toPlainText().contains(QStringLiteral("Процесс запущен"))
                      && !logConsole->toPlainText().contains(QStringLiteral("Сервис отвечает")),
                  QStringLiteral("log filter shows matching lines only"));
            logFilter->clear();
            spin(50);
            check(logConsole->toPlainText().contains(QStringLiteral("Сервис отвечает")),
                  QStringLiteral("clearing the log filter restores all lines"));
        }

        if (!logsShot.isEmpty()) {
            SettingsManager::instance().setValue(SettingsKeys::ShowLogs, true);
            spin(100);
            window.grab().save(logsShot);
            SettingsManager::instance().setValue(SettingsKeys::ShowLogs, false);
            spin(50);
        }

        spin(100);
        check(window.grab().save(mainShot), QStringLiteral("running screenshot saved"));

        SettingsManager::instance().setValue(SettingsKeys::ShowLogs, true);
        spin(100);
        logConsole->setFocus();
        logConsole->selectAll();
        QTest::keyClick(logConsole, Qt::Key_C, Qt::ControlModifier);
        spin(700);
        qInfo().noquote() << "after Ctrl+C state:" << static_cast<int>(process->state())
                          << "selected empty:" << logConsole->textCursor().selectedText().isEmpty();
        check(process->state() == HostProcess::State::Running,
              QStringLiteral("Ctrl+C in logs does not stop the host"));
        check(QApplication::clipboard()->text().contains(QStringLiteral("Процесс запущен")),
              QStringLiteral("Ctrl+C copies selected logs"));
        logConsole->textCursor().clearSelection();
        QTest::keyClick(logConsole, Qt::Key_C, Qt::ControlModifier);
        spin(300);
        check(process->state() == HostProcess::State::Running,
              QStringLiteral("Ctrl+C with empty selection does not stop the host"));
        if (hostList) {
            hostList->setFocus();
            QTest::keyClick(hostList, Qt::Key_C, Qt::ControlModifier);
            spin(300);
            check(process->state() == HostProcess::State::Running,
                  QStringLiteral("Ctrl+C in the host list does not stop the host"));
        }
        SettingsManager::instance().setValue(SettingsKeys::ShowLogs, false);
        spin(100);

        check(QMetaObject::invokeMethod(&window, "stopSelectedHost", Qt::DirectConnection),
              QStringLiteral("stop slot invoked"));
        check(waitFor([&]() { return process->state() == HostProcess::State::Stopped && !process->isActive(); }, 12000),
              QStringLiteral("host stops from the UI"));
        spin(100);
        check(stateLabel && stateLabel->text() == QStringLiteral("Остановлен"),
              QStringLiteral("details show Stopped after stop"));
        check(editButton && editButton->isEnabled(), QStringLiteral("edit host button is enabled again after stop"));

        bool editDialogSeen = false;
        bool editDialogWasEditMode = false;
        QTimer::singleShot(100, [&]() {
            auto *dialog = qobject_cast<HostWizardDialog *>(QApplication::activeModalWidget());
            if (!dialog)
                return;
            editDialogSeen = true;
            editDialogWasEditMode = dialog->isEditMode();
            auto *nameEdit = dialog->findChild<QLineEdit *>(QStringLiteral("WizardName"));
            if (nameEdit)
                nameEdit->setText(QStringLiteral("Edited Host Name"));
            auto *autoStartCheck = dialog->findChild<QCheckBox *>(QStringLiteral("WizardAutoStart"));
            if (autoStartCheck)
                autoStartCheck->setChecked(true);
            QMetaObject::invokeMethod(dialog, "accept", Qt::DirectConnection);
        });
        check(QMetaObject::invokeMethod(&window, "editSelectedHost", Qt::DirectConnection),
              QStringLiteral("editSelectedHost slot invoked"));
        check(editDialogSeen && editDialogWasEditMode, QStringLiteral("edit dialog opens in edit mode"));
        spin(100);
        check(hostList && hostList->item(0)->text().contains(QStringLiteral("Edited Host Name")),
              QStringLiteral("edited name appears in the host list after save"));
        HostConfig editedConfig;
        QString editLoadError;
        check(HostConfig::loadFromFolder(QDir(temp.path()).filePath(QStringLiteral("VoidCRM")),
                                         &editedConfig, &editLoadError)
                  && editedConfig.name == QStringLiteral("Edited Host Name"),
              QStringLiteral("edited name is saved to host.json"));
        check(editedConfig.autoStart, QStringLiteral("autoStart enabled through the edit dialog is saved"));
        check(editButton && editButton->isEnabled(), QStringLiteral("edit host button is enabled after edit"));
        if (hostList) {
            hostList->setCurrentRow(1);
            spin(100);
            check(stateLabel && stateLabel->text() == QStringLiteral("Ошибка"),
                  QStringLiteral("invalid host shows an error state"));
            check(errorLabel && !errorLabel->text().isEmpty() && !errorLabel->isHidden(),
                  QStringLiteral("invalid host error message is visible"));
            check(window.grab().save(brokenShot), QStringLiteral("broken-host screenshot saved"));
        }
    }

    // --- Host creation wizard ---
    const QString wizardDir = QDir(temp.path()).filePath(QStringLiteral("WizardDemo"));
    QDir().mkpath(wizardDir);
    const QString demoProgram = QDir(wizardDir).filePath(QStringLiteral("WizardDemo.exe"));
    check(writeFile(demoProgram, QByteArrayLiteral("placeholder")),
          QStringLiteral("wizard demo program created"));

    bool wizardFilled = false;
    QTimer::singleShot(100, [&]() {
        auto *dialog = qobject_cast<HostWizardDialog *>(QApplication::activeModalWidget());
        if (!dialog) {
            qWarning().noquote() << "Wizard dialog not found";
            return;
        }
        auto *programEdit = dialog->findChild<QLineEdit *>(QStringLiteral("WizardProgram"));
        auto *nameEdit = dialog->findChild<QLineEdit *>(QStringLiteral("WizardName"));
        auto *startCheck = dialog->findChild<QCheckBox *>(QStringLiteral("WizardStart"));
        if (!programEdit || !nameEdit || !startCheck) {
            qWarning().noquote() << "Wizard fields not found";
            QMetaObject::invokeMethod(dialog, "reject", Qt::DirectConnection);
            return;
        }
        programEdit->setText(QDir::toNativeSeparators(demoProgram));
        nameEdit->setText(QStringLiteral("Wizard Demo"));
        startCheck->setChecked(false);
        auto *portCheck = dialog->findChild<QCheckBox *>(QStringLiteral("WizardPortCheck"));
        auto *portEdit = dialog->findChild<QLineEdit *>(QStringLiteral("WizardPort"));
        check(portEdit && !portEdit->text().isEmpty(), QStringLiteral("wizard port field has a suggested value"));
        if (portCheck)
            portCheck->setChecked(true);
        QCoreApplication::processEvents();
        dialog->grab().save(wizardShot);
        if (portCheck)
            portCheck->setChecked(false);
        wizardFilled = true;
        QMetaObject::invokeMethod(dialog, "accept", Qt::DirectConnection);
    });
    check(QMetaObject::invokeMethod(&window, "createHost", Qt::DirectConnection),
          QStringLiteral("createHost slot invoked"));
    check(wizardFilled, QStringLiteral("wizard dialog was found and filled"));
    const QString wizardHostFile = QDir(wizardDir).filePath(QStringLiteral("host.json"));
    check(QFileInfo::exists(wizardHostFile), QStringLiteral("wizard writes host.json"));
    HostConfig wizardConfig;
    QString wizardError;
    check(HostConfig::loadFromFolder(wizardDir, &wizardConfig, &wizardError),
          QStringLiteral("wizard host.json loads"));
    check(wizardConfig.name == QStringLiteral("Wizard Demo"), QStringLiteral("wizard saves the name"));
    check(wizardConfig.command == QStringLiteral("WizardDemo.exe"),
          QStringLiteral("wizard stores the program file name"));
    check(!wizardConfig.port.has_value(), QStringLiteral("wizard omits an unused port"));
    check(hostList && hostList->count() == 3, QStringLiteral("wizard host appears in the list"));
    check(hostList && hostList->currentItem()
              && hostList->currentItem()->data(Qt::UserRole).toString() == QDir::cleanPath(wizardDir),
          QStringLiteral("wizard host is selected after creation"));

    {
        SettingsDialog settingsDialog(&window);
        settingsDialog.setAttribute(Qt::WA_DontShowOnScreen, true);
        settingsDialog.show();
        spin(100);
        auto *box = settingsDialog.findChild<QDialogButtonBox *>();
        check(box != nullptr, QStringLiteral("settings dialog button box exists"));
        auto *autoStartCheck = settingsDialog.findChild<QCheckBox *>(QStringLiteral("AutoStartCheckbox"));
        check(autoStartCheck != nullptr, QStringLiteral("Windows-login autostart checkbox exists"));
        check(autoStartCheck && !autoStartCheck->isChecked(),
              QStringLiteral("Windows-login autostart is unchecked initially"));
        QPushButton *applyButton = box ? box->button(QDialogButtonBox::Apply) : nullptr;
        check(applyButton && applyButton->text() == QStringLiteral("Применить"),
              QStringLiteral("settings apply button exists"));
        if (applyButton) {
            applyButton->click();
            spin(50);
            check(settingsDialog.isVisible(), QStringLiteral("apply does not close the settings dialog"));
            if (autoStartCheck) {
                autoStartCheck->setChecked(true);
                applyButton->click();
                spin(50);
                check(AutoStart::isEnabled(),
                      QStringLiteral("apply registers VoidHost autostart for the current test user"));
                check(settingsDialog.isVisible(),
                      QStringLiteral("apply does not close after changing autostart"));
            }
        }
        if (!settingsShot.isEmpty())
            settingsDialog.grab().save(settingsShot);
        settingsDialog.close();
        check(AutoStart::setEnabled(false),
              QStringLiteral("test autostart registry value is cleaned up after settings dialog"));
        check(!AutoStart::isEnabled(), QStringLiteral("Windows-login autostart is off after cleanup"));
    }

    // Startup-folder fallback must also work in a QApplication (COM) context.
    {
        QString startupError;
        check(AutoStart::setStartupFolderEntry(true, &startupError),
              QStringLiteral("Startup-folder shortcut can be created from the GUI process: ") + startupError);
        check(AutoStart::isEnabled(), QStringLiteral("Startup-folder shortcut enables autostart in the GUI process"));
        check(AutoStart::setEnabled(false), QStringLiteral("cleanup removes the GUI-process Startup shortcut"));
        check(!AutoStart::isEnabled(), QStringLiteral("autostart is disabled after GUI-process shortcut cleanup"));
    }

    // --- autoStart when the application opens again ---
    {
        const QString autoFolder = QDir(temp.path()).filePath(QStringLiteral("VoidCRM"));
        HostConfig autoConfig;
        QString autoError;
        check(HostConfig::loadFromFolder(autoFolder, &autoConfig, &autoError) && autoConfig.autoStart,
              QStringLiteral("host.json has autoStart enabled before the simulated restart"));
        MainWindow restarted;
        restarted.setAttribute(Qt::WA_DontShowOnScreen, true);
        restarted.resize(1200, 760);
        restarted.show();
        spin(100);
        check(waitFor([&]() {
                  for (HostProcess *p : restarted.findChildren<HostProcess *>()) {
                      if (p->state() == HostProcess::State::Running)
                          return true;
                  }
                  return false;
              }, 12000), QStringLiteral("autoStart host starts when the app opens"));
        int runningAutoStarted = 0;
        for (HostProcess *p : restarted.findChildren<HostProcess *>()) {
            if (p->state() == HostProcess::State::Running)
                ++runningAutoStarted;
        }
        check(runningAutoStarted == 1, QStringLiteral("only the host marked autoStart is started automatically"));
    }

    qInfo().noquote() << "Failures:" << failures;
    QDir(configDir).removeRecursively();
    return failures;
}
