#include "hostwizard.h"

#include <QApplication>
#include <QCheckBox>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QGroupBox>
#include <QLineEdit>
#include <QTemporaryDir>

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { ++failures; qCritical().noquote() << "FAIL:" << msg; } else { qInfo().noquote() << "PASS:" << msg; } } while (0)

static bool writeText(const QString &path, const QByteArray &text)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return false;
    return file.write(text) == text.size();
}

static HostConfig runWizard(const QString &programPath, const QString &argsText = QString())
{
    HostWizardDialog dialog;
    auto *programEdit = dialog.findChild<QLineEdit *>(QStringLiteral("WizardProgram"));
    auto *startCheck = dialog.findChild<QCheckBox *>(QStringLiteral("WizardStart"));
    auto *advanced = dialog.findChild<QGroupBox *>(QStringLiteral("WizardAdvanced"));
    auto *argsEdit = dialog.findChild<QLineEdit *>(QStringLiteral("WizardArgs"));
    if (!programEdit || !startCheck || !advanced || !argsEdit) {
        ++failures; qCritical() << "missing wizard widgets"; return {};
    }
    programEdit->setText(QDir::toNativeSeparators(programPath));
    startCheck->setChecked(false);
    if (!argsText.isEmpty()) {
        advanced->setChecked(true);
        argsEdit->setText(argsText);
    }
    QMetaObject::invokeMethod(&dialog, "accept", Qt::DirectConnection);
    CHECK(dialog.result() == QDialog::Accepted, QStringLiteral("wizard accepted for ") + QFileInfo(programPath).fileName());
    return dialog.config();
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QTemporaryDir temp;
    const QString dir = temp.path();
    const QString exePath = QDir(dir).filePath(QStringLiteral("demo.exe"));
    const QString pyPath = QDir(dir).filePath(QStringLiteral("demo script.py"));
    const QString batPath = QDir(dir).filePath(QStringLiteral("demo.bat"));
    const QString ps1Path = QDir(dir).filePath(QStringLiteral("demo.ps1"));
    writeText(exePath, QByteArray("MZ", 2));
    writeText(pyPath, QByteArray("print('hi')\n"));
    writeText(batPath, QByteArray("@echo hi\n"));
    writeText(ps1Path, QByteArray("Write-Output hi\n"));

    HostConfig exeConfig = runWizard(exePath);
    CHECK(exeConfig.command == QStringLiteral("demo.exe"), QStringLiteral("exe command is the file name"));
    CHECK(exeConfig.args.isEmpty(), QStringLiteral("exe has no default args"));

    HostConfig pyConfig = runWizard(pyPath);
    CHECK(pyConfig.command.contains(QStringLiteral("python"), Qt::CaseInsensitive) || pyConfig.command.contains(QStringLiteral("py"), Qt::CaseInsensitive), QStringLiteral("py command is a Python interpreter: ") + pyConfig.command);
    CHECK(pyConfig.args.size() == 1 && pyConfig.args.at(0) == QStringLiteral("demo script.py"), QStringLiteral("py script name is stored in args"));
    CHECK(pyConfig.folderPath == QDir::cleanPath(dir), QStringLiteral("py host folder is the script folder"));

    HostConfig pyArgsConfig = runWizard(pyPath, QStringLiteral("--port 9100 --name test"));
    qInfo().noquote() << "py args:" << pyArgsConfig.args.join(" | ");
    CHECK(pyArgsConfig.args.size() == 5 && pyArgsConfig.args.at(0) == QStringLiteral("demo script.py"), QStringLiteral("extra args are appended after the script name"));
    CHECK(pyArgsConfig.args.contains(QStringLiteral("--port")), QStringLiteral("extra args present"));

    HostConfig batConfig = runWizard(batPath);
    CHECK(batConfig.command.endsWith(QStringLiteral("cmd.exe"), Qt::CaseInsensitive), QStringLiteral("bat command uses cmd.exe: ") + batConfig.command);
    CHECK(batConfig.args.size() >= 2 && batConfig.args.contains(QStringLiteral("demo.bat")), QStringLiteral("bat script name present in args"));

    HostConfig ps1Config = runWizard(ps1Path);
    CHECK(ps1Config.command.contains(QStringLiteral("powershell"), Qt::CaseInsensitive) || ps1Config.command.contains(QStringLiteral("pwsh"), Qt::CaseInsensitive), QStringLiteral("ps1 command uses PowerShell: ") + ps1Config.command);
    CHECK(ps1Config.args.contains(QStringLiteral("demo.ps1")), QStringLiteral("ps1 script name present in args"));

    qInfo().noquote() << "Failures:" << failures;
    return failures;
}
