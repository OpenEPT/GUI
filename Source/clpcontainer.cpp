#include "clpcontainer.h"

CLPContainer::CLPContainer(QObject *parent,
                           CLPWnd* aDeviceWnd,
                           CLPDevice* aDevice,
                           ApplicationParameters* appParam,
                           QDockWidget* dock)
    : QObject{parent}
{
    deviceWnd       = aDeviceWnd;
    device          = aDevice;
    m_AppParamsRef  = appParam;
    m_dock          = dock;
    log             = new Log();

    /* Acquisition-duration counter (same mechanism as EPP). */
    elapsedTime     = 0;
    acqPaused       = false;
    durationTimer   = new QTimer(this);
    connect(durationTimer, SIGNAL(timeout()), this, SLOT(onDurationTimeout()));

    if(deviceWnd != nullptr)
    {
        /* Route log output into this device window's log dock (same as EPP). */
        log->assignLogWidget(deviceWnd->getLogWidget());
        connect(deviceWnd->getLogDock(), SIGNAL(sigFilterChanged(int)),        log, SLOT(setFilter(int)));
        connect(deviceWnd->getLogDock(), SIGNAL(sigClearRequested()),          log, SLOT(clear()));
        connect(deviceWnd->getLogDock(), SIGNAL(sigFollowOutputChanged(bool)), log, SLOT(setFollowOutput(bool)));
        log->setFollowOutput(deviceWnd->getLogDock()->getFollowOutput());

        connect(deviceWnd, SIGNAL(sigWndClosed()), this, SLOT(onDeviceWndClosed()));

        /* Selecting the samples-stream server interface auto-creates the stream. */
        connect(deviceWnd, SIGNAL(sigNewInterfaceSelected(QString)), this, SLOT(onDeviceWndInterfaceChanged(QString)));
        connect(deviceWnd, SIGNAL(sigStartAcquisition()),            this, SLOT(onDeviceWndStartAcquisition()));
        connect(deviceWnd, SIGNAL(sigStopAcquisition()),             this, SLOT(onDeviceWndStopAcquisition()));
        connect(deviceWnd, SIGNAL(sigPauseAcquisition()),            this, SLOT(onDeviceWndPauseAcquisition()));
        connect(deviceWnd, SIGNAL(sigSamplingPeriodChanged(QString)),this, SLOT(onDeviceWndSamplingPeriodChanged(QString)));
        connect(deviceWnd, SIGNAL(sigTransmissionPeriodChanged(QString)),this, SLOT(onDeviceWndTransmissionPeriodChanged(QString)));
        connect(deviceWnd, SIGNAL(sigMaxNumberOfBuffersChanged(uint)),this, SLOT(onDeviceWndMaxNumberOfBuffersChanged(uint)));
        connect(deviceWnd, SIGNAL(sigNewControlMessageRcvd(QString)), this, SLOT(onConsoleWndMessageRcvd(QString)));
        connect(deviceWnd, SIGNAL(sigKeepAliveConfigChanged(bool,int)), this, SLOT(onKeepAliveConfigChanged(bool,int)));

        /* Advance options: acquire reads the device settings; set applies the
         * writable ones (device name, sampling period). */
        connect(deviceWnd, SIGNAL(sigDeviceConfigGet()),                     this, SLOT(onDeviceWndConfigGet()));
        connect(deviceWnd, SIGNAL(sigDeviceConfigSet(QMap<QString,QString>)),this, SLOT(onDeviceWndConfigSet(QMap<QString,QString>)));
        connect(deviceWnd, SIGNAL(sigDeviceConfigStore()),                   this, SLOT(onDeviceWndConfigStore()));
        connect(deviceWnd, SIGNAL(sigDeviceReset()),                         this, SLOT(onDeviceWndReset()));

        /* File Storage (EEPROM) memory editor: read/write/format the whole chip. */
        connect(deviceWnd, SIGNAL(sigReadFullBDContent()),       this, SLOT(onDeviceWndReadEeprom()));
        connect(deviceWnd, SIGNAL(sigSetBDContent(QByteArray)),  this, SLOT(onDeviceWndWriteEeprom(QByteArray)));
        connect(deviceWnd, SIGNAL(sigBDFormat()),                this, SLOT(onDeviceWndFormatEeprom()));
    }

    if(device != nullptr)
    {
        connect(device, SIGNAL(sigControlLinkConnected()),    this, SLOT(onDeviceControlLinkConnected()));
        connect(device, SIGNAL(sigControlLinkDisconnected()), this, SLOT(onDeviceControlLinkDisconnected()));
        connect(device, SIGNAL(sigNewResponseReceived(QString,bool)), this, SLOT(onDeviceHandleControlMsgResponse(QString,bool)));
        connect(device, SIGNAL(sigEepromProgress(int,QString)),       this, SLOT(onDeviceEepromProgress(int,QString)));

        connect(device, SIGNAL(sigVoltageCurrentSamplesReceived(QVector<double>,QVector<double>,QVector<double>,QVector<double>)),
                this, SLOT(onDeviceNewVoltageCurrentSamplesReceived(QVector<double>,QVector<double>,QVector<double>,QVector<double>)));
        connect(device, SIGNAL(sigNewConsumptionDataReceived(QVector<double>,QVector<double>,dataprocessing_consumption_mode_t)),
                this, SLOT(onDeviceNewConsumptionDataReceived(QVector<double>,QVector<double>,dataprocessing_consumption_mode_t)));
        connect(device, SIGNAL(sigNewBatteryStateReceived(QVector<double>,QVector<double>,QVector<quint16>,QVector<double>)),
                this, SLOT(onDeviceNewBatteryStateReceived(QVector<double>,QVector<double>,QVector<quint16>,QVector<double>)));
        connect(device, SIGNAL(sigNewSamplesBuffersProcessingStatistics(double,uint,uint,uint,unsigned short)),
                this, SLOT(onDeviceNewSamplesBuffersProcessingStatistics(double,uint,uint,uint,unsigned short)));
    }

    log->printLogMessage("CLP device container successfully created", LOG_MESSAGE_TYPE_INFO);
}

CLPContainer::~CLPContainer()
{
    if(m_dock)
    {
        m_dock->close();
        m_dock->deleteLater();
        m_dock = nullptr;
    }

    if(device)
    {
        device->closeConnection();
        device->deleteLater();
        device = nullptr;
    }

    if(deviceWnd)
    {
        deviceWnd->deleteLater();
        deviceWnd = nullptr;
    }

    if(log)
    {
        log->deleteLater();
        log = nullptr;
    }
}

bool CLPContainer::getDeviceName(QString* name)
{
    QString deviceName;
    if(device != nullptr) device->getName(&deviceName);
    *name = deviceName;
    return true;
}

CLPDevice* CLPContainer::getDevice()
{
    return device;
}

CLPWnd* CLPContainer::getDeviceWnd()
{
    return deviceWnd;
}

QDockWidget* CLPContainer::getDock()
{
    return m_dock;
}

void CLPContainer::onDeviceWndClosed()
{
    emit sigDeviceClosed(this);
}

void CLPContainer::onDeviceControlLinkConnected()
{
    if(deviceWnd != nullptr) deviceWnd->setDeviceNetworkState(DEVICE_STATE_CONNECTED);
    log->printLogMessage("Device control link established", LOG_MESSAGE_TYPE_INFO);
}

void CLPContainer::onDeviceControlLinkDisconnected()
{
    if(deviceWnd != nullptr) deviceWnd->setDeviceNetworkState(DEVICE_STATE_DISCONNECTED);
    log->printLogMessage("Device control link disconnected", LOG_MESSAGE_TYPE_WARNING);
}

void CLPContainer::onDeviceWndInterfaceChanged(QString interfaceIp)
{
    if(device == nullptr) return;

    int streamID = -1;
    if(!device->createStreamLink(interfaceIp, &streamID))
    {
        if(deviceWnd != nullptr) deviceWnd->setDeviceInterfaceSelectionState(DEVICE_INTERFACE_SELECTION_STATE_UNDEFINED);
        log->printLogMessage("Unable to create stream link (interface " + interfaceIp + ")", LOG_MESSAGE_TYPE_ERROR);
    }
    else
    {
        if(deviceWnd != nullptr) deviceWnd->setDeviceInterfaceSelectionState(DEVICE_INTERFACE_SELECTION_STATE_SELECTED);
        log->printLogMessage("Stream link (sid=" + QString::number(streamID) + ") successfully created", LOG_MESSAGE_TYPE_INFO);
    }
}

void CLPContainer::onDeviceWndStartAcquisition()
{
    if(device == nullptr) return;
    if(device->startAcquisition())
    {
        /* Fresh start resets the duration; a start after Pause continues it. */
        if(!acqPaused) elapsedTime = 0;
        acqPaused = false;
        deviceWnd->setStatisticsElapsedTime(elapsedTime);
        durationTimer->start(1000);
        log->printLogMessage("Acquisition successfully started", LOG_MESSAGE_TYPE_INFO);
    }
    else
        log->printLogMessage("Unable to start acquisition", LOG_MESSAGE_TYPE_ERROR);
}

void CLPContainer::onDeviceWndStopAcquisition()
{
    if(device == nullptr) return;
    if(device->stopAcquisition())
    {
        durationTimer->stop();
        acqPaused   = false;
        elapsedTime = 0;
        deviceWnd->setStatisticsElapsedTime(0);
        log->printLogMessage("Acquisition successfully stopped", LOG_MESSAGE_TYPE_INFO);
    }
    else
        log->printLogMessage("Unable to stop acquisition", LOG_MESSAGE_TYPE_ERROR);
}

void CLPContainer::onConsoleWndMessageRcvd(QString msg)
{
    if(device != nullptr) device->sendControlMsg(msg);
}

void CLPContainer::onDeviceHandleControlMsgResponse(QString msg, bool exeStatus)
{
    if(deviceWnd != nullptr) deviceWnd->printConsoleMsg(msg, exeStatus);
}

void CLPContainer::onKeepAliveConfigChanged(bool enabled, int periodMs)
{
    if(device != nullptr) device->setKeepAlive(enabled, periodMs);
    log->printLogMessage(enabled
        ? ("KeepAlive enabled (every " + QString::number(periodMs) + " ms)")
        : QString("KeepAlive disabled"), LOG_MESSAGE_TYPE_INFO);
}

void CLPContainer::onDeviceWndConfigGet()
{
    if(device == nullptr) return;
    device->acquireConfiguration();
    log->printLogMessage("Device configuration acquired", LOG_MESSAGE_TYPE_INFO);
}

void CLPContainer::onDeviceWndConfigSet(QMap<QString, QString> changedFields)
{
    if(device == nullptr) return;
    device->applyConfiguration(changedFields);
    log->printLogMessage("Device configuration applied", LOG_MESSAGE_TYPE_INFO);
}

void CLPContainer::onDeviceWndConfigStore()
{
    if(device == nullptr) return;
    if(device->storeConfiguration())
        log->printLogMessage("Device configuration stored (takes effect on next restart)", LOG_MESSAGE_TYPE_INFO);
    else
        log->printLogMessage("Unable to store device configuration", LOG_MESSAGE_TYPE_ERROR);
}

void CLPContainer::onDeviceWndReset()
{
    if(device == nullptr) return;

    /* Same behavior as EPP: send the reset (wait for the device's response),
     * then tear this device down so the user can add it again fresh. */
    device->reset();
    log->printLogMessage("Reset device ...", LOG_MESSAGE_TYPE_WARNING);

    if(durationTimer) durationTimer->stop();

    emit sigDeviceClosed(this);
}

void CLPContainer::onDeviceWndReadEeprom()
{
    if(device == nullptr) return;

    QString hex;
    if(device->readEeprom(&hex))
    {
        deviceWnd->setBDContent(hex);
        log->printLogMessage("EEPROM content read", LOG_MESSAGE_TYPE_INFO);
    }
    else
    {
        log->printLogMessage("Unable to read EEPROM content", LOG_MESSAGE_TYPE_ERROR);
    }
}

void CLPContainer::onDeviceWndWriteEeprom(QByteArray content)
{
    if(device == nullptr) return;

    if(device->writeEeprom(content))
    {
        log->printLogMessage("EEPROM content written", LOG_MESSAGE_TYPE_INFO);

        /* Refresh the view with what is actually stored. */
        QString hex;
        if(device->readEeprom(&hex)) deviceWnd->setBDContent(hex);
    }
    else
    {
        log->printLogMessage("Unable to write EEPROM content", LOG_MESSAGE_TYPE_ERROR);
    }
}

void CLPContainer::onDeviceWndFormatEeprom()
{
    if(device == nullptr) return;

    if(device->formatEeprom())
    {
        log->printLogMessage("EEPROM formatted", LOG_MESSAGE_TYPE_INFO);

        QString hex;
        if(device->readEeprom(&hex)) deviceWnd->setBDContent(hex);
    }
    else
    {
        log->printLogMessage("Unable to format EEPROM", LOG_MESSAGE_TYPE_ERROR);
    }
}

void CLPContainer::onDeviceEepromProgress(int percentage, QString status)
{
    if(deviceWnd != nullptr) deviceWnd->setConfigurationBDProgressStatus(percentage, status);
}

void CLPContainer::onDeviceWndPauseAcquisition()
{
    if(device == nullptr) return;
    if(device->pauseAcquisition())
    {
        /* Pause keeps the elapsed time; a following Start continues from it. */
        durationTimer->stop();
        acqPaused = true;
        log->printLogMessage("Acquisition successfully paused", LOG_MESSAGE_TYPE_INFO);
    }
    else
        log->printLogMessage("Unable to pause acquisition", LOG_MESSAGE_TYPE_ERROR);
}

void CLPContainer::onDurationTimeout()
{
    elapsedTime += 1;
    if(deviceWnd != nullptr) deviceWnd->setStatisticsElapsedTime(elapsedTime);
}

void CLPContainer::onDeviceWndSamplingPeriodChanged(QString periodMs)
{
    if(device == nullptr) return;
    if(device->setSamplingPeriod(periodMs))
        log->printLogMessage("Sampling period set to " + periodMs + " ms", LOG_MESSAGE_TYPE_INFO);
    else
        log->printLogMessage("Unable to set sampling period (" + periodMs + " ms)", LOG_MESSAGE_TYPE_ERROR);
}

void CLPContainer::onDeviceWndTransmissionPeriodChanged(QString periodMs)
{
    if(device == nullptr) return;
    if(device->setTransmissionPeriod(periodMs))
    {
        log->printLogMessage("Transmission period set to " + periodMs + " ms", LOG_MESSAGE_TYPE_INFO);
    }
    else
    {
        log->printLogMessage("Unable to set transmission period (" + periodMs + " ms)", LOG_MESSAGE_TYPE_ERROR);
    }
}

void CLPContainer::onDeviceWndMaxNumberOfBuffersChanged(unsigned int maxPackets)
{
    if(device == nullptr) return;
    device->setMaxNumberOfPackets(maxPackets);
    log->printLogMessage("Max number of packets set to " + QString::number(maxPackets), LOG_MESSAGE_TYPE_INFO);
}

void CLPContainer::onDeviceNewVoltageCurrentSamplesReceived(QVector<double> voltage, QVector<double> current,
                                                            QVector<double> voltageKeys, QVector<double> currentKeys)
{
    if(deviceWnd == nullptr) return;
    deviceWnd->plotVoltageValues(voltage, voltageKeys);
    deviceWnd->plotCurrentValues(current, currentKeys);
}

void CLPContainer::onDeviceNewConsumptionDataReceived(QVector<double> consumption, QVector<double> keys,
                                                      dataprocessing_consumption_mode_t mode)
{
    Q_UNUSED(mode);
    if(deviceWnd != nullptr) deviceWnd->plotConsumptionValues(consumption, keys);
}

void CLPContainer::onDeviceNewBatteryStateReceived(QVector<double> soc, QVector<double> soh,
                                                   QVector<quint16> status, QVector<double> keys)
{
    /* SoC is plotted; SoH and status have no view yet */
    Q_UNUSED(soh);
    Q_UNUSED(status);
    if(deviceWnd != nullptr) deviceWnd->plotSocValues(soc, keys);
}

void CLPContainer::onDeviceNewSamplesBuffersProcessingStatistics(double dropRate, unsigned int dropPacketsNo,
                                                                 unsigned int fullReceivedBuffersNo,
                                                                 unsigned int lastBufferID, unsigned short ebp)
{
    Q_UNUSED(ebp);
    if(deviceWnd != nullptr) deviceWnd->setStatisticsData(dropRate, dropPacketsNo, fullReceivedBuffersNo, lastBufferID);
}
