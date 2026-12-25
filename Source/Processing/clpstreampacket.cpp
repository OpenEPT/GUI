#include "Processing/clpstreampacket.h"

#include <QtEndian>
#include <cstring>

/* The record size each known channel must have */
static const quint8 recordSize[CLP_STREAM_CHANNEL_COUNT] = { 8, 12 };

static const uchar* bytes(const char* p)
{
    return reinterpret_cast<const uchar*>(p);
}

/* Little-endian float at p */
static float readFloatLE(const char* p)
{
    quint32 u = qFromLittleEndian<quint32>(bytes(p));
    float   f = 0.0f;
    memcpy(&f, &u, sizeof(f));
    return f;
}

quint16 CLPStreamPacket::crc16(const char* data, int length)
{
    quint16 crc = 0xFFFFu;
    for(int i = 0; i < length; i++)
    {
        crc ^= (quint16)((quint16)(quint8)data[i] << 8);
        for(int bit = 0; bit < 8; bit++)
        {
            if(crc & 0x8000u)
            {
                crc = (quint16)((crc << 1) ^ 0x1021u);
            }
            else
            {
                crc = (quint16)(crc << 1);
            }
        }
    }
    return crc;
}

clp_stream_parse_status_t CLPStreamPacket::parse(const QByteArray& datagram, clp_stream_packet_t* packet)
{
    const char* data = datagram.constData();
    const int   size = datagram.size();

    /* 1. TRANSITION ONLY: today's packet, translated into a channel-0 packet whose index is its counter */
    if(size >= CLP_STREAM_LEGACY_HEADER_SIZE + 8
       && size <= CLP_STREAM_LEGACY_HEADER_SIZE + 8 * CLP_STREAM_LEGACY_MAX_RECORDS
       && (size - CLP_STREAM_LEGACY_HEADER_SIZE) % 8 == 0
       && qFromLittleEndian<quint32>(bytes(data + 4)) == CLP_STREAM_LEGACY_MAGIC)
    {
        packet->channel   = CLP_STREAM_CHANNEL_RAW;
        packet->index     = qFromLittleEndian<quint32>(bytes(data));
        packet->indexStep = 1;
        packet->recSize   = 8;
        packet->recCount  = (quint8)((size - CLP_STREAM_LEGACY_HEADER_SIZE) / 8);
        packet->records   = data + CLP_STREAM_LEGACY_HEADER_SIZE;
        packet->legacy    = true;
        return CLP_STREAM_PARSE_OK;
    }

    /* 2. */
    if(size < CLP_STREAM_MIN_SIZE) return CLP_STREAM_PARSE_TOO_SHORT;

    /* 3. */
    if(qFromLittleEndian<quint16>(bytes(data)) != CLP_STREAM_MAGIC) return CLP_STREAM_PARSE_BAD_MAGIC;

    /* 4. */
    if((quint8)data[2] != CLP_STREAM_VERSION) return CLP_STREAM_PARSE_BAD_VERSION;

    /* 5. */
    const quint8 recSize  = (quint8)data[10];
    const quint8 recCount = (quint8)data[11];
    if(size != CLP_STREAM_HEADER_SIZE + recSize * recCount + CLP_STREAM_CRC_SIZE) return CLP_STREAM_PARSE_BAD_LENGTH;

    /* 6. */
    if(crc16(data, size - CLP_STREAM_CRC_SIZE) != qFromLittleEndian<quint16>(bytes(data + size - CLP_STREAM_CRC_SIZE)))
    {
        return CLP_STREAM_PARSE_BAD_CRC;
    }

    /* 7. */
    const quint8 channel = (quint8)data[3];
    if(channel >= CLP_STREAM_CHANNEL_COUNT) return CLP_STREAM_PARSE_UNKNOWN_CHANNEL;

    /* 8. */
    const quint16 indexStep = qFromLittleEndian<quint16>(bytes(data + 8));
    if(recSize != recordSize[channel] || recCount == 0 || indexStep == 0) return CLP_STREAM_PARSE_BAD_RECORD;

    /* 9. */
    packet->channel   = (clp_stream_channel_t)channel;
    packet->index     = qFromLittleEndian<quint32>(bytes(data + 4));
    packet->indexStep = indexStep;
    packet->recSize   = recSize;
    packet->recCount  = recCount;
    packet->records   = data + CLP_STREAM_HEADER_SIZE;
    packet->legacy    = false;
    return CLP_STREAM_PARSE_OK;
}

clp_stream_raw_record_t CLPStreamPacket::rawRecord(const clp_stream_packet_t& packet, int k)
{
    const char* p = packet.records + k * packet.recSize;
    clp_stream_raw_record_t record;
    record.voltage = readFloatLE(p);
    record.current = readFloatLE(p + 4);
    return record;
}

clp_stream_battery_record_t CLPStreamPacket::batteryRecord(const clp_stream_packet_t& packet, int k)
{
    const char* p = packet.records + k * packet.recSize;
    clp_stream_battery_record_t record;
    record.soc    = readFloatLE(p);
    record.soh    = readFloatLE(p + 4);
    record.status = qFromLittleEndian<quint16>(bytes(p + 8));   /* the u16 at p + 10 is reserved */
    return record;
}
