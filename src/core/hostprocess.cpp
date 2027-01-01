#include "hostprocess.h"

#include <QDebug>
#include <QHostAddress>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcessEnvironment>
#include <QSaveFile>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>
#include <QVector>

#ifdef Q_OS_WIN
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#else
#  include <signal.h>
#  include <unistd.h>
#endif

namespace {

constexpr int kPortCheckIntervalMs = 800;
constexpr int kHealthCheckTimeoutMs = 2000;
constexpr qsizetype kMaxLogHistory = 5000;

QString decodeProcessOutput(const QByteArray &data)
{
    if (data.isEmpty())
        return {};

    const QString utf8 = QString::fromUtf8(data);
    if (!utf8.contains(QChar::ReplacementCharacter))
        return utf8;

#ifdef Q_OS_WIN
    // Console utilities (cmd, ping, ...) write in the OEM code page, not UTF-8.
    const int byteCount = static_cast<int>(data.size());
    const int length = MultiByteToWideChar(CP_OEMCP, 0, data.constData(), byteCount, nullptr, 0);
    if (length > 0) {
        QVector<wchar_t> buffer(length);
        if (MultiByteToWideChar(CP_OEMCP, 0, data.constData(), byteCount, buffer.data(), length) == length)
            return QString::fromWCharArray(buffer.constData(), length);
    }
#endif

    return QString::fromLocal8Bit(data);
}

} // namespace

HostProcess::HostProcess(const HostConfig &config, QObject *parent)
    : QObject(parent)
    , m_config(config)
    , m_process(new QProcess(this))
    , m_portTimer(new QTimer(this))
    , m_stopTimer(new QTimer(this))
    , m_portSocket(new QTcpSocket(this))
    , m_network(new QNetworkAccessManager(this))
    , m_healthTimer(new QTimer(this))
{
    m_process->setProcessChannelMode(QProcess::SeparateChannels);
    m_process->setWorkingDirectory(m_config.resolvedWorkingDirectory());

    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    for (auto it = m_config.env.constBegin(); it != m_config.env.constEnd(); ++it)
        environment.insert(it.key(), it.value());
    m_process->setProcessEnvironment(environment);

#ifdef Q_OS_WIN
    // Keep console services from opening their own console window. Their output
    // is captured through QProcess channels instead.
    m_process->setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *args) {
        args->flags |= CREATE_NO_WINDOW;
    });

    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
        info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation, &info, sizeof(info))) {
            CloseHandle(job);
            job = nullptr;
        }
    }
    m_job = job;
#else
    // Each host runs in its own process group so the whole tree can be signalled.
    m_process->setChildProcessModifier([]() { ::setpgid(0, 0); });
#endif

    connect(m_process, &QProcess::started, this, &HostProcess::onProcessStarted);
    connect(m_process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, &HostProcess::onProcessFinished);
    connect(m_process, &QProcess::errorOccurred, this, &HostProcess::onProcessError);
    connect(m_process, &QProcess::readyReadStandardOutput, this, &HostProcess::onStandardOutput);
    connect(m_process, &QProcess::readyReadStandardError, this, &HostProcess::onStandardError);

    m_portTimer->setInterval(kPortCheckIntervalMs);
    connect(m_portTimer, &QTimer::timeout, this, &HostProcess::checkPort);
    m_stopTimer->setSingleShot(true);
    connect(m_stopTimer, &QTimer::timeout, this, &HostProcess::onStopTimeout);
    connect(m_portSocket, &QTcpSocket::connected, this, &HostProcess::onPortCheckConnected);
    connect(m_portSocket, &QTcpSocket::errorOccurred, this, &HostProcess::onPortCheckFailed);
    m_healthTimer->setInterval(kPortCheckIntervalMs);
    connect(m_healthTimer, &QTimer::timeout, this, &HostProcess::checkHealth);
}

HostProcess::~HostProcess()
{
    // Receivers (the window, UI widgets) may already be partially destroyed
    // when child objects are deleted. A destructor must not notify anyone.
    blockSignals(true);
    m_process->disconnect(this);
    m_portSocket->disconnect(this);
    m_portTimer->disconnect(this);
    m_stopTimer->disconnect(this);
    m_healthTimer->disconnect(this);

    m_stopTimer->stop();
    m_portTimer->stop();
    m_portSocket->abort();
    m_healthTimer->stop();
    if (m_healthReply) {
        m_healthReply->disconnect(this);
        m_healthReply->abort();
        m_healthReply = nullptr;
    }

    if (m_process->state() != QProcess::NotRunning) {
        m_stopRequested = true;
        m_process->terminate();
        if (!m_process->waitForFinished(700)) {
            killProcessTree();
            m_process->waitForFinished(1500);
        }
    }

#ifdef Q_OS_WIN
    if (m_job) {
        if (m_jobAssigned)
            TerminateJobObject(static_cast<HANDLE>(m_job), 1);
        CloseHandle(static_cast<HANDLE>(m_job));
        m_job = nullptr;
    }
#endif
}

QString HostProcess::stateText(State state)
{
    switch (state) {
    case State::Stopped:
        return tr("Остановлен");
    case State::Starting:
        return tr("Запускается");
    case State::Running:
        return tr("Работает");
    case State::Stopping:
        return tr("Останавливается");
    case State::Error:
        return tr("Ошибка");
    }
    return QString();
}

qint64 HostProcess::pid() const
{
    if (m_process->state() == QProcess::NotRunning)
        return 0;
    return m_process->processId();
}

bool HostProcess::isActive() const
{
    // State::Starting is announced before QProcess::start() flips QProcess to
    // Starting. The UI calls isActive() from the stateChanged handler; the
    // transient false there used to leave Stop disabled while healthUrl waited.
    return m_state == State::Starting || m_state == State::Stopping
        || m_process->state() != QProcess::NotRunning;
}

void HostProcess::start()
{
    if (m_process->state() != QProcess::NotRunning)
        return;

    const QString program = m_config.resolvedProgram();
    if (program.isEmpty()) {
        fail(tr("Не задана команда запуска"));
        return;
    }

    m_stdoutBuffer.clear();
    m_stderrBuffer.clear();
    m_lastError.clear();
    m_stopRequested = false;
    m_restartRequested = false;
    stopReadinessMonitoring();
    m_stopTimer->stop();

    if (m_config.port.has_value()) {
        // Catch the most common configuration problem before spawning the process:
        // another application already listens on the declared port.
        QTcpServer probe;
        if (!probe.listen(QHostAddress::LocalHost, static_cast<quint16>(*m_config.port))) {
            fail(tr("Порт %1 уже занят другим процессом (%2)")
                     .arg(*m_config.port)
                     .arg(probe.errorString()));
            return;
        }
    }

    setState(State::Starting);
    m_process->setWorkingDirectory(m_config.resolvedWorkingDirectory());
    m_process->start(program, m_config.args);
}

void HostProcess::stop()
{
    stopProcess(false);
}

void HostProcess::restart()
{
    if (!isActive()) {
        start();
        return;
    }
    stopProcess(true);
}

void HostProcess::stopProcess(bool restartAfter)
{
    m_restartRequested = restartAfter;

    if (m_process->state() == QProcess::NotRunning) {
        if (m_restartRequested) {
            m_restartRequested = false;
            start();
        }
        return;
    }

    if (m_state == State::Stopping)
        return;

    m_stopRequested = true;
    stopReadinessMonitoring();
    setState(State::Stopping);
    appendLogLine(tr("Остановка процесса…"));

#ifdef Q_OS_WIN
    m_process->terminate();
#else
    const qint64 treePid = m_process->processId();
    if (treePid > 0)
        ::kill(-static_cast<pid_t>(treePid), SIGTERM);
    else
        m_process->terminate();
#endif

    m_stopTimer->start(m_config.stopTimeoutSeconds * 1000);
}

void HostProcess::onProcessStarted()
{
    appendLogLine(tr("Процесс запущен (PID %1)").arg(m_process->processId()));

#ifdef Q_OS_WIN
    m_jobAssigned = false;
    if (m_job) {
        const qint64 childPid = m_process->processId();
        if (childPid > 0) {
            HANDLE processHandle = OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE,
                                               static_cast<DWORD>(childPid));
            if (processHandle) {
                if (AssignProcessToJobObject(static_cast<HANDLE>(m_job), processHandle)) {
                    m_jobAssigned = true;
                } else {
                    qWarning().noquote() << "AssignProcessToJobObject failed:" << GetLastError();
                }
                CloseHandle(processHandle);
            } else {
                qWarning().noquote() << "OpenProcess failed:" << GetLastError();
            }
        }
    }
#endif

    if (m_state == State::Stopping)
        return;

    if (!m_config.healthUrl.isEmpty()) {
        setState(State::Starting);
        m_healthTimer->start();
        checkHealth();
    } else if (m_config.port.has_value()) {
        m_portCheckInFlight = false;
        setState(State::Starting);
        m_portTimer->start();
        checkPort();
    } else {
        setState(State::Running);
    }
}

void HostProcess::onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    stopReadinessMonitoring();
    m_stopTimer->stop();

    consumeOutput(m_stdoutBuffer, m_process->readAllStandardOutput(), false);
    consumeOutput(m_stderrBuffer, m_process->readAllStandardError(), true);
    flushOutput(m_stdoutBuffer, false);
    flushOutput(m_stderrBuffer, true);

    appendLogLine(tr("Процесс завершён (код возврата: %1)").arg(exitCode));

    const bool wasStopRequested = m_stopRequested;
    m_stopRequested = false;

#ifdef Q_OS_WIN
    if (m_job) {
        // Kill any leftover children even if the parent exited on its own.
        TerminateJobObject(static_cast<HANDLE>(m_job), 1);
        m_jobAssigned = false;
    }
#endif

    if (wasStopRequested) {
        m_lastError.clear();
        setState(State::Stopped);
    } else if (exitStatus == QProcess::CrashExit || exitCode != 0) {
        if (exitStatus == QProcess::CrashExit)
            fail(tr("Процесс аварийно завершился"));
        else
            fail(tr("Процесс завершился с кодом %1").arg(exitCode));
    } else {
        setState(State::Stopped);
    }

    if (m_restartRequested) {
        m_restartRequested = false;
        QTimer::singleShot(0, this, &HostProcess::start);
    }
}

void HostProcess::onProcessError(QProcess::ProcessError error)
{
    if (error != QProcess::FailedToStart)
        return;

    stopReadinessMonitoring();
    m_stopTimer->stop();
    m_stopRequested = false;
    m_restartRequested = false;
    fail(tr("Не удалось запустить процесс «%1»").arg(m_config.resolvedProgram()));
}

void HostProcess::onStandardOutput()
{
    consumeOutput(m_stdoutBuffer, m_process->readAllStandardOutput(), false);
}

void HostProcess::onStandardError()
{
    consumeOutput(m_stderrBuffer, m_process->readAllStandardError(), true);
}

void HostProcess::onPortCheckConnected()
{
    m_portCheckInFlight = false;
    m_portSocket->abort();
    if (m_state != State::Starting)
        return;
    m_portTimer->stop();
    setState(State::Running);
    if (m_config.port.has_value())
        appendLogLine(tr("Сервис отвечает на порту %1").arg(*m_config.port));
}

void HostProcess::onPortCheckFailed()
{
    m_portCheckInFlight = false;
    m_portSocket->abort();
}

void HostProcess::checkPort()
{
    if (m_state != State::Starting || !m_config.port.has_value() || m_portCheckInFlight)
        return;

    m_portSocket->abort();
    m_portCheckInFlight = true;
    m_portSocket->connectToHost(QHostAddress::LocalHost, static_cast<quint16>(*m_config.port));
}

void HostProcess::checkHealth()
{
    if (m_state != State::Starting || m_config.healthUrl.isEmpty() || m_healthReply)
        return;

    QNetworkRequest request{QUrl(m_config.healthUrl)};
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setRawHeader("Cache-Control", "no-cache");

    QNetworkReply *reply = m_network->get(request);
    m_healthReply = reply;
    QTimer::singleShot(kHealthCheckTimeoutMs, reply, [this, reply]() {
        if (m_healthReply == reply)
            reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, &HostProcess::onHealthCheckFinished);
}

void HostProcess::onHealthCheckFinished()
{
    auto *reply = qobject_cast<QNetworkReply *>(sender());
    if (!reply)
        return;
    if (reply != m_healthReply) {
        reply->deleteLater();
        return;
    }
    m_healthReply = nullptr;
    const QNetworkReply::NetworkError networkError = reply->error();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    reply->deleteLater();

    if (m_state != State::Starting)
        return;

    if (networkError == QNetworkReply::NoError && status >= 200 && status < 400) {
        m_healthTimer->stop();
        setState(State::Running);
        appendLogLine(tr("Проверка готовности пройдена: HTTP %1").arg(status));
    }
}

void HostProcess::onStopTimeout()
{
    if (m_process->state() == QProcess::NotRunning)
        return;

    appendLogLine(tr("Процесс не остановился за %1 с — завершаю принудительно")
                      .arg(m_config.stopTimeoutSeconds));
    killProcessTree();
    if (m_process->state() != QProcess::NotRunning)
        m_process->waitForFinished(1500);
}

void HostProcess::stopReadinessMonitoring()
{
    m_portTimer->stop();
    m_portSocket->abort();
    m_portCheckInFlight = false;
    m_healthTimer->stop();
    if (m_healthReply) {
        QNetworkReply *reply = m_healthReply;
        m_healthReply = nullptr;
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }
}

void HostProcess::killProcessTree()
{
#ifdef Q_OS_WIN
    if (m_job && m_jobAssigned) {
        TerminateJobObject(static_cast<HANDLE>(m_job), 1);
        return;
    }

    const qint64 childPid = m_process->processId();
    if (childPid > 0) {
        QProcess killer;
        killer.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *args) {
            args->flags |= CREATE_NO_WINDOW;
        });
        killer.start(QStringLiteral("taskkill"),
                     {QStringLiteral("/PID"), QString::number(childPid),
                      QStringLiteral("/T"), QStringLiteral("/F")});
        killer.waitForFinished(3000);
    }
    if (m_process->state() != QProcess::NotRunning)
        m_process->kill();
#else
    const qint64 treePid = m_process->processId();
    if (treePid > 0)
        ::kill(-static_cast<pid_t>(treePid), SIGKILL);
    if (m_process->state() != QProcess::NotRunning)
        m_process->kill();
#endif
}

void HostProcess::setState(State state)
{
    if (m_state == state)
        return;
    m_state = state;
    emit stateChanged(state);
}

void HostProcess::fail(const QString &message)
{
    m_lastError = message;
    appendLogLine(message);
    emit errorOccurred(message);
    if (m_state != State::Error) {
        m_state = State::Error;
        emit stateChanged(m_state);
    }
}

QStringList HostProcess::logHistory() const
{
    QStringList result;
    result.reserve(m_logEntries.size());
    for (const HostLogEntry &entry : m_logEntries)
        result.append(entry.text);
    return result;
}

bool HostProcess::saveLogs(const QString &filePath, QString *error) const
{
    if (error)
        error->clear();
    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        if (error)
            *error = tr("Не удалось открыть %1 для записи: %2").arg(filePath, file.errorString());
        return false;
    }
    QByteArray data;
    for (const HostLogEntry &entry : m_logEntries)
        data += entry.formattedText().toUtf8() + '\n';
    if (file.write(data) != data.size()) {
        file.cancelWriting();
        if (error)
            *error = tr("Не удалось записать %1").arg(filePath);
        return false;
    }
    if (!file.commit()) {
        if (error)
            *error = tr("Не удалось сохранить %1: %2").arg(filePath, file.errorString());
        return false;
    }
    return true;
}

void HostProcess::appendLogLine(const QString &line, bool isStderr)
{
    m_logEntries.append(HostLogEntry{QDateTime::currentDateTime(), line, isStderr});
    if (m_logEntries.size() > kMaxLogHistory)
        m_logEntries.removeFirst();
    emit logLine(line);
}

void HostProcess::consumeOutput(QByteArray &buffer, const QByteArray &chunk, bool isStderr)
{
    buffer.append(chunk);
    int newline = -1;
    while ((newline = buffer.indexOf('\n')) >= 0) {
        QByteArray line = buffer.left(newline);
        buffer.remove(0, newline + 1);
        if (line.endsWith('\r'))
            line.chop(1);
        appendLogLine(decodeProcessOutput(line), isStderr);
    }
}

void HostProcess::flushOutput(QByteArray &buffer, bool isStderr)
{
    if (buffer.isEmpty())
        return;
    QByteArray line = buffer;
    buffer.clear();
    if (line.endsWith('\r'))
        line.chop(1);
    appendLogLine(decodeProcessOutput(line), isStderr);
}
