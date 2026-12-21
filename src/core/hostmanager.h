#ifndef HOSTMANAGER_H
#define HOSTMANAGER_H

#include "hostconfig.h"
#include "hostprocess.h"

#include <QHash>
#include <QList>
#include <QObject>
#include <QString>

class HostManager : public QObject
{
    Q_OBJECT

public:
    struct Entry
    {
        QString folderPath;
        bool valid = false;
        QString error;
        HostConfig config;
        HostProcess *process = nullptr;
    };

    explicit HostManager(QObject *parent = nullptr);
    ~HostManager() override;

    QList<Entry> entries() const { return m_entries; }
    const Entry *entryForFolder(const QString &folderPath) const;

    bool addHost(const QString &folderPath, QString *error = nullptr);
    bool removeHost(const QString &folderPath, QString *error = nullptr);
    bool reloadHost(const QString &folderPath);

signals:
    void hostsChanged();
    void hostStateChanged(const QString &folderPath, HostProcess::State state);
    void hostLogLine(const QString &folderPath, const QString &line);
    void hostError(const QString &folderPath, const QString &message);

private:
    void rebuild();
    void connectProcess(const QString &folderPath, HostProcess *process);

    QList<Entry> m_entries;
    QHash<QString, HostProcess *> m_processes;
};

#endif // HOSTMANAGER_H
