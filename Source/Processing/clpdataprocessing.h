#ifndef CLPDATAPROCESSING_H
#define CLPDATAPROCESSING_H

#include <QObject>
#include <QUdpSocket>
#include <QVector>
#include <QElapsedTimer>

#include "Processing/dataprocessing.h"      /* dataprocessing_consumption_mode_t */
#include "Processing/clpstreampacket.h"     /* the wire format */

/* Receive statistics since the last reset: the stream health */
typedef struct
{
    unsigned int    receivedPackets[CLP_STREAM_CHANNEL_COUNT];
    unsigned int    receivedRecords[CLP_STREAM_CHANNEL_COUNT];
    unsigned int    lostRecords[CLP_STREAM_CHANNEL_COUNT];      /* from index gaps */
    unsigned int    latePackets;                                 /* started before the expected index: dropped */
    unsigned int    rejectedPackets[CLP_STREAM_PARSE_COUNT];     /* by parse() status; [OK] stays 0 */
    unsigned int    wrongPortPackets;                            /* valid, but not the channel its port carries */
    unsigned int    legacyPackets;                               /* TRANSITION ONLY: today's packets accepted */
}clp_stream_statistics_t;

/**
 * @brief Receives the CLP stream and decodes it: the receive layer.
 *
 * Owns one QUdpSocket per channel (GUI thread), checks each datagram with CLPStreamPacket::parse(),
 * places every record on the board's index timeline, and emits per channel.
 */
class CLPDataProcessing : public QObject
{
    Q_OBJECT
public:
    explicit CLPDataProcessing(QObject *parent = nullptr);
    ~CLPDataProcessing();

    bool    start(quint16 rawPort, quint16 batteryStatePort);   /* bind one socket per channel */
    void    stop();                              /* close both sockets */
    void    setSamplingPeriod(double periodMs);  /* ms per index step; re-bases a paused timeline */
    void    setNumberOfBuffersToCollect(int n);  /* packets per emit, counted per channel */
    void    reset();                             /* new timeline; drops what is pending, closes the gate */
    void    acquisitionStarted();                /* both sessions started: opens the gate */
    void    acquisitionPaused();                 /* decodes what arrived, closes the gate, keeps the timeline */

signals:
    /* channel 0 */
    void    sigNewVoltageCurrentSamplesReceived(QVector<double> voltage, QVector<double> current,
                                                QVector<double> voltageKeys, QVector<double> currentKeys);
    void    sigNewConsumptionDataReceived(QVector<double> consumption, QVector<double> keys,
                                          dataprocessing_consumption_mode_t consumptionMode);
    void    sigSamplesBufferReceiveStatistics(double dropRate, unsigned int dropPacketsNo,
                                              unsigned int fullPacketCounter, unsigned int lastPacketID,
                                              unsigned short ebp);
    /* channel 1 */
    void    sigNewBatteryStateReceived(QVector<double> soc, QVector<double> soh,
                                       QVector<quint16> status, QVector<double> keys);
    /* both channels, once per read */
    void    sigStreamStatistics(clp_stream_statistics_t statistics);

private slots:
    void    onRawReadyRead();
    void    onBatteryStateReadyRead();

private:
    void    readPending(QUdpSocket* socket, clp_stream_channel_t channel);             /* read loop, gate */
    void    processDatagram(const QByteArray& datagram, clp_stream_channel_t channel); /* parse, port, track, decode */
    bool    trackIndex(const clp_stream_packet_t& packet);          /* origin, gaps, late packets */
    double  keyOf(quint32 index) const;                              /* index -> ms */
    void    decodeRaw(const clp_stream_packet_t& packet);           /* channel 0 */
    void    decodeBatteryState(const clp_stream_packet_t& packet);  /* channel 1 */
    void    emitRaw();                                               /* the three channel-0 signals */
    void    emitBatteryState();
    void    drain(QUdpSocket* socket);                               /* read and drop what is pending */
    void    clearRaw();
    void    clearBatteryState();

    QUdpSocket*             rawSocket;                          /* channel 0 */
    QUdpSocket*             batteryStateSocket;                 /* channel 1 */
    double                  samplingPeriodMs;
    bool                    acquiring;                          /* the gate */

    /* the index timeline */
    bool                    hasOrigin;
    quint32                 originIndex;                        /* index0, or where the period last changed */
    double                  originKeyMs;                        /* key at originIndex: 0 after a reset */
    quint32                 lastIndex;                          /* newest record index received */
    bool                    rebasePending;                      /* period changed while paused: re-base on resume */
    double                  rebaseKeyMs;                        /* key of lastIndex at the old period */
    QElapsedTimer           pauseTimer;                         /* how long the pause lasts, on the PC's clock */
    bool                    expectValid[CLP_STREAM_CHANNEL_COUNT];
    quint32                 expectedIndex[CLP_STREAM_CHANNEL_COUNT];
    clp_stream_statistics_t statistics;

    /* TRANSITION ONLY: places today's packets on the timeline */
    bool                    legacyValid;
    quint32                 legacyCounter;                      /* counter of the last one */
    quint32                 legacyNextIndex;                    /* index its successor gets */

    double                  cumulativeConsumptionMAh;           /* computed here, from the current */
    int                     numberOfBuffersToCollect;
    int                     collectedBuffers[CLP_STREAM_CHANNEL_COUNT];
    QVector<double>         accVoltage;                         /* channel 0 */
    QVector<double>         accCurrent;
    QVector<double>         accKeys;
    QVector<double>         accConsumption;
    QVector<double>         accSoc;                             /* channel 1 */
    QVector<double>         accSoh;
    QVector<quint16>        accStatus;
    QVector<double>         accStateKeys;
};

#endif // CLPDATAPROCESSING_H
