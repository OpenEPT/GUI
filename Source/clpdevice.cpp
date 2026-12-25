#include "clpdevice.h"

CLPDevice::CLPDevice(QObject *parent, ApplicationParameters* params, unsigned int deviceID)
    : QObject{parent}
{
    controlLink       = NULL;
    deviceIDDynamic   = deviceID;
    m_params          = new DeviceParameters(DeviceParameters::CLP);
    m_AppParams       = params;
    clpDataProcessing = new CLPDataProcessing(this);
    streamID          = -1;
    batteryStateStreamID = -1;
}

CLPDevice::~CLPDevice()
{
}

DeviceParameters* CLPDevice::parameters() const
{
    return m_params;
}

void CLPDevice::controlLinkAssign(ControlLink* link)
{
    controlLink = link;
    connect(controlLink, SIGNAL(sigConnected()),           this, SLOT(onControlLinkConnected()));
    connect(controlLink, SIGNAL(sigDisconnected()),        this, SLOT(onControlLinkDisconnected()));
    connect(controlLink, SIGNAL(sigAsyncMessage(QString)), this, SLOT(onControlLinkAsyncMessage(QString)));

    m_params->setParamValue("deviceIp",    link->getDeviceIP_Addr());
    m_params->setParamValue("controlPort", QString::number(link->getDeviceIP_Port()));

    emit sigControlLinkConnected();
}

void CLPDevice::closeConnection()
{
    if(controlLink != NULL)
    {
        controlLink->sendConnectionClose(1000);
        controlLink->deleteLater();
        controlLink = NULL;
    }
}

void CLPDevice::sendControlMsg(QString msg)
{
    if(controlLink == NULL) return;
    QString response = "";
    bool exeStatus = controlLink->executeCommand(msg, &response, 1000);
    /* Return the response (and whether it succeeded) to the console. */
    emit sigNewResponseReceived(response, exeStatus);
}

bool CLPDevice::setName(QString aNewDeviceName)
{
    if(controlLink == NULL) return false;
    QString response;
    QString command = "device setname -value=\"" + aNewDeviceName + "\"";
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    m_params->setParamValue("deviceName", aNewDeviceName);
    return true;
}

bool CLPDevice::getName(QString* aDeviceName)
{
    *aDeviceName = m_params->getParamValue("deviceName");
    return true;
}

bool CLPDevice::getDeviceNameFromDevice()
{
    if(controlLink == NULL) return false;
    QString name;
    if(!controlLink->getDeviceName(&name)) return false;
    name = name.trimmed();
    if(name.isEmpty()) return false;
    m_params->setParamValue("deviceName", name);
    return true;
}

bool CLPDevice::reset()
{
    if(controlLink == NULL) return false;
    QString response;
    return controlLink->executeCommand(QString("device reset"), &response, 1000);
}

bool CLPDevice::setDiodeState(int diode, bool state)
{
    if(controlLink == NULL) return false;
    QString response;
    QString command = QString("device diode state set -diode=%1 -state=%2").arg(diode).arg(state ? 1 : 0);
    return controlLink->executeCommand(command, &response, 1000);
}

bool CLPDevice::getDiodeState(int diode, bool* state)
{
    if(controlLink == NULL) return false;
    QString response;
    QString command = QString("device diode state get -diode=%1").arg(diode);
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    if(state != NULL) *state = (response.trimmed() == "1");
    return true;
}

bool CLPDevice::createStreamLink(QString ip, int* id)
{
    if(controlLink == NULL) return false;

    quint16 rawPort   = m_AppParams->getParamValue("streamServiceBasePort").toUShort() + deviceIDDynamic;
    quint16 statePort = m_AppParams->getParamValue("batteryStateStreamServiceBasePort").toUShort() + deviceIDDynamic;
    streamInterfaceIp = ip;

    /* (re)bind the UDP receivers for this stream */
    clpDataProcessing->stop();
    clpDataProcessing->reset();
    if(!clpDataProcessing->start(rawPort, statePort)) return false;

    connect(clpDataProcessing, SIGNAL(sigNewVoltageCurrentSamplesReceived(QVector<double>,QVector<double>,QVector<double>,QVector<double>)),
            this, SLOT(onNewVoltageCurrentSamplesReceived(QVector<double>,QVector<double>,QVector<double>,QVector<double>)), Qt::UniqueConnection);
    connect(clpDataProcessing, SIGNAL(sigNewConsumptionDataReceived(QVector<double>,QVector<double>,dataprocessing_consumption_mode_t)),
            this, SLOT(onNewConsumptionDataReceived(QVector<double>,QVector<double>,dataprocessing_consumption_mode_t)), Qt::UniqueConnection);
    connect(clpDataProcessing, SIGNAL(sigSamplesBufferReceiveStatistics(double,uint,uint,uint,unsigned short)),
            this, SLOT(onNewSamplesBuffersProcessingStatistics(double,uint,uint,uint,unsigned short)), Qt::UniqueConnection);
    connect(clpDataProcessing, SIGNAL(sigNewBatteryStateReceived(QVector<double>,QVector<double>,QVector<quint16>,QVector<double>)),
            this, SLOT(onNewBatteryStateReceived(QVector<double>,QVector<double>,QVector<quint16>,QVector<double>)), Qt::UniqueConnection);
    connect(clpDataProcessing, SIGNAL(sigStreamStatistics(clp_stream_statistics_t)),
            this, SLOT(onStreamStatistics(clp_stream_statistics_t)), Qt::UniqueConnection);

    /* One session per port, raw first */
    streamID             = -1;
    batteryStateStreamID = -1;

    QString response;
    QString command = "device stream create -ip=" + ip + " -port=" + QString::number(rawPort);
    bool ok = controlLink->executeCommand(command, &response, 3000);
    if(ok) streamID = response.trimmed().toInt(&ok);    /* the reply is the sid */

    if(ok)
    {
        command = "device stream create -ip=" + ip + " -port=" + QString::number(statePort);
        ok = controlLink->executeCommand(command, &response, 3000);
        if(ok) batteryStateStreamID = response.trimmed().toInt(&ok);
    }

    if(!ok)
    {
        clpDataProcessing->stop();      /* release both ports */
        streamID             = -1;
        batteryStateStreamID = -1;
        return false;
    }

    if(id != NULL) *id = streamID;
    m_params->setParamValue("streamLinkPort", QString::number(rawPort));
    m_params->setParamValue("streamId",       QString::number(streamID));
    return true;
}

bool CLPDevice::setSamplingPeriod(QString periodMs)
{
    if(controlLink == NULL || streamID < 0) return false;
    unsigned int ms = periodMs.toUInt();
    if(ms == 0U) return false;

    QString response;
    QString command = QString("device stream period set -sid=%1 -period=%2").arg(streamID).arg(ms);
    if(!controlLink->executeCommand(command, &response, 3000)) return false;

    /* Keep the plot time axis in sync with the device sampling period (ms). */
    clpDataProcessing->setSamplingPeriod((double)ms);
    m_params->setParamValue("samplingPeriod", QString::number(ms));
    return true;
}

bool CLPDevice::setTransmissionPeriod(QString periodMs)
{
    if(controlLink == NULL) return false;
    unsigned int ms = periodMs.toUInt();
    if(ms == 0U) return false;

    QString response;
    QString command = QString("device stream transmission set -period=%1").arg(ms);
    if(!controlLink->executeCommand(command, &response, 3000)) return false;

    m_params->setParamValue("transmissionPeriod", QString::number(ms));
    return true;
}

void CLPDevice::setMaxNumberOfPackets(unsigned int maxPackets)
{
    clpDataProcessing->setNumberOfBuffersToCollect((int)maxPackets);
    m_params->setParamValue("maxNumberOfBuffers", QString::number(maxPackets));
}

void CLPDevice::setKeepAlive(bool enabled, int periodMs)
{
    if(controlLink == NULL) return;
    if(periodMs > 0) controlLink->setHeartbeatPeriod(periodMs);
    controlLink->setHeartbeatEnabled(enabled);
}

int CLPDevice::eepromSize()
{
    if(controlLink == NULL) return 0;
    QString response;
    if(!controlLink->executeCommand(QString("device eeprom size get"), &response, 1000))
        return 128;                 /* fallback to the AT24CS01 size */
    bool ok = false;
    int size = response.trimmed().toInt(&ok);
    return ok ? size : 128;
}

bool CLPDevice::readEeprom(QString* hexOut)
{
    if(controlLink == NULL || hexOut == NULL) return false;

    int size = eepromSize();
    if(size <= 0) return false;

    const int chunk = 32;   /* matches CONTROL_EEPROM_CHUNK_MAX on the device */
    QString full;

    for(int offset = 0; offset < size; offset += chunk)
    {
        int current = (size - offset < chunk) ? (size - offset) : chunk;

        QString command = QString("device eeprom read -offset=%1 -len=%2").arg(offset).arg(current);
        QString response;
        if(!controlLink->executeCommand(command, &response, 3000)) return false;

        full += response.trimmed();   /* response is the hex payload */
        emit sigEepromProgress((offset + current) * 100 / size, "Reading EEPROM...");
    }

    *hexOut = full;
    return true;
}

bool CLPDevice::writeEeprom(const QByteArray& data)
{
    if(controlLink == NULL) return false;

    int total = data.size();
    if(total == 0) return false;

    const int chunk = 32;   /* matches CONTROL_EEPROM_CHUNK_MAX on the device */

    for(int offset = 0; offset < total; offset += chunk)
    {
        int current = (total - offset < chunk) ? (total - offset) : chunk;
        QByteArray part = data.mid(offset, current);
        QString hex = QString(part.toHex()).toUpper();

        QString command = QString("device eeprom write -offset=%1 -data=%2").arg(offset).arg(hex);
        QString response;
        if(!controlLink->executeCommand(command, &response, 3000)) return false;

        emit sigEepromProgress((offset + current) * 100 / total, "Writing EEPROM...");
    }

    return true;
}

bool CLPDevice::formatEeprom()
{
    if(controlLink == NULL) return false;
    QString response;
    return controlLink->executeCommand(QString("device eeprom format"), &response, 5000);
}

void CLPDevice::acquireConfiguration()
{
    if(controlLink == NULL) return;
    QString response;

    /* Device name (via "device hello"). */
    getDeviceNameFromDevice();

    if(controlLink->executeCommand(QString("device swserial get"), &response, 1000))
        m_params->setParamValue("fwVersion", response.trimmed());

    if(controlLink->executeCommand(QString("device hwserial get"), &response, 1000))
        m_params->setParamValue("deviceSerial", response.trimmed());

    /* Network info is answered by the ESP (DHCP-assigned). */
    if(controlLink->executeCommand(QString("device ipinfo gateway get"), &response, 1000))
        m_params->setParamValue("deviceGateway", response.trimmed());

    if(controlLink->executeCommand(QString("device ipinfo netmask get"), &response, 1000))
        m_params->setParamValue("deviceNetmask", response.trimmed());

    /* Calibration: the current-sense shunt resistance. */
    if(controlLink->executeCommand(QString("device param shunt get"), &response, 1000))
        m_params->setParamValue("shuntValue", response.trimmed());

    /* Network / radio configuration (from the STM configuration / EEPROM). */
    if(controlLink->executeCommand(QString("device wifi mode get"), &response, 1000))
        m_params->setParamValue("wifiMode", response.trimmed());

    if(controlLink->executeCommand(QString("device wifi apssid get"), &response, 1000))
        m_params->setParamValue("apSsid", response.trimmed());

    if(controlLink->executeCommand(QString("device wifi apip get"), &response, 1000))
        m_params->setParamValue("apIp", response.trimmed());

    if(controlLink->executeCommand(QString("device wifi ssid get"), &response, 1000))
        m_params->setParamValue("staSsid", response.trimmed());

    if(controlLink->executeCommand(QString("device wifi pass get"), &response, 1000))
        m_params->setParamValue("staPass", response.trimmed());

    /* EEPROM (File Storage) size. */
    if(controlLink->executeCommand(QString("device eeprom size get"), &response, 1000))
        m_params->setParamValue("bdSize", response.trimmed());

    /* Control port is known from the link; stream id from the created stream. */
    m_params->setParamValue("controlPort", QString::number(controlLink->getDeviceIP_Port()));
    if(streamID >= 0)
        m_params->setParamValue("streamId", QString::number(streamID));
}

void CLPDevice::applyConfiguration(QMap<QString, QString> changedFields)
{
    if(changedFields.contains("deviceName"))
        setName(changedFields.value("deviceName"));

    if(changedFields.contains("samplingPeriod"))
        setSamplingPeriod(changedFields.value("samplingPeriod"));

    if(controlLink == NULL) return;

    /* Network / radio configuration. Each set updates the device RAM value; the
     * user persists them to the EEPROM with Store (device config store). The
     * value is quoted so SSIDs/passwords with spaces survive the command parser. */
    struct { const char* key; const char* cmd; } netFields[] = {
        { "wifiMode", "device wifi mode set"   },
        { "apSsid",   "device wifi apssid set" },
        { "apIp",     "device wifi apip set"   },
        { "staSsid",  "device wifi ssid set"   },
        { "staPass",  "device wifi pass set"   },
    };

    for(unsigned int i = 0; i < sizeof(netFields) / sizeof(netFields[0]); i++)
    {
        QString key(netFields[i].key);
        if(!changedFields.contains(key)) continue;

        QString response;
        QString command = QString("%1 -value=\"%2\"").arg(netFields[i].cmd, changedFields.value(key));
        controlLink->executeCommand(command, &response, 1000);
    }
}

bool CLPDevice::storeConfiguration()
{
    if(controlLink == NULL) return false;
    QString response;
    return controlLink->executeCommand(QString("device config store"), &response, 3000);
}

bool CLPDevice::startAcquisition()
{
    if(controlLink == NULL || streamID < 0 || batteryStateStreamID < 0) return false;
    QString response;

    /* Raw samples on one session, battery state on the other */
    QString command = QString("device stream start -sid=%1 -ch=1 -adc=0").arg(streamID);
    if(!controlLink->executeCommand(command, &response, 3000)) return false;

    command = QString("device stream start -sid=%1 -ch=2 -adc=0").arg(batteryStateStreamID);
    if(!controlLink->executeCommand(command, &response, 3000))
    {
        command = QString("device stream stop -sid=%1").arg(streamID);
        controlLink->executeCommand(command, &response, 3000);
        return false;
    }

    clpDataProcessing->acquisitionStarted();
    return true;
}

bool CLPDevice::stopAcquisition()
{
    if(controlLink == NULL || streamID < 0 || batteryStateStreamID < 0) return false;
    QString response;
    QString command = QString("device stream stop -sid=%1").arg(streamID);
    bool rawOk = controlLink->executeCommand(command, &response, 3000);
    command = QString("device stream stop -sid=%1").arg(batteryStateStreamID);
    bool stateOk = controlLink->executeCommand(command, &response, 3000);

    /* Stop resets the time axis so the next acquisition starts at key 0 (EPP behavior). */
    clpDataProcessing->reset();
    return rawOk && stateOk;
}

bool CLPDevice::pauseAcquisition()
{
    /* Pause stops both sessions but keeps the time axis, so resuming with
     * Start continues from where it left off (unlike Stop). */
    if(controlLink == NULL || streamID < 0 || batteryStateStreamID < 0) return false;
    QString response;
    QString command = QString("device stream stop -sid=%1").arg(streamID);
    bool rawOk = controlLink->executeCommand(command, &response, 3000);
    command = QString("device stream stop -sid=%1").arg(batteryStateStreamID);
    bool stateOk = controlLink->executeCommand(command, &response, 3000);

    clpDataProcessing->acquisitionPaused();

    return rawOk && stateOk;
}

void CLPDevice::onNewVoltageCurrentSamplesReceived(QVector<double> voltage, QVector<double> current,
                                                   QVector<double> voltageKeys, QVector<double> currentKeys)
{
    emit sigVoltageCurrentSamplesReceived(voltage, current, voltageKeys, currentKeys);
}

void CLPDevice::onNewConsumptionDataReceived(QVector<double> consumption, QVector<double> keys,
                                             dataprocessing_consumption_mode_t mode)
{
    emit sigNewConsumptionDataReceived(consumption, keys, mode);
}

void CLPDevice::onNewSamplesBuffersProcessingStatistics(double dropRate, unsigned int dropPacketsNo,
                                                        unsigned int fullReceivedBuffersNo,
                                                        unsigned int lastBufferID, unsigned short ebp)
{
    emit sigNewSamplesBuffersProcessingStatistics(dropRate, dropPacketsNo, fullReceivedBuffersNo, lastBufferID, ebp);
}

void CLPDevice::onNewBatteryStateReceived(QVector<double> soc, QVector<double> soh,
                                          QVector<quint16> status, QVector<double> keys)
{
    emit sigNewBatteryStateReceived(soc, soh, status, keys);
}

void CLPDevice::onStreamStatistics(clp_stream_statistics_t statistics)
{
    emit sigStreamStatistics(statistics);
}

void CLPDevice::onControlLinkConnected()
{
    emit sigControlLinkConnected();
}

void CLPDevice::onControlLinkDisconnected()
{
    emit sigControlLinkDisconnected();
}

void CLPDevice::onControlLinkAsyncMessage(QString message)
{
    /* CLP has no asynchronous notifications yet. */
    Q_UNUSED(message);
}
