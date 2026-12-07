#ifndef CLPDATAPROCESSING_H
#define CLPDATAPROCESSING_H

#include <QObject>
#include <QUdpSocket>
#include <QVector>

#include "Processing/dataprocessing.h"   /* reuse dataprocessing_consumption_mode_t / dev_info_t */

/*
 * CLP stream packet magic.
 *
 * The EPP firmware tagged its UDP sample packets with magic low-word 0xA5A5
 * (DRV_AIN_ADC_BUFFER_MARKER). The CLP uses a distinct magic so the two packet
 * types can never be confused on the same socket/port.
 */
#define CLP_STREAM_MAGIC    0xA5C1u

/*
 * CLP stream UDP packet layout (little-endian), forwarded by the ESP:
 *
 *   offset 0 : uint32  counter   (packet id)
 *   offset 4 : uint32  magic     (low 16 bits == CLP_STREAM_MAGIC; high 16 reserved)
 *   offset 8 : repeated { float voltage; float current; }  (8 bytes per sample)
 *
 * This differs from the EPP packet (int16 samples in two halves); CLP streams
 * float voltage/current pairs sourced from the INA234.
 */

/**
 * @brief Dedicated data-processing class for CLP sample streams.
 *
 * Owns a QUdpSocket, validates the CLP magic on each datagram, decodes the
 * float voltage/current pairs and emits them (plus a cumulative consumption and
 * basic receive statistics) for the plots.
 */
class CLPDataProcessing : public QObject
{
    Q_OBJECT
public:
    explicit CLPDataProcessing(QObject *parent = nullptr);
    ~CLPDataProcessing();

    bool    start(quint16 port);                 /* bind the UDP socket */
    void    stop();
    void    setSamplingPeriod(double periodMs);  /* per-sample spacing on the time axis */
    void    setNumberOfBuffersToCollect(int n);  /* packets accumulated before one plot update */
    void    reset();

signals:
    void    sigNewVoltageCurrentSamplesReceived(QVector<double> voltage, QVector<double> current,
                                                QVector<double> voltageKeys, QVector<double> currentKeys);
    void    sigNewConsumptionDataReceived(QVector<double> consumption, QVector<double> keys,
                                          dataprocessing_consumption_mode_t consumptionMode);
    void    sigSamplesBufferReceiveStatistics(double dropRate, unsigned int dropPacketsNo,
                                              unsigned int fullPacketCounter, unsigned int lastPacketID,
                                              unsigned short ebp);

private slots:
    void    onReadyRead();

private:
    QUdpSocket*     udpSocket;
    double          samplingPeriodMs;
    double          runningKeyMs;              /* continuous time axis (ms) */
    double          cumulativeConsumptionMAh;  /* integral of current (mAh) */

    unsigned int    receivedPacketCounter;
    unsigned int    dropPacketsNo;
    unsigned int    lastPacketID;
    bool            firstPacketReceived;

    /* "Max number of packets": accumulate this many received packets before one
     * plot update (1 = plot every packet). GUI-side only, like the EPP device. */
    int             numberOfBuffersToCollect;
    int             collectedBuffers;
    QVector<double> accVoltage;
    QVector<double> accCurrent;
    QVector<double> accKeys;
    QVector<double> accConsumption;
};

#endif // CLPDATAPROCESSING_H
