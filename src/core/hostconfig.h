#ifndef HOSTCONFIG_H
#define HOSTCONFIG_H

#include <QHash>
#include <QString>
#include <QStringList>

#include <optional>

struct HostConfig
{
    QString folderPath;
    QString name;
    QString command;
    QStringList args;
    QString workingDirectory;
    QHash<QString, QString> env;
    std::optional<int> port;
    QString healthUrl;
    static constexpr int DefaultStopTimeoutSeconds = 3;
    int stopTimeoutSeconds = DefaultStopTimeoutSeconds;
    bool autoStart = false;

    QString filePath() const;
    QString resolvedProgram() const;
    QString resolvedWorkingDirectory() const;

    static bool loadFromFolder(const QString &folderPath, HostConfig *out,
                               QString *error = nullptr);
    static bool loadFromFile(const QString &filePath, HostConfig *out,
                             QString *error = nullptr);
    static bool normalizeHealthUrl(const QString &input, QString *normalized,
                                   QString *error = nullptr);
    bool save(QString *error = nullptr) const;
};

#endif // HOSTCONFIG_H
