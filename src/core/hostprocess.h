#ifndef HOSTPROCESS_H
#define HOSTPROCESS_H

#include "hostconfig.h"

#include <QObject>
#include <QProcess>
#include <QStringList>

class QTcpSocket;
class QTimer;
class QNetworkAccessManager;
class QNetworkReply;

class HostProcess : public QObject
{
    Q_OBJECT

public:
    enum class State { Stopped, Starting, Running, Stopping, Error };
    Q_ENUM(State)

    explicit HostProcess(const HostConfig &config, QObject *parent = nullptr);
    ~HostProcess() override;

    const HostConfig &config() const { return m_config; }
    State state() const { return m_state; }
    QString lastError() const { return m_lastError; }
    qint64 pid() const;
    bool isActive() const;
    QStringList logHistory() const { return m_logHistory; }

    static QString stateText(State state);

public slots:
    void start();
    void stop();
    void restart();

signals:
    void stateChanged(HostProcess::State state);
    void logLine(const QString &line);
    void errorOccurred(const QString &message);

private slots:
    void onProcessStarted();
    void onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus);
    void onProcessError(QProcess::ProcessError error);
    void onStandardOutput();
    void onStandardError();
    void onPortCheckConnected();
    void onPortCheckFailed();
    void checkHealth();
    void onHealthCheckFinished();
    void onStopTimeout();

private:
    void stopProcess(bool restartAfter);
    void setState(State state);
    void fail(const QString &message);
    void appendLogLine(const QString &line);
    void consumeOutput(QByteArray &buffer, const QByteArray &chunk);
    void flushOutput(QByteArray &buffer);
    void stopReadinessMonitoring();
    void checkPort();
    void killProcessTree();

    HostConfig m_config;
    QProcess *m_process = nullptr;
    State m_state = State::Stopped;
    QString m_lastError;
    QStringList m_logHistory;
    QByteArray m_stdoutBuffer;
    QByteArray m_stderrBuffer;
    QTimer *m_portTimer = nullptr;
    QTimer *m_stopTimer = nullptr;
    QTcpSocket *m_portSocket = nullptr;
    QNetworkAccessManager *m_network = nullptr;
    QTimer *m_healthTimer = nullptr;
    QNetworkReply *m_healthReply = nullptr;
    bool m_portCheckInFlight = false;
    bool m_stopRequested = false;
    bool m_restartRequested = false;
#ifdef Q_OS_WIN
    void *m_job = nullptr;
    bool m_jobAssigned = false;
#endif
};

#endif // HOSTPROCESS_H
