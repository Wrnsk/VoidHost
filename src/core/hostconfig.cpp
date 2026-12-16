#include "hostconfig.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QSaveFile>

#include <cmath>

namespace {

bool setError(QString *error, const QString &message)
{
    if (error)
        *error = message;
    return false;
}

} // namespace

QString HostConfig::filePath() const
{
    if (folderPath.isEmpty())
        return {};
    return QDir(folderPath).filePath(QStringLiteral("host.json"));
}

QString HostConfig::resolvedWorkingDirectory() const
{
    const QString raw = workingDirectory.trimmed();
    if (raw.isEmpty() || raw == QLatin1String("."))
        return folderPath;
    if (QDir::isAbsolutePath(raw))
        return QDir::cleanPath(raw);
    return QDir::cleanPath(QDir(folderPath).filePath(raw));
}

QString HostConfig::resolvedProgram() const
{
    const QString raw = command.trimmed();
    if (raw.isEmpty())
        return {};

    if (QDir::isAbsolutePath(raw))
        return QDir::cleanPath(raw);

    const bool looksLikePath = raw.contains(QLatin1Char('/'))
        || raw.contains(QLatin1Char('\\'))
        || raw.startsWith(QLatin1Char('.'));
    if (looksLikePath)
        return QDir::cleanPath(QDir(folderPath).filePath(raw));

    // A bare command name (for example "python") is looked up on PATH.
    // Only treat it as local if a file with that name exists in the host folder.
    const QString localCandidate = QDir(folderPath).filePath(raw);
    if (QFileInfo::exists(localCandidate))
        return QDir::cleanPath(localCandidate);
    return raw;
}

bool HostConfig::loadFromFolder(const QString &folderPath, HostConfig *out, QString *error)
{
    if (error)
        error->clear();
    if (folderPath.trimmed().isEmpty())
        return setError(error, QStringLiteral("Host folder is empty"));

    const QString folder = QDir::cleanPath(QDir(folderPath).absolutePath());
    return loadFromFile(QDir(folder).filePath(QStringLiteral("host.json")), out, error);
}

bool HostConfig::loadFromFile(const QString &filePath, HostConfig *out, QString *error)
{
    if (error)
        error->clear();
    if (!out)
        return setError(error, QStringLiteral("Output config is null"));

    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly))
        return setError(error, QStringLiteral("Cannot open %1: %2").arg(filePath, file.errorString()));

    QJsonParseError parseError{};
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
        return setError(error, QStringLiteral("Invalid JSON in %1: %2").arg(filePath, parseError.errorString()));

    const QJsonObject root = document.object();

    const QJsonValue schemaValue = root.value(QStringLiteral("schemaVersion"));
    if (!schemaValue.isUndefined()
        && (!schemaValue.isDouble() || schemaValue.toDouble() != 1.0))
        return setError(error, QStringLiteral("Unsupported schemaVersion in %1").arg(filePath));

    HostConfig config;
    config.folderPath = QFileInfo(filePath).absolutePath();

    config.name = root.value(QStringLiteral("name")).toString().trimmed();
    if (config.name.isEmpty()) {
        const QString folderName = QDir(config.folderPath).dirName();
        config.name = folderName.isEmpty() ? QStringLiteral("Host") : folderName;
    }

    const QJsonValue commandValue = root.value(QStringLiteral("command"));
    if (!commandValue.isString() || commandValue.toString().trimmed().isEmpty())
        return setError(error, QStringLiteral("Field 'command' is required and must be a non-empty string"));
    config.command = commandValue.toString().trimmed();

    const QJsonValue argsValue = root.value(QStringLiteral("args"));
    if (!argsValue.isUndefined()) {
        if (!argsValue.isArray())
            return setError(error, QStringLiteral("Field 'args' must be an array of strings"));
        const QJsonArray argsArray = argsValue.toArray();
        for (const QJsonValue &value : argsArray) {
            if (!value.isString())
                return setError(error, QStringLiteral("Field 'args' must contain only strings"));
            config.args.append(value.toString());
        }
    }

    const QJsonValue workDirValue = root.value(QStringLiteral("workingDirectory"));
    if (!workDirValue.isUndefined()) {
        if (!workDirValue.isString())
            return setError(error, QStringLiteral("Field 'workingDirectory' must be a string"));
        config.workingDirectory = workDirValue.toString();
    }
    if (!QFileInfo(config.resolvedWorkingDirectory()).isDir())
        return setError(error, QStringLiteral("Working directory does not exist or is not a directory: %1")
                            .arg(config.resolvedWorkingDirectory()));

    const QJsonValue envValue = root.value(QStringLiteral("env"));
    if (!envValue.isUndefined()) {
        if (!envValue.isObject())
            return setError(error, QStringLiteral("Field 'env' must be an object with string values"));
        const QJsonObject envObject = envValue.toObject();
        for (auto it = envObject.constBegin(); it != envObject.constEnd(); ++it) {
            if (!it.value().isString())
                return setError(error, QStringLiteral("Value of env '%1' must be a string").arg(it.key()));
            config.env.insert(it.key(), it.value().toString());
        }
    }

    const QJsonValue portValue = root.value(QStringLiteral("port"));
    if (!portValue.isUndefined() && !portValue.isNull()) {
        if (!portValue.isDouble())
            return setError(error, QStringLiteral("Field 'port' must be a number or null"));
        const double number = portValue.toDouble();
        if (!std::isfinite(number) || std::trunc(number) != number
            || number < 1.0 || number > 65535.0)
            return setError(error, QStringLiteral("Field 'port' must be an integer between 1 and 65535"));
        config.port = static_cast<int>(number);
    }

    const QJsonValue autoStartValue = root.value(QStringLiteral("autoStart"));
    if (!autoStartValue.isUndefined()) {
        if (!autoStartValue.isBool())
            return setError(error, QStringLiteral("Field 'autoStart' must be a boolean"));
        config.autoStart = autoStartValue.toBool();
    }

    *out = config;
    return true;
}

bool HostConfig::save(QString *error) const
{
    if (error)
        error->clear();
    if (folderPath.trimmed().isEmpty())
        return setError(error, QStringLiteral("Host folder is not set"));
    if (command.trimmed().isEmpty())
        return setError(error, QStringLiteral("Command is empty"));

    QJsonObject root;
    root.insert(QStringLiteral("schemaVersion"), 1);
    root.insert(QStringLiteral("name"), name);
    root.insert(QStringLiteral("command"), command);

    QJsonArray argsArray;
    for (const QString &arg : args)
        argsArray.append(arg);
    root.insert(QStringLiteral("args"), argsArray);

    root.insert(QStringLiteral("workingDirectory"),
                workingDirectory.isEmpty() ? QStringLiteral(".") : workingDirectory);

    if (port.has_value())
        root.insert(QStringLiteral("port"), *port);

    root.insert(QStringLiteral("autoStart"), autoStart);

    QJsonObject envObject;
    for (auto it = env.constBegin(); it != env.constEnd(); ++it)
        envObject.insert(it.key(), it.value());
    root.insert(QStringLiteral("env"), envObject);

    const QString targetPath = filePath();
    QSaveFile file(targetPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
        return setError(error, QStringLiteral("Cannot open %1 for writing: %2").arg(targetPath, file.errorString()));

    const QByteArray data = QJsonDocument(root).toJson(QJsonDocument::Indented);
    if (file.write(data) != data.size()) {
        file.cancelWriting();
        return setError(error, QStringLiteral("Cannot write %1").arg(targetPath));
    }
    if (!file.commit())
        return setError(error, QStringLiteral("Cannot save %1: %2").arg(targetPath, file.errorString()));
    return true;
}

