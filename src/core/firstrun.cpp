#include "firstrun.h"

#include "hostconfig.h"
#include "hostregistry.h"
#include "settingsmanager.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

namespace {

constexpr auto kDemoResourceDir = ":/examples/demo-server/";

QString demoFolderPath()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
        .filePath(QStringLiteral("examples/demo-server"));
}

bool writeBundledFile(const QString &fileName, const QString &folder)
{
    const QString targetPath = QDir(folder).filePath(fileName);
    if (QFileInfo::exists(targetPath))
        return true;

    QFile source(QString::fromLatin1(kDemoResourceDir) + fileName);
    if (!source.open(QIODevice::ReadOnly)) {
        qWarning().noquote() << "Demo example resource is missing:" << source.fileName();
        return false;
    }

    QFile target(targetPath);
    if (!target.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        qWarning().noquote() << "Cannot write demo example file:" << targetPath
                             << ":" << target.errorString();
        return false;
    }

    const QByteArray data = source.readAll();
    if (target.write(data) != data.size()) {
        qWarning().noquote() << "Cannot write demo example file:" << targetPath;
        return false;
    }
    return true;
}

} // namespace

QString FirstRun::installDemoExample()
{
    SettingsManager &settings = SettingsManager::instance();
    if (settings.boolValue(SettingsKeys::FirstRunExampleSeeded, false))
        return {};

    HostRegistry &registry = HostRegistry::instance();
    if (!registry.folders().isEmpty()) {
        // Not a fresh installation (or the user already has hosts). Do not
        // inject the example later, even if the list becomes empty.
        settings.setValue(SettingsKeys::FirstRunExampleSeeded, true);
        return {};
    }

    const QString folder = demoFolderPath();
    if (!QDir().mkpath(folder)) {
        qWarning().noquote() << "Cannot create demo example folder:" << folder;
        return {};
    }

    const QStringList files{QStringLiteral("demo_server.py"),
                            QStringLiteral("host.json"),
                            QStringLiteral("README.md")};
    for (const QString &name : files) {
        if (!writeBundledFile(name, folder))
            return {};
    }

    HostConfig config;
    QString error;
    if (!HostConfig::loadFromFolder(folder, &config, &error)) {
        qWarning().noquote() << "Bundled demo example is invalid:" << error;
        return {};
    }
    if (!registry.addFolder(folder, &error)) {
        qWarning().noquote() << "Cannot add bundled demo example:" << error;
        return {};
    }

    settings.setValue(SettingsKeys::FirstRunExampleSeeded, true);
    qInfo().noquote() << "Demo example added:" << folder;
    return folder;
}
