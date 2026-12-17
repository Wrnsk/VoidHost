#include "hostregistry.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QSaveFile>
#include <QStandardPaths>

#include <utility>

namespace {

constexpr int kRegistrySchemaVersion = 1;

} // namespace

HostRegistry &HostRegistry::instance()
{
    static HostRegistry registry;
    return registry;
}

HostRegistry::HostRegistry()
    : m_filePath(QDir(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation))
                     .filePath(QStringLiteral("hosts.json")))
{
    QDir().mkpath(QFileInfo(m_filePath).absolutePath());
    load();
}

QString HostRegistry::normalizeFolder(const QString &folderPath)
{
    const QString trimmed = folderPath.trimmed();
    if (trimmed.isEmpty())
        return {};
    return QDir::cleanPath(QFileInfo(trimmed).absoluteFilePath());
}

bool HostRegistry::sameFolder(const QString &a, const QString &b)
{
#ifdef Q_OS_WIN
    return QString::compare(a, b, Qt::CaseInsensitive) == 0;
#else
    return a == b;
#endif
}

void HostRegistry::load()
{
    m_folders.clear();

    QFile file(m_filePath);
    if (!file.exists())
        return;
    if (!file.open(QIODevice::ReadOnly)) {
        qWarning().noquote() << "Cannot open host registry:" << m_filePath << ":" << file.errorString();
        return;
    }

    QJsonParseError parseError{};
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        qWarning().noquote() << "Invalid host registry:" << m_filePath << ":" << parseError.errorString();
        return;
    }

    const QJsonObject root = document.object();
    const QJsonValue schemaValue = root.value(QStringLiteral("schemaVersion"));
    if (!schemaValue.isUndefined()
        && (!schemaValue.isDouble() || schemaValue.toDouble() != kRegistrySchemaVersion)) {
        qWarning().noquote() << "Unsupported host registry schemaVersion:" << m_filePath;
        return;
    }

    const QJsonValue hostsValue = root.value(QStringLiteral("hosts"));
    if (!hostsValue.isUndefined() && !hostsValue.isArray()) {
        qWarning().noquote() << "Invalid 'hosts' field in host registry:" << m_filePath;
        return;
    }

    const QJsonArray hosts = hostsValue.toArray();
    for (const QJsonValue &value : hosts) {
        if (!value.isString()) {
            qWarning().noquote() << "Skipping non-string entry in host registry:" << m_filePath;
            continue;
        }

        const QString folder = normalizeFolder(value.toString());
        if (folder.isEmpty())
            continue;

        bool duplicate = false;
        for (const QString &existing : std::as_const(m_folders)) {
            if (sameFolder(existing, folder)) {
                duplicate = true;
                break;
            }
        }
        if (!duplicate)
            m_folders.append(folder);
    }
}

bool HostRegistry::save(QString *error) const
{
    if (error)
        error->clear();

    QJsonObject root;
    root.insert(QStringLiteral("schemaVersion"), kRegistrySchemaVersion);
    QJsonArray hosts;
    for (const QString &folder : m_folders)
        hosts.append(folder);
    root.insert(QStringLiteral("hosts"), hosts);

    QSaveFile file(m_filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        if (error)
            *error = QStringLiteral("Не удалось открыть %1 для записи: %2").arg(m_filePath, file.errorString());
        return false;
    }

    const QByteArray data = QJsonDocument(root).toJson(QJsonDocument::Indented);
    if (file.write(data) != data.size()) {
        file.cancelWriting();
        if (error)
            *error = QStringLiteral("Не удалось записать %1").arg(m_filePath);
        return false;
    }
    if (!file.commit()) {
        if (error)
            *error = QStringLiteral("Не удалось сохранить %1: %2").arg(m_filePath, file.errorString());
        return false;
    }
    return true;
}

bool HostRegistry::addFolder(const QString &folderPath, QString *error)
{
    if (error)
        error->clear();

    const QString folder = normalizeFolder(folderPath);
    if (folder.isEmpty()) {
        if (error)
            *error = QStringLiteral("Не указана папка хоста");
        return false;
    }

    for (const QString &existing : std::as_const(m_folders)) {
        if (sameFolder(existing, folder)) {
            if (error)
                *error = QStringLiteral("Эта папка хоста уже добавлена в список");
            return false;
        }
    }

    m_folders.append(folder);
    if (!save(error)) {
        m_folders.removeLast();
        return false;
    }

    emit changed();
    return true;
}

bool HostRegistry::removeFolder(const QString &folderPath, QString *error)
{
    if (error)
        error->clear();

    const QString folder = normalizeFolder(folderPath);
    int index = -1;
    for (qsizetype i = 0; i < m_folders.size(); ++i) {
        if (sameFolder(m_folders.at(i), folder)) {
            index = static_cast<int>(i);
            break;
        }
    }

    if (index < 0) {
        if (error)
            *error = QStringLiteral("Эта папка хоста не найдена в списке");
        return false;
    }

    const QString removed = m_folders.takeAt(index);
    if (!save(error)) {
        m_folders.insert(index, removed);
        return false;
    }

    emit changed();
    return true;
}
