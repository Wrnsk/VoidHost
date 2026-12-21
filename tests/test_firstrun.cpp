#include "core/firstrun.h"
#include "core/hostconfig.h"
#include "core/hostregistry.h"
#include "core/settingsmanager.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { ++failures; qCritical().noquote() << "FAIL:" << msg; } else { qInfo().noquote() << "PASS:" << msg; } } while (0)

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName(QStringLiteral("VoidFirstRunTest"));
    QCoreApplication::setApplicationName(QStringLiteral("VoidHostFirstRunTest"));

    const QString configDir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    const QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir(configDir).removeRecursively();
    QDir(dataDir).removeRecursively();
    qInfo().noquote() << "configDir=" << configDir;
    qInfo().noquote() << "dataDir=" << dataDir;

    const QString demoFolder = FirstRun::installDemoExample();
    CHECK(!demoFolder.isEmpty(), QStringLiteral("first run returns demo folder"));
    CHECK(!HostRegistry::instance().folders().isEmpty(), QStringLiteral("demo host was registered"));
    CHECK(QFileInfo::exists(QDir(demoFolder).filePath(QStringLiteral("host.json"))), QStringLiteral("host.json extracted"));
    CHECK(QFileInfo::exists(QDir(demoFolder).filePath(QStringLiteral("demo_server.py"))), QStringLiteral("demo server extracted"));
    CHECK(QFileInfo::exists(QDir(demoFolder).filePath(QStringLiteral("README.md"))), QStringLiteral("README extracted"));
    HostConfig cfg; QString err;
    CHECK(HostConfig::loadFromFolder(demoFolder, &cfg, &err), QStringLiteral("extracted host.json is valid: ") + err);
    CHECK(cfg.command == QStringLiteral("python"), QStringLiteral("demo command is python"));
    CHECK(cfg.port.has_value() && *cfg.port == 8765, QStringLiteral("demo port is 8765"));
    CHECK(SettingsManager::instance().boolValue(SettingsKeys::FirstRunExampleSeeded, false), QStringLiteral("first-run flag set after seeding"));
    CHECK(FirstRun::installDemoExample().isEmpty(), QStringLiteral("second call does nothing"));

    CHECK(HostRegistry::instance().removeFolder(demoFolder), QStringLiteral("demo host can be removed"));
    CHECK(HostRegistry::instance().folders().isEmpty(), QStringLiteral("registry empty after remove"));
    CHECK(FirstRun::installDemoExample().isEmpty(), QStringLiteral("removed demo is not re-added"));
    CHECK(HostRegistry::instance().folders().isEmpty(), QStringLiteral("registry stays empty after second launch"));

    QDir(configDir).removeRecursively();
    QDir(dataDir).removeRecursively();
    qInfo().noquote() << "Failures:" << failures;
    return failures;
}
