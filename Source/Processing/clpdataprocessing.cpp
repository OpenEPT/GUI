#include "Processing/clpdataprocessing.h"

#include <QNetworkDatagram>
#include <cstring>

CLPDataProcessing::CLPDataProcessing(QObject *parent)
    : QObject(parent)
{
    udpSocket               = nullptr;
    samplingPeriodMs        = 1000.0;   /* default CLP sampling period (ms) */
    runningKeyMs            = 0.0;
    cumulativeConsumptionMAh= 0.0;
    receivedPacketCounter   = 0;
    dropPacketsNo           = 0;
    lastPacketID            = 0;
    firstPacketReceived     = false;
    numberOfBuffersToCollect= 1;
    collectedBuffers        = 0;
}

CLPDataProcessing::~CLPDataProcessing()
{
    stop();
}

bool CLPDataProcessing::start(quint16 port)
{
    stop();
    udpSocket = new QUdpSocket(this);
    const bool bindOk = udpSocket->bind(QHostAddress::AnyIPv4, port);
    if(!bindOk)
    {
        delete udpSocket;
        udpSocket = nullptr;
        return false;
    }
    connect(udpSocket, SIGNAL(readyRead()), this, SLOT(onReadyRead()));
    return true;
}

void CLPDataProcessing::stop()
{
    if(udpSocket != nullptr)
    {
        udpSocket->close();
        udpSocket->deleteLater();
        udpSocket = nullptr;
    }
}

void CLPDataProcessing::setSamplingPeriod(double periodMs)
{
    if(periodMs > 0.0) samplingPeriodMs = periodMs;
}

void CLPDataProcessing::setNumberOfBuffersToCollect(int n)
{
    numberOfBuffersToCollect = (n >= 1) ? n : 1;
    collectedBuffers = 0;
    accVoltage.clear();
    accCurrent.clear();
    accKeys.clear();
    accConsumption.clear();
}

void CLPDataProcessing::reset()
{
    runningKeyMs             = 0.0;
    cumulativeConsumptionMAh = 0.0;
    receivedPacketCounter    = 0;
    dropPacketsNo            = 0;
    lastPacketID             = 0;
    firstPacketReceived      = false;
    collectedBuffers         = 0;
    accVoltage.clear();
    accCurrent.clear();
    accKeys.clear();
    accConsumption.clear();
}

void CLPDataProcessing::onReadyRead()
{
    while(udpSocket != nullptr && udpSocket->hasPendingDatagrams())
    {
        QNetworkDatagram datagram = udpSocket->receiveDatagram();
        QByteArray       data      = datagram.data();

        /* Header: counter(4) + magic(4) */
        if(data.size() < 8) continue;

        quint32 counter = 0;
        quint32 magic   = 0;
        memcpy(&counter, data.constData() + 0, 4);
        memcpy(&magic,   data.constData() + 4, 4);

        /* Only accept CLP-tagged packets */
        if((magic & 0xFFFFu) != CLP_STREAM_MAGIC) continue;

        const int payloadBytes = data.size() - 8;
        const int sampleCount   = payloadBytes / (int)(2 * sizeof(float)); /* (voltage,current) pairs */
        if(sampleCount <= 0) continue;

        /* Packet-drop statistics */
        if(firstPacketReceived)
        {
            if(counter > (lastPacketID + 1U))
            {
                dropPacketsNo += (counter - lastPacketID - 1U);
            }
        }
        else
        {
            firstPacketReceived = true;
        }
        lastPacketID = counter;
        receivedPacketCounter += 1U;

        const char* p = data.constData() + 8;
        for(int i = 0; i < sampleCount; i++)
        {
            float v = 0.0f;
            float c = 0.0f;
            memcpy(&v, p + i * 8 + 0, 4);
            memcpy(&c, p + i * 8 + 4, 4);

            accVoltage.append((double)v);
            accCurrent.append((double)c * 1000.0);  /* A -> mA (the current chart is in mA) */
            accKeys.append(runningKeyMs);           /* time axis in ms */

            /* cumulative consumption in mAh: I[A] * dt[ms] / 3600.0 */
            cumulativeConsumptionMAh += (double)c * samplingPeriodMs / 3600.0;
            accConsumption.append(cumulativeConsumptionMAh);

            runningKeyMs += samplingPeriodMs;
        }

        /* Accumulate "max number of packets" packets before one plot update. */
        collectedBuffers += 1;
        if(collectedBuffers < numberOfBuffersToCollect) continue;

        emit sigNewVoltageCurrentSamplesReceived(accVoltage, accCurrent, accKeys, accKeys);
        emit sigNewConsumptionDataReceived(accConsumption, accKeys, DATAPROCESSING_CONSUMPTION_MODE_CUMULATIVE);

        double dropRate = 0.0;
        if((receivedPacketCounter + dropPacketsNo) > 0U)
        {
            dropRate = (double)dropPacketsNo / (double)(receivedPacketCounter + dropPacketsNo) * 100.0;
        }
        emit sigSamplesBufferReceiveStatistics(dropRate, dropPacketsNo, receivedPacketCounter, lastPacketID, 0);

        collectedBuffers = 0;
        accVoltage.clear();
        accCurrent.clear();
        accKeys.clear();
        accConsumption.clear();
    }
}
