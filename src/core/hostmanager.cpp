#include "hostmanager.h"

#include "hostregistry.h"

#include <QSet>

HostManager::HostManager(QObject *parent)
    : QObject(parent)
{
    connect(&HostRegistry::instance(), &HostRegistry::changed,
            this, &HostManager::rebuild);
    rebuild();
}

HostManager::~HostManager()
{
    blockSignals(true);
    QObject::disconnect(&HostRegistry::instance(), nullptr, this, nullptr);
}

const HostManager::Entry *HostManager::entryForFolder(const QString &folderPath) const
{
    for (const Entry &entry : m_entries) {
        if (entry.folderPath == folderPath)
            return &entry;
    }
    return nullptr;
}

bool HostManager::addHost(const QString &folderPath, QString *error)
{
    HostConfig config;
    QString configError;
    if (!HostConfig::loadFromFolder(folderPath, &config, &configError)) {
        if (error)
            *error = configError;
        return false;
    }

    return HostRegistry::instance().addFolder(folderPath, error);
}

bool HostManager::removeHost(const QString &folderPath, QString *error)
{
    return HostRegistry::instance().removeFolder(folderPath, error);
}

bool HostManager::reloadHost(const QString &folderPath)
{
    const Entry *entry = entryForFolder(folderPath);
    if (!entry)
        return false;

    HostProcess *oldProcess = m_processes.value(entry->folderPath, nullptr);
    if (oldProcess && oldProcess->isActive())
        return false;

    if (oldProcess) {
        m_processes.remove(entry->folderPath);
        oldProcess->disconnect(this);
        oldProcess->deleteLater();
    }

    // Rebuild reads host.json again, so the new configuration comes from disk.
    rebuild();
    return true;
}

void HostManager::connectProcess(const QString &folderPath, HostProcess *process)
{
    connect(process, &HostProcess::stateChanged, this,
            [this, folderPath](HostProcess::State state) {
                emit hostStateChanged(folderPath, state);
            });
    connect(process, &HostProcess::logLine, this,
            [this, folderPath](const QString &line) {
                emit hostLogLine(folderPath, line);
            });
    connect(process, &HostProcess::errorOccurred, this,
            [this, folderPath](const QString &message) {
                emit hostError(folderPath, message);
            });
}

void HostManager::rebuild()
{
    const QStringList folders = HostRegistry::instance().folders();
    QSet<QString> wanted;
    for (const QString &folder : folders)
        wanted.insert(folder);

    for (auto it = m_processes.begin(); it != m_processes.end();) {
        if (wanted.contains(it.key())) {
            ++it;
            continue;
        }
        HostProcess *process = it.value();
        it = m_processes.erase(it);
        process->stop();
        process->deleteLater();
    }

    QList<Entry> entries;
    entries.reserve(folders.size());

    for (const QString &folder : folders) {
        Entry entry;
        entry.folderPath = folder;

        HostProcess *process = m_processes.value(folder, nullptr);
        if (!process) {
            HostConfig config;
            QString error;
            if (!HostConfig::loadFromFolder(folder, &config, &error)) {
                entry.valid = false;
                entry.error = error;
                entries.append(entry);
                continue;
            }

            process = new HostProcess(config, this);
            m_processes.insert(folder, process);
            connectProcess(folder, process);
        }

        entry.valid = true;
        entry.config = process->config();
        entry.process = process;
        entries.append(entry);
    }

    m_entries = entries;
    emit hostsChanged();
}
