#ifndef CLPDEVICE_H
#define CLPDEVICE_H

#include <QObject>
#include <QString>
#include <QVector>
#include <QMap>
#include <QByteArray>
#include "Links/controllink.h"
#include "Processing/clpdataprocessing.h"
#include "Processing/Parameters/deviceparameters.h"
#include "Processing/Parameters/applicationparameters.h"

/*
 * CLPDevice - backend/communication model for a CLP device.
 *
 * A CLP exposes only the commands implemented by the CLP firmware (STM + ESP
 * bridge):
 *      device hello                            -> identify (ping)
 *      device setname -value="<name>"          -> set device name
 *      device reset                            -> software reset
 *      device diode state set -diode=.. -state=..
 *      device diode state get -diode=..
 *
 * Everything an EPP has (acquisition, load control, charger, battery params,
 * over/under-voltage/current protections, ADC configuration, calibration,
 * EEPROM, ...) is intentionally NOT present here - those commands do not exist
 * on a CLP. GUI widgets without a matching command simply stay blank.
 */
class CLPDevice : public QObject
{
    Q_OBJECT
public:
    explicit CLPDevice(QObject *parent = nullptr, ApplicationParameters* params = nullptr, unsigned int deviceID = 0);
    ~CLPDevice();

    DeviceParameters*   parameters() const;

    void    controlLinkAssign(ControlLink* link);
    void    closeConnection();
    void    sendControlMsg(QString msg);

    bool    setName(QString aNewDeviceName);        /* device setname */
    bool    getName(QString* aDeviceName);
    bool    getDeviceNameFromDevice();              /* device hello (ping) */

    bool    reset();                                /* device reset */

    bool    setDiodeState(int diode, bool state);   /* device diode state set */
    bool    getDiodeState(int diode, bool* state);  /* device diode state get */

    /* Stream over UDP, forwarded by the ESP: two sessions, one port each.
     * Raw samples (channel 0) on streamServiceBasePort + n, battery state (channel 1)
     * on batteryStateStreamServiceBasePort + n.
     * createStreamLink: bind both UDP receivers and "device stream create" one session per port. */
    bool    createStreamLink(QString ip, int* id);  /* device stream create (x2); id = raw sid */
    bool    startAcquisition();                     /* device stream start, both sessions */
    bool    stopAcquisition();                      /* device stream stop, both + reset time axis to 0 */
    bool    pauseAcquisition();                     /* device stream stop, both, keep time axis */

    bool    setSamplingPeriod(QString periodMs);    /* device stream period set */
    bool    setTransmissionPeriod(QString periodMs);/* device stream transmission set */
    void    setMaxNumberOfPackets(unsigned int maxPackets); /* GUI-side: packets per plot update */
    void    setKeepAlive(bool enabled, int periodMs);      /* control-link keep-alive (ping) */

    /* Advance options (read-only acquire): read the values the firmware can
     * report and populate the parameter store; apply the writable ones. */
    void    acquireConfiguration();
    void    applyConfiguration(QMap<QString, QString> changedFields);
    bool    storeConfiguration();                   /* device config store (persist to EEPROM) */

    /* On-board AT24CS01 EEPROM (whole-chip access over the "device eeprom"
     * commands; transferred in hex chunks so it passes the ESP text bridge). */
    int     eepromSize();                           /* device eeprom size get */
    bool    readEeprom(QString* hexOut);            /* device eeprom read (loops over offsets) */
    bool    writeEeprom(const QByteArray& data);    /* device eeprom write (loops over offsets) */
    bool    formatEeprom();                         /* device eeprom format */

signals:
    void    sigControlLinkConnected();
    void    sigControlLinkDisconnected();
    void    sigNewResponseReceived(QString response, bool executionStatus);
    void    sigEepromProgress(int percentage, QString status);

    void    sigVoltageCurrentSamplesReceived(QVector<double> voltage, QVector<double> current,
                                             QVector<double> voltageKeys, QVector<double> currentKeys);
    void    sigNewConsumptionDataReceived(QVector<double> consumption, QVector<double> keys,
                                          dataprocessing_consumption_mode_t mode);
    void    sigNewSamplesBuffersProcessingStatistics(double dropRate, unsigned int dropPacketsNo,
                                                     unsigned int fullReceivedBuffersNo,
                                                     unsigned int lastBufferID, unsigned short ebp);
    void    sigNewBatteryStateReceived(QVector<double> soc, QVector<double> soh,
                                       QVector<quint16> status, QVector<double> keys);
    void    sigStreamStatistics(clp_stream_statistics_t statistics);

public slots:
    void    onControlLinkConnected();
    void    onControlLinkDisconnected();
    void    onControlLinkAsyncMessage(QString message);

    void    onNewVoltageCurrentSamplesReceived(QVector<double> voltage, QVector<double> current,
                                               QVector<double> voltageKeys, QVector<double> currentKeys);
    void    onNewConsumptionDataReceived(QVector<double> consumption, QVector<double> keys,
                                         dataprocessing_consumption_mode_t mode);
    void    onNewSamplesBuffersProcessingStatistics(double dropRate, unsigned int dropPacketsNo,
                                                    unsigned int fullReceivedBuffersNo,
                                                    unsigned int lastBufferID, unsigned short ebp);
    void    onNewBatteryStateReceived(QVector<double> soc, QVector<double> soh,
                                      QVector<quint16> status, QVector<double> keys);
    void    onStreamStatistics(clp_stream_statistics_t statistics);

private:
    ControlLink*            controlLink;
    CLPDataProcessing*      clpDataProcessing;
    DeviceParameters*       m_params;
    ApplicationParameters*  m_AppParams;
    unsigned int            deviceIDDynamic;
    QString                 streamInterfaceIp;
    int                     streamID;               /* raw session (channel 0) */
    int                     batteryStateStreamID;   /* battery-state session (channel 1) */
};

#endif // CLPDEVICE_H
