#ifndef CLPCONTAINER_H
#define CLPCONTAINER_H

#include <QObject>
#include <QDockWidget>
#include <QMap>
#include <QString>
#include <QByteArray>
#include <QTimer>
#include "clpdevice.h"
#include "Windows/CLP/clpwnd.h"
#include "Utility/log.h"
#include "Processing/Parameters/applicationparameters.h"

/*
 * CLPContainer - ties a CLPWnd to its CLPDevice.
 *
 * CLP currently only supports device identification ("device hello" / ping) and
 * the connection heartbeat, so the container does little more than reflect the
 * connection state and forward the window-closed event. Window controls that
 * have no matching CLP firmware command (acquisition, load, battery, charger,
 * protections, ...) are intentionally left unwired and stay blank.
 */
class CLPContainer : public QObject
{
    Q_OBJECT
public:
    explicit CLPContainer(QObject *parent = nullptr,
                          CLPWnd* aDeviceWnd = nullptr,
                          CLPDevice* aDevice = nullptr,
                          ApplicationParameters* appParam = nullptr,
                          QDockWidget* dock = nullptr);
    ~CLPContainer();

    bool            getDeviceName(QString* name);
    CLPDevice*      getDevice();
    CLPWnd*         getDeviceWnd();
    QDockWidget*    getDock();

signals:
    void    sigDeviceClosed(CLPContainer* container);

public slots:
    void    onDeviceWndClosed();
    void    onDeviceControlLinkConnected();
    void    onDeviceControlLinkDisconnected();

    void    onDeviceWndInterfaceChanged(QString interfaceIp);
    void    onDeviceWndStartAcquisition();
    void    onDeviceWndStopAcquisition();
    void    onDeviceWndPauseAcquisition();
    void    onDeviceWndSamplingPeriodChanged(QString periodMs);
    void    onDeviceWndTransmissionPeriodChanged(QString periodMs);
    void    onDeviceWndMaxNumberOfBuffersChanged(unsigned int maxPackets);
    void    onConsoleWndMessageRcvd(QString msg);
    void    onDeviceHandleControlMsgResponse(QString msg, bool exeStatus);
    void    onKeepAliveConfigChanged(bool enabled, int periodMs);
    void    onDeviceWndConfigGet();
    void    onDeviceWndConfigSet(QMap<QString, QString> changedFields);
    void    onDeviceWndConfigStore();
    void    onDeviceWndReset();
    void    onDeviceWndReadEeprom();
    void    onDeviceWndWriteEeprom(QByteArray content);
    void    onDeviceWndFormatEeprom();
    void    onDeviceEepromProgress(int percentage, QString status);
    void    onDurationTimeout();

    void    onDeviceNewVoltageCurrentSamplesReceived(QVector<double> voltage, QVector<double> current,
                                                     QVector<double> voltageKeys, QVector<double> currentKeys);
    void    onDeviceNewConsumptionDataReceived(QVector<double> consumption, QVector<double> keys,
                                               dataprocessing_consumption_mode_t mode);
    void    onDeviceNewBatteryStateReceived(QVector<double> soc, QVector<double> soh,
                                            QVector<quint16> status, QVector<double> keys);
    void    onDeviceNewSamplesBuffersProcessingStatistics(double dropRate, unsigned int dropPacketsNo,
                                                          unsigned int fullReceivedBuffersNo,
                                                          unsigned int lastBufferID, unsigned short ebp);

private:
    CLPWnd*                 deviceWnd;
    CLPDevice*              device;
    ApplicationParameters*  m_AppParamsRef;
    QDockWidget*            m_dock;
    Log*                    log;

    QTimer*                 durationTimer;   /* ticks every 1 s during acquisition */
    int                     elapsedTime;     /* acquisition duration in seconds */
    bool                    acqPaused;       /* true while paused (keeps elapsedTime) */
};

#endif // CLPCONTAINER_H
