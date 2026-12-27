#include "core/hostconfig.h"
#include "core/hostregistry.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QTemporaryDir>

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

static bool writeFile(const QString &path, const QByteArray &data)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    return file.write(data) == data.size();
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("VoidTest"));
    QCoreApplication::setApplicationName(QStringLiteral("VoidHostHostTest"));
    QStandardPaths::setTestModeEnabled(true);

    const QString configDir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    QDir(configDir).removeRecursively();
    QDir().mkpath(configDir);

    QTemporaryDir temp;
    check(temp.isValid(), QStringLiteral("temporary directory created"));

    // --- HostConfig ---
    const QString hostDir = QDir(temp.path()).filePath(QStringLiteral("VoidCRM"));
    QDir().mkpath(QDir(hostDir).filePath(QStringLiteral("data")));
    const QByteArray validJson = QByteArrayLiteral(
        "{\n"
        "  \"schemaVersion\": 1,\n"
        "  \"name\": \"VoidCRM\",\n"
        "  \"command\": \"bin/VoidCRM.exe\",\n"
        "  \"args\": [\"--port\", \"8080\"],\n"
        "  \"workingDirectory\": \"data\",\n"
        "  \"port\": 8080,\n"
        "  \"healthUrl\": \"http://127.0.0.1:8080/health\",\n"
        "  \"stopTimeoutSeconds\": 12,\n"
        "  \"autoStart\": true,\n"
        "  \"env\": {\"VOID_ENV\": \"test\"}\n"
        "}\n");
    check(writeFile(QDir(hostDir).filePath(QStringLiteral("host.json")), validJson),
          QStringLiteral("valid host.json written"));

    HostConfig loaded;
    QString error;
    check(HostConfig::loadFromFolder(hostDir, &loaded, &error),
          QStringLiteral("valid host.json loads"));
    check(loaded.name == QStringLiteral("VoidCRM"), QStringLiteral("name parsed"));
    check(loaded.args == QStringList({QStringLiteral("--port"), QStringLiteral("8080")}),
          QStringLiteral("args parsed"));
    check(loaded.port.has_value() && *loaded.port == 8080, QStringLiteral("port parsed"));
    check(loaded.healthUrl == QStringLiteral("http://127.0.0.1:8080/health"),
          QStringLiteral("healthUrl parsed"));
    check(loaded.stopTimeoutSeconds == 12, QStringLiteral("stopTimeoutSeconds parsed"));
    check(loaded.autoStart, QStringLiteral("autoStart parsed"));
    check(loaded.env.value(QStringLiteral("VOID_ENV")) == QStringLiteral("test"),
          QStringLiteral("env parsed"));
    check(loaded.resolvedProgram() == QDir::cleanPath(QDir(hostDir).filePath(QStringLiteral("bin/VoidCRM.exe"))),
          QStringLiteral("relative command resolved against host folder"));
    check(loaded.resolvedWorkingDirectory() == QDir::cleanPath(QDir(hostDir).filePath(QStringLiteral("data"))),
          QStringLiteral("relative workingDirectory resolved"));

    const QString pathCommandDir = QDir(temp.path()).filePath(QStringLiteral("PathCommand"));
    QDir().mkpath(pathCommandDir);
    check(writeFile(QDir(pathCommandDir).filePath(QStringLiteral("host.json")),
                    QByteArrayLiteral("{\"command\":\"tool\"}")),
          QStringLiteral("path-command host.json written"));
    HostConfig pathCommand;
    check(HostConfig::loadFromFolder(pathCommandDir, &pathCommand, &error),
          QStringLiteral("host without optional fields loads"));
    check(!pathCommand.port.has_value(), QStringLiteral("port is optional"));
    check(pathCommand.healthUrl.isEmpty(), QStringLiteral("healthUrl is optional"));
    check(pathCommand.stopTimeoutSeconds == HostConfig::DefaultStopTimeoutSeconds,
          QStringLiteral("default stop timeout is three seconds"));
    check(pathCommand.resolvedProgram() == QStringLiteral("tool"),
          QStringLiteral("bare command stays on PATH"));
    check(pathCommand.resolvedWorkingDirectory() == QDir::cleanPath(pathCommandDir),
          QStringLiteral("default workingDirectory is host folder"));

    const auto expectLoadFailure = [&](const QString &folderName, const QByteArray &json,
                                       const QString &expectedErrorPart, const QString &label) {
        const QString dir = QDir(temp.path()).filePath(folderName);
        QDir().mkpath(dir);
        writeFile(QDir(dir).filePath(QStringLiteral("host.json")), json);
        HostConfig cfg;
        QString err;
        const bool ok = HostConfig::loadFromFolder(dir, &cfg, &err);
        check(!ok && err.contains(expectedErrorPart), label);
    };
    expectLoadFailure(QStringLiteral("MissingCommand"), QByteArrayLiteral("{\"name\":\"x\"}"),
                      QStringLiteral("command"), QStringLiteral("missing command rejected"));
    expectLoadFailure(QStringLiteral("BadJson"), QByteArrayLiteral("{ not json"),
                      QStringLiteral("JSON"), QStringLiteral("invalid JSON rejected"));
    expectLoadFailure(QStringLiteral("BadPort"),
                      QByteArrayLiteral("{\"command\":\"x\",\"port\":70000}"),
                      QStringLiteral("port"), QStringLiteral("out-of-range port rejected"));
    expectLoadFailure(QStringLiteral("BadSchema"),
                      QByteArrayLiteral("{\"schemaVersion\":2,\"command\":\"x\"}"),
                      QStringLiteral("schemaVersion"), QStringLiteral("unsupported schema rejected"));
    expectLoadFailure(QStringLiteral("BadEnv"),
                      QByteArrayLiteral("{\"command\":\"x\",\"env\":{\"K\":5}}"),
                      QStringLiteral("строкой"), QStringLiteral("non-string env value rejected"));
    expectLoadFailure(QStringLiteral("BadHealthUrl"),
                      QByteArrayLiteral("{\"command\":\"x\",\"healthUrl\":\"ftp://127.0.0.1/health\"}"),
                      QStringLiteral("http"), QStringLiteral("non-http healthUrl rejected"));
    expectLoadFailure(QStringLiteral("BadStopTimeout"),
                      QByteArrayLiteral("{\"command\":\"x\",\"stopTimeoutSeconds\":0}"),
                      QStringLiteral("stopTimeoutSeconds"), QStringLiteral("out-of-range stop timeout rejected"));

    QString normalizedUrl;
    QString urlError;
    check(HostConfig::normalizeHealthUrl(QStringLiteral("  http://127.0.0.1:9000/health  "),
                                         &normalizedUrl, &urlError)
              && normalizedUrl == QStringLiteral("http://127.0.0.1:9000/health"),
          QStringLiteral("healthUrl is trimmed when normalized"));
    check(!HostConfig::normalizeHealthUrl(QStringLiteral("not a url"), &normalizedUrl, &urlError)
              && !urlError.isEmpty(),
          QStringLiteral("malformed healthUrl is rejected"));

    const QString saveDir = QDir(temp.path()).filePath(QStringLiteral("SavedHost"));
    QDir().mkpath(saveDir);
    HostConfig toSave;
    toSave.folderPath = saveDir;
    toSave.name = QStringLiteral("Saved Host");
    toSave.command = QStringLiteral("run.exe");
    toSave.args = {QStringLiteral("one"), QStringLiteral("two words")};
    toSave.workingDirectory = QStringLiteral(".");
    toSave.port = 9090;
    toSave.healthUrl = QStringLiteral("http://127.0.0.1:9090/health");
    toSave.stopTimeoutSeconds = 17;
    toSave.autoStart = true;
    toSave.env.insert(QStringLiteral("KEY"), QStringLiteral("VALUE"));
    QString saveError;
    check(toSave.save(&saveError), QStringLiteral("HostConfig::save succeeds"));
    HostConfig reloaded;
    check(HostConfig::loadFromFolder(saveDir, &reloaded, &error), QStringLiteral("saved host reloads"));
    check(reloaded.name == toSave.name && reloaded.command == toSave.command
              && reloaded.args == toSave.args && reloaded.port == toSave.port
              && reloaded.healthUrl == toSave.healthUrl
              && reloaded.stopTimeoutSeconds == toSave.stopTimeoutSeconds
              && reloaded.autoStart == toSave.autoStart && reloaded.env == toSave.env,
          QStringLiteral("saved host round-trips"));

    // --- HostRegistry ---
    const QString missingPath = QDir::cleanPath(QDir(temp.path()).filePath(QStringLiteral("MissingHost")));
    QJsonObject registryObject;
    registryObject.insert(QStringLiteral("schemaVersion"), 1);
    QJsonArray seedArray;
    seedArray.append(missingPath);
    registryObject.insert(QStringLiteral("hosts"), seedArray);
    check(writeFile(QDir(configDir).filePath(QStringLiteral("hosts.json")),
                    QJsonDocument(registryObject).toJson()),
          QStringLiteral("seed hosts.json written"));

    HostRegistry &registry = HostRegistry::instance();
    check(registry.folders() == QStringList({missingPath}),
          QStringLiteral("registry loads existing paths, including missing folders"));

    int changeCount = 0;
    QObject::connect(&registry, &HostRegistry::changed, [&changeCount]() { ++changeCount; });

    const QString hostA = QDir(temp.path()).filePath(QStringLiteral("HostA"));
    const QString hostB = QDir(temp.path()).filePath(QStringLiteral("HostB"));
    QDir().mkpath(hostA);
    QDir().mkpath(hostB);
    QString registryError;
    check(registry.addFolder(hostA, &registryError), QStringLiteral("host A added to registry"));
    check(!registry.addFolder(hostA, &registryError), QStringLiteral("duplicate host folder rejected"));
    check(!registry.addFolder(hostA + QStringLiteral("/"), &registryError),
          QStringLiteral("duplicate with trailing slash rejected"));
    check(!registry.addFolder(QString(), &registryError), QStringLiteral("empty host folder rejected"));
    check(registry.addFolder(hostB, &registryError), QStringLiteral("host B added to registry"));
    check(registry.folders().size() == 3, QStringLiteral("registry has three entries"));
    check(changeCount == 2, QStringLiteral("changed emitted for successful adds only"));

    QFile registryFile(QDir(configDir).filePath(QStringLiteral("hosts.json")));
    check(registryFile.open(QIODevice::ReadOnly), QStringLiteral("registry file readable"));
    const QJsonObject savedRegistry = QJsonDocument::fromJson(registryFile.readAll()).object();
    check(savedRegistry.value(QStringLiteral("schemaVersion")).toInt() == 1,
          QStringLiteral("registry schemaVersion saved"));
    check(savedRegistry.value(QStringLiteral("hosts")).toArray().size() == 3,
          QStringLiteral("registry hosts array saved"));
    registryFile.close();

    check(registry.removeFolder(hostA, &registryError), QStringLiteral("host A removed"));
    check(!registry.removeFolder(hostA, &registryError), QStringLiteral("removing missing entry fails"));
    check(registry.folders().size() == 2, QStringLiteral("registry has two entries after removal"));
    check(changeCount == 3, QStringLiteral("changed emitted for successful removal only"));

    qInfo().noquote() << "Failures:" << failures;
    QDir(configDir).removeRecursively();
    return failures;
}
