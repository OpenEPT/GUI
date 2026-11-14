#include "statuslink.h"

StatusLink::StatusLink(QObject *parent)
    : QObject{parent}
{
    tcpServer       = nullptr;
    tcpServerThread = new QThread(this);
    tcpServerThread->setObjectName("OpenEPT - Status link server");
    connect(tcpServerThread, SIGNAL(started()),this,SLOT(onServerStarted()));
}

void StatusLink::startServer()
{
    tcpServerThread->start();
}

void StatusLink::stopServer()
{
    for(QTcpSocket* clientSocket : clientList)
    {
        if(clientSocket != nullptr)
        {
            clientSocket->close();
            clientSocket->deleteLater();
        }
    }
    clientList.clear();

    if(tcpServer != nullptr)
    {
        tcpServer->close();
        tcpServer->deleteLater();
        tcpServer = nullptr;
    }

    if(tcpServerThread != nullptr && tcpServerThread->isRunning())
    {
        tcpServerThread->quit();
        tcpServerThread->wait();
    }
}

void StatusLink::setPort(quint16 aPortNo)
{
    portNo = aPortNo;
}

quint16 StatusLink::getPort()
{
    return portNo;
}

void StatusLink::onServerStarted()
{
    tcpServer   = new QTcpServer();

    const bool listenOk =
            tcpServer->listen(QHostAddress::AnyIPv4, portNo);

    if(listenOk == false)
    {
        qDebug() << "Status Link Server bind failed";
        qDebug() << "Port:" << portNo;
        qDebug() << "Error:" << tcpServer->serverError();
        qDebug() << "Error string:" << tcpServer->errorString();

        return;
    }
    connect(tcpServer, SIGNAL(newConnection()), this, SLOT(onNewConnectionAdded()));

}

void StatusLink::onNewConnectionAdded()
{
    QTcpSocket* tmpSocket;
    while(tcpServer->hasPendingConnections())
    {
        tmpSocket = tcpServer->nextPendingConnection();
        clientList.append(tmpSocket);
        connect(tmpSocket, SIGNAL(readyRead()), this, SLOT(onReadPendingData()));
        emit sigNewClientConnected(QHostAddress(tmpSocket->peerAddress().toIPv4Address()).toString());
    }
}

void StatusLink::onReadPendingData()
{
    char message[STATUS_LINK_BUFFER_SIZE];
    memset(message, 0, STATUS_LINK_BUFFER_SIZE);
    QString clientIp;
    QTcpSocket *clientSocket = qobject_cast<QTcpSocket*>(sender());
    clientIp = QHostAddress(clientSocket->peerAddress().toIPv4Address()).toString();
    qint64 length;
    while((length = clientSocket->read(message, STATUS_LINK_BUFFER_SIZE)) > 0)
    {
        emit sigNewStatusMessageReceived(clientIp, QString::fromUtf8(message, (int)length));
    }
}
