#ifndef HOSTREGISTRY_H
#define HOSTREGISTRY_H

#include <QObject>
#include <QString>
#include <QStringList>

class HostRegistry : public QObject
{
    Q_OBJECT

public:
    static HostRegistry &instance();

    QString filePath() const { return m_filePath; }
    QStringList folders() const { return m_folders; }

    bool addFolder(const QString &folderPath, QString *error = nullptr);
    bool removeFolder(const QString &folderPath, QString *error = nullptr);

signals:
    void changed();

private:
    HostRegistry();
    HostRegistry(const HostRegistry &) = delete;
    HostRegistry &operator=(const HostRegistry &) = delete;

    void load();
    bool save(QString *error = nullptr) const;

    static QString normalizeFolder(const QString &folderPath);
    static bool sameFolder(const QString &a, const QString &b);

    QString m_filePath;
    QStringList m_folders;
};

#endif // HOSTREGISTRY_H

