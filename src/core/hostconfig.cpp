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
#include <QUrl>

#include <cmath>

namespace {

bool setError(QString *error, const QString &message)
{
    if (error)
        *error = message;
    return false;
}

} // namespace

bool HostConfig::normalizeHealthUrl(const QString &input, QString *normalized,
                                    QString *error)
{
    if (error)
        error->clear();
    const QString trimmed = input.trimmed();
    if (trimmed.isEmpty()) {
        if (normalized)
            normalized->clear();
        return true;
    }

    const QUrl url(trimmed, QUrl::StrictMode);
    if (!url.isValid() || url.host().isEmpty()
        || (url.scheme() != QLatin1String("http") && url.scheme() != QLatin1String("https"))) {
        return setError(error, QStringLiteral("Проверка готовности: укажите полный http:// или https:// адрес"));
    }
    if (normalized)
        *normalized = trimmed;
    return true;
}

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
        return setError(error, QStringLiteral("Не указана папка хоста"));

    const QString folder = QDir::cleanPath(QDir(folderPath).absolutePath());
    return loadFromFile(QDir(folder).filePath(QStringLiteral("host.json")), out, error);
}

bool HostConfig::loadFromFile(const QString &filePath, HostConfig *out, QString *error)
{
    if (error)
        error->clear();
    if (!out)
        return setError(error, QStringLiteral("Внутренняя ошибка: конфигурация не задана"));

    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly))
        return setError(error, QStringLiteral("Не удалось открыть %1: %2").arg(filePath, file.errorString()));

    QJsonParseError parseError{};
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
        return setError(error, QStringLiteral("Некорректный JSON в %1: %2").arg(filePath, parseError.errorString()));

    const QJsonObject root = document.object();

    const QJsonValue schemaValue = root.value(QStringLiteral("schemaVersion"));
    if (!schemaValue.isUndefined()
        && (!schemaValue.isDouble() || schemaValue.toDouble() != 1.0))
        return setError(error, QStringLiteral("Неподдерживаемая версия schemaVersion в %1").arg(filePath));

    HostConfig config;
    config.folderPath = QFileInfo(filePath).absolutePath();

    config.name = root.value(QStringLiteral("name")).toString().trimmed();
    if (config.name.isEmpty()) {
        const QString folderName = QDir(config.folderPath).dirName();
        config.name = folderName.isEmpty() ? QStringLiteral("Host") : folderName;
    }

    const QJsonValue commandValue = root.value(QStringLiteral("command"));
    if (!commandValue.isString() || commandValue.toString().trimmed().isEmpty())
        return setError(error, QStringLiteral("Поле «command» обязательно и должно быть непустой строкой"));
    config.command = commandValue.toString().trimmed();

    const QJsonValue argsValue = root.value(QStringLiteral("args"));
    if (!argsValue.isUndefined()) {
        if (!argsValue.isArray())
            return setError(error, QStringLiteral("Поле «args» должно быть массивом строк"));
        const QJsonArray argsArray = argsValue.toArray();
        for (const QJsonValue &value : argsArray) {
            if (!value.isString())
                return setError(error, QStringLiteral("Поле «args» должно содержать только строки"));
            config.args.append(value.toString());
        }
    }

    const QJsonValue workDirValue = root.value(QStringLiteral("workingDirectory"));
    if (!workDirValue.isUndefined()) {
        if (!workDirValue.isString())
            return setError(error, QStringLiteral("Поле «workingDirectory» должно быть строкой"));
        config.workingDirectory = workDirValue.toString();
    }
    if (!QFileInfo(config.resolvedWorkingDirectory()).isDir())
        return setError(error, QStringLiteral("Рабочая папка не существует или не является папкой: %1")
                            .arg(config.resolvedWorkingDirectory()));

    const QJsonValue envValue = root.value(QStringLiteral("env"));
    if (!envValue.isUndefined()) {
        if (!envValue.isObject())
            return setError(error, QStringLiteral("Поле «env» должно быть объектом со строковыми значениями"));
        const QJsonObject envObject = envValue.toObject();
        for (auto it = envObject.constBegin(); it != envObject.constEnd(); ++it) {
            if (!it.value().isString())
                return setError(error, QStringLiteral("Значение переменной окружения «%1» должно быть строкой").arg(it.key()));
            config.env.insert(it.key(), it.value().toString());
        }
    }

    const QJsonValue portValue = root.value(QStringLiteral("port"));
    if (!portValue.isUndefined() && !portValue.isNull()) {
        if (!portValue.isDouble())
            return setError(error, QStringLiteral("Поле «port» должно быть числом или null"));
        const double number = portValue.toDouble();
        if (!std::isfinite(number) || std::trunc(number) != number
            || number < 1.0 || number > 65535.0)
            return setError(error, QStringLiteral("Поле «port» должно быть целым числом от 1 до 65535"));
        config.port = static_cast<int>(number);
    }

    const QJsonValue autoStartValue = root.value(QStringLiteral("autoStart"));
    if (!autoStartValue.isUndefined()) {
        if (!autoStartValue.isBool())
            return setError(error, QStringLiteral("Поле «autoStart» должно быть логическим значением (true/false)"));
        config.autoStart = autoStartValue.toBool();
    }

    const QJsonValue healthUrlValue = root.value(QStringLiteral("healthUrl"));
    if (!healthUrlValue.isUndefined() && !healthUrlValue.isNull()) {
        if (!healthUrlValue.isString())
            return setError(error, QStringLiteral("Поле «healthUrl» должно быть строкой"));
        QString normalized;
        QString urlError;
        if (!normalizeHealthUrl(healthUrlValue.toString(), &normalized, &urlError))
            return setError(error, urlError);
        config.healthUrl = normalized;
    }

    const QJsonValue stopTimeoutValue = root.value(QStringLiteral("stopTimeoutSeconds"));
    if (!stopTimeoutValue.isUndefined() && !stopTimeoutValue.isNull()) {
        if (!stopTimeoutValue.isDouble())
            return setError(error, QStringLiteral("Поле «stopTimeoutSeconds» должно быть числом"));
        const double number = stopTimeoutValue.toDouble();
        if (!std::isfinite(number) || std::trunc(number) != number
            || number < 1.0 || number > 300.0)
            return setError(error, QStringLiteral("Поле «stopTimeoutSeconds» должно быть целым числом от 1 до 300"));
        config.stopTimeoutSeconds = static_cast<int>(number);
    }

    *out = config;
    return true;
}

bool HostConfig::save(QString *error) const
{
    if (error)
        error->clear();
    if (folderPath.trimmed().isEmpty())
        return setError(error, QStringLiteral("Не указана папка хоста"));
    if (command.trimmed().isEmpty())
        return setError(error, QStringLiteral("Не задана команда запуска"));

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

    if (!healthUrl.isEmpty())
        root.insert(QStringLiteral("healthUrl"), healthUrl);
    root.insert(QStringLiteral("stopTimeoutSeconds"), stopTimeoutSeconds);

    root.insert(QStringLiteral("autoStart"), autoStart);

    QJsonObject envObject;
    for (auto it = env.constBegin(); it != env.constEnd(); ++it)
        envObject.insert(it.key(), it.value());
    root.insert(QStringLiteral("env"), envObject);

    const QString targetPath = filePath();
    QSaveFile file(targetPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
        return setError(error, QStringLiteral("Не удалось открыть %1 для записи: %2").arg(targetPath, file.errorString()));

    const QByteArray data = QJsonDocument(root).toJson(QJsonDocument::Indented);
    if (file.write(data) != data.size()) {
        file.cancelWriting();
        return setError(error, QStringLiteral("Не удалось записать %1").arg(targetPath));
    }
    if (!file.commit())
        return setError(error, QStringLiteral("Не удалось сохранить %1: %2").arg(targetPath, file.errorString()));
    return true;
}
