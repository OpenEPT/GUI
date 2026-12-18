#include <QDataStream>
#include <QNetworkDatagram>
#include <QDebug>
#include "streamlink.h"

StreamLink::StreamLink(QObject *parent)
    : QObject{parent}
{
    port = 0;
    id  = 0;
    udpSocket = nullptr;
    packetSize = STREAM_LINK_PACKET_SIZE;
    udpThread = new QThread(this);
    this->moveToThread(udpThread);
    udpThread->setObjectName("OpenEPT - UDP Thread");
    QObject::connect(udpThread, &QThread::started, this, &StreamLink::initStreamLinkThread, Qt::QueuedConnection);
}

void StreamLink::setPort(quint16 aPort)
{
    port = aPort;
}

void StreamLink::setID(unsigned int aID)
{
    id = aID;
}

unsigned int StreamLink::getID()
{
    return id;
}

void StreamLink::enable()
{
    udpThread->start();
}

void StreamLink::disable()
{
    if(udpThread == nullptr) return;

    if(udpThread->isRunning())
    {
        QMetaObject::invokeMethod(this, "closeSocket", Qt::BlockingQueuedConnection);
        udpThread->quit();
        udpThread->wait();
    }
}

void StreamLink::closeSocket()
{
    if(udpSocket != nullptr)
    {
        udpSocket->disconnect();
        udpSocket->close();
        delete udpSocket;
        udpSocket = nullptr;
    }
}

void StreamLink::flush()
{
    udpSocket->flush();
}

void StreamLink::setPacketSize(unsigned int aPacketSize)
{
    packetSize = aPacketSize;
}

void StreamLink::initStreamLinkThread()
{
    udpSocket = new QUdpSocket();
    const bool bindOk = udpSocket->bind(QHostAddress::AnyIPv4, port);
    if(bindOk == false)
    {
        qDebug() << "StreamLink UDP bind failed";
        qDebug() << "Port:" << port;
        qDebug() << "Error:" << udpSocket->error();
        qDebug() << "Error string:" << udpSocket->errorString();
        return;
    }
    int rcvbufsize = 120000*1024*2;
    int socketDesc = udpSocket->socketDescriptor();
    int ret = 0;
    udpSocket->setReadBufferSize(rcvbufsize);
    // ret = setsockopt(socketDesc,SOL_SOCKET,SO_RCVBUF,(char*)&rcvbufsize,sizeof(rcvbufsize));
    // qDebug()<< ret ;
    connect(udpSocket, SIGNAL(readyRead()), this, SLOT(readPendingData()));
}

void StreamLink::readPendingData()
{
    unsigned int counter;
    unsigned int magic;
    while(udpSocket->hasPendingDatagrams())
    {
        QByteArray receivedData;
        QVector<short> data;
        QVector<double> data_double;

        receivedData.resize(udpSocket->pendingDatagramSize());
        QNetworkDatagram datagram = udpSocket->receiveDatagram();
        receivedData = datagram.data();

        data.resize(packetSize);
        memcpy(data.data(), receivedData.data()+8, packetSize*2);
        memcpy(&counter, receivedData.data(), 4);
        memcpy(&magic, receivedData.data()+4, 4);
        data_double.reserve(data.size());
        std::copy(data.cbegin(), data.cend(), std::back_inserter(data_double));        
        emit sigNewSamplesBufferReceived(data_double, counter, magic);
    }
}
