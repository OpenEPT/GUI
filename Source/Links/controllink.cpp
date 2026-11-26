#include "controllink.h"
#include "seriallink.h"
#include <QtGlobal>
#include <QHostAddress>
#include <QTimer>

#ifdef Q_OS_WIN
#include "Ws2tcpip.h"
#include "WinSock2.h"
#elif defined(Q_OS_LINUX)
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/tcp.h>
#include <netinet/in.h>
#include <unistd.h>
#endif

ControlLink::ControlLink(QObject *parent)
    : QObject{parent}
{
    tcpSocket       =   new QTcpSocket(this);
    tcpSocket->setSocketOption(QAbstractSocket::KeepAliveOption, 1);
    serialLink      =   nullptr;
    transport       =   CONTROL_LINK_TRANSPORT_TCP;
    protocol        =   CONTROL_LINK_PROTOCOL_EPP;
    ipAddress       =   "0.0.0.0";
    serialPortName  =   "";
    portNumber      =   0;
    linkStatus      =   CONTROL_LINK_STATUS_DISABLED;
    reconnectTimer  = new QTimer(this);
    connect(reconnectTimer, SIGNAL(timeout()), this, SLOT(reconnect()));

    missedHeartbeats = 0;
    commandBusy      = false;
    heartbeatEnabled = true;
    heartbeatPeriodMs = CONTROL_LINK_HEARTBEAT_PERIOD;
    heartbeatTimer   = new QTimer(this);
    connect(heartbeatTimer, SIGNAL(timeout()), this, SLOT(onHeartbeat()));

}

ControlLink::~ControlLink()
{
    if(transport == CONTROL_LINK_TRANSPORT_SERIAL)
    {
        if(serialLink != nullptr) { serialLink->close(); delete serialLink; serialLink = nullptr; }
    }
    else if(linkStatus == CONTROL_LINK_STATUS_ESTABLISHED)
    {
        tcpSocket->disconnect();
    }
}

control_link_status_t   ControlLink::establishLink(QString aIpAddress, QString aPortNumber)
{
    QHostAddress    hostAddress(aIpAddress);
    qint16          hostPort = aPortNumber.toUShort();
    linkStatus = CONTROL_LINK_STATUS_DISABLED;
    ipAddress = aIpAddress;
    portNumber = hostPort;
    connect(tcpSocket, SIGNAL(disconnected()), this, SLOT(onDisconnected()));
    connect(tcpSocket, SIGNAL(connected()), this, SLOT(onReconnected()));
    tcpSocket->connectToHost(hostAddress, hostPort);
    if(tcpSocket->waitForConnected(1000))
    {
        setSocketKeepAlive();
    }
    return linkStatus;
}

control_link_status_t   ControlLink::establishSerialLink(QString aPortName, qint32 aBaudRate)
{
    transport       = CONTROL_LINK_TRANSPORT_SERIAL;
    linkStatus      = CONTROL_LINK_STATUS_DISABLED;
    serialPortName  = aPortName;
    ipAddress       = aPortName;   /* reuse for display (getDeviceIP_Addr) */

    if(serialLink == nullptr)
    {
        serialLink = new SerialLink(this);
        connect(serialLink, &SerialLink::sigAsyncMessage, this, &ControlLink::sigAsyncMessage);
        connect(serialLink, &SerialLink::sigDisconnected, this, &ControlLink::onSerialDisconnected);
    }

    if(!serialLink->open(aPortName, aBaudRate))
    {
        linkStatus = CONTROL_LINK_STATUS_DISABLED;
        return linkStatus;
    }

    linkStatus = CONTROL_LINK_STATUS_ESTABLISHED;

    /* Mirror TCP timing: deliver sigConnected through the event loop, after the
     * caller has assigned this link to the Device and connected the signal. */
    QTimer::singleShot(0, this, [this](){ emit sigConnected(); });

    return linkStatus;
}

void ControlLink::onSerialDisconnected()
{
    linkStatus = CONTROL_LINK_STATUS_DISABLED;
    emit sigDisconnected();
}

bool ControlLink::transferBdWrite(const QByteArray& data, int timeout)
{
    if(transport != CONTROL_LINK_TRANSPORT_SERIAL || serialLink == nullptr) return false;
    return serialLink->transferBdWrite(data, timeout);
}

bool ControlLink::transferBdRead(QByteArray* out, int timeout)
{
    if(transport != CONTROL_LINK_TRANSPORT_SERIAL || serialLink == nullptr) return false;
    return serialLink->transferBdRead(out, timeout);
}

bool ControlLink::prvReadResponse(QString* response, int timeout)
{
    QByteArray receivedData;

    while(true)
    {
        if(!tcpSocket->waitForReadyRead(timeout))
        {
            *response = "Unable to read data";
            return false;
        }

        receivedData += tcpSocket->readAll();

        /* ===== MIN HEADER SIZE ===== */
        if(receivedData.size() < 4)
            continue;

        if(receivedData[0] != 'O' || receivedData[1] != 'K' || receivedData[2] != ' ')
        {
            *response = "ERROR";
            return false;
        }

        char format = receivedData[3];

        /* ===== HEX / TEXT MODE ===== */
        if(format == 'H')
        {
            int endIndex = receivedData.indexOf("\r\n");
            if(endIndex == -1)
                continue;

            QByteArray payload = receivedData.mid(4, endIndex - 4);
            *response = QString::fromUtf8(payload);
            return true;
        }

        /* ===== BINARY MODE ===== */
        else if(format == 'B')
        {
            /* need at least header + size */
            if(receivedData.size() < 6)
                continue;

            uint16_t payloadSize = ((uint8_t)receivedData[4] << 8) | (uint8_t)receivedData[5];

            int totalSize = 4 + 2 + payloadSize + 2; // OK B + size + payload + CRLF

            if(receivedData.size() < totalSize)
                continue;

            QByteArray payload = receivedData.mid(6, payloadSize);

            *response = payload.toHex().toUpper();
            return true;
        }

        else
        {
            *response = "Unknown format";
            return false;
        }
    }
}


void ControlLink::reconnect()
{
    if(transport == CONTROL_LINK_TRANSPORT_SERIAL) return;   /* serial auto-reconnect is Phase 2 */
    if(tcpSocket->state() == QAbstractSocket::ConnectedState) return;
    if(tcpSocket->state() != QAbstractSocket::UnconnectedState)
        tcpSocket->abort();
    tcpSocket->connectToHost(ipAddress, portNumber);
    tcpSocket->waitForConnected(100);
}

bool                    ControlLink::getDeviceName(QString *deviceName)
{
    QString response;
    if(!executeCommand(QString("device hello"), &response, CONTROL_LINK_COMMAND_TIMEOUT)) return false;
    *deviceName = response;
    return true;
}

void ControlLink::setProtocol(control_link_protocol_t aProtocol)
{
    protocol = aProtocol;
}
bool ControlLink::executeCommand(QString command, QString* response, int timeout)
{
    if(response == nullptr)
        return false;

    response->clear();

    if(linkStatus != CONTROL_LINK_STATUS_ESTABLISHED)
    {
        *response = "Control link not established";
        return false;
    }

    /* ===== SERIAL (Charger): delegated to the threaded SerialLink ===== */
    if(transport == CONTROL_LINK_TRANSPORT_SERIAL)
    {
        if(serialLink == nullptr) { *response = "Control link not established"; return false; }
        return serialLink->executeCommand(command, response, timeout);
    }

    /* ===== TCP command framing ===== */
    QByteArray packet;

    if(protocol == CONTROL_LINK_PROTOCOL_CLP)
    {
        /* CLP: plain-text command terminated by CRLF. The ESP bridge wraps it
         * as "\r\n-c:<command>\r\n" toward the STM; no 0xA5 header here. */
        packet.append(command.toUtf8());
        packet.append("\r\n");
    }
    else
    {
        /* EPP: binary "0xA5 0xA5 H" header + command. */
        packet.append((char)0xA5);
        packet.append((char)0xA5);
        packet.append('H');
        packet.append(command.toUtf8());
    }

    bool prevBusy = commandBusy;
    commandBusy = true;

    tcpSocket->flush();
    tcpSocket->write(packet);
    tcpSocket->waitForBytesWritten(timeout);

    bool ok = prvReadResponse(response, timeout);

    commandBusy = prevBusy;
    if(ok && !prevBusy && linkStatus == CONTROL_LINK_STATUS_ESTABLISHED)
    {
        missedHeartbeats = 0;
        if(heartbeatEnabled) heartbeatTimer->start(heartbeatPeriodMs);
    }
    return ok;
}

bool ControlLink::executeCommand(QByteArray request, QString* response, int timeout)
{
    if(response == nullptr)
        return false;

    response->clear();

    if(linkStatus != CONTROL_LINK_STATUS_ESTABLISHED)
    {
        *response = "Control link not established";
        return false;
    }

    /* Binary (0xA5 'B') framing is EPP/TCP-only. The serial charger uses a
     * text BD protocol which is a Phase-2 item. */
    if(transport == CONTROL_LINK_TRANSPORT_SERIAL)
    {
        *response = "Binary commands not supported over serial";
        return false;
    }

    QByteArray packet;

    /* HEADER */
    packet.append((char)0xA5);
    packet.append((char)0xA5);
    packet.append('B');

    /* LENGTH (uint16_t, big endian) */
    uint16_t len = request.size();
    packet.append((char)(len & 0xFF));
    packet.append((char)((len >> 8) & 0xFF));

    /* PAYLOAD */
    packet.append(request);

    bool prevBusy = commandBusy;
    commandBusy = true;

    tcpSocket->flush();

    if(tcpSocket->write(packet) == -1)
    {
        commandBusy = prevBusy;
        *response = "Write failed";
        return false;
    }

    if(!tcpSocket->waitForBytesWritten(timeout))
    {
        commandBusy = prevBusy;
        *response = "Write timeout";
        return false;
    }

    bool ok = prvReadResponse(response, timeout);

    commandBusy = prevBusy;
    if(ok && !prevBusy && linkStatus == CONTROL_LINK_STATUS_ESTABLISHED)
    {
        missedHeartbeats = 0;
        if(heartbeatEnabled) heartbeatTimer->start(heartbeatPeriodMs);
    }
    return ok;
}

QString ControlLink::getDeviceIP_Addr()
{
    return ipAddress;
}

quint16 ControlLink::getDeviceIP_Port()
{
    return portNumber;
}
bool   ControlLink::sendConnectionClose(int timeout)
{
    if(transport != CONTROL_LINK_TRANSPORT_TCP) return false;
    if(tcpSocket == nullptr) return false;
    if(tcpSocket->state() != QAbstractSocket::ConnectedState) return false;
    QString response;
    return executeCommand(QString("device connection close"), &response, timeout);
}
bool   ControlLink::setSocketKeepAlive()
{
    char enableKeepAlive = 1;
    qintptr sd = tcpSocket->socketDescriptor();
    int response;
#ifdef Q_OS_WIN
     response = setsockopt(sd, SOL_SOCKET, SO_KEEPALIVE, &enableKeepAlive, sizeof(enableKeepAlive));
     if(response != 0) return false;

     int maxIdle = 1; /* seconds */
     response = setsockopt(sd, IPPROTO_TCP, TCP_KEEPIDLE, (const char*)&maxIdle, 4);
     if(response != 0) return false;

     int count = 1;  // send up to 2 keepalive packets out, then disconnect if no response
     response = setsockopt(sd, IPPROTO_TCP , TCP_KEEPCNT, (const char*)&count, 4);
     if(response != 0) return false;

     int interval = 2;   // send a keepalive packet out every 2 seconds (after the 5 second idle period)
     response = setsockopt(sd, IPPROTO_TCP, TCP_KEEPINTVL, (const char*)&interval, 4);
     if(response != 0) return false;
#elif defined(Q_OS_LINUX)
    if (setsockopt(sd, SOL_SOCKET, SO_KEEPALIVE, &enableKeepAlive, sizeof(enableKeepAlive)) < 0)
        return false;

    int maxIdle = 1;  // Seconds before starting to send keepalive probes
    if (setsockopt(sd, IPPROTO_TCP, TCP_KEEPIDLE, &maxIdle, sizeof(maxIdle)) < 0)
        return false;

    int count = 1;  // Number of keepalive probes before considering the connection dead
    if (setsockopt(sd, IPPROTO_TCP, TCP_KEEPCNT, &count, sizeof(count)) < 0)
        return false;

    int interval = 2;  // Interval between individual keepalive probes
    if (setsockopt(sd, IPPROTO_TCP, TCP_KEEPINTVL, &interval, sizeof(interval)) < 0)
        return false;

#ifdef TCP_USER_TIMEOUT
    int userTimeout = 5000;
    if (setsockopt(sd, IPPROTO_TCP, TCP_USER_TIMEOUT, &userTimeout, sizeof(userTimeout)) < 0)
        return false;
#endif
#endif

    return true;
}
void ControlLink::onDisconnected()
{
    heartbeatTimer->stop();
    missedHeartbeats = 0;
    linkStatus = CONTROL_LINK_STATUS_DISABLED;
    emit sigDisconnected();
    linkStatus = CONTROL_LINK_STATUS_RECONNECTING;
    reconnectTimer->start(CONTROL_LINK_RECONNECT_PERIOD);
}

void ControlLink::onReconnected()
{
    if(linkStatus == CONTROL_LINK_STATUS_RECONNECTING)
    {
        reconnectTimer->stop();
    }
    linkStatus = CONTROL_LINK_STATUS_ESTABLISHED;
    setSocketKeepAlive();
    missedHeartbeats = 0;
    if(heartbeatEnabled) heartbeatTimer->start(heartbeatPeriodMs);
    emit sigConnected();

}

void ControlLink::setHeartbeatEnabled(bool enabled)
{
    heartbeatEnabled = enabled;
    if(heartbeatTimer == nullptr) return;
    if(enabled)
    {
        if(linkStatus == CONTROL_LINK_STATUS_ESTABLISHED) heartbeatTimer->start(heartbeatPeriodMs);
    }
    else
    {
        heartbeatTimer->stop();
    }
}

void ControlLink::setHeartbeatPeriod(int periodMs)
{
    if(periodMs <= 0) return;
    heartbeatPeriodMs = periodMs;
    if(heartbeatTimer != nullptr && heartbeatTimer->isActive()) heartbeatTimer->start(heartbeatPeriodMs);
}

void ControlLink::onHeartbeat()
{
    if(!heartbeatEnabled) return;
    if(transport != CONTROL_LINK_TRANSPORT_TCP) return;
    if(linkStatus != CONTROL_LINK_STATUS_ESTABLISHED) return;

    /* A real command is in flight: the link is proven alive, skip this tick. */
    if(commandBusy)
    {
        missedHeartbeats = 0;
        return;
    }

    /* Both EPP and CLP use "device ping" as the keep-alive command. */
    QString heartbeatCmd = QString("device ping");

    QString response;
    if(executeCommand(heartbeatCmd, &response, CONTROL_LINK_HEARTBEAT_TIMEOUT))
    {
        missedHeartbeats = 0;
        return;
    }

    missedHeartbeats += 1;
    if(missedHeartbeats >= CONTROL_LINK_HEARTBEAT_MAX_MISS)
    {
        missedHeartbeats = 0;
        heartbeatTimer->stop();
        tcpSocket->abort();
    }
}
