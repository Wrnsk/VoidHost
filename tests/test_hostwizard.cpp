#include "hostwizard.h"
#include "core/hostconfig.h"
#include "core/hostmanager.h"
#include "core/hostregistry.h"

#include <QAbstractButton>
#include <QApplication>
#include <QCheckBox>
#include <QDebug>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGroupBox>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>

#include <cstdio>
#include <cstring>
#include <functional>

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { ++failures; qCritical().noquote() << "FAIL:" << msg; } else { qInfo().noquote() << "PASS:" << msg; } } while (0)

static bool writeBytes(const QString &path, const QByteArray &data)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    return file.write(data) == data.size();
}

static QByteArray readBytes(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return file.readAll();
}

static bool waitFor(const std::function<bool()> &pred, int timeoutMs = 12000)
{
    QElapsedTimer timer;
    timer.start();
    while (!pred() && timer.elapsed() < timeoutMs) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 30);
        QThread::msleep(10);
    }
    return pred();
}

// Arms a repeating timer that answers the next modal QMessageBox.
static void armMessageBoxHandler(const QString &buttonText, QString *capturedText = nullptr)
{
    auto *timer = new QTimer;
    timer->setInterval(30);
    QObject::connect(timer, &QTimer::timeout, [=]() {
        auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        if (!box)
            return;
        timer->stop();
        timer->deleteLater();
        if (capturedText)
            *capturedText = box->text();
        for (QAbstractButton *button : box->buttons()) {
            if (buttonText.isEmpty() || button->text() == buttonText) {
                button->click();
                return;
            }
        }
        box->accept();
    });
    timer->start();
}

static HostConfig makeConfig(const QString &dir, const QString &name,
                            const QString &command, const QStringList &args = {})
{
    HostConfig config;
    config.folderPath = QDir::cleanPath(dir);
    config.name = name;
    config.command = command;
    config.args = args;
    config.workingDirectory = QStringLiteral(".");
    return config;
}

int main(int argc, char *argv[])
{
    if (argc > 1 && std::strcmp(argv[1], "--emit-lines") == 0) {
        for (int i = 0; i < 6000; ++i) {
            const QByteArray line = QStringLiteral("line %1 xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx")
                .arg(i, 5, 10, QLatin1Char('0')).toUtf8() + '\n';
            std::fwrite(line.constData(), 1, static_cast<size_t>(line.size()), stdout);
        }
        std::fflush(stdout);
        return 0;
    }

    QApplication app(argc, argv);
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName(QStringLiteral("VoidChecklistTest"));
    QCoreApplication::setApplicationName(QStringLiteral("VoidHostChecklistTest"));
    const QString configDir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    QDir(configDir).removeRecursively();
    QDir().mkpath(configDir);
    QTemporaryDir temp;
    CHECK(temp.isValid(), QStringLiteral("temp directory created"));
    const QString root = temp.path();

    // --- Wizard: auto-name, advanced fields, Cyrillic/space path ---
    const QString wizDir = QDir(root).filePath(QStringLiteral("Хост с пробелом"));
    QDir().mkpath(wizDir);
    const QString wizProg = QDir(wizDir).filePath(QStringLiteral("Мой сервис.exe"));
    writeBytes(wizProg, QByteArrayLiteral("MZ placeholder"));
    const QString workDir = QDir(wizDir).filePath(QStringLiteral("рабочая папка"));
    QDir().mkpath(workDir);

    HostWizardDialog wizard;
    auto *programEdit = wizard.findChild<QLineEdit *>(QStringLiteral("WizardProgram"));
    auto *nameEdit = wizard.findChild<QLineEdit *>(QStringLiteral("WizardName"));
    auto *advanced = wizard.findChild<QGroupBox *>(QStringLiteral("WizardAdvanced"));
    auto *workingDirEdit = wizard.findChild<QLineEdit *>(QStringLiteral("WizardWorkingDir"));
    auto *argsEdit = wizard.findChild<QLineEdit *>(QStringLiteral("WizardArgs"));
    auto *envEdit = wizard.findChild<QPlainTextEdit *>(QStringLiteral("WizardEnv"));
    auto *portCheck = wizard.findChild<QCheckBox *>(QStringLiteral("WizardPortCheck"));
    auto *portEdit = wizard.findChild<QLineEdit *>(QStringLiteral("WizardPort"));
    auto *autoStartCheck = wizard.findChild<QCheckBox *>(QStringLiteral("WizardAutoStart"));
    auto *healthUrlEdit = wizard.findChild<QLineEdit *>(QStringLiteral("WizardHealthUrl"));
    auto *stopTimeoutSpin = wizard.findChild<QSpinBox *>(QStringLiteral("WizardStopTimeout"));
    CHECK(programEdit && nameEdit && advanced && workingDirEdit && argsEdit && envEdit && portCheck && portEdit
              && autoStartCheck && healthUrlEdit && stopTimeoutSpin,
          QStringLiteral("wizard fields found"));
    if (programEdit && nameEdit && advanced && workingDirEdit && argsEdit && envEdit && portCheck && portEdit
        && autoStartCheck && healthUrlEdit && stopTimeoutSpin) {
        programEdit->setText(QDir::toNativeSeparators(wizProg));
        CHECK(nameEdit->text() == QStringLiteral("Мой сервис"), QStringLiteral("name is auto-filled from the program file"));
        advanced->setChecked(true);
        workingDirEdit->setText(QDir::toNativeSeparators(workDir));
        argsEdit->setText(QStringLiteral("--port 9000 \"two words\""));
        envEdit->setPlainText(QStringLiteral("KEY=VALUE\nSECOND=2"));
        portCheck->setChecked(true);
        portEdit->setText(QStringLiteral("8123"));
        autoStartCheck->setChecked(true);
        healthUrlEdit->setText(QStringLiteral("http://127.0.0.1:8123/health"));
        stopTimeoutSpin->setValue(7);
        QMetaObject::invokeMethod(&wizard, "accept", Qt::DirectConnection);
        CHECK(wizard.result() == QDialog::Accepted, QStringLiteral("wizard accepts full valid form"));
        const HostConfig cfg = wizard.config();
        CHECK(cfg.name == QStringLiteral("Мой сервис"), QStringLiteral("wizard saves auto name"));
        CHECK(cfg.command == QStringLiteral("Мой сервис.exe"), QStringLiteral("wizard saves exe name in folder"));
        CHECK(cfg.args == QStringList({QStringLiteral("--port"), QStringLiteral("9000"), QStringLiteral("two words")}),
              QStringLiteral("wizard parses quoted args correctly"));
        CHECK(cfg.env.value(QStringLiteral("KEY")) == QStringLiteral("VALUE")
                  && cfg.env.value(QStringLiteral("SECOND")) == QStringLiteral("2"),
              QStringLiteral("wizard parses environment lines"));
        CHECK(cfg.port.has_value() && *cfg.port == 8123, QStringLiteral("wizard keeps explicitly entered port"));
        CHECK(cfg.autoStart, QStringLiteral("wizard saves the autoStart checkbox"));
        CHECK(cfg.healthUrl == QStringLiteral("http://127.0.0.1:8123/health"),
              QStringLiteral("wizard saves healthUrl"));
        CHECK(cfg.stopTimeoutSeconds == 7, QStringLiteral("wizard saves stopTimeoutSeconds"));
        CHECK(QDir::cleanPath(cfg.resolvedWorkingDirectory()) == QDir::cleanPath(workDir),
              QStringLiteral("wizard keeps advanced working directory"));
        QString saveError;
        CHECK(cfg.save(&saveError), QStringLiteral("wizard config saves host.json: ") + saveError);
        HostConfig reloaded;
        CHECK(HostConfig::loadFromFolder(wizDir, &reloaded, &saveError),
              QStringLiteral("wizard host.json reloads: ") + saveError);
        CHECK(reloaded.autoStart, QStringLiteral("autoStart survives host.json round-trip"));
        CHECK(reloaded.healthUrl == QStringLiteral("http://127.0.0.1:8123/health")
                  && reloaded.stopTimeoutSeconds == 7,
              QStringLiteral("healthUrl and stop timeout survive host.json round-trip"));
    } else {
        QCoreApplication::exit(1);
    }

    // --- Validation without leaving the dialog (message boxes are auto-answered) ---
    {
        HostWizardDialog badEnv;
        badEnv.findChild<QLineEdit *>(QStringLiteral("WizardProgram"))->setText(QDir::toNativeSeparators(wizProg));
        badEnv.findChild<QGroupBox *>(QStringLiteral("WizardAdvanced"))->setChecked(true);
        badEnv.findChild<QPlainTextEdit *>(QStringLiteral("WizardEnv"))->setPlainText(QStringLiteral("BAD_LINE"));
        QString text;
        armMessageBoxHandler(QString(), &text);
        QMetaObject::invokeMethod(&badEnv, "accept", Qt::DirectConnection);
        CHECK(text.contains(QStringLiteral("Неверная строка окружения")), QStringLiteral("bad env line shows a validation error"));
        CHECK(badEnv.result() != QDialog::Accepted, QStringLiteral("bad env line does not accept the dialog"));
    }
    {
        HostWizardDialog badProgram;
        badProgram.findChild<QLineEdit *>(QStringLiteral("WizardProgram"))
            ->setText(QDir::toNativeSeparators(QDir(root).filePath(QStringLiteral("missing.exe"))));
        QString text;
        armMessageBoxHandler(QString(), &text);
        QMetaObject::invokeMethod(&badProgram, "accept", Qt::DirectConnection);
        CHECK(text.contains(QStringLiteral("Программа не найдена")), QStringLiteral("missing program shows an error"));
        CHECK(badProgram.result() != QDialog::Accepted, QStringLiteral("missing program does not accept the dialog"));
    }
    {
        HostWizardDialog emptyName;
        emptyName.findChild<QLineEdit *>(QStringLiteral("WizardProgram"))->setText(QDir::toNativeSeparators(wizProg));
        emptyName.findChild<QLineEdit *>(QStringLiteral("WizardName"))->setText(QStringLiteral(" "));
        QString text;
        armMessageBoxHandler(QString(), &text);
        QMetaObject::invokeMethod(&emptyName, "accept", Qt::DirectConnection);
        CHECK(text.contains(QStringLiteral("Укажите имя хоста")), QStringLiteral("empty name shows an error"));
        CHECK(emptyName.result() != QDialog::Accepted, QStringLiteral("empty name does not accept the dialog"));
    }

    {
        HostWizardDialog badHealth;
        badHealth.findChild<QLineEdit *>(QStringLiteral("WizardProgram"))->setText(QDir::toNativeSeparators(wizProg));
        badHealth.findChild<QLineEdit *>(QStringLiteral("WizardHealthUrl"))->setText(QStringLiteral("not a url"));
        QString text;
        armMessageBoxHandler(QString(), &text);
        QMetaObject::invokeMethod(&badHealth, "accept", Qt::DirectConnection);
        CHECK(text.contains(QStringLiteral("Проверка готовности")), QStringLiteral("bad healthUrl shows a validation error"));
        CHECK(badHealth.result() != QDialog::Accepted, QStringLiteral("bad healthUrl does not accept the dialog"));
    }

    // --- Existing host.json: wizard offers to add it without overwriting ---
    {
        const QString existingDir = QDir(root).filePath(QStringLiteral("Existing host"));
        QDir().mkpath(existingDir);
        writeBytes(QDir(existingDir).filePath(QStringLiteral("Existing.exe")), QByteArrayLiteral("MZ placeholder"));
        const QByteArray original = QByteArrayLiteral(
            "{\n  \"schemaVersion\": 1,\n  \"name\": \"Existing\",\n  \"command\": \"Existing.exe\"\n}\n");
        writeBytes(QDir(existingDir).filePath(QStringLiteral("host.json")), original);
        HostWizardDialog existing;
        existing.findChild<QLineEdit *>(QStringLiteral("WizardProgram"))
            ->setText(QDir::toNativeSeparators(QDir(existingDir).filePath(QStringLiteral("Existing.exe"))));
        QString prompt;
        armMessageBoxHandler(QStringLiteral("Добавить существующий"), &prompt);
        QMetaObject::invokeMethod(&existing, "accept", Qt::DirectConnection);
        CHECK(prompt.contains(QStringLiteral("уже есть host.json")), QStringLiteral("existing host.json triggers the add-existing prompt"));
        CHECK(existing.result() == QDialog::Accepted && existing.openExisting(),
              QStringLiteral("add-existing choice closes the wizard as accepted"));
        CHECK(readBytes(QDir(existingDir).filePath(QStringLiteral("host.json"))) == original,
              QStringLiteral("existing host.json content is not overwritten"));
    }

    // --- HostManager: duplicate add, two hosts side by side, remove keeps files ---
    HostManager manager;
    QString err;
    CHECK(manager.addHost(wizDir, &err), QStringLiteral("wizard host can be added: ") + err);
    const int beforeDuplicate = manager.entries().size();
    CHECK(!manager.addHost(wizDir, &err), QStringLiteral("same folder cannot be added twice"));
    CHECK(manager.entries().size() == beforeDuplicate, QStringLiteral("duplicate add does not create a second entry"));

    const auto makeCmdHost = [&](const QString &folderName, const QString &hostName) {
        const QString dir = QDir(root).filePath(folderName);
        QDir().mkpath(dir);
        HostConfig config = makeConfig(dir, hostName, QStringLiteral("cmd.exe"),
                                        {QStringLiteral("/d"), QStringLiteral("/c"),
                                         QStringLiteral("ping -n 30 127.0.0.1 >nul")});
        config.save();
        return dir;
    };
    const QString hostA = makeCmdHost(QStringLiteral("Два хоста — Альфа"), QStringLiteral("Альфа"));
    const QString hostB = makeCmdHost(QStringLiteral("Host B with spaces"), QStringLiteral("Бета"));
    CHECK(manager.addHost(hostA, &err) && manager.addHost(hostB, &err),
          QStringLiteral("two hosts with spaces/Cyrillic paths added"));
    HostProcess *procA = manager.entryForFolder(hostA) ? manager.entryForFolder(hostA)->process : nullptr;
    HostProcess *procB = manager.entryForFolder(hostB) ? manager.entryForFolder(hostB)->process : nullptr;
    CHECK(procA && procB, QStringLiteral("process objects exist for both hosts"));
    if (procA && procB) {
        procA->start();
        procB->start();
        CHECK(waitFor([&]() { return procA->state() == HostProcess::State::Running
                                 && procB->state() == HostProcess::State::Running; }, 15000),
              QStringLiteral("two hosts run at the same time"));
        procA->stop();
        CHECK(waitFor([&]() { return procA->state() == HostProcess::State::Stopped && !procA->isActive(); }, 12000),
              QStringLiteral("first host stops from running state"));
        CHECK(procB->state() == HostProcess::State::Running && procB->isActive(),
              QStringLiteral("stopping one host does not touch the other"));
        procB->stop();
        CHECK(waitFor([&]() { return procB->state() == HostProcess::State::Stopped && !procB->isActive(); }, 12000),
              QStringLiteral("second host also stops"));
    }
    CHECK(manager.removeHost(hostA, &err), QStringLiteral("host can be removed from the list: ") + err);
    CHECK(QFileInfo::exists(QDir(hostA).filePath(QStringLiteral("host.json"))),
          QStringLiteral("removing a host leaves its files on disk"));
    CHECK(manager.entryForFolder(hostA) == nullptr, QStringLiteral("removed host disappears from manager entries"));

    // --- Long output: history is capped and the event loop keeps processing ---
    {
        const QString longDir = QDir(root).filePath(QStringLiteral("LongOutput"));
        QDir().mkpath(longDir);
        HostConfig longConfig = makeConfig(longDir, QStringLiteral("Long Output"),
                                             QCoreApplication::applicationFilePath(),
                                             {QStringLiteral("--emit-lines")});
        longConfig.save();
        CHECK(manager.addHost(longDir, &err), QStringLiteral("long-output host added: ") + err);
        const HostManager::Entry *longEntry = manager.entryForFolder(longDir);
        HostProcess *longProc = longEntry ? longEntry->process : nullptr;
        CHECK(longProc != nullptr, QStringLiteral("long-output host has a process"));
        if (longProc) {
            longProc->start();
            CHECK(waitFor([&]() {
                const QStringList logs = longProc->logHistory();
                return longProc->state() == HostProcess::State::Stopped && !longProc->isActive()
                    && !logs.isEmpty() && logs.last().contains(QStringLiteral("Процесс завершён"));
            }, 25000), QStringLiteral("6000-line process finishes and final log arrives"));
            const QStringList logs = longProc->logHistory();
            CHECK(logs.size() <= 5000, QStringLiteral("log history is capped at 5000 lines"));
            CHECK(logs.size() > 1000, QStringLiteral("many log lines were actually captured"));
            CHECK(logs.last().contains(QStringLiteral("Процесс завершён (код возврата: 0)")),
                  QStringLiteral("final process message is present after long output"));
        }
    }

    // --- Editing a host: reuse wizard, round-trip fields, preserve autoStart ---
    {
        const QString editDir = QDir(root).filePath(QStringLiteral("EditHost"));
        QDir().mkpath(editDir);
        HostConfig original = makeConfig(editDir, QStringLiteral("Before Edit"), QStringLiteral("cmd.exe"),
                                         {QStringLiteral("--name"), QStringLiteral("two words"),
                                          QStringLiteral("quote\"inside"), QStringLiteral("C:\\Program Files\\x\\")});
        original.port = 8123;
        original.autoStart = true;
        original.env.insert(QStringLiteral("KEY"), QStringLiteral("VALUE"));
        original.env.insert(QStringLiteral("SECOND"), QStringLiteral("2=2"));
        CHECK(original.save(&err), QStringLiteral("editable host.json saved"));
        CHECK(manager.addHost(editDir, &err), QStringLiteral("editable host added: ") + err);
        HostProcess *before = manager.entryForFolder(editDir) ? manager.entryForFolder(editDir)->process : nullptr;
        CHECK(before != nullptr, QStringLiteral("editable host has a process"));

        HostWizardDialog unchanged(original);
        CHECK(unchanged.isEditMode(), QStringLiteral("edit-mode dialog is marked as editing"));
        QMetaObject::invokeMethod(&unchanged, "accept", Qt::DirectConnection);
        CHECK(unchanged.result() == QDialog::Accepted, QStringLiteral("edit dialog accepts unchanged config"));
        HostConfig roundTripped;
        QString editError;
        CHECK(HostConfig::loadFromFolder(editDir, &roundTripped, &editError),
              QStringLiteral("edited host.json loads: ") + editError);
        CHECK(roundTripped.args == original.args, QStringLiteral("args survive edit dialog round-trip"));
        CHECK(roundTripped.env == original.env, QStringLiteral("env survives edit dialog round-trip"));
        CHECK(roundTripped.port == original.port, QStringLiteral("port survives edit dialog round-trip"));
        CHECK(roundTripped.workingDirectory == QStringLiteral("."),
              QStringLiteral("default working directory survives edit dialog round-trip"));
        CHECK(roundTripped.healthUrl.isEmpty()
                  && roundTripped.stopTimeoutSeconds == HostConfig::DefaultStopTimeoutSeconds,
              QStringLiteral("new optional fields keep defaults after unchanged edit"));
        CHECK(roundTripped.autoStart, QStringLiteral("autoStart is preserved by the editor"));

        HostWizardDialog modified(roundTripped);
        auto *editName = modified.findChild<QLineEdit *>(QStringLiteral("WizardName"));
        auto *editCommand = modified.findChild<QLineEdit *>(QStringLiteral("WizardProgram"));
        auto *editArgs = modified.findChild<QLineEdit *>(QStringLiteral("WizardArgs"));
        auto *editEnv = modified.findChild<QPlainTextEdit *>(QStringLiteral("WizardEnv"));
        auto *editPortCheck = modified.findChild<QCheckBox *>(QStringLiteral("WizardPortCheck"));
        auto *editWorkingDir = modified.findChild<QLineEdit *>(QStringLiteral("WizardWorkingDir"));
        auto *editAutoStart = modified.findChild<QCheckBox *>(QStringLiteral("WizardAutoStart"));
        auto *editHealthUrl = modified.findChild<QLineEdit *>(QStringLiteral("WizardHealthUrl"));
        auto *editStopTimeout = modified.findChild<QSpinBox *>(QStringLiteral("WizardStopTimeout"));
        CHECK(editName && editCommand && editArgs && editEnv && editPortCheck && editWorkingDir && editAutoStart
                  && editHealthUrl && editStopTimeout,
              QStringLiteral("edit dialog fields found"));
        CHECK(editAutoStart && editAutoStart->isChecked(),
              QStringLiteral("edit dialog reflects the saved autoStart value"));
        CHECK(editWorkingDir && editWorkingDir->text().isEmpty()
                  && editWorkingDir->placeholderText().contains(QStringLiteral("по умолчанию")),
              QStringLiteral("default working directory is shown as a placeholder, not a dot"));
        if (editName && editCommand && editArgs && editEnv && editPortCheck && editWorkingDir && editAutoStart
            && editHealthUrl && editStopTimeout) {
            editName->setText(QStringLiteral("After Edit"));
            editCommand->setText(QCoreApplication::applicationFilePath());
            editArgs->setText(QStringLiteral("--changed one"));
            editEnv->setPlainText(QStringLiteral("NEW=1\nSECOND=two"));
            editPortCheck->setChecked(false);
            editAutoStart->setChecked(false);
            editHealthUrl->setText(QStringLiteral("http://127.0.0.1:8124/health"));
            editStopTimeout->setValue(9);
            QMetaObject::invokeMethod(&modified, "accept", Qt::DirectConnection);
            CHECK(modified.result() == QDialog::Accepted, QStringLiteral("edit dialog accepts changed config"));
            HostConfig changed;
            CHECK(HostConfig::loadFromFolder(editDir, &changed, &editError),
                  QStringLiteral("changed host.json loads: ") + editError);
            CHECK(changed.name == QStringLiteral("After Edit"), QStringLiteral("edited name saved"));
            CHECK(changed.command == QCoreApplication::applicationFilePath(),
                  QStringLiteral("edited command saved"));
            CHECK(changed.args == QStringList({QStringLiteral("--changed"), QStringLiteral("one")}),
                  QStringLiteral("edited args saved"));
            CHECK(changed.env.value(QStringLiteral("NEW")) == QStringLiteral("1")
                      && changed.env.value(QStringLiteral("SECOND")) == QStringLiteral("two"),
                  QStringLiteral("edited env saved"));
            CHECK(!changed.port.has_value(), QStringLiteral("port can be removed by editing"));
            CHECK(changed.workingDirectory == QStringLiteral("."),
                  QStringLiteral("empty working directory field still saves the default '.'"));
            CHECK(!changed.autoStart, QStringLiteral("autoStart can be turned off by editing"));
            CHECK(changed.healthUrl == QStringLiteral("http://127.0.0.1:8124/health"),
                  QStringLiteral("healthUrl can be edited"));
            CHECK(changed.stopTimeoutSeconds == 9, QStringLiteral("stop timeout can be edited"));

            const QByteArray savedBytes = readBytes(QDir(editDir).filePath(QStringLiteral("host.json")));
            HostWizardDialog invalidEdit(changed);
            invalidEdit.findChild<QLineEdit *>(QStringLiteral("WizardName"))->setText(QStringLiteral(" "));
            QString editMessage;
            armMessageBoxHandler(QString(), &editMessage);
            QMetaObject::invokeMethod(&invalidEdit, "accept", Qt::DirectConnection);
            CHECK(invalidEdit.result() != QDialog::Accepted, QStringLiteral("invalid edit does not close dialog"));
            CHECK(editMessage.contains(QStringLiteral("Укажите имя хоста")),
                  QStringLiteral("invalid edit reports the problem"));
            CHECK(readBytes(QDir(editDir).filePath(QStringLiteral("host.json"))) == savedBytes,
                  QStringLiteral("invalid edit does not touch host.json"));

            CHECK(manager.reloadHost(editDir), QStringLiteral("HostManager reloads the edited host"));
            const HostManager::Entry *reloaded = manager.entryForFolder(editDir);
            CHECK(reloaded && reloaded->valid && reloaded->config.name == QStringLiteral("After Edit"),
                  QStringLiteral("manager exposes the edited config"));
            CHECK(reloaded && reloaded->process && reloaded->process != before,
                  QStringLiteral("reloadHost creates a fresh HostProcess"));
        }
    }

    qInfo().noquote() << "Failures:" << failures;
    QDir(configDir).removeRecursively();
    return failures;
}
