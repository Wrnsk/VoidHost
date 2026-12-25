#include "singleinstance.h"

#include <QLocalServer>
#include <QLocalSocket>

SingleInstance::SingleInstance(const QString &serverName, QObject *parent)
    : QObject(parent)
    , m_serverName(serverName)
{
}

SingleInstance::~SingleInstance()
{
    if (m_server)
        m_server->close();
}

SingleInstance::AcquireResult SingleInstance::tryBecomePrimary()
{
    if (m_server && m_server->isListening())
        return AcquireResult::Primary;

    m_errorString.clear();

    QLocalSocket probe;
    probe.connectToServer(m_serverName);
    if (probe.waitForConnected(200)) {
        probe.abort();
        return AcquireResult::AlreadyRunning;
    }

#ifndef Q_OS_WIN
    // A crashed instance can leave a stale local-socket file on Unix.
    QLocalServer::removeServer(m_serverName);
#endif

    m_server = new QLocalServer(this);
    if (m_server->listen(m_serverName)) {
        connect(m_server, &QLocalServer::newConnection, this, &SingleInstance::onNewConnection);
        return AcquireResult::Primary;
    }
    m_errorString = m_server->errorString();

    // Another instance may have claimed the name after our probe.
    QLocalSocket retry;
    retry.connectToServer(m_serverName);
    if (retry.waitForConnected(200)) {
        retry.abort();
        return AcquireResult::AlreadyRunning;
    }

    delete m_server;
    m_server = nullptr;
    return AcquireResult::Error;
}

bool SingleInstance::notifyExisting(int timeoutMs)
{
    QLocalSocket socket;
    socket.connectToServer(m_serverName);
    if (!socket.waitForConnected(timeoutMs)) {
        m_errorString = socket.errorString();
        return false;
    }
    socket.write(QByteArrayLiteral("activate\n"));
    socket.flush();
    return true;
}

void SingleInstance::onNewConnection()
{
    while (QLocalSocket *socket = m_server->nextPendingConnection()) {
        connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
        socket->disconnectFromServer();
        socket->deleteLater();
        m_pendingActivation = true;
        emit activationRequested();
    }
}

bool SingleInstance::takePendingActivation()
{
    const bool pending = m_pendingActivation;
    m_pendingActivation = false;
    return pending;
}
