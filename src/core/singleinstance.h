#ifndef SINGLEINSTANCE_H
#define SINGLEINSTANCE_H

#include <QObject>
#include <QString>

class QLocalServer;

// Guards a single running instance and forwards an activation request to it.
class SingleInstance : public QObject
{
    Q_OBJECT

public:
    enum class AcquireResult { Primary, AlreadyRunning, Error };

    explicit SingleInstance(const QString &serverName, QObject *parent = nullptr);
    ~SingleInstance() override;

    AcquireResult tryBecomePrimary();
    bool notifyExisting(int timeoutMs = 2000);
    bool takePendingActivation();

    QString errorString() const { return m_errorString; }

signals:
    void activationRequested();

private slots:
    void onNewConnection();

private:
    QString m_serverName;
    QLocalServer *m_server = nullptr;
    QString m_errorString;
    bool m_pendingActivation = false;
};

#endif // SINGLEINSTANCE_H
