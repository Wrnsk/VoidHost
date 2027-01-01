#include "core/hostconfig.h"
#include "core/hostprocess.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QProcess>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>

#include <functional>

#ifdef Q_OS_WIN
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#endif

static int failures = 0;
static QStringList warnings;

static void messageHandler(QtMsgType type, const QMessageLogContext &, const QString &message)
{
    if (type == QtWarningMsg || type == QtCriticalMsg)
        warnings.append(message);
    fprintf(stderr, "%s\n", qPrintable(message));
}

static void check(bool condition, const QString &what)
{
    if (condition) {
        qInfo().noquote() << "PASS:" << what;
    } else {
        ++failures;
        qWarning().noquote() << "FAIL:" << what;
    }
}

static bool waitFor(const std::function<bool()> &predicate, int timeoutMs = 8000)
{
    if (predicate())
        return true;

    QEventLoop loop;
    QTimer poll;
    poll.setInterval(10);
    QObject::connect(&poll, &QTimer::timeout, &loop, [&]() {
        if (predicate())
            loop.quit();
    });
    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    poll.start();
    timeout.start(timeoutMs);
    loop.exec();
    return predicate();
}

static bool processAlive(qint64 pid)
{
#ifdef Q_OS_WIN
    HANDLE handle = OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(pid));
    if (!handle)
        return false;
    const DWORD result = WaitForSingleObject(handle, 0);
    CloseHandle(handle);
    return result == WAIT_TIMEOUT;
#else
    return ::kill(static_cast<pid_t>(pid), 0) == 0;
#endif
}

static void appendLog(const QString &path, const QString &message)
{
    QFile file(path);
    if (file.open(QIODevice::Append | QIODevice::Text))
        file.write((message + QLatin1Char('\n')).toUtf8());
}

static HostConfig makeConfig(const QString &folder, const QString &command, const QStringList &args = {})
{
    HostConfig config;
    config.folderPath = folder;
    config.name = QStringLiteral("Test Host");
    config.command = command;
    config.args = args;
    return config;
}

static quint16 freeLocalPort()
{
    QTcpServer probe;
    if (!probe.listen(QHostAddress::LocalHost, 0))
        return 0;
    const quint16 port = probe.serverPort();
    probe.close();
    return port;
}

int main(int argc, char *argv[])
{
    qInstallMessageHandler(messageHandler);
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("VoidTest"));
    QCoreApplication::setApplicationName(QStringLiteral("VoidHostProcessTest"));

    const QStringList arguments = QCoreApplication::arguments();
    if (arguments.size() >= 3 && arguments.at(1) == QStringLiteral("--child")) {
        appendLog(arguments.at(2) + QStringLiteral(".log"),
                  QStringLiteral("child mode started, args=") + arguments.join(QLatin1Char('|')));
        QFile pidFile(arguments.at(2));
        const bool opened = pidFile.open(QIODevice::WriteOnly | QIODevice::Truncate);
        qint64 written = -1;
        if (opened) {
            written = pidFile.write(QByteArray::number(QCoreApplication::applicationPid()));
            pidFile.close();
        }
        appendLog(arguments.at(2) + QStringLiteral(".log"),
                  QStringLiteral("child opened=%1 written=%2 pid=%3").arg(opened).arg(written).arg(QCoreApplication::applicationPid()));
        QTimer::singleShot(600000, &app, &QCoreApplication::quit);
        return app.exec();
    }
    if (arguments.size() >= 3 && arguments.at(1) == QStringLiteral("--parent")) {
        const QString logPath = arguments.at(2) + QStringLiteral(".log");
        appendLog(logPath, QStringLiteral("parent mode started, args=") + arguments.join(QLatin1Char('|')));
        QTimer::singleShot(500, [arguments, logPath]() {
            appendLog(logPath, QStringLiteral("parent spawning child, exe=%1").arg(QCoreApplication::applicationFilePath()));
            auto *child = new QProcess;
            QObject::connect(child, &QProcess::errorOccurred, [logPath](QProcess::ProcessError error) {
                appendLog(logPath, QStringLiteral("child error=%1").arg(static_cast<int>(error)));
            });
            QObject::connect(child, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                             [logPath](int code, QProcess::ExitStatus status) {
                appendLog(logPath, QStringLiteral("child finished code=%1 status=%2").arg(code).arg(static_cast<int>(status)));
            });
            child->setProgram(QCoreApplication::applicationFilePath());
            child->setArguments({QStringLiteral("--child"), arguments.at(2)});
            child->start();
        });
        QTimer::singleShot(600000, &app, &QCoreApplication::quit);
        return app.exec();
    }
    if (arguments.size() >= 3 && arguments.at(1) == QStringLiteral("--serve")) {
        QTcpServer server;
        if (!server.listen(QHostAddress::LocalHost, static_cast<quint16>(arguments.at(2).toUShort())))
            return 2;
        QTimer::singleShot(600000, &app, &QCoreApplication::quit);
        return app.exec();
    }
    if (arguments.size() >= 3 && arguments.at(1) == QStringLiteral("--http-serve")) {
        QTcpServer server;
        if (!server.listen(QHostAddress::LocalHost, static_cast<quint16>(arguments.at(2).toUShort())))
            return 2;
        QObject::connect(&server, &QTcpServer::newConnection, &server, [&server]() {
            while (QTcpSocket *socket = server.nextPendingConnection()) {
                QObject::connect(socket, &QTcpSocket::readyRead, socket, [socket]() {
                    const QByteArray request = socket->readAll();
                    if (!request.contains("\r\n\r\n"))
                        return;
                    const QByteArray body = QByteArrayLiteral("ok");
                    socket->write("HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nContent-Length: "
                                  + QByteArray::number(body.size())
                                  + "\r\nConnection: close\r\n\r\n" + body);
                    socket->disconnectFromHost();
                });
                QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });
        QTimer::singleShot(600000, &app, &QCoreApplication::quit);
        return app.exec();
    }

    QTemporaryDir temp;
    check(temp.isValid(), QStringLiteral("temporary directory created"));

    // 1. Quick process with output; state should end as Stopped.
    {
        HostProcess process(makeConfig(temp.path(), QStringLiteral("cmd"),
                                      {QStringLiteral("/c"), QStringLiteral("echo hello")}));
        QStringList logs;
        QObject::connect(&process, &HostProcess::logLine, [&logs](const QString &line) { logs << line; });
        process.start();
        const bool ended = waitFor([&]() {
            return process.state() == HostProcess::State::Stopped
                || process.state() == HostProcess::State::Error;
        });
        check(ended, QStringLiteral("quick process finishes"));
        check(process.state() == HostProcess::State::Stopped,
              QStringLiteral("zero exit code -> Stopped"));
        check(logs.contains(QStringLiteral("hello")), QStringLiteral("stdout line captured"));
        check(process.lastError().isEmpty(), QStringLiteral("no error after clean exit"));
    }


    // 1b. Log entries carry timestamps and a stderr flag; logs can be saved to a file.
    {
        HostProcess process(makeConfig(temp.path(), QStringLiteral("cmd"),
                                      {QStringLiteral("/c"), QStringLiteral("echo out-line & echo err-line 1>&2")}));
        process.start();
        check(waitFor([&]() { return process.state() == HostProcess::State::Stopped; }),
              QStringLiteral("logging test process finishes"));
        const QList<HostLogEntry> entries = process.logEntries();
        bool timestampsValid = !entries.isEmpty();
        bool hasStdout = false;
        bool hasStderr = false;
        for (const HostLogEntry &entry : entries) {
            timestampsValid = timestampsValid && entry.timestamp.isValid();
            if (entry.text.contains(QStringLiteral("out-line")) && !entry.isStderr)
                hasStdout = true;
            if (entry.text.contains(QStringLiteral("err-line")) && entry.isStderr)
                hasStderr = true;
        }
        check(timestampsValid, QStringLiteral("every log entry has a valid timestamp"));
        check(hasStdout, QStringLiteral("stdout log is not marked as stderr"));
        check(hasStderr, QStringLiteral("stderr log is marked as stderr"));
        const QString logFile = QDir(temp.path()).filePath(QStringLiteral("saved-logs.txt"));
        QString saveError;
        check(process.saveLogs(logFile, &saveError), QStringLiteral("logs save to a text file: ") + saveError);
        QFile saved(logFile);
        const bool opened = saved.open(QIODevice::ReadOnly);
        const QByteArray savedText = opened ? saved.readAll() : QByteArray();
        check(opened && savedText.contains(QByteArrayLiteral("out-line")) && savedText.contains(QByteArrayLiteral("[stderr] err-line")),
              QStringLiteral("saved log file contains timestamped stdout and marked stderr lines"));
        check(!savedText.isEmpty() && savedText.contains(QByteArrayLiteral("] [stderr] ")),
              QStringLiteral("saved log file uses timestamp and stderr markers"));
    }

    // 2. Non-zero exit code is reported as an error.
    {
        HostProcess process(makeConfig(temp.path(), QStringLiteral("cmd"),
                                      {QStringLiteral("/c"), QStringLiteral("exit 3")}));
        process.start();
        const bool ended = waitFor([&]() { return process.state() == HostProcess::State::Error; });
        check(ended, QStringLiteral("non-zero exit -> Error state"));
        check(process.lastError().contains(QStringLiteral("3")),
              QStringLiteral("exit code is mentioned in the error"));
    }

    // 3. Failed start is reported as an error.
    {
        HostProcess process(makeConfig(temp.path(), QStringLiteral("definitely_not_a_real_program_voidhost")));
        process.start();
        const bool ended = waitFor([&]() { return process.state() == HostProcess::State::Error; });
        check(ended, QStringLiteral("unknown program -> Error state"));
        check(!process.lastError().isEmpty(), QStringLiteral("start failure has a message"));
    }

    // 4. Long-running process starts, reaches Running and stops.
    {
        HostProcess process(makeConfig(temp.path(), QStringLiteral("ping"),
                                      {QStringLiteral("-n"), QStringLiteral("60"), QStringLiteral("127.0.0.1")}));
        QStringList logs;
        QObject::connect(&process, &HostProcess::logLine, [&logs](const QString &line) { logs << line; });
        process.start();
        check(waitFor([&]() { return process.state() == HostProcess::State::Running; }),
              QStringLiteral("long-running process reaches Running"));
        check(process.pid() > 0, QStringLiteral("running process has a PID"));
        process.stop();
        check(waitFor([&]() { return !process.isActive(); }), QStringLiteral("process stops"));
        check(process.state() == HostProcess::State::Stopped,
              QStringLiteral("requested stop -> Stopped"));
        check(process.lastError().isEmpty(), QStringLiteral("no error after requested stop"));
        check(logs.contains(QStringLiteral("Остановка процесса…")),
              QStringLiteral("stop is logged"));
    }

    // 5. Port pre-check and port-ready detection.
    {
        quint16 freePort = 0;
        {
            QTcpServer probe;
            if (probe.listen(QHostAddress::LocalHost, 0)) {
                freePort = probe.serverPort();
                probe.close();
            }
        }
        check(freePort > 0, QStringLiteral("free port found"));

        HostConfig config = makeConfig(temp.path(), QCoreApplication::applicationFilePath(),
                                       {QStringLiteral("--serve"), QString::number(freePort)});
        config.port = static_cast<int>(freePort);
        HostProcess process(config);

        QTcpServer blocker;
        check(blocker.listen(QHostAddress::LocalHost, freePort), QStringLiteral("port is occupied by another process"));
        process.start();
        check(process.state() == HostProcess::State::Error,
              QStringLiteral("busy port is rejected before starting"));
        check(process.lastError().contains(QString::number(freePort)),
              QStringLiteral("busy-port error names the port"));
        check(!process.isActive(), QStringLiteral("no process was spawned for a busy port"));
        blocker.close();

        process.start();
        check(waitFor([&]() { return process.state() == HostProcess::State::Running; }, 15000),
              QStringLiteral("listening port turns Starting into Running"));
        process.stop();
        check(waitFor([&]() { return !process.isActive(); }), QStringLiteral("port host stops"));
    }

    // 5b. healthUrl uses an HTTP readiness check instead of TCP port polling.
    {
        const quint16 httpPort = freeLocalPort();
        check(httpPort > 0, QStringLiteral("free HTTP port found"));
        HostConfig config = makeConfig(temp.path(), QCoreApplication::applicationFilePath(),
                                       {QStringLiteral("--http-serve"), QString::number(httpPort)});
        config.port = static_cast<int>(httpPort);
        config.healthUrl = QStringLiteral("http://127.0.0.1:%1/health").arg(httpPort);
        HostProcess process(config);
        QStringList logs;
        QObject::connect(&process, &HostProcess::logLine,
                         [&logs](const QString &line) { logs << line; });
        process.start();
        check(waitFor([&]() { return process.state() == HostProcess::State::Running; }, 15000),
              QStringLiteral("HTTP 200 at healthUrl turns Starting into Running"));
        check(logs.contains(QStringLiteral("Проверка готовности пройдена: HTTP 200")),
              QStringLiteral("successful HTTP health check is logged"));
        process.stop();
        check(waitFor([&]() { return !process.isActive(); }, 10000),
              QStringLiteral("HTTP-health host stops"));
    }


    // 5b2. HTTP polling stops once the host has reached Running.
    {
        const quint16 healthPort = freeLocalPort();
        QTcpServer healthServer;
        check(healthServer.listen(QHostAddress::LocalHost, healthPort),
              QStringLiteral("in-process HTTP health server listens"));
        int healthRequests = 0;
        QObject::connect(&healthServer, &QTcpServer::newConnection, &healthServer, [&healthServer, &healthRequests]() {
            while (QTcpSocket *socket = healthServer.nextPendingConnection()) {
                QObject::connect(socket, &QTcpSocket::readyRead, socket, [socket, &healthRequests]() {
                    if (socket->property("answered").toBool())
                        return;
                    const QByteArray request = socket->property("request").toByteArray() + socket->readAll();
                    socket->setProperty("request", request);
                    if (!request.contains("\r\n\r\n"))
                        return;
                    socket->setProperty("answered", true);
                    ++healthRequests;
                    socket->write("HTTP/1.1 200 OK\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                    socket->disconnectFromHost();
                });
                QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });
        HostConfig config = makeConfig(temp.path(), QStringLiteral("ping"),
                                       {QStringLiteral("-n"), QStringLiteral("60"), QStringLiteral("127.0.0.1")});
        config.healthUrl = QStringLiteral("http://127.0.0.1:%1/health").arg(healthPort);
        HostProcess process(config);
        process.start();
        check(waitFor([&]() { return process.state() == HostProcess::State::Running; }, 10000),
              QStringLiteral("in-process HTTP health server brings host to Running"));
        const int requestsAtRunning = healthRequests;
        check(requestsAtRunning >= 1, QStringLiteral("health endpoint received at least one request"));
        waitFor([]() { return false; }, 1500);
        check(healthRequests == requestsAtRunning,
              QStringLiteral("HTTP health polling stops after the host reaches Running"));
        process.stop();
        check(waitFor([&]() { return !process.isActive(); }, 5000),
              QStringLiteral("host with in-process health server stops"));
    }

    // 5c2. Pre-start busy-port check still applies when healthUrl is configured.
    {
        const quint16 busyPort = freeLocalPort();
        QTcpServer blocker;
        check(blocker.listen(QHostAddress::LocalHost, busyPort), QStringLiteral("blocker holds the healthUrl port"));
        HostConfig config = makeConfig(temp.path(), QCoreApplication::applicationFilePath(),
                                       {QStringLiteral("--http-serve"), QString::number(busyPort)});
        config.port = static_cast<int>(busyPort);
        config.healthUrl = QStringLiteral("http://127.0.0.1:%1/health").arg(busyPort);
        HostProcess process(config);
        process.start();
        check(process.state() == HostProcess::State::Error,
              QStringLiteral("busy port is still rejected before starting a healthUrl host"));
        check(process.lastError().contains(QString::number(busyPort)),
              QStringLiteral("busy-port error still names the port with healthUrl"));
        check(!process.isActive(), QStringLiteral("no process is spawned when the healthUrl port is busy"));
        blocker.close();
    }

    // 5c. A TCP listener that does not answer HTTP does not satisfy healthUrl.
    {
        const quint16 rawPort = freeLocalPort();
        HostConfig config = makeConfig(temp.path(), QCoreApplication::applicationFilePath(),
                                       {QStringLiteral("--serve"), QString::number(rawPort)});
        config.healthUrl = QStringLiteral("http://127.0.0.1:%1/health").arg(rawPort);
        config.port = static_cast<int>(rawPort);
        config.stopTimeoutSeconds = 1;
        HostProcess process(config);
        process.start();
        check(waitFor([&]() { return process.state() == HostProcess::State::Starting; }, 5000),
              QStringLiteral("healthUrl host enters Starting"));
        waitFor([]() { return false; }, 3000);
        check(process.state() == HostProcess::State::Starting,
              QStringLiteral("plain TCP listener does not satisfy an HTTP healthUrl even when port is configured"));
        process.stop();
        check(waitFor([&]() { return !process.isActive(); }, 5000),
              QStringLiteral("host with unanswered healthUrl stops"));
    }

    // 5d. stopTimeoutSeconds controls the graceful shutdown grace period.
    {
        HostConfig config = makeConfig(temp.path(), QStringLiteral("ping"),
                                       {QStringLiteral("-n"), QStringLiteral("60"), QStringLiteral("127.0.0.1")});
        config.stopTimeoutSeconds = 1;
        HostProcess process(config);
        QStringList logs;
        QObject::connect(&process, &HostProcess::logLine,
                         [&logs](const QString &line) { logs << line; });
        process.start();
        check(waitFor([&]() { return process.state() == HostProcess::State::Running; }, 8000),
              QStringLiteral("host with custom stop timeout runs"));
        process.stop();
        check(waitFor([&]() { return !process.isActive(); }, 5000),
              QStringLiteral("host with custom stop timeout stops"));
        bool hasTimeoutMessage = false;
        for (const QString &line : logs) {
            if (line.contains(QStringLiteral("за 1 с"))) {
                hasTimeoutMessage = true;
                break;
            }
        }
        check(hasTimeoutMessage,
              QStringLiteral("configured one-second stop timeout is used in the log"));
    }


    // 5e. TLS healthUrl against a plain HTTP server: host stays Starting, but Stop must still work.
    {
        const quint16 httpsPort = freeLocalPort();
        HostConfig config = makeConfig(temp.path(), QCoreApplication::applicationFilePath(),
                                       {QStringLiteral("--http-serve"), QString::number(httpsPort)});
        config.healthUrl = QStringLiteral("https://127.0.0.1:%1/health").arg(httpsPort);
        config.stopTimeoutSeconds = 1;
        HostProcess process(config);
        bool activeAtStartingSignal = false;
        QObject::connect(&process, &HostProcess::stateChanged, [&](HostProcess::State state) {
            if (state == HostProcess::State::Starting)
                activeAtStartingSignal = process.isActive();
        });
        process.start();
        check(activeAtStartingSignal,
              QStringLiteral("isActive is true when Starting is announced (UI keeps Stop enabled)"));
        check(waitFor([&]() { return process.state() == HostProcess::State::Starting; }, 5000),
              QStringLiteral("HTTPS-on-HTTP healthUrl host enters Starting"));
        waitFor([]() { return false; }, 2500);
        check(process.state() == HostProcess::State::Starting,
              QStringLiteral("HTTPS healthUrl on plain HTTP stays Starting"));
        process.stop();
        check(waitFor([&]() { return !process.isActive(); }, 5000),
              QStringLiteral("host stuck in Starting with HTTPS healthUrl can be stopped"));
        check(process.state() == HostProcess::State::Stopped,
              QStringLiteral("host reaches Stopped after stopping from Starting with healthUrl"));
    }

    // 6. Restart produces a new process.
    {
        HostProcess process(makeConfig(temp.path(), QStringLiteral("ping"),
                                      {QStringLiteral("-n"), QStringLiteral("60"), QStringLiteral("127.0.0.1")}));
        process.start();
        check(waitFor([&]() { return process.state() == HostProcess::State::Running; }),
              QStringLiteral("process starts before restart"));
        const qint64 firstPid = process.pid();
        process.restart();
        check(waitFor([&]() {
            return process.state() == HostProcess::State::Running && process.pid() > 0
                && process.pid() != firstPid;
        }, 12000), QStringLiteral("restart reaches Running with a new PID"));
        process.stop();
        check(waitFor([&]() { return !process.isActive(); }), QStringLiteral("restarted host stops"));
    }

    // 7. Stopping a host kills its child process tree (Windows Job Object).
    {
        const QString pidFile = QDir(temp.path()).filePath(QStringLiteral("child.pid"));
        HostProcess process(makeConfig(temp.path(), QCoreApplication::applicationFilePath(),
                                      {QStringLiteral("--parent"), pidFile}));
        process.start();
        check(waitFor([&]() { return process.state() == HostProcess::State::Running; }),
              QStringLiteral("host with a child process reaches Running"));
        check(waitFor([&]() {
            const QFileInfo info(pidFile);
            return info.exists() && info.size() > 0;
        }, 8000), QStringLiteral("grandchild writes its PID"));
        QFile pidHandle(pidFile);
        qint64 childPid = 0;
        if (pidHandle.open(QIODevice::ReadOnly))
            childPid = pidHandle.readAll().trimmed().toLongLong();
        if (childPid <= 0) {
            QFile logFile(pidFile + QStringLiteral(".log"));
            if (logFile.open(QIODevice::ReadOnly))
                qInfo().noquote() << "TREE DEBUG:" << QString::fromUtf8(logFile.readAll());
        }
        check(childPid > 0, QStringLiteral("grandchild PID is valid"));
        check(processAlive(childPid), QStringLiteral("grandchild is alive before stop"));
        process.stop();
        check(waitFor([&]() { return !process.isActive(); }, 10000),
              QStringLiteral("host with children stops"));
        check(waitFor([&]() { return !processAlive(childPid); }, 5000),
              QStringLiteral("grandchild is killed with the host"));
    }

    const bool jobWarnings = std::any_of(warnings.cbegin(), warnings.cend(), [](const QString &w) {
        return w.contains(QStringLiteral("AssignProcessToJobObject")) || w.contains(QStringLiteral("OpenProcess failed"));
    });
    check(!jobWarnings, QStringLiteral("Windows job object assignment did not fail"));

    qInfo().noquote() << "Failures:" << failures;
    return failures;
}
