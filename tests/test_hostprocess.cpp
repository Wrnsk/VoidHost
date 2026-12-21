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
