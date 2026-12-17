#include <math.h>
#include "stdio.h"
#include "device.h"
#include <QtMath>
#include <QDateTime>
#include <QCoreApplication>

Device::Device(QObject *parent, ApplicationParameters* params, unsigned int deviceID)
    : QObject{parent}
{
    adcResolution           = DEVICE_ADC_RESOLUTION_UKNOWN;
    adcChSamplingTime       = DEVICE_ADC_SAMPLING_TIME_UKNOWN;
    adcAveraging            = DEVICE_ADC_AVERAGING_UKNOWN;
    adcClockingDiv          = DEVICE_ADC_CLOCK_DIV_UKNOWN;
    //adc                     = DEVICE_ADC_UNKNOWN;
    //deviceName              = "";
    samplingPeriod          = (double)DEVICE_ADC_DEFAULT_SAMPLING_PERIOD;
    controlLink             = NULL;
    streamLink              = NULL;
    statusLink              = NULL;
    statusKeepaliveWatchdog = new QTimer(this);
    statusKeepaliveWatchdog->setInterval(45000);
    connect(statusKeepaliveWatchdog, &QTimer::timeout, this, &Device::onStatusKeepaliveTimeout);
    energyPointLink         = NULL;
    dataProcessing          = new DataProcessing();
    energyPointProcessing   = new EPProcessing();
    chargingAnalysis        = new ChargingAnalysis();
    epEnabled               = false;
    deviceIDDynamic         =deviceID;
    m_params                = new DeviceParameters();
    m_AppParams             = params;

}

Device::~Device()
{
    if(streamLink != NULL)
    {
        streamLink->disable();
        delete streamLink;
        streamLink = NULL;
    }
    if(statusLink != NULL)
    {
        statusLink->stopServer();
        delete statusLink;
        statusLink = NULL;
    }
    if(energyPointLink != NULL)
    {
        energyPointLink->stopServer();
        delete energyPointLink;
        energyPointLink = NULL;
    }
    if(controlLink != NULL)
    {
        delete controlLink;
        controlLink = NULL;
    }
}

void Device::closeConnection()
{
    if(controlLink != NULL)
    {
        controlLink->sendConnectionClose(1000);
    }
}

DeviceParameters *Device::parameters() const
{
    return m_params;
}

bool Device::acquisitionStart()
{
    QString response;
    int streamID = m_params->getParamVariant("streamId").toInt();
    syncSamplesNoFromParameters();
    if(streamLink == NULL) return false;
    streamLink->flush();
    if(adc == DEVICE_ADC_UNKNOWN) return false;
    QString command = "device stream start -sid=" + QString::number(streamID) + " -adc=" + QString::number(adc-1);
    if(controlLink == NULL) return false;
    dataProcessing->setAcquisitionStatus(DATAPROCESSING_ACQUISITION_STATUS_ACTIVE);
    if(!controlLink->executeCommand(command, &response, 1000)) return false;

    emit sigAcqusitionStarted();

    return true;
}

bool Device::acquisitionStop()
{
    QString response;
    int streamID = m_params->getParamVariant("streamId").toInt();
    QString command = "device stream stop -sid=" + QString::number(streamID);
    if(controlLink == NULL) return false;
    dataProcessing->setAcquisitionStatus(DATAPROCESSING_ACQUISITION_STATUS_INACTIVE);
    chargingAnalysis->clear();
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    emit sigAcqusitionStopped();

    return true;
}

void Device::drainAcquisitionPipeline()
{
    if(dataProcessing == NULL) return;
    QCoreApplication::sendPostedEvents(dataProcessing, QEvent::MetaCall);
}

void Device::armCounterRoll()
{
    if(dataProcessing == NULL) return;
    QMetaObject::invokeMethod(dataProcessing, "armCounterRoll", Qt::QueuedConnection);
}

bool Device::acquisitionPause()
{
    QString response;
    int streamID = m_params->getParamVariant("streamId").toInt();
    QString command = "device stream stop -sid=" + QString::number(streamID);
    if(controlLink == NULL) return false;
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    dataProcessing->setAcquisitionStatus(DATAPROCESSING_ACQUISITION_STATUS_INACTIVE);
    return true;
}

bool Device::setName(QString aNewDeviceName)
{
    QString response;
    QString command = "device setname -value=\"" + aNewDeviceName + "\"";
    if(controlLink == NULL) return false;
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    if(response != "OK") return false;
    m_params->setParamValue("deviceName", aNewDeviceName);
    return true;
}

bool Device::getName(QString *aDeviceName)
{
    *aDeviceName = m_params->getParamValue("deviceName");
    return true;
}

bool Device::getDeviceNameFromDevice()
{
    if(controlLink == NULL) return false;
    QString name;
    if(!controlLink->getDeviceName(&name)) return false;
    name = name.trimmed();
    if(name.isEmpty()) return false;
    m_params->setParamValue("deviceName", name);
    return true;
}

void Device::controlLinkAssign(ControlLink* link)
{
    controlLink = link;
    connect(controlLink, SIGNAL(sigConnected()), this, SLOT(onControlLinkConnected()));
    connect(controlLink, SIGNAL(sigDisconnected()), this, SLOT(onControlLinkDisconnected()));
    connect(controlLink, SIGNAL(sigAsyncMessage(QString)), this, SLOT(onControlLinkAsyncMessage(QString)));
    m_params->setParamValue("deviceIp",link->getDeviceIP_Addr());
    m_params->setParamValue("controlPort",QString::number(link->getDeviceIP_Port()));
    emit sigControlLinkConnected();

}

bool Device::createStreamLink(QString ip, int* id)
{
    QString response;
    quint16 port = m_AppParams->getParamValue("streamServiceBasePort").toUShort() + deviceIDDynamic;
    QString command = "device stream create -ip=" + ip +  " -port=" + QString::number(port);
    if(controlLink == NULL) return false;
    streamInterfaceIp = ip;

    /* Prepare stream server */
    if(streamLink != NULL)
    {
        streamLink->disable();
        delete streamLink;
        streamLink = NULL;
    }
    streamLink = new StreamLink();
    streamLink->setPort(port);
    streamLink->enable();

    QObject::connect(streamLink, &StreamLink::sigNewSamplesBufferReceived, dataProcessing, &DataProcessing::onNewSampleBufferReceived, Qt::QueuedConnection);
    connect(dataProcessing, SIGNAL(sigNewVoltageCurrentSamplesReceived(QVector<double>,QVector<double>,QVector<double>,QVector<double>)),
            this, SLOT(onNewVoltageCurrentSamplesReceived(QVector<double>,QVector<double>,QVector<double>,QVector<double>)), Qt::UniqueConnection);

    connect(dataProcessing, &DataProcessing::sigAcquisitionCounterReset,
            this, &Device::sigAcquisitionCounterReset, static_cast<Qt::ConnectionType>(Qt::QueuedConnection | Qt::UniqueConnection));

    connect(dataProcessing, SIGNAL(sigNewConsumptionDataReceived(QVector<double>,QVector<double>,dataprocessing_consumption_mode_t)),
            this, SLOT(onNewConsumptionDataReceived(QVector<double>,QVector<double>,dataprocessing_consumption_mode_t)), Qt::UniqueConnection);

    connect(dataProcessing, SIGNAL(sigSamplesBufferReceiveStatistics(double,uint,uint,uint,unsigned short)), this, SLOT(onNewSamplesBuffersProcessingStatistics(double,uint,uint,uint,unsigned short)), Qt::UniqueConnection);

    connect(dataProcessing, SIGNAL(sigEBP(QVector<double>,QVector<double>)), this, SLOT(onNewEBP(QVector<double>,QVector<double>)), Qt::UniqueConnection);

    connect(dataProcessing, SIGNAL(sigSignalStatistics(dataprocessing_dev_info_t,dataprocessing_dev_info_t,dataprocessing_dev_info_t)),
            this, SLOT(onNewStatisticsReceived(dataprocessing_dev_info_t,dataprocessing_dev_info_t,dataprocessing_dev_info_t)), Qt::UniqueConnection);

    connect(dataProcessing, SIGNAL(sigAverageValues(double, double)), chargingAnalysis, SLOT(onAddData(double, double)), Qt::UniqueConnection);

    connect(chargingAnalysis, SIGNAL(sigChargingStatusChanged(charginganalysis_status_t)),
            this, SLOT(onChargingStatusChanged(charginganalysis_status_t)), Qt::UniqueConnection);

    /*  */
    if(!controlLink->executeCommand(command, &response, 3000)) return false;
    int streamID = response.toInt();
    streamLink->setID(streamID);
    *id = streamID;
    m_params->setParamValue("streamLinkPort",QString::number(port));
    m_params->setParamValue("streamId",QString::number(streamID));

    return true;
}

bool Device::isStreamLinkConfigured()
{
    return !streamInterfaceIp.isEmpty();
}

bool Device::recreateStreamLink()
{
    if(streamInterfaceIp.isEmpty()) return false;
    int streamID = -1;
    return createStreamLink(streamInterfaceIp, &streamID);
}

bool Device::reestablishStatusLink()
{
    if(streamInterfaceIp.isEmpty()) return false;
    return establishStatusLink(streamInterfaceIp);
}

bool Device::establishStatusLink(QString ip)
{
    QString response;
    if(statusLink == NULL) return false;
    QString port = m_params->getParamValue("statusLinkPort");
    QString command = "device slink create -ip=" + ip +  " -port=" + port;

    if(controlLink == NULL) return false;
    if(!controlLink->executeCommand(command, &response, 10000))
    {
        m_params->setParamInitialized("statusLinkPort",false);
        return false;
    }

    if(statusKeepaliveWatchdog) statusKeepaliveWatchdog->start();

    return true;
}


bool  Device::establishEPLink(QString ip)
{
    QString response;
    if(energyPointLink == NULL) return false;

    QString command = "device eplink create -ip=" + ip +  " -port=" + QString::number(energyPointLink->getPort());

    if(controlLink == NULL) return false;

    if(!controlLink->executeCommand(command, &response, 1000))
    {
        m_params->setParamInitialized("energyPointLinkPort",false);
        return false;
    }


    return true;
}
void Device::epLinkServerCreate()
{
    energyPointLink  = new EDLink();
    energyPointLink->setPort(m_AppParams->getParamValue("epServiceBasePort").toUShort() + deviceIDDynamic);
    energyPointLink->startServer();
    m_params->setParamValue("energyPointLinkPort", QString::number(energyPointLink->getPort()));
    connect(energyPointLink, SIGNAL(sigNewEPNameReceived(uint,uint,QString)), energyPointProcessing, SLOT(onNewEPNameReceived(uint,uint,QString)), Qt::QueuedConnection);
    connect(dataProcessing, SIGNAL(sigEBPValue(uint,double,double)), energyPointProcessing, SLOT(onNewEPValueReceived(uint,double,double)), Qt::QueuedConnection);
    connect(energyPointProcessing, SIGNAL(sigEPProcessed(double,double,QString)), this, SLOT(onNewEBPFull(double,double,QString)), Qt::QueuedConnection);
}

void Device::statusLinkServerCreate()
{
     statusLink = new StatusLink();
     statusLink->setPort(m_AppParams->getParamValue("statusServiceBasePort").toUShort() + deviceIDDynamic);
     statusLink->startServer();
     m_params->setParamValue("statusLinkPort", QString::number(statusLink->getPort()));
     connect(statusLink, SIGNAL(sigNewClientConnected(QString)), this, SLOT(onStatusLinkNewDeviceAdded(QString)));
     connect(statusLink, SIGNAL(sigNewStatusMessageReceived(QString,QString)), this, SLOT(onStatusLinkNewMessageReceived(QString,QString)));

}

void Device::controlLinkReconnect()
{
    controlLink->reconnect();
}

void Device::sendControlMsg(QString msg)
{
    /* call controLink execute Commnad to communicate with FW -> */
    QString response="";
    bool exeStatus = controlLink->executeCommand(msg, &response, 1000);
    /* emit Response to deviceContainer <- */
    emit sigNewResponseReceived(response, exeStatus);
}

bool Device::setADC(device_adc_t aAdc)
{
   adc = aAdc;
   return true;
}

bool Device::setEPEnable(bool aEPEnable)
{
    epEnabled = aEPEnable;
    return true;
}

bool Device::setResolution(device_adc_resolution_t resolution)
{
    QString response;
    QString selection;
    int streamID = m_params->getParamVariant("streamId").toInt();
    QString command = "device adc chresolution set -sid=" + QString::number(streamID) + " -value=";
    switch(resolution)
    {
    case DEVICE_ADC_RESOLUTION_UKNOWN:
        return false;
        break;
    case DEVICE_ADC_RESOLUTION_16BIT:
        command += "16";
        selection = "16";
        adcResolutionSampleTimeOffset = DEVICE_ADC_RESOLUTION_16BIT_STIME_OFFSET;
        break;
    case DEVICE_ADC_RESOLUTION_14BIT:
        command += "14";
        selection = "14";
        adcResolutionSampleTimeOffset = DEVICE_ADC_RESOLUTION_14BIT_STIME_OFFSET;
        break;
    case DEVICE_ADC_RESOLUTION_12BIT:
        command += "12";
        selection = "12";
        adcResolutionSampleTimeOffset = DEVICE_ADC_RESOLUTION_12BIT_STIME_OFFSET;
        break;
    case DEVICE_ADC_RESOLUTION_10BIT:
        command += "10";
        selection = "10";
        adcResolutionSampleTimeOffset = DEVICE_ADC_RESOLUTION_10BIT_STIME_OFFSET;
        break;
    }
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    //Proveriti da li je ok, ako nije vratiti false, ako jeste vratiti true
    if(response != "OK"){
        return false;
    }
    adcResolution = resolution;
    obtainSamplingTime();
    dataProcessing->setResolution(adcResolution);
    m_params->setParamValue("adcResolution", selection);
    return true;
}

bool Device::getResolution(device_adc_resolution_t *resolution)
{
    QString response;
    int streamID = m_params->getParamVariant("streamId").toInt();
    QString command = "device adc chresolution get -sid=" + QString::number(streamID);
    int tmpResolution;
    QString signalResponse =  "";
    QString selection = "";
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    //Parse response
    tmpResolution = response.toInt();
    switch(tmpResolution)
    {
    case 16:
        adcResolution = DEVICE_ADC_RESOLUTION_16BIT;
        signalResponse += "16";
        selection = "16";
        adcResolutionSampleTimeOffset = DEVICE_ADC_RESOLUTION_16BIT_STIME_OFFSET;
        break;
    case 14:
        adcResolution = DEVICE_ADC_RESOLUTION_14BIT;
        signalResponse += "14";
        selection = "14";
        adcResolutionSampleTimeOffset = DEVICE_ADC_RESOLUTION_14BIT_STIME_OFFSET;
        break;
    case 12:
        adcResolution = DEVICE_ADC_RESOLUTION_12BIT;
        signalResponse += "12";
        selection = "12";
        adcResolutionSampleTimeOffset = DEVICE_ADC_RESOLUTION_12BIT_STIME_OFFSET;
        break;
    case 10:
        adcResolution = DEVICE_ADC_RESOLUTION_10BIT;
        signalResponse += "10";
        selection = "10";
        adcResolutionSampleTimeOffset = DEVICE_ADC_RESOLUTION_10BIT_STIME_OFFSET;
        break;
    default:
        adcResolution = DEVICE_ADC_RESOLUTION_UKNOWN;
        signalResponse += "0";
        selection = "0";
        adcResolutionSampleTimeOffset = 0;
        break;
    }
    if(resolution != NULL)
    {
        *resolution = adcResolution;
    }
    emit sigResolutionObtained(signalResponse);
    obtainSamplingTime();
    dataProcessing->setResolution(adcResolution);
    m_params->setParamValue("adcResolution", selection);

    return true;
}

void Device::syncSamplesNoFromParameters()
{
    unsigned int packetSize;
    bool ok = false;

    if(m_params == NULL) return;

    packetSize = m_params->getParamValue("streamPacketSize").toUInt(&ok);
    if(!ok || packetSize == 0) return;
    if(packetSize == samplesNo) return;

    samplesNo = packetSize;
    dataProcessing->setSamplesNo(packetSize);
    energyPointProcessing->setSamplesNo(packetSize);
}

bool Device::setSamplesNo(unsigned int aSamplesNo)
{
    QString response;
    int streamID = m_params->getParamVariant("streamId").toInt();
    QString command = "device adc samplesno set -sid=" + QString::number(streamID) +" -value=" + QString::number(aSamplesNo);
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    //Parse response
    samplesNo = aSamplesNo;
    if(streamLink != NULL) streamLink->setPacketSize(aSamplesNo*2);
    dataProcessing->setSamplesNo(aSamplesNo);
    energyPointProcessing->setSamplesNo(aSamplesNo);
    m_params->setParamValue("streamPacketSize", QString::number(aSamplesNo));
    return true;
}

bool Device::setClockDiv(device_adc_clock_div_t clockDiv)
{
    QString response;
    int streamID = m_params->getParamVariant("streamId").toInt();
    QString command = "device adc chclkdiv set -sid=" + QString::number(streamID) + " -value=";
    switch(clockDiv)
    {
    case DEVICE_ADC_CLOCK_DIV_UKNOWN:
        return false;
        break;
    case DEVICE_ADC_CLOCK_DIV_1:
        command += "1";
        break;
    case DEVICE_ADC_CLOCK_DIV_2:
        command += "2";
        break;
    case DEVICE_ADC_CLOCK_DIV_4:
        command += "4";
        break;
    case DEVICE_ADC_CLOCK_DIV_8:
        command += "8";
        break;
    case DEVICE_ADC_CLOCK_DIV_16:
        command += "16";
        break;
    case DEVICE_ADC_CLOCK_DIV_32:
        command += "32";
        break;
    case DEVICE_ADC_CLOCK_DIV_64:
        command += "64";
        break;
    case DEVICE_ADC_CLOCK_DIV_128:
        command += "128";
        break;
    case DEVICE_ADC_CLOCK_DIV_256:
        command += "256";
        break;
    }
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    if(response != "OK"){
        return false;
    }
    adcClockingDiv = clockDiv;
    obtainSamplingTime();
    return true;
}

bool Device::getClockDiv(device_adc_clock_div_t *clockDiv)
{
    QString response;
    int streamID = m_params->getParamVariant("streamId").toInt();
    QString command = "device adc chclkdiv get -sid=" + QString::number(streamID);
    int tmpClkDiv;
    QString signalResponse =  "";
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    //Parse response
    tmpClkDiv = response.toInt();
    switch(tmpClkDiv)
    {
    case 1:
        adcClockingDiv = DEVICE_ADC_CLOCK_DIV_1;
        signalResponse = "1";
        break;
    case 2:
        adcClockingDiv = DEVICE_ADC_CLOCK_DIV_2;
        signalResponse = "2";
        break;
    case 4:
        adcClockingDiv = DEVICE_ADC_CLOCK_DIV_4;
        signalResponse = "4";
        break;
    case 8:
        adcClockingDiv = DEVICE_ADC_CLOCK_DIV_8;
        signalResponse = "8";
        break;
    case 16:
        adcClockingDiv = DEVICE_ADC_CLOCK_DIV_16;
        signalResponse = "16";
        break;
    case 32:
        adcClockingDiv = DEVICE_ADC_CLOCK_DIV_32;
        signalResponse = "32";
        break;
    case 64:
        adcClockingDiv = DEVICE_ADC_CLOCK_DIV_64;
        signalResponse = "64";
        break;
    case 128:
        adcClockingDiv = DEVICE_ADC_CLOCK_DIV_128;
        signalResponse = "128";
        break;
    default:
        adcClockingDiv = DEVICE_ADC_CLOCK_DIV_UKNOWN;
        signalResponse = "0";
        break;
    }
    if(clockDiv != NULL) *clockDiv = adcClockingDiv;
    emit sigClockDivObtained(signalResponse);
    obtainSamplingTime();
    return true;
}

bool Device::setChSampleTime(device_adc_ch_sampling_time_t sampleTime)
{
    QString response;
    int streamID = m_params->getParamVariant("streamId").toInt();
    QString command = "device adc chstime set -sid=" + QString::number(streamID) + " -value=";
    switch(sampleTime)
    {
    case DEVICE_ADC_SAMPLING_TIME_UKNOWN:
        return false;
        break;
    case DEVICE_ADC_SAMPLING_TIME_1C5:
        command += "1";
        adcSampleTimeOffset = 1.5;
        break;
    case DEVICE_ADC_SAMPLING_TIME_2C5:
        command += "2";
        adcSampleTimeOffset = 2.5;
        break;
    case DEVICE_ADC_SAMPLING_TIME_8C5:
        command += "8";
        adcSampleTimeOffset = 8.5;
        break;
    case DEVICE_ADC_SAMPLING_TIME_16C5:
        command += "16";
        adcSampleTimeOffset = 16.5;
        break;
    case DEVICE_ADC_SAMPLING_TIME_32C5:
        command += "32";
        adcSampleTimeOffset = 32.5;
        break;
    case DEVICE_ADC_SAMPLING_TIME_64C5:
        command += "64";
        adcSampleTimeOffset = 64.5;
        break;
    case DEVICE_ADC_SAMPLING_TIME_387C5:
        command += "387";
        adcSampleTimeOffset = 387.5;
        break;
    case DEVICE_ADC_SAMPLING_TIME_810C5:
        command += "810";
        adcSampleTimeOffset = 810.5;
        break;
    }
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    if(response != "OK"){
        return false;
    }
    adcChSamplingTime = sampleTime;
    obtainSamplingTime();
    return true;
}

bool Device::getChSampleTime(device_adc_ch_sampling_time_t *sampleTime)
{
    QString response;
    int streamID = m_params->getParamVariant("streamId").toInt();
    QString command = "device adc chstime get -sid=" + QString::number(streamID);
    int tmpChSTime;
    QString signalResponse =  "";
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    //Parse response
    tmpChSTime = response.toInt();
    switch(tmpChSTime)
    {
    case 1:
        adcChSamplingTime = DEVICE_ADC_SAMPLING_TIME_1C5;
        signalResponse      =   "1C5";
        adcSampleTimeOffset =   1.5;
        break;
    case 2:
        adcChSamplingTime = DEVICE_ADC_SAMPLING_TIME_2C5;
        signalResponse      =   "2C5";
        adcSampleTimeOffset =   2.5;
        break;
    case 8:
        adcChSamplingTime = DEVICE_ADC_SAMPLING_TIME_8C5;
        signalResponse      =   "8C5";
        adcSampleTimeOffset =   8.5;
        break;
    case 16:
        adcChSamplingTime = DEVICE_ADC_SAMPLING_TIME_16C5;
        signalResponse      =   "16C5";
        adcSampleTimeOffset =   16.5;
        break;
    case 32:
        adcChSamplingTime = DEVICE_ADC_SAMPLING_TIME_32C5;
        signalResponse      =   "32C5";
        adcSampleTimeOffset =   32.5;
        break;
    case 64:
        adcChSamplingTime = DEVICE_ADC_SAMPLING_TIME_64C5;
        signalResponse      =   "64C5";
        adcSampleTimeOffset =   64.5;
        break;
    case 128:
        adcChSamplingTime = DEVICE_ADC_SAMPLING_TIME_387C5;
        signalResponse      =   "387C5";
        adcSampleTimeOffset =   387.5;
        break;
    default:
        adcChSamplingTime = DEVICE_ADC_SAMPLING_TIME_810C5;
        signalResponse      =   "810C5";
        adcSampleTimeOffset =   810.5;
        break;
    }
    if(sampleTime != NULL) *sampleTime = adcChSamplingTime;
    emit sigChSampleTimeObtained(signalResponse);
    obtainSamplingTime();
    return true;
}

bool Device::setAvrRatio(device_adc_averaging_t averagingRatio)
{
    QString response;
    int streamID = m_params->getParamVariant("streamId").toInt();
    QString command = "device adc chavrratio set -sid=" + QString::number(streamID) + " -value=";
    switch(averagingRatio)
    {
    case DEVICE_ADC_AVERAGING_UKNOWN:
        return false;
        break;
    case DEVICE_ADC_AVERAGING_DISABLED:
        command += "1";
        break;
    case DEVICE_ADC_AVERAGING_2:
        command += "2";
        break;
    case DEVICE_ADC_AVERAGING_4:
        command += "4";
        break;
    case DEVICE_ADC_AVERAGING_8:
        command += "8";
        break;
    case DEVICE_ADC_AVERAGING_16:
        command += "16";
        break;
    case DEVICE_ADC_AVERAGING_32:
        command += "32";
        break;
    case DEVICE_ADC_AVERAGING_64:
        command += "64";
        break;
    case DEVICE_ADC_AVERAGING_128:
        command += "128";
        break;
    case DEVICE_ADC_AVERAGING_256:
        command += "256";
        break;
    case DEVICE_ADC_AVERAGING_512:
        command += "512";
        break;
    case DEVICE_ADC_AVERAGING_1024:
        command += "1024";
        break;
    }
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    if(response != "OK"){
        return false;
    }
    adcAveraging = averagingRatio;
    obtainSamplingTime();
    return true;
}

bool Device::getAvrRatio(device_adc_averaging_t *averagingRatio)
{
    QString response;
    int streamID = m_params->getParamVariant("streamId").toInt();
    QString command = "device adc chavrratio get -sid=" + QString::number(streamID);
    int tmpADCAvgRatio;
    QString signalResponse =  "";
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    //Parse response
    tmpADCAvgRatio = response.toInt();
    switch(tmpADCAvgRatio)
    {
    case 1:
        adcAveraging = DEVICE_ADC_AVERAGING_DISABLED;
        signalResponse = "1";
        break;
    case 2:
        adcAveraging = DEVICE_ADC_AVERAGING_2;
        signalResponse = "2";
        break;
    case 4:
        adcAveraging = DEVICE_ADC_AVERAGING_4;
        signalResponse = "4";
        break;
    case 8:
        adcAveraging = DEVICE_ADC_AVERAGING_8;
        signalResponse = "8";
        break;
    case 16:
        adcAveraging = DEVICE_ADC_AVERAGING_16;
        signalResponse = "16";
        break;
    case 32:
        adcAveraging = DEVICE_ADC_AVERAGING_32;
        signalResponse = "32";
        break;
    case 64:
        adcAveraging = DEVICE_ADC_AVERAGING_64;
        signalResponse = "64";
        break;
    case 128:
        adcAveraging = DEVICE_ADC_AVERAGING_128;
        signalResponse = "128";
        break;
    case 256:
        adcAveraging = DEVICE_ADC_AVERAGING_256;
        signalResponse = "256";
        break;
    case 512:
        adcAveraging = DEVICE_ADC_AVERAGING_512;
        signalResponse = "512";
        break;
    case 1024:
        adcAveraging = DEVICE_ADC_AVERAGING_1024;
        signalResponse = "1024";
        break;
    default:
        adcAveraging = DEVICE_ADC_AVERAGING_UKNOWN;
        signalResponse = "0";
        break;
    }
    if(averagingRatio != NULL) *averagingRatio = adcAveraging;
    emit sigAvgRatio(signalResponse);
    obtainSamplingTime();
    return true;
}
bool Device::setSamplingPeriod(QString time)
{
    int prescaller = 1;
    int period = 1;
    double rest = 1000;
    double tmprest = 1;
    double timeValue = time.toDouble();

    for(int i = 1; i < 65536; i++)
    {
        for(int j = 1; j < 65536; j++)
        {
            tmprest = (timeValue*(double)DEVICE_ADC_TIMER_INPUT_CLK/(double)1000000) - ((i+1.0)*(j+1.0));
            if(abs(tmprest) < abs(rest))
            {
                rest = abs(tmprest);
                prescaller = i;
                period = j;
            }
        }
        if(rest < 0.01) break;
    }
    QString response;
    int streamID = m_params->getParamVariant("streamId").toInt();
    QString command = "device adc speriod set -sid=" + QString::number(streamID) + " -period=" + QString::number(period) + " -prescaler=" + QString::number(prescaller) ;
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    if(response != "OK"){
        return false;
    }
    samplingPeriod = 1.0/(double)DEVICE_ADC_TIMER_INPUT_CLK*((double)prescaller+1)*((double)period+1)*1000; //ms
    dataProcessing->setSamplingPeriod(samplingPeriod*1000);
    return true;
}

bool Device::getSamplingPeriod(QString *time)
{
    QString response;
    int streamID = m_params->getParamVariant("streamId").toInt();
    QString command = "device adc speriod get -sid=" + QString::number(streamID);
    unsigned int tmpSTime;
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    //Parse response
    tmpSTime = response.toDouble();
    samplingPeriod = response.toDouble();
    if(time != NULL) *time = QString::number(tmpSTime);
    emit sigSampleTimeObtained(response);
    obtainSamplingTime();
    dataProcessing->setSamplingPeriod(samplingPeriod);
    return true;
}

bool Device::getCalParam()
{
    float vref, voff, vcor,coff, ccor;
    float dacoff = dataProcessing->getCalibrationData()->dacOffset;
    float daccor = dataProcessing->getCalibrationData()->dacCorrection;
    QString response;
    QString command = "device param cal get";

    if(!controlLink->executeCommand(command, &response, 1000))
        return false;

    QStringList tokens = response.split(" ", Qt::SkipEmptyParts);

    QMap<QString, float*> paramMap;
    paramMap["VREF"] = &vref;
    paramMap["VOFF"] = &voff;
    paramMap["VCOR"] = &vcor;
    paramMap["COFF"] = &coff;
    paramMap["CCOR"] = &ccor;
    paramMap["DACOFF"] = &dacoff;
    paramMap["DACCOR"] = &daccor;

    for(const QString &token : tokens)
    {
        QStringList pair = token.split("=");

        if(pair.size() != 2)
            continue;

        QString key = pair[0].trimmed();
        QString valueStr = pair[1].trimmed();

        if(paramMap.contains(key))
        {
            bool ok;
            float val = valueStr.toFloat(&ok);

            if(!ok)
                return false;

            *(paramMap[key]) = val;
        }
    }

    // Provera da li su svi parametri popunjeni (opciono ali preporučeno)

    dataProcessing->setCalibrationData(vref, voff, vcor, coff, ccor);
    dataProcessing->getCalibrationData()->dacOffset = dacoff;
    dataProcessing->getCalibrationData()->dacCorrection = daccor;
    m_params->setParamValue("loadDacOffset", QString::number(dacoff));
    m_params->setParamValue("loadDacCor", QString::number(daccor));
    m_params->setParamValue("adcVRef", QString::number(vref));
    m_params->setParamValue("adcVOff", QString::number(voff));
    m_params->setParamValue("adcVCor", QString::number(vcor));
    m_params->setParamValue("adcVCOffset", QString::number(coff));
    m_params->setParamValue("adcCCor", QString::number(ccor));
    emit sigCalParamObtained(vref, voff, vcor, coff, ccor);
    return true;
}

bool Device::setCalParam()
{
    QString response;
    float vref = dataProcessing->getCalibrationData()->adcVoltageRef;
    float voff = dataProcessing->getCalibrationData()->voltageOff;
    float vcor = dataProcessing->getCalibrationData()->voltageCorr;
    float coff = dataProcessing->getCalibrationData()->voltageCurrOffset;
    float ccor = dataProcessing->getCalibrationData()->currentCorrection;
    float dacoff = dataProcessing->getCalibrationData()->dacOffset;
    float daccor = dataProcessing->getCalibrationData()->dacCorrection;

    QString command = QString("device param cal set -vref=%1 -voff=%2 -vcor=%3 -coff=%4 -ccor=%5 -dacoff=%6 -daccor=%7")
            .arg(vref, 0, 'f', 4)
            .arg(voff, 0, 'f', 4)
            .arg(vcor, 0, 'f', 4)
            .arg(coff, 0, 'f', 4)
            .arg(ccor, 0, 'f', 4)
            .arg(dacoff, 0, 'f', 4)
            .arg(daccor, 0, 'f', 4);

    if(!controlLink->executeCommand(command, &response, 1000))
        return false;

    if(response.trimmed() != "OK")
        return false;

    m_params->setParamValue("adcVRef", QString::number(vref));
    m_params->setParamValue("adcVOff", QString::number(voff));
    m_params->setParamValue("adcVCor", QString::number(vcor));
    m_params->setParamValue("adcVCOffset", QString::number(coff));
    m_params->setParamValue("adcCCor", QString::number(ccor));
    m_params->setParamValue("loadDacOffset", QString::number(dacoff));
    m_params->setParamValue("loadDacCor", QString::number(daccor));
    return true;
}

bool Device::storeParam()
{
    QString response;
    QString command = "device param store";
    if(!controlLink->executeCommand(command, &response, 5000)) return false;
    return true;
}

bool Device::reset()
{
    QString response;
    QString command = "device reset";
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    return true;
}
bool Device::getShuntParam()
{
    float shunt = 0.0f;

    QString response;
    QString command = "device param shunt get";

    if(!controlLink->executeCommand(command, &response, 1000))
        return false;

    // Očekivano: "SHUNT=0.045"
    QStringList tokens = response.split(" ", Qt::SkipEmptyParts);

    for(const QString &token : tokens)
    {
        QStringList pair = token.split("=");

        if(pair.size() != 2)
            continue;

        QString key = pair[0].trimmed();
        QString valueStr = pair[1].trimmed();

        if(key == "SHUNT")
        {
            bool ok;
            shunt = valueStr.toFloat(&ok);

            if(!ok)
                return false;

            dataProcessing->setShunt(shunt);
            m_params->setParamValue("shuntValue", QString::number(shunt));
            emit sigShuntParamObtained(shunt);
            return true;
        }
    }

    return false;
}
bool Device::getGainParam()
{
    float gain = 0.0f;

    QString response;
    QString command = "device param gain get";

    if(!controlLink->executeCommand(command, &response, 1000))
        return false;

    // Očekivano: "GAIN=10.0"
    QStringList tokens = response.split(" ", Qt::SkipEmptyParts);

    for(const QString &token : tokens)
    {
        QStringList pair = token.split("=");

        if(pair.size() != 2)
            continue;

        QString key = pair[0].trimmed();
        QString valueStr = pair[1].trimmed();

        if(key == "GAIN")
        {
            bool ok;
            gain = valueStr.toFloat(&ok);

            if(!ok)
                return false;

            dataProcessing->setGain(gain);
            m_params->setParamValue("gainValue", QString::number(gain));
            emit sigGainParamObtained(gain);
            return true;
        }
    }

    return false;
}


bool Device::getMAC()
{
    QString response;
    QString command = "device ipinfo mac get";

    if(!controlLink->executeCommand(command, &response, 1000))
        return false;

    QString value = response.trimmed();

    if(value.isEmpty())
        return false;

    m_params->setParamValue("deviceMac", value);
    emit sigMACObtained(value);

    return true;
}

bool Device::setDeviceIp(QString value)
{
    QString response;
    QString command = "device ipinfo ip set -value=" + value;
    if(controlLink == NULL) return false;
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    if(response != "OK") return false;
    m_params->setParamValue("deviceIp", value);
    return true;
}

bool Device::getDeviceIp()
{
    QString response;
    QString command = "device ipinfo ip get";
    if(controlLink == NULL) return false;
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    QString value = response.trimmed();
    if(value.isEmpty()) return false;
    m_params->setParamValue("deviceIp", value);
    return true;
}

bool Device::setDeviceNetmask(QString value)
{
    QString response;
    QString command = "device ipinfo netmask set -value=" + value;
    if(controlLink == NULL) return false;
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    if(response != "OK") return false;
    m_params->setParamValue("deviceNetmask", value);
    return true;
}

bool Device::getDeviceNetmask()
{
    QString response;
    QString command = "device ipinfo netmask get";
    if(controlLink == NULL) return false;
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    QString value = response.trimmed();
    if(value.isEmpty()) return false;
    m_params->setParamValue("deviceNetmask", value);
    return true;
}

bool Device::setDeviceGateway(QString value)
{
    QString response;
    QString command = "device ipinfo gateway set -value=" + value;
    if(controlLink == NULL) return false;
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    if(response != "OK") return false;
    m_params->setParamValue("deviceGateway", value);
    return true;
}

bool Device::getDeviceGateway()
{
    QString response;
    QString command = "device ipinfo gateway get";
    if(controlLink == NULL) return false;
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    QString value = response.trimmed();
    if(value.isEmpty()) return false;
    m_params->setParamValue("deviceGateway", value);
    return true;
}

bool Device::getHWSerial()
{
    QString response;
    QString command = "device hwserial get";

    if(!controlLink->executeCommand(command, &response, 1000))
        return false;

    QString value = response.trimmed();

    if(value.isEmpty())
        return false;


    m_params->setParamValue("deviceSerial", value);
    emit sigHWSerialObtained(value);

    return true;
}

bool Device::getSWSerial()
{
    QString response;
    QString command = "device swserial get";

    if(!controlLink->executeCommand(command, &response, 1000))
        return false;

    QString value = response.trimmed();

    if(value.isEmpty())
        return false;

    m_params->setParamValue("fwVersion", value);
    emit sigSWSerialObtained(value);

    return true;
}



bool Device::setVOffset(QString off)
{
    QString response;
    int streamID = m_params->getParamVariant("streamId").toInt();
    QString command = "device adc voffset set -sid=" + QString::number(streamID) + " -value=";
    command += off;
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    if(response != "OK"){
        return false;
    }
    voltageOffset = off;
    return true;
}

bool Device::getVOffset(QString *off)
{
    QString response;
    int streamID = m_params->getParamVariant("streamId").toInt();
    QString command = "device adc voffset get -sid=" + QString::number(streamID);
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    //Parse response
    voltageOffset = response;
    if(off != NULL) *off = voltageOffset;
    emit sigVOffsetObtained(response);
    return true;
}

bool Device::setCOffset(QString off)
{
    QString response;
    int streamID = m_params->getParamVariant("streamId").toInt();
    QString command = "device adc coffset set -sid=" + QString::number(streamID) + " -value=";
    command += off;
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    if(response != "OK"){
        return false;
    }
    currentOffset = off;
    return true;
}

bool Device::getCOffset(QString *off)
{
    QString response;
    int streamID = m_params->getParamVariant("streamId").toInt();
    QString command = "device adc coffset get -sid=" + QString::number(streamID);
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    //Parse response
    currentOffset = response;
    if(off != NULL) *off = currentOffset;
    emit sigCOffsetObtained(response);
    return true;
}

bool Device::setUVoltageValue(float value)
{
    QString response;
    QString command = "device uvoltage value set -value=" + QString::number(value, 'g', 4);

    if(controlLink == NULL) return false;
    if(!controlLink->executeCommand(command, &response, 1000)) return false;

    if(response != "OK") return false;

    m_params->setParamValue("underVoltageValue", QString::number(value));


    return true;
}

bool Device::getUVoltageValue(float *value)
{
    QString response;
    QString command = "device uvoltage value get";

    if(!controlLink->executeCommand(command, &response, 1000)) return false;

    float tmp = response.toFloat();

    if(value != nullptr) *value = tmp;

    m_params->setParamValue("underVoltageValue", QString::number(tmp));
    emit sigUVoltageValueObtained(tmp);

    return true;
}
bool Device::setOVoltageValue(float value)
{
    QString response;
    QString command = "device ovoltage value set -value=" + QString::number(value, 'g', 4);

    if(controlLink == NULL) return false;
    if(!controlLink->executeCommand(command, &response, 1000)) return false;

    if(response != "OK") return false;


    m_params->setParamValue("overVoltageValue", QString::number(value));

    return true;
}

bool Device::getOVoltageValue(float *value)
{
    QString response;
    QString command = "device ovoltage value get";

    if(!controlLink->executeCommand(command, &response, 1000)) return false;

    float tmp = response.toFloat();

    if(value != nullptr) *value = tmp;

    m_params->setParamValue("overVoltageValue", QString::number(tmp));
    emit sigOVoltageValueObtained(tmp);

    return true;
}
bool Device::setOCurrentValue(int value)
{
    QString response;
    QString command = "device ocurrent value set -value=" + QString::number(value);

    if(controlLink == NULL) return false;
    if(!controlLink->executeCommand(command, &response, 1000)) return false;

    if(response != "OK") return false;

    m_params->setParamValue("overCurrentValue", QString::number(value));
    return true;
}

bool Device::getOCurrentValue(int *value)
{
    QString response;
    QString command = "device ocurrent value get";

    if(!controlLink->executeCommand(command, &response, 1000)) return false;

    int tmp = response.toInt();

    if(value != nullptr) *value = tmp;

    m_params->setParamValue("overCurrentValue", QString::number(tmp));
    emit sigOCurrentValueObtained(tmp);

    return true;
}

bool Device::getBDSize(int *value)
{
    QString response;
    QString command = "device fsystem bd size get";

    if(!controlLink->executeCommand(command, &response, 1000)) return false;

    int tmp = response.toInt();

    if(value != nullptr) *value = tmp;

    m_params->setParamValue("bdSize", QString::number(tmp));
    emit sigBDSizeObtained(tmp);

    return true;
}

bool Device::getBDFContentFull(QString *content)
{
    if(controlLink == NULL || content == nullptr)
        return false;

    int bdSize = m_params->getParamValue("bdSize").toInt();

    if(bdSize <= 0)
        return false;

    const int chunkSize = 512;
    QString fullContent = "";

    int i = 1;

    for(int offset = 0; offset < bdSize; offset += chunkSize)
    {
        int currentSize = chunkSize;

        if((offset + currentSize) > bdSize)
        {
            currentSize = bdSize - offset;
        }

        QString command = "device fsystem bd read -offset=" +
                          QString::number(offset) +
                          " -size=" +
                          QString::number(currentSize);

        QString response;

        if(!controlLink->executeCommand(command, &response, 3000))
        {
            return false;
        }

        /* response je HEX payload */
        fullContent += response;

        emit sigBDChunkRead((float)i*((float)currentSize/(float)bdSize)*100);
        i++;

    }

    *content = fullContent;

    return true;
}

bool Device::getChargerBDContentFull(QString *content)
{
    if(controlLink == NULL || content == nullptr)
        return false;

    QString fullContent = "";

    int i = 1;

    QString command = "charger bd read";

    QString response;

    if(!controlLink->executeCommand(command, &response, 3000))
    {
        return false;
    }

    fullContent += response;

    *content = fullContent;

    return true;
}

bool Device::setChargerBDContent(QByteArray *content)
{
    if(controlLink == NULL || content == nullptr)
        return false;

    int totalBytes = content->size();

    if(totalBytes == 0)
        return false;

    QByteArray command;
    command += "charger bd write";
    command += " -size=128";
    command += " -data=";
    command += *content;
    command += " \r\n";

    QString response;

    if(!controlLink->executeCommand(command, &response, 3000))
    {
        return false;
    }

    //emit sigBDChunkWrite((float)i*((float)currentBytes/(float)totalBytes)*100);

    return true;
}

bool Device::setBDFContent(QByteArray *content)
{
    if(controlLink == NULL || content == nullptr)
        return false;

    int totalBytes = content->size();

    if(totalBytes == 0)
        return false;

    const int chunkBytes = 256;
    int i = 1;

    for(int offset = 0; offset < totalBytes; offset += chunkBytes)
    {
        int currentBytes = chunkBytes;

        if((offset + currentBytes) > totalBytes)
        {
            currentBytes = totalBytes - offset;
        }

        QByteArray chunk = content->mid(offset, currentBytes);

        /* HEX encoding (KLJUČNO) */
        QByteArray hexData = chunk;

        /* formiranje komande kao QByteArray */
        QByteArray command;
        command += "device fsystem bd write -offset=";
        command += QByteArray::number(offset);
        command += " -size=";
        command += QByteArray::number(currentBytes);
        command += " -data=";
        command += hexData;
        command += " \r\n";

        QString response;

        if(!controlLink->executeCommand(command, &response, 3000))
        {
            return false;
        }

        emit sigBDChunkWrite((float)i*((float)currentBytes/(float)totalBytes)*100);
        i++;
    }

    return true;
}

bool Device::BDFormat()
{
    QString response;
    QString command = "device fsystem bd format";
    if(!controlLink->executeCommand(command, &response, 5000)) return false;
    return true;
}

bool Device::getADCInputClk(QString *clk)
{
    QString response;
    int streamID = m_params->getParamVariant("streamId").toInt();
    QString command = "device adc clk get -sid=" + QString::number(streamID);
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    //Parse response
    adcInputClk = response;
    adcInputClkValue = response.toDouble();
    if(clk != NULL) *clk = adcInputClk;
    emit sigAdcInputClkObtained(response);
    obtainSamplingTime();
    return true;
}

double Device::obtainSamplingTime()
{
    if(adc == DEVICE_ADC_INTERNAL)
    {
        adcSampleTime = (adcResolutionSampleTimeOffset + adcSampleTimeOffset)*(double)adcClockingDiv/adcInputClkValue*(double)adcAveraging*1000;
    }
    else
    {
        adcSampleTime = samplingPeriod/1000; //convert us to ms
    }
    emit sigSamplingTimeChanged(adcSampleTime);
    dataProcessing->setSamplingTime(adcSampleTime); // ms
    m_params->setParamValue("samplingPeriod", QString::number(samplingPeriod));
    return adcSampleTime;
}

bool Device::acquireDeviceConfiguration(device_adc_t aAdc)
{
    adc = aAdc;
    getDeviceNameFromDevice();
    getMAC();
    getDeviceIp();
    getDeviceNetmask();
    getDeviceGateway();
    getHWSerial();
    getSWSerial();
    getSamplingPeriod();
    getLoadStatus();
    getLoadCurrent();
    getBatStatus();
    getPPathStatus();
    getChargerConnectionStatus();
    getUVoltageStatus();
    getUVoltageValue();
    getOVoltageStatus();
    getOVoltageValue();
    getOCurrentStatus();
    getOCurrentValue();
    getBDSize();
    getChargerCurrent();
    getChargerTermCurrent();
    getChargerTermVoltage();
    getChargerMaxChargingCurrent();
    getCalParam();
    getShuntParam();
    getGainParam();
    if(adc == DEVICE_ADC_INTERNAL)
    {
        getResolution();
        getClockDiv();
        getChSampleTime();
        getVOffset();
        getCOffset();
        getAvrRatio();
        getADCInputClk();
        dataProcessing->setDeviceMode(DATAPROCESSING_DEVICE_MODE_INT);
    }
    else
    {
        getResolution();
        dataProcessing->setDeviceMode(DATAPROCESSING_DEVICE_MODE_EXT);
    }
    return true;
}

bool Device::setDataProcessingMaxNumberOfBuffers(unsigned int maxNumber)
{
    return dataProcessing->setNumberOfBuffersToCollect(maxNumber);
}

bool Device::setDataProcessingConsumptionType(dataprocessing_consumption_mode_t aConsumptionMode)
{
    return dataProcessing->setConsumptionMode(aConsumptionMode);
}

bool Device::setDataProcessingMeasurementType(dataprocessing_measurement_mode_t aMeasurementMode)
{
    return dataProcessing->setMeasurementMode(aMeasurementMode);
}

CalibrationData *Device::getCalibrationData()
{
    return dataProcessing->getCalibrationData();
}

void Device::calibrationUpdated()
{
    dataProcessing->calibrationDataUpdated();
}

bool Device::getChargerConnectionStatus(bool *status)
{
    QString response;
    QString command = "charger connection status get";

    if(!controlLink->executeCommand(command, &response, 10000))
        return false;

    chargerConnectionStatus = response.toDouble();

    if(status != NULL)
    {
        *status = chargerConnectionStatus;
    }

    emit sigChargerConnectionStatusObtained(chargerConnectionStatus);

    return true;
}

bool Device::setPPathStatus(bool status)
{
    QString response;
    QString command;
    if(status)
    {
        command = "device ppath enable";
    }
    else
    {
        command = "device ppath disable";
    }
    if(controlLink == NULL) return false;
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    if(response != "OK"){
        return false;
    }
    return true;
}

bool Device::getPPathStatus(bool *status)
{
    QString response;
    QString command = "device ppath get";
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    //Parse response
    ppathState = response.toDouble();
    if(status != NULL)*status = ppathState;
    emit sigPPathStateObtained(ppathState);
    return true;
}

bool Device::setBatStatus(bool status)
{
    QString response;
    QString command;
    if(status)
    {
        command = "device bat enable";
    }
    else
    {
        command = "device bat disable";
    }
    if(controlLink == NULL) return false;
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    if(response != "OK"){
        return false;
    }
    return true;
}

bool Device::getBatStatus(bool *status)
{
    QString response;
    QString command = "device bat get";
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    //Parse response
    batState = response.toDouble();
    if(status != NULL)*status = batState;
    emit sigBatStateObtained(batState);
    return true;
}

bool Device::setDACStatus(bool status)
{
    QString response;
    QString command = "device dac enable set -value=";
    if(status)
    {
        command += QString::number(1);
    }
    else
    {
        command += QString::number(0);
    }
    if(controlLink == NULL) return false;
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    if(response != "OK"){
        return false;
    }
    return true;
}

bool Device::getDACStatus(bool *status)
{
    QString response;
    QString command = "device dac state get";
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    //Parse response
    dacState = response.toDouble();
    if(status != NULL) *status = dacState;
    emit sigDACStateObtained(dacState);
    return true;
}

bool Device::setLoadStatus(bool status)
{
    QString response;
    QString command;
    if(status)
    {
         command = "device load enable";
    }
    else
    {
        command = "device load disable";
    }
    if(controlLink == NULL) return false;
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    if(response != "OK"){
        return false;
    }
    return true;
}

bool Device::getLoadStatus(bool *status)
{
    QString response;
    QString command = "device load get";
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    //Parse response
    loadState = response.toDouble();
    if(status != NULL) *status = loadState;
    emit sigLoadStateObtained(loadState);
    return true;
}
double Device::computeFittedValue(double current)
{
    // Coefficients derived from symbolic inverse
//    const double scale = 824022.56;
//    const double shift = 824027.57;
//    const double innerFactor = 2.1932e-6;

//    return scale * qSqrt(innerFactor * current + 1.0) - shift;
    const double scale = 1670467.39;
    const double shift = 1670471.97;
    const double innerFactor = 1.4243e-6;

    return scale * qSqrt(innerFactor * current + 1.0) - shift;
}
double  Device::computeFittedValueInverse(double current)
{
    // Quadratic coefficients from the fitted model
    const double a = 9.58636195e-06;
    const double b = 1.17902637;
    const double c = 3.34474657;
    return a*current*current + b*current + c;
//    const double a = 1.4149e-5;
//    const double b = 1.1733;
//    const double c = -2.0508;

//    return a * current * current + b * current + c;

}
bool Device::setLoadCurrent(int current)
{
    QString response;
    /*Current in mA. Firmware converts it to DAC value and applies it when DAC is enabled (Start)*/
    QString command = "device load current set -value=" + QString::number(current);
    if(controlLink == NULL) return false;
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    if(response != "OK"){
        return false;
    }
    return true;
}

bool Device::getLoadCurrent(int *current)
{
    QString response;
    QString command = "device load current get";
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    //Parse response
    loadValue = response.toInt();
    if(current != NULL) *current = loadValue;
    emit sigLoadCurrentObtained(loadValue);
    return true;
}

bool Device::setLoadWave(Waveform wave)
{
    QString response;
    QStringList commands = wave.getCommands();
    if(controlLink == NULL) return false;
    /*Wave commands are sent one by one: clear, chunks, counter*/
    for(int i = 0; i < commands.size(); i++)
    {
        response.clear();
        if(!controlLink->executeCommand(commands[i], &response, 1000)) return false;
        if(response != "OK") return false;
    }
    return true;
}

bool Device::setLoadWaveState(bool active)
{
    QString response;
    /*Firmware: 1 = LOAD_WAVE_STATE_ACTIVE, 2 = LOAD_WAVE_STATE_INACTIVE*/
    QString command = "device wave state set -value=" + QString::number(active ? 1 : 2);
    if(controlLink == NULL) return false;
    if(!controlLink->executeCommand(command, &response, 3000)) return false;
    if(response != "OK") return false;
    return true;
}

bool Device::clearLoadWave()
{
    QString response;
    QString command = "device wave clear";
    if(controlLink == NULL) return false;
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    if(response != "OK") return false;
    return true;
}

bool Device::setChargerStatus(bool status)
{
    QString response;
    QString command;
    if(status)
    {
         command = "charger charging enable";
    }
    else
    {
        command = "charger charging disable";
    }
    if(controlLink == NULL) return false;
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    if(response != "OK"){
        return false;
    }
    return true;
}

bool Device::getChargerStatus(bool *status)
{
    QString response;
    QString command = "charger state get";
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    //Parse response
    chargerState = response.toDouble();
    if(status != NULL) *status = chargerState;
    emit sigChargerStateObtained(chargerState);
    return true;
}

bool Device::setChargerCurrent(int current)
{
    QString response;
    QString command = "charger charging current set -value=" + QString::number(current);
    if(controlLink == NULL) return false;
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    if(response != "OK"){
        return false;
    }
    return true;
}

bool Device::getChargerCurrent(int *current)
{
    QString response;
    QString command = "charger charging current get";
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    //Parse response
    chargerCurrent = response.toInt();
    if(current != NULL) *current = chargerCurrent;
    emit sigChargerCurrentObtained(chargerCurrent);
    return true;
}

bool Device::setChargerTermCurrent(int current)
{
    QString response;
    QString command = "charger charging termcurrent set -value=" + QString::number(current);
    if(controlLink == NULL) return false;
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    if(response != "OK"){
        return false;
    }
    return true;
}

bool Device::getChargerTermCurrent(int *current)
{
    QString response;
    QString command = "charger charging termcurrent get";
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    //Parse response
    chargerTermCurrent = response.toInt();
    if(current != NULL) *current = chargerTermCurrent;
    emit sigChargerTermCurrentObtained(chargerTermCurrent);
    return true;
}

bool Device::setChargerMaxChargingCurrent(int current)
{
    QString response;
    QString command = "charger charging maxcurrent set -value=" + QString::number(current);
    if(controlLink == NULL) return false;
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    if(response != "OK"){
     return false;
    }
    return true;
}
bool Device::getChargerMaxChargingCurrent(int* current)
{
    QString response;
    QString command = "charger charging maxcurrent get";
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    //Parse response
    chargerTermCurrent = response.toInt();
    if(current != NULL) *current = chargerTermCurrent;
    emit sigChargerMaxChargingCurrentObtained(chargerTermCurrent);
    return true;
}

bool Device::setChargerTermVoltage(float voltage)
{
    QString response;
    QString command = "charger charging termvoltage set -value=" + QString::number(voltage,'g',3);
    if(controlLink == NULL) return false;
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    if(response != "OK"){
        return false;
    }
    return true;
}

bool Device::getChargerTermVoltage(float *voltage)
{
    QString response;
    QString command = "charger charging termvoltage get";
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    //Parse response
    chargerTermVoltage = response.toFloat();
    if(voltage != NULL) *voltage = chargerTermVoltage;
    emit sigChargerTermVoltageObtained(chargerTermVoltage);
    return true;
}

bool Device::getChargerHWSerial(QString* serial)
{
    QString response;
    QString command = "charger hwserial get";
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    //Parse response
    if(serial != NULL) *serial = response;
    emit sigChargerHWSerialObtained(response);
    return true;
}

bool Device::getChargerFWVersion(QString *version)
{
    QString response;
    QString command = "charger fwversion get";
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    //Parse response
    if(version != NULL) *version = response;
    emit sigChargerFWVersionObtained(response);
    return true;
}

bool Device::getChargerRegister(int reg, int* value)
{
    QString response;
    QString command = QString("charger reg read -reg=%1").arg(reg, 0, 16);
    if(controlLink == NULL) return false;
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    /* Firmware replies "OK: 0x<hex>" */
    int idx = response.indexOf("0x");
    if(idx < 0) return false;
    bool ok = false;
    int v = response.mid(idx + 2).trimmed().toInt(&ok, 16);
    if(!ok) return false;
    if(value != NULL) *value = v;
    return true;
}

bool Device::setChargerRegister(int reg, int value)
{
    QString response;
    QString command = QString("charger reg write -reg=%1 -value=%2").arg(reg, 0, 16).arg(value, 0, 16);
    if(controlLink == NULL) return false;
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    if(response != "OK") return false;
    return true;
}

void Device::onControlLinkAsyncMessage(QString message)
{
    /* Asynchronous status-link notifications pushed by the charger firmware,
     * e.g. "charger charging mode cc" on a charging-mode change. */
    QString m = message.trimmed();
    if(m.startsWith("charger charging mode"))
    {
        QString mode = m.section(' ', 3).trimmed();   /* word after "... mode " */
        emit sigChargerModeObtained(mode);
    }
    else if(m.startsWith("charger status stat0"))
    {
        /* "charger status stat0 N" - raw STAT0 register byte, pushed ~1 Hz. */
        bool ok = false;
        int stat0 = m.section(' ', 3).trimmed().toInt(&ok);
        if(ok) emit sigChargerStatusObtained(stat0);
    }
    else if(m.startsWith("bat voltage"))
    {
        /* "bat voltage N" where N is the raw 12-bit ADC count of PC3. */
        bool ok = false;
        quint16 raw = (quint16)m.section(' ', 2).trimmed().toUInt(&ok);
        if(ok)
        {
            /* Voltage at the ADC pin: Vpin = raw / 4095 * Vref (3.3 V).
             * The input is attenuated by an on-board resistive divider before
             * PC3, so the real input voltage is Vpin * DIVIDER_RATIO. */
            const double VREF           = 3.3;
            const double DIVIDER_RATIO  = 2.0;   /* /2 divider on PC3 */
            double vpin     = (double)raw / 4095.0 * VREF;
            double voltageV = vpin * DIVIDER_RATIO;
            emit sigChargerVoltageObtained(voltageV, raw);
        }
    }
}

int Device::getChargerEepromSize()
{
    if(controlLink == NULL) return -1;
    QString response;
    if(!controlLink->executeCommand(QString("charger bd size get"), &response, 1000)) return -1;
    bool ok = false;
    int sz = response.trimmed().toInt(&ok);
    return ok ? sz : -1;
}

bool Device::readChargerEeprom(QByteArray* out)
{
    if(controlLink == NULL || out == NULL) return false;
    /* Full board-data read via the binary response frame. */
    return controlLink->transferBdRead(out, 3000);
}

bool Device::writeChargerEeprom(const QByteArray& data)
{
    if(controlLink == NULL) return false;
    /* Full board-data write via the binary request frame. */
    return controlLink->transferBdWrite(data, 3000);
}

bool Device::formatChargerEeprom()
{
    if(controlLink == NULL) return false;
    QString response;
    if(!controlLink->executeCommand(QString("charger bd format"), &response, 5000)) return false;
    return (response == "OK");
}

bool Device::storeChargerConfig()
{
    if(controlLink == NULL) return false;
    QString response;
    if(!controlLink->executeCommand(QString("charger config store"), &response, 3000)) return false;
    return (response == "OK");
}

bool Device::startChargerVoltageStream()
{
    if(controlLink == NULL) return false;
    QString response;
    if(!controlLink->executeCommand(QString("charger voltage stream start"), &response, 1000)) return false;
    return (response == "OK");
}

bool Device::stopChargerVoltageStream()
{
    if(controlLink == NULL) return false;
    QString response;
    if(!controlLink->executeCommand(QString("charger voltage stream stop"), &response, 1000)) return false;
    return (response == "OK");
}

bool Device::getChargerVCal(double* gain)
{
    if(controlLink == NULL || gain == NULL) return false;
    QString response;
    if(!controlLink->executeCommand(QString("charger vcal get"), &response, 1000)) return false;
    bool ok = false;
    double g = response.trimmed().toDouble(&ok);
    if(!ok || g <= 0.0) return false;
    *gain = g;
    return true;
}

bool Device::setChargerVCal(double gain)
{
    if(controlLink == NULL) return false;
    QString response;
    QString command = "charger vcal set -value=" + QString::number(gain, 'f', 8);
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    return (response == "OK");
}

bool Device::latchTrigger()
{
    QString response;
    QString command = "device latch trigger";
    if(controlLink == NULL) return false;
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    if(response != "OK"){
        return false;
    }
    return true;
}

bool Device::getUVoltageStatus(bool *status)
{
    QString response;
    QString command = "device uvoltage state get";
    if(controlLink == NULL) return false;
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    //Parse response
    uvoltage = response.toDouble();
    if(status != NULL) *status = uvoltage;
    emit sigUVoltageObtained(uvoltage);
    return true;
}

bool Device::getOVoltageStatus(bool *status)
{
    QString response;
    QString command = "device ovoltage state get";
    if(controlLink == NULL) return false;
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    //Parse response
    ovoltage = response.toDouble();
    if(status != NULL) *status = ovoltage;
    emit sigOVoltageObtained(ovoltage);
    return true;
}

bool Device::getOCurrentStatus(bool *status)
{
    QString response;
    QString command = "device ocurrent state get";
    if(controlLink == NULL) return false;
    if(!controlLink->executeCommand(command, &response, 1000)) return false;
    //Parse response
    ocurrent = response.toDouble();
    if(status != NULL) *status = ocurrent;
    emit sigOCurrentObtained(ocurrent);
    return true;
}

void Device::onControlLinkConnected()
{
    emit sigControlLinkConnected();
}

void Device::onControlLinkDisconnected()
{
    if(streamLink != NULL)
    {
        streamLink->disable();
        delete streamLink;
        streamLink = NULL;
    }

    if(dataProcessing->getAcquisitionStatus() == DATAPROCESSING_ACQUISITION_STATUS_ACTIVE)
    {
        dataProcessing->setAcquisitionStatus(DATAPROCESSING_ACQUISITION_STATUS_INACTIVE);
        chargingAnalysis->clear();
        emit sigAcqusitionStopped();
    }

    emit sigControlLinkDisconnected();
}

void Device::onStatusLinkNewDeviceAdded(QString aDeviceIP)
{
    emit sigStatusLinkNewDeviceAdded(aDeviceIP);
}

void Device::onStatusKeepaliveTimeout()
{
    /* No status-link traffic (incl. keepalive) within the watchdog window.
       Report only once per down episode to avoid flooding the log over long
       (multi-day) outages; recovery is announced from onStatusLinkNewMessageReceived. */
    if(statusKeepaliveStaleReported) return;
    statusKeepaliveStaleReported = true;
    emit sigStatusLinkStale();
}

void Device::onStatusLinkNewMessageReceived(QString aDeviceIP, QString aMessage)
{
    /* Any traffic on the status link proves it is alive -> re-arm the watchdog
       and, if we had reported it stale, announce recovery once. */
    if(statusKeepaliveWatchdog) statusKeepaliveWatchdog->start();
    if(statusKeepaliveStaleReported)
    {
        statusKeepaliveStaleReported = false;
        emit sigStatusLinkRecovered();
    }

    QStringList messages = aMessage.split("\r\n", Qt::SkipEmptyParts);

    for (const QString &message : messages)
    {
        /* Firmware status-link keepalive probe - silently ignored. It still
           re-armed the watchdog (at the top of this function), so a healthy
           link produces no log; only a stale/lost link is reported. */
        if (message.contains("__ka__"))
            continue;

        if (!message.isEmpty() && message[0] == 1)  // First character '1'
        {
            QString content = message.mid(1).trimmed();  // Skip first character and trim

            if (content.startsWith("uvoltage ", Qt::CaseInsensitive))
            {
                QString action = content.mid(QString("uvoltage ").length()).trimmed();

                if (action.compare("enabled", Qt::CaseInsensitive) == 0)
                    emit sigUVoltageObtained(true);
                else
                    emit sigUVoltageObtained(false);
            }
            if (content.startsWith("ovoltage ", Qt::CaseInsensitive))
            {
                QString action = content.mid(QString("uvoltage ").length()).trimmed();

                if (action.compare("enabled", Qt::CaseInsensitive) == 0)
                    emit sigOVoltageObtained(true);
                else
                    emit sigOVoltageObtained(false);
            }
            if (content.startsWith("ocurrent ", Qt::CaseInsensitive))
            {
                QString action = content.mid(QString("ocurrent ").length()).trimmed();

                if (action.compare("enabled", Qt::CaseInsensitive) == 0)
                    emit sigOCurrentObtained(true);
                else
                    emit sigOCurrentObtained(false);
            }
            else if (content.compare("charger charging done", Qt::CaseInsensitive) == 0)
            {
                emit sigChargingDone();
            }
            else if (content.compare("load wave stopped", Qt::CaseInsensitive) == 0)
            {
                emit sigLoadWaveStopped();
            }
            else if(content.compare("charger connection connected", Qt::CaseInsensitive) == 0)
            {
                emit sigChargerConnectionStatusObtained(true);
            }
            else if(content.compare("charger connection disconnected", Qt::CaseInsensitive) == 0)
            {
                emit sigChargerConnectionStatusObtained(false);
            }
        }
        else
        {
            QString content = message;
            if(!content.isEmpty() && content[0] == QChar(0))
            {
                content = content.mid(1);
            }
            emit sigStatusLinkNewMessageReceived(aDeviceIP, content.trimmed());
        }
    }
}

void Device::onEPLinkNewDeviceAdded(QString aDeviceIP)
{

}

void Device::onEPLinkNewMessageReceived(QString aDeviceIP, QString aMessage)
{

}

void Device::onNewVoltageCurrentSamplesReceived(QVector<double> voltage, QVector<double> current, QVector<double> voltageKeys, QVector<double> currentKeys)
{
    emit sigVoltageCurrentSamplesReceived(voltage, current, voltageKeys, currentKeys);
}

void Device::onNewSamplesBuffersProcessingStatistics(double dropRate,  unsigned int dropPacketsNo, unsigned int fullReceivedBuffersNo, unsigned int lastBufferID, unsigned short ebp)
{
    emit sigNewSamplesBuffersProcessingStatistics(dropRate, dropPacketsNo, fullReceivedBuffersNo, lastBufferID, ebp);
}

void Device::onNewConsumptionDataReceived(QVector<double> consumption, QVector<double> keys, dataprocessing_consumption_mode_t mode)
{
    emit sigNewConsumptionDataReceived(consumption, keys, mode);
}

void Device::onNewStatisticsReceived(dataprocessing_dev_info_t voltageStat, dataprocessing_dev_info_t currentStat, dataprocessing_dev_info_t consumptioStat)
{
    emit sigNewStatisticsReceived(voltageStat, currentStat, consumptioStat);
}

void Device::onNewEBP(QVector<double> ebpValues, QVector<double> ebpKeys)
{
    emit sigNewEBP(ebpValues, ebpKeys);
}

void Device::onNewEBPFull(double value, double key, QString name)
{
    if((dataProcessing->getAcquisitionStatus() == DATAPROCESSING_ACQUISITION_STATUS_ACTIVE) && (epEnabled == true))
    {
        emit sigNewEBPFull(value, key, name);
    }
}

void Device::onChargingStatusChanged(charginganalysis_status_t status)
{
    emit sigChargingStatusChanged(status);
}
