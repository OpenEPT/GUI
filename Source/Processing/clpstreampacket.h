/**
 * @file    clpstreampacket.h
 * @brief   CLP stream packet v1: the wire format in one place.
 *          parse() turns one UDP datagram into a checked packet, or says why it can't.
 */

#ifndef CLPSTREAMPACKET_H
#define CLPSTREAMPACKET_H

#include <QByteArray>
#include <QtGlobal>

/* ---- packet v1 (firmware data-streaming design, section 5) ---- */
#define CLP_STREAM_MAGIC                0xA5C2u     /* C2 A5 on the wire */
#define CLP_STREAM_VERSION              1u
#define CLP_STREAM_HEADER_SIZE          12
#define CLP_STREAM_CRC_SIZE             2
#define CLP_STREAM_MIN_SIZE             (CLP_STREAM_HEADER_SIZE + CLP_STREAM_CRC_SIZE)     /* 14 */

/* ---- TRANSITION ONLY: today's packet (counter u32, magic u32, then 1..30 x {f32 V, f32 I}).
        The counter numbers packets, not samples. Removed once every board runs v1. ---- */
#define CLP_STREAM_LEGACY_MAGIC         0x0000A5C1u /* u32 at offset 4 */
#define CLP_STREAM_LEGACY_HEADER_SIZE   8           /* size 8 + 8k; a v1 packet is 14 + 8k or 14 + 12k: never equal */
#define CLP_STREAM_LEGACY_MAX_RECORDS   30

typedef enum
{
    CLP_STREAM_CHANNEL_RAW = 0,         /* {f32 V, f32 I}, 8 B, indexStep 1: the raw port */
    CLP_STREAM_CHANNEL_BATTERY_STATE,   /* {f32 SoC, f32 SoH, u16 status, u16 reserved}, 12 B, indexStep N: the state port */
    CLP_STREAM_CHANNEL_COUNT
}clp_stream_channel_t;

typedef enum
{
    CLP_STREAM_PARSE_OK = 0,
    CLP_STREAM_PARSE_TOO_SHORT,         /* under 14 B */
    CLP_STREAM_PARSE_BAD_MAGIC,         /* not 0xA5C2 */
    CLP_STREAM_PARSE_BAD_VERSION,       /* a layout this GUI doesn't know */
    CLP_STREAM_PARSE_BAD_LENGTH,        /* size != 12 + recSize * recCount + 2 */
    CLP_STREAM_PARSE_BAD_CRC,           /* CRC-16/CCITT-FALSE mismatch */
    CLP_STREAM_PARSE_UNKNOWN_CHANNEL,   /* a valid packet of a newer channel: skipped */
    CLP_STREAM_PARSE_BAD_RECORD,        /* recSize not the channel's; recCount or indexStep 0 */
    CLP_STREAM_PARSE_COUNT
}clp_stream_parse_status_t;

/* A checked packet. records points into the datagram, which must outlive it. */
typedef struct
{
    clp_stream_channel_t    channel;
    quint32                 index;          /* index of the first record */
    quint16                 indexStep;      /* record k is at index + k * indexStep */
    quint8                  recSize;
    quint8                  recCount;
    const char*             records;        /* recCount * recSize bytes */
    bool                    legacy;         /* TRANSITION ONLY: translated from today's packet; index = its counter */
}clp_stream_packet_t;

typedef struct
{
    float       voltage;                    /* V */
    float       current;                    /* A */
}clp_stream_raw_record_t;

typedef struct
{
    float       soc;                        /* % */
    float       soh;                        /* % */
    quint16     status;                     /* metadata, placeholder until the algorithms define it */
}clp_stream_battery_record_t;

namespace CLPStreamPacket
{
    /* CRC-16/CCITT-FALSE: poly 0x1021, init 0xFFFF, no reflection, no final XOR ("123456789" gives 0x29B1) */
    quint16                     crc16(const char* data, int length);

    /* Check one datagram and fill packet. Anything but OK means: drop it and count the reason. */
    clp_stream_parse_status_t   parse(const QByteArray& datagram, clp_stream_packet_t* packet);

    /* Record k of a channel-0 packet */
    clp_stream_raw_record_t     rawRecord(const clp_stream_packet_t& packet, int k);

    /* Record k of a channel-1 packet */
    clp_stream_battery_record_t batteryRecord(const clp_stream_packet_t& packet, int k);
}

#endif // CLPSTREAMPACKET_H
