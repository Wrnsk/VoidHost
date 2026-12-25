#include "core/singleinstance.h"

#include <QCoreApplication>
#include <QDebug>
#include <QElapsedTimer>
#include <QThread>

#include <functional>

static int failures = 0;

static void check(bool condition, const QString &what)
{
    if (condition) {
        qInfo().noquote() << "PASS:" << what;
    } else {
        ++failures;
        qWarning().noquote() << "FAIL:" << what;
    }
}

static bool waitFor(const std::function<bool()> &predicate, int timeoutMs)
{
    QElapsedTimer timer;
    timer.start();
    while (!predicate()) {
        if (timer.elapsed() >= timeoutMs)
            return false;
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
        QThread::msleep(10);
    }
    return true;
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("VoidSingleInstanceTest"));
    QCoreApplication::setApplicationName(QStringLiteral("VoidHostTestSingleInstance"));

    const QString serverName = QStringLiteral("VoidHostSingleInstanceTest-%1")
                                   .arg(QCoreApplication::applicationPid());
    int activations = 0;

    {
        SingleInstance first(serverName);
        check(first.tryBecomePrimary() == SingleInstance::AcquireResult::Primary,
              QStringLiteral("first instance becomes primary: ") + first.errorString());
        QObject::connect(&first, &SingleInstance::activationRequested, &first,
                         [&activations]() { ++activations; });

        SingleInstance second(serverName);
        check(second.tryBecomePrimary() == SingleInstance::AcquireResult::AlreadyRunning,
              QStringLiteral("second instance sees an existing primary"));
        check(second.notifyExisting(),
              QStringLiteral("second instance notifies the primary: ") + second.errorString());
        check(waitFor([&activations]() { return activations >= 1; }, 2000),
              QStringLiteral("primary receives the activation request"));

        check(second.notifyExisting(), QStringLiteral("repeated notification is accepted"));
        check(waitFor([&activations]() { return activations >= 2; }, 2000),
              QStringLiteral("primary receives repeated activation requests"));
        check(first.takePendingActivation(), QStringLiteral("pending activation flag is reported"));
        check(!first.takePendingActivation(), QStringLiteral("pending activation flag is consumed once"));
    }

    SingleInstance after(serverName);
    check(after.tryBecomePrimary() == SingleInstance::AcquireResult::Primary,
          QStringLiteral("primary can be acquired again after the previous owner exits"));

    qInfo().noquote() << "Failures:" << failures;
    return failures;
}
