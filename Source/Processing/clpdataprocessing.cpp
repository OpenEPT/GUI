#include "Processing/clpdataprocessing.h"

#include <QNetworkDatagram>

CLPDataProcessing::CLPDataProcessing(QObject *parent)
    : QObject(parent)
{
    rawSocket               = nullptr;
    batteryStateSocket      = nullptr;
    samplingPeriodMs        = 1000.0;   /* default CLP sampling period (ms) */
    numberOfBuffersToCollect= 1;
    reset();
}

CLPDataProcessing::~CLPDataProcessing()
{
    stop();
}

bool CLPDataProcessing::start(quint16 rawPort, quint16 batteryStatePort)
{
    stop();
    rawSocket          = new QUdpSocket(this);
    batteryStateSocket = new QUdpSocket(this);
    connect(rawSocket,          SIGNAL(readyRead()), this, SLOT(onRawReadyRead()));
    connect(batteryStateSocket, SIGNAL(readyRead()), this, SLOT(onBatteryStateReadyRead()));

    if(!rawSocket->bind(QHostAddress::AnyIPv4, rawPort) ||
       !batteryStateSocket->bind(QHostAddress::AnyIPv4, batteryStatePort))
    {
        stop();
        return false;
    }
    return true;
}

void CLPDataProcessing::stop()
{
    if(rawSocket != nullptr)
    {
        rawSocket->close();
        rawSocket->deleteLater();
        rawSocket = nullptr;
    }
    if(batteryStateSocket != nullptr)
    {
        batteryStateSocket->close();
        batteryStateSocket->deleteLater();
        batteryStateSocket = nullptr;
    }
}

void CLPDataProcessing::setSamplingPeriod(double periodMs)
{
    if(periodMs <= 0.0) return;

    if(hasOrigin && acquiring)
    {
        /* Changed while streaming: re-base at the last index with the old period, so earlier keys stay valid */
        originKeyMs = keyOf(lastIndex);
        originIndex = lastIndex;
    }
    else if(hasOrigin && !rebasePending)
    {
        /* Changed while paused: the board kept sampling at the old period, so the index gap on resume mixes
         * both periods. The first packet after resume is placed at this key plus the pause's length. */
        rebaseKeyMs   = keyOf(lastIndex);
        rebasePending = true;
    }
    samplingPeriodMs = periodMs;
}

void CLPDataProcessing::setNumberOfBuffersToCollect(int n)
{
    numberOfBuffersToCollect = (n >= 1) ? n : 1;
    clearRaw();
    clearBatteryState();
}

void CLPDataProcessing::reset()
{
    /* Called on create and on Stop. What Stop flushed must not open the next timeline. */
    acquiring = false;
    drain(rawSocket);
    drain(batteryStateSocket);

    hasOrigin   = false;
    originIndex = 0;
    originKeyMs = 0.0;
    lastIndex   = 0;
    rebasePending = false;
    rebaseKeyMs   = 0.0;
    for(int ch = 0; ch < CLP_STREAM_CHANNEL_COUNT; ch++)
    {
        expectValid[ch]   = false;
        expectedIndex[ch] = 0;
    }
    statistics = clp_stream_statistics_t();

    /* TRANSITION ONLY */
    legacyValid     = false;
    legacyCounter   = 0;
    legacyNextIndex = 0;

    cumulativeConsumptionMAh = 0.0;
    clearRaw();
    clearBatteryState();
}

void CLPDataProcessing::acquisitionStarted()
{
    /* Both sessions started. After a pause expectValid[] is false, so the index jump isn't counted as loss. */
    acquiring = true;
}

void CLPDataProcessing::acquisitionPaused()
{
    /* Both sessions stopped; the board sends its flushed packets before each OK. */
    readPending(rawSocket,          CLP_STREAM_CHANNEL_RAW);
    readPending(batteryStateSocket, CLP_STREAM_CHANNEL_BATTERY_STATE);
    if(!accKeys.isEmpty())      emitRaw();
    if(!accStateKeys.isEmpty()) emitBatteryState();

    acquiring = false;
    for(int ch = 0; ch < CLP_STREAM_CHANNEL_COUNT; ch++)
    {
        expectValid[ch] = false;
    }
    legacyValid = false;    /* TRANSITION ONLY */
    pauseTimer.start();
}

void CLPDataProcessing::onRawReadyRead()
{
    readPending(rawSocket, CLP_STREAM_CHANNEL_RAW);
}

void CLPDataProcessing::onBatteryStateReadyRead()
{
    readPending(batteryStateSocket, CLP_STREAM_CHANNEL_BATTERY_STATE);
}

void CLPDataProcessing::drain(QUdpSocket* socket)
{
    while(socket != nullptr && socket->hasPendingDatagrams())
    {
        socket->receiveDatagram();
    }
}

void CLPDataProcessing::readPending(QUdpSocket* socket, clp_stream_channel_t channel)
{
    if(socket == nullptr) return;

    while(socket->hasPendingDatagrams())
    {
        QNetworkDatagram datagram = socket->receiveDatagram();
        if(!acquiring) continue;    /* gate closed: drop it */
        processDatagram(datagram.data(), channel);
    }

    /* Even a stream of rejected packets shows */
    if(acquiring) emit sigStreamStatistics(statistics);
}

void CLPDataProcessing::processDatagram(const QByteArray& datagram, clp_stream_channel_t channel)
{
    clp_stream_packet_t packet;
    clp_stream_parse_status_t status = CLPStreamPacket::parse(datagram, &packet);
    if(status != CLP_STREAM_PARSE_OK)
    {
        statistics.rejectedPackets[status]++;
        return;
    }

    if(packet.channel != channel)
    {
        statistics.wrongPortPackets++;
        return;
    }

    /* TRANSITION ONLY: place today's packet right after the previous one (its counter numbers packets) */
    if(packet.legacy)
    {
        statistics.legacyPackets++;
        quint32 counter = packet.index;
        if(legacyValid)
        {
            qint32 g = (qint32)(counter - legacyCounter - 1u);
            if(g < 0)
            {
                statistics.latePackets++;
                return;
            }
            packet.index = legacyNextIndex + (quint32)g * packet.recCount;
        }
        else
        {
            packet.index = hasOrigin ? lastIndex + 1u : 0u;
        }
        legacyCounter   = counter;
        legacyNextIndex = packet.index + packet.recCount;
        legacyValid     = true;
    }

    if(!trackIndex(packet)) return;

    if(packet.channel == CLP_STREAM_CHANNEL_RAW)
    {
        decodeRaw(packet);
    }
    else
    {
        decodeBatteryState(packet);
    }
}

bool CLPDataProcessing::trackIndex(const clp_stream_packet_t& packet)
{
    const int     ch        = packet.channel;
    const quint32 lastOfPkt = packet.index + (quint32)(packet.recCount - 1) * packet.indexStep;

    /* First packet after a reset: it starts the timeline */
    if(!hasOrigin)
    {
        hasOrigin   = true;
        originIndex = packet.index;
        originKeyMs = 0.0;
        lastIndex   = lastOfPkt;
    }

    /* First packet after a pause in which the period changed */
    if(rebasePending)
    {
        rebasePending = false;
        originIndex   = packet.index;
        originKeyMs   = rebaseKeyMs + (pauseTimer.isValid() ? (double)pauseTimer.elapsed() : 0.0);
        lastIndex     = lastOfPkt;
    }

    if(expectValid[ch])
    {
        qint32 d = (qint32)(packet.index - expectedIndex[ch]);     /* u32 difference: wrap-safe */
        if(d < 0)
        {
            statistics.latePackets++;   /* the keys only grow */
            return false;
        }
        if(d > 0)
        {
            statistics.lostRecords[ch] += (unsigned int)d / packet.indexStep;
        }
    }
    expectedIndex[ch] = packet.index + (quint32)packet.recCount * packet.indexStep;
    expectValid[ch]   = true;

    if((qint32)(lastOfPkt - lastIndex) > 0) lastIndex = lastOfPkt;

    statistics.receivedPackets[ch]++;
    statistics.receivedRecords[ch] += packet.recCount;
    return true;
}

double CLPDataProcessing::keyOf(quint32 index) const
{
    /* A battery-state record that arrives before the first raw packet may get a few ms below 0 */
    return originKeyMs + (double)(qint32)(index - originIndex) * samplingPeriodMs;
}

void CLPDataProcessing::decodeRaw(const clp_stream_packet_t& packet)
{
    for(int k = 0; k < packet.recCount; k++)
    {
        clp_stream_raw_record_t r = CLPStreamPacket::rawRecord(packet, k);
        double key = keyOf(packet.index + (quint32)k * packet.indexStep);

        accVoltage.append((double)r.voltage);
        accCurrent.append((double)r.current * 1000.0);     /* A -> mA (the current chart is in mA) */
        accKeys.append(key);

        /* cumulative consumption in mAh, computed here (the board doesn't send it): I[A] * dt[ms] / 3600 */
        cumulativeConsumptionMAh += (double)r.current * samplingPeriodMs / 3600.0;
        accConsumption.append(cumulativeConsumptionMAh);
    }

    collectedBuffers[CLP_STREAM_CHANNEL_RAW]++;
    if(collectedBuffers[CLP_STREAM_CHANNEL_RAW] >= numberOfBuffersToCollect) emitRaw();
}

void CLPDataProcessing::emitRaw()
{
    emit sigNewVoltageCurrentSamplesReceived(accVoltage, accCurrent, accKeys, accKeys);
    emit sigNewConsumptionDataReceived(accConsumption, accKeys, DATAPROCESSING_CONSUMPTION_MODE_CUMULATIVE);

    /* Samples, not packets */
    unsigned int lost     = statistics.lostRecords[CLP_STREAM_CHANNEL_RAW];
    unsigned int got      = statistics.receivedRecords[CLP_STREAM_CHANNEL_RAW];
    double       dropRate = 0.0;
    if((lost + got) > 0U)
    {
        dropRate = 100.0 * (double)lost / (double)(lost + got);
    }
    emit sigSamplesBufferReceiveStatistics(dropRate, lost, got, expectedIndex[CLP_STREAM_CHANNEL_RAW] - 1u, 0);

    clearRaw();
}

void CLPDataProcessing::decodeBatteryState(const clp_stream_packet_t& packet)
{
    for(int k = 0; k < packet.recCount; k++)
    {
        clp_stream_battery_record_t b = CLPStreamPacket::batteryRecord(packet, k);
        accSoc.append((double)b.soc);
        accSoh.append((double)b.soh);
        accStatus.append(b.status);
        accStateKeys.append(keyOf(packet.index + (quint32)k * packet.indexStep));
    }

    collectedBuffers[CLP_STREAM_CHANNEL_BATTERY_STATE]++;
    if(collectedBuffers[CLP_STREAM_CHANNEL_BATTERY_STATE] >= numberOfBuffersToCollect) emitBatteryState();
}

void CLPDataProcessing::emitBatteryState()
{
    emit sigNewBatteryStateReceived(accSoc, accSoh, accStatus, accStateKeys);
    clearBatteryState();
}

void CLPDataProcessing::clearRaw()
{
    collectedBuffers[CLP_STREAM_CHANNEL_RAW] = 0;
    accVoltage.clear();
    accCurrent.clear();
    accKeys.clear();
    accConsumption.clear();
}

void CLPDataProcessing::clearBatteryState()
{
    collectedBuffers[CLP_STREAM_CHANNEL_BATTERY_STATE] = 0;
    accSoc.clear();
    accSoh.clear();
    accStatus.clear();
    accStateKeys.clear();
}
