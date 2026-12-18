#include <QMessageBox>
#include <QTimer>
#include <QFile>
#include <QTextStream>
#include "Processing/batteryparamsextraction.h"

#define DEVICECONTAINER_RELAX_SAMPLES_MAX      2000000
#define DEVICECONTAINER_RELAX_CHECK_PERIOD     500.0
#define DEVICECONTAINER_UV_WATCH_GRACE_MS      60000
#define DEVICECONTAINER_UV_WATCH_POLL_MS       5000
#define DEVICECONTAINER_UV_WATCH_POLLS         6
#define DEVICECONTAINER_DIR_STRUCTURE_VERSION  "1"
#include <devicecontainer.h>
#include "devicecontainer.h"

DeviceContainer::DeviceContainer(QObject *parent,
                                 DeviceWnd* aDeviceWnd,
                                 Device* aDevice,
                                 ApplicationParameters* appParam,
                                 QDockWidget* dock)
    : QObject{parent}
{
    deviceWnd       = aDeviceWnd;
    device          = aDevice;
    log             = new Log();
    fileProcessing  = new FileProcessing();
    batteryParamsExtraction = new BatteryParamsExtraction(this);
    connect(batteryParamsExtraction, &BatteryParamsExtraction::sigCycleFinished,
            this, &DeviceContainer::onBatParamCycleFinished);
    samplingPeriodMs = 0;
    uVoltageActive = false;
    uVoltageThreshold = 0;
    uvWatchActive = false;
    uvWatchHandled = false;
    uvWatchPhase = 0;
    uvWatchPollsLeft = 0;
    uvWatchTimer = new QTimer(this);
    uvWatchTimer->setSingleShot(true);
    connect(uvWatchTimer, &QTimer::timeout, this, &DeviceContainer::onUvWatchTimeout);
    oVoltageActive = false;
    oCurrentActive = false;
    batParamRelaxEnabled = false;
    batParamRelaxThreshold = 0;
    batParamRelaxWindow = 0;
    batParamRelaxFilter = 0;
    batParamAverageSum = 0;
    batParamAverageFirst = 0;
    batParamRelaxPassesDone = 0;
    batParamRelaxPauseActive = false;
    batParamRelaxRunning = false;
    batParamRelaxRestarting = false;
    batParamExtractionRunning = false;
    batParamProcedureActive = false;

    profileAnalysisType = "";
    profileBatteryName = "";
    profileBatteryCapacity = "";
    profileTypeWritten = false;

    batParamUVFinal = false;
    batParamLastSampleKey = 0;

    batParamGuardMs = 0;
    batParamSocStart = 100;
    batParamDischargedmAh = 0;
    batParamTrackLastKey = 0;
    batParamCurrentRegion = -1;
    batParamPendingRegion = -1;

    chargeMarkersEnabled = false;
    chargeMarkerActive = false;
    chargeMarkerStartPlaced = false;
    chargeMarkerCharge = 0;
    chargeMarkerStartKey = 0;
    chargeMarkerLastKey = 0;
    chdischInitActive = false;
    initMarkerActive = false;
    initMarkerStartPlaced = false;
    initMarkerLastKey = 0;
    dischargeMarkerActive = false;
    dischargeMarkerStartPlaced = false;
    dischargeMarkerLastKey = 0;
    chargeCycleCounter = 0;
    batteryParamsWnd = NULL;
    qRegisterMetaType<batteryparams_cycle_t>("batteryparams_cycle_t");
    log->assignLogWidget(deviceWnd->getLogWidget());
    connect(deviceWnd->getLogDock(), SIGNAL(sigFilterChanged(int)), log, SLOT(setFilter(int)));
    connect(deviceWnd->getLogDock(), SIGNAL(sigClearRequested()), log, SLOT(clear()));
    connect(deviceWnd->getLogDock(), SIGNAL(sigFollowOutputChanged(bool)), log, SLOT(setFollowOutput(bool)));
    log->setFollowOutput(deviceWnd->getLogDock()->getFollowOutput());
    m_AppParamsRef  = appParam;
    consumptionProfileName = "";
    consumptionProfileNameSet = false;
    consumptionProfileNameExists = false;
    prvCycleRollPending = false;
    prvCycleRollPath = "";
    prvCycleRollNumber = -1;
    globalSaveToFileEnabled   = false;
    epEnabled           = false;
    m_dock              = dock;

    elapsedTime     = 0;
    timer           = new QTimer();

    connect(timer,      SIGNAL(timeout()),                                           this, SLOT(onTimeout()));


    /*Device window signals*/
    connect(deviceWnd,  SIGNAL(sigWndClosed()),                                     this, SLOT(onDeviceWndClosed()));
    connect(deviceWnd,  SIGNAL(sigSaveToFileEnabled(bool)),                         this, SLOT(onDeviceWndSaveToFileChanged(bool)));
    connect(deviceWnd,  SIGNAL(sigEPEnable(bool)),                                  this, SLOT(onDeviceWndEPEnable(bool)));
    connect(deviceWnd,  SIGNAL(sigNewControlMessageRcvd(QString)),                  this, SLOT(onConsoleWndMessageRcvd(QString)));
    connect(deviceWnd,  SIGNAL(sigSamplesNoChanged(unsigned int)),                  this, SLOT(onDeviceWndSamplesNoChanged(unsigned int)));
    connect(deviceWnd,  SIGNAL(sigSamplingPeriodChanged(QString)),                  this, SLOT(onDeviceWndSamplingPeriodChanged(QString)));
    connect(deviceWnd,  SIGNAL(sigNewInterfaceSelected(QString)),                   this, SLOT(onDeviceWndInterfaceChanged(QString)));
    connect(deviceWnd,  SIGNAL(sigStartAcquisition()),                              this, SLOT(onDeviceWndAcquisitionStart()));
    connect(deviceWnd,  SIGNAL(sigStopAcquisition()),                               this, SLOT(onDeviceWndAcquisitionStop()));
    connect(deviceWnd,  SIGNAL(sigPauseAcquisition()),                              this, SLOT(onDeviceWndAcquisitionPause()));
    connect(deviceWnd,  SIGNAL(sigRefreshAcquisition()),                            this, SLOT(onDeviceWndAcquisitionRefresh()));
    connect(deviceWnd,  SIGNAL(sigMaxNumberOfBuffersChanged(uint)),                 this, SLOT(onDeviceWndMaxNumberOfBuffersChanged(uint)));
    connect(deviceWnd,  SIGNAL(sigConsumptionTypeChanged(QString)),                 this, SLOT(onDeviceWndConsumptionTypeChanged(QString)));
    connect(deviceWnd,  SIGNAL(sigMeasurementTypeChanged(QString)),                 this, SLOT(onDeviceWndMeasurementTypeChanged(QString)));
    connect(deviceWnd,  SIGNAL(sigConsumptionProfileNameChanged(QString)),          this, SLOT(onDeviceWndConsumptionProfileNameChanged(QString)));
    connect(deviceWnd,  SIGNAL(sigProfileAnalysisTypeChanged(QString,QString,QString)), this, SLOT(onDeviceWndProfileAnalysisTypeChanged(QString,QString,QString)));
    connect(deviceWnd,  SIGNAL(sigCalibrationUpdated()),                            this, SLOT(onDeviceWndCalibrationUpdated()));
    connect(deviceWnd,  SIGNAL(sigCalibrationStoreRequest()),                       this, SLOT(onDeviceWndCalibrationStoreRequest()));
    connect(deviceWnd,  SIGNAL(sigAutoCalApplyCalibration()),                       this, SLOT(onDeviceWndAutoCalApply()));
    connect(deviceWnd,  SIGNAL(sigAutoCalSetLoadCurrent(int)),                      this, SLOT(onDeviceWndAutoCalSetLoadCurrent(int)));
    connect(deviceWnd,  SIGNAL(sigAutoCalSetLoadEnabled(bool)),                     this, SLOT(onDeviceWndAutoCalSetLoadEnabled(bool)));
    connect(deviceWnd,  SIGNAL(sigAutoCalResetProtection()),                        this, SLOT(onDeviceWndAutoCalResetProtection()));

    connect(deviceWnd,  SIGNAL(sigLoadStatusChanged(bool)),                         this, SLOT(onDeviceWndLoadStatusChanged(bool)));
    connect(deviceWnd,  SIGNAL(sigPPathStatusChanged(bool)),                        this, SLOT(onDeviceWndPPathStatusChanged(bool)));
    connect(deviceWnd,  SIGNAL(sigBatteryStatusChanged(bool)),                      this, SLOT(onDeviceWndBatteryStatusChanged(bool)));
    connect(deviceWnd,  SIGNAL(sigResetProtection()),                               this, SLOT(onDeviceWndResetProtection()));
    connect(deviceWnd,  SIGNAL(sigLoadCurrentStatusChanged(bool)),                  this, SLOT(onDeviceWndLoadCurrentSetStatus(bool)));
    connect(deviceWnd,  SIGNAL(sigLoadCurrentChanged(unsigned int)),                this, SLOT(onDeviceWndLoadCurrentSetValue(unsigned int)));
    connect(deviceWnd,  &DeviceWnd::sigLoadWaveChanged,                              this, &DeviceContainer::onDeviceWndLoadWaveSet);
    connect(deviceWnd,  &DeviceWnd::sigLoadWaveStatusChanged,                        this, &DeviceContainer::onDeviceWndLoadWaveSetStatus);
    connect(deviceWnd,  &DeviceWnd::sigBatParamViewRequested,                        this, &DeviceContainer::onDeviceWndBatParamViewRequested);
    connect(deviceWnd,  &DeviceWnd::sigBatParamProcedureActive,                      this, &DeviceContainer::onDeviceWndBatParamProcedureActive);
    connect(deviceWnd,  &DeviceWnd::sigBatParamCapacityChanged,                      this, &DeviceContainer::onDeviceWndBatParamCapacityChanged);
    connect(deviceWnd,  &DeviceWnd::sigBatParamRelaxationChanged,                    this, &DeviceContainer::onDeviceWndBatParamRelaxationChanged);
    connect(deviceWnd,  &DeviceWnd::sigBatParamExtractionRunning,                    this, &DeviceContainer::onDeviceWndBatParamExtractionRunning);
    connect(deviceWnd,  &DeviceWnd::sigLoadWaveClear,                                this, &DeviceContainer::onDeviceWndLoadWaveClear);
    connect(deviceWnd,  SIGNAL(sigChargingCurrentStatusChanged(bool)),              this, SLOT(onDeviceWndChargingCurrentSetStatus(bool)));
    connect(deviceWnd,  &DeviceWnd::sigChargeMarkersEnabled,                        this, &DeviceContainer::onDeviceWndChargeMarkersEnabled);
    connect(deviceWnd,  SIGNAL(sigChargingCurrentChanged(unsigned int)),            this, SLOT(onDeviceWndChargingCurrentSetValue(unsigned int)));
    connect(deviceWnd,  SIGNAL(sigChargingTermCurrentChanged(unsigned int)),        this, SLOT(onDeviceWndChargingTermCurrentSetValue(unsigned int)));
    connect(deviceWnd,  SIGNAL(sigChargingTermVoltageChanged(float)),               this, SLOT(onDeviceWndChargingTermVoltageSetValue(float)));
    connect(deviceWnd,  SIGNAL(sigChDschSaveToFileToggled(bool)),                   this, SLOT(onDeviceWndChDschSaveToFileChanged(bool)));
    connect(deviceWnd,  SIGNAL(sigChDschAcqControl(int,int)),                       this, SLOT(onDeviceWndChDschAcqControl(int,int)));
    connect(deviceWnd,  SIGNAL(sigChDschProgramInfo(QString)),                      this, SLOT(onDeviceWndChDschProgramInfo(QString)));
    connect(deviceWnd,  &DeviceWnd::sigChDschTimingInfo, this, [this](QString line){
        if(consumptionProfileNameSet) fileProcessing->appendSummaryFile(line);
    });
    connect(device,     SIGNAL(sigStatusLinkStale()),                               this, SLOT(onDeviceStatusLinkStale()));
    connect(device,     &Device::sigStatusLinkRecovered, this, [this](){
        log->printLogMessage("Status link recovered (keepalive/traffic resumed)", LOG_MESSAGE_TYPE_INFO);
    });
    connect(deviceWnd,  SIGNAL(sigChDschInitActive(bool)),                          this, SLOT(onDeviceWndChDschInitActive(bool)));
    connect(deviceWnd,  SIGNAL(sigChDschDischargeActive(bool)),                     this, SLOT(onDeviceWndChDschDischargeActive(bool)));

    /*Device signals*/
    connect(device,     SIGNAL(sigControlLinkConnected()),                          this, SLOT(onDeviceControlLinkConnected()));
    connect(device,     SIGNAL(sigControlLinkDisconnected()),                       this, SLOT(onDeviceControlLinkDisconnected()));
    connect(device,     SIGNAL(sigStatusLinkNewDeviceAdded(QString)),               this, SLOT(onDeviceStatusLinkNewDeviceAdded(QString)));
    connect(device,     SIGNAL(sigStatusLinkNewMessageReceived(QString,QString)),   this, SLOT(onDeviceStatusLinkNewMessageReceived(QString,QString)));
    connect(device,     SIGNAL(sigNewResponseReceived(QString, bool)),              this, SLOT(onDeviceHandleControlMsgResponse(QString, bool)));
    connect(device,     SIGNAL(sigSampleTimeObtained(QString)),                     this, SLOT(onDeviceSamplingPeriodObtained(QString)));
    connect(device,     SIGNAL(sigSamplingTimeChanged(double)),                     this, SLOT(onDeviceSamplingTimeChanged(double)));
    connect(device,     SIGNAL(sigAcqusitionStarted()),                             this, SLOT(onDeviceAcquisitonStarted()));
    connect(device,     SIGNAL(sigAcqusitionStopped()),                             this, SLOT(onDeviceAcquisitonStopped()));
    connect(device,     &Device::sigAcquisitionCounterReset,                        this, &DeviceContainer::onAcquisitionCounterReset);

    connect(device,     SIGNAL(sigPPathStateObtained(bool)),                        this,  SLOT(onDevicePPathStateObtained(bool)));
    connect(device,     SIGNAL(sigBatStateObtained(bool)),                          this,  SLOT(onDeviceBatStateObtained(bool)));
    connect(device,     SIGNAL(sigLoadStateObtained(bool)),                         this,  SLOT(onDeviceLoadStateObtained(bool)));
    connect(device,     SIGNAL(sigLoadCurrentObtained(int )),                       this,  SLOT(onDeviceLoadCurrentObtained(int)));
    connect(device,     SIGNAL(sigDACStateObtained(bool)),                          this,  SLOT(onDeviceDACStateObtained(bool)));
    connect(device,     SIGNAL(sigOVoltageObtained(bool)),                          this,  SLOT(onDeviceOVoltageObtained(bool)));
    connect(device,     SIGNAL(sigUVoltageObtained(bool)),                          this,  SLOT(onDeviceUVoltageObtained(bool)));
    connect(device,     SIGNAL(sigOCurrentObtained(bool)),                          this,  SLOT(onDeviceOCurrentObtained(bool)));
    connect(device,     SIGNAL(sigChargerConnectionStatusObtained(bool)),           this,  SLOT(onDeviceChargerConnectionStatusOntained(bool)));

    connect(device,     SIGNAL(sigChargerCurrentObtained(int )),                    this,  SLOT(onDeviceChargerCurrentObtained(int)));
    connect(device,     SIGNAL(sigChargerTermCurrentObtained(int )),                this,  SLOT(onDeviceChargerTermCurrentObtained(int)));
    connect(device,     SIGNAL(sigChargerTermVoltageObtained(float )),              this,  SLOT(onDeviceChargerTermVoltageObtained(float)));
    connect(device,     SIGNAL(sigChargerMaxChargingCurrentObtained(int )),         this,  SLOT(onDeviceChargerMaxCurrentObtained(int)));
    connect(device,     SIGNAL(sigChargingDone()),                                  this,  SLOT(onDeviceChargingDone()));
    connect(device,     &Device::sigLoadWaveStopped,                                this,  &DeviceContainer::onDeviceLoadWaveStopped);


    connect(device,     SIGNAL(sigChargerHWSerialObtained(QString)),                this,  SLOT(onDeviceChargerHWSerialObtained(QString)));
    connect(device,     SIGNAL(sigChargerFWVersionObtained(QString)),                this,  SLOT(onDeviceChargerFWVersionObtained(QString)));

    connect(device,     SIGNAL(sigVoltageCurrentSamplesReceived(QVector<double>,QVector<double>,QVector<double>, QVector<double>)),
            this, SLOT(onDeviceNewVoltageCurrentSamplesReceived(QVector<double>,QVector<double>,QVector<double>, QVector<double>)));
    connect(device,     SIGNAL(sigNewSamplesBuffersProcessingStatistics(double,uint,uint,uint, unsigned short)), this, SLOT(onDeviceNewSamplesBuffersProcessingStatistics(double,uint,uint,uint, unsigned short)));
    connect(device,     SIGNAL(sigNewConsumptionDataReceived(QVector<double>,QVector<double>, dataprocessing_consumption_mode_t)),
            this, SLOT(onDeviceNewConsumptionDataReceived(QVector<double>,QVector<double>, dataprocessing_consumption_mode_t)));
    connect(device,     SIGNAL(sigNewEBP(QVector<double>,QVector<double>)), this, SLOT(onDeviceNewEBP(QVector<double>,QVector<double>)));
    connect(device,     SIGNAL(sigNewEBPFull(double,double,QString)), this, SLOT(onDeviceNewEBPFull(double,double,QString)));
    connect(device,     SIGNAL(sigNewStatisticsReceived(dataprocessing_dev_info_t,dataprocessing_dev_info_t,dataprocessing_dev_info_t)),
            this, SLOT(onDeviceNewStatisticsReceived(dataprocessing_dev_info_t,dataprocessing_dev_info_t,dataprocessing_dev_info_t)));

    connect(device,     SIGNAL(sigChargingStatusChanged(charginganalysis_status_t)),
            this, SLOT(onDeviceMeasurementEnergyFlowStatusChanged(charginganalysis_status_t)));

    connect(device, SIGNAL(sigUVoltageValueObtained(float)),
            this, SLOT(onDeviceUVoltageValueObtained(float)));

    connect(device, SIGNAL(sigOVoltageValueObtained(float)),
            this, SLOT(onDeviceOVoltageValueObtained(float)));

    connect(device, SIGNAL(sigOCurrentValueObtained(int)),
            this, SLOT(onDeviceOCurrentValueObtained(int)));


    connect(device, SIGNAL(sigBDSizeObtained(int)),
            this, SLOT(onDeviceBDSizeObtained (int)));

    connect(deviceWnd, SIGNAL(sigReadFullBDContent()),
            this, SLOT(onDeviceWndGetBDContent()));

    connect(deviceWnd, SIGNAL(sigSetBDContent(QByteArray)),
            this, SLOT(onDeviceWndSetBDContent(QByteArray)));

    connect(device, SIGNAL(sigBDChunkRead(float)), this, SLOT(onDeviceBDChunkRead(float)));
    connect(device, SIGNAL(sigBDChunkWrite(float)), this, SLOT(onDeviceBDChunkWrite(float)));


    connect(deviceWnd, SIGNAL(sigBDFormat()),
            this, SLOT(onDeviceWndBDFormat()));


    connect(deviceWnd, SIGNAL(sigChargerReadFullBDContent()),
            this, SLOT(onDeviceWndChargerGetBDContent()));


    connect(deviceWnd, SIGNAL(sigChargerSetBDContent(QByteArray)),
            this, SLOT(onDeviceWndChargerSetBDContent(QByteArray)));



    deviceWnd->setCalibrationData(device->getCalibrationData());

    log->printLogMessage("Device container successfully created", LOG_MESSAGE_TYPE_INFO);
    device->statusLinkServerCreate();
    device->epLinkServerCreate();
    fillDeviceSetFunctions();

    connect(deviceWnd,
            &DeviceWnd::sigDeviceConfigSet,
            this,
            &DeviceContainer::onDeviceConfigUpdate);

    connect(deviceWnd,
            &DeviceWnd::sigDeviceConfigGet,
            this,
            &DeviceContainer::onDeviceConfigGet);
    connect(deviceWnd,
            &DeviceWnd::sigDeviceConfigStore,
            this,
            &DeviceContainer::onDeviceConfigStore);

    connect(deviceWnd,
            &DeviceWnd::sigDeviceReset,
            this,
            &DeviceContainer::onDeviceReset);

}
void DeviceContainer::fillDeviceSetFunctions()
{
    auto params = device->parameters();

    /**************************************************************
     * GENERAL
     **************************************************************/

    {
        auto &p = params->getParamRef("deviceName");
        p.setFn = [this](const QVariant& v){
            return device->setName(v.toString());
        };
        p.getFn = [this](){
            device->getDeviceNameFromDevice();
        };
    }

    /**************************************************************
     * NETWORK
     **************************************************************/

    {
        auto &p = params->getParamRef("deviceIp");
        p.setFn = [this](const QVariant& v){
            return device->setDeviceIp(v.toString());
        };
        p.getFn = [this](){
            device->getDeviceIp();
        };
    }

    {
        auto &p = params->getParamRef("deviceNetmask");
        p.setFn = [this](const QVariant& v){
            return device->setDeviceNetmask(v.toString());
        };
        p.getFn = [this](){
            device->getDeviceNetmask();
        };
    }

    {
        auto &p = params->getParamRef("deviceGateway");
        p.setFn = [this](const QVariant& v){
            return device->setDeviceGateway(v.toString());
        };
        p.getFn = [this](){
            device->getDeviceGateway();
        };
    }

    /**************************************************************
     * PROTECTION
     **************************************************************/

    {
        auto &p = params->getParamRef("underVoltageValue");
        p.setFn = [this](const QVariant& v){
            return device->setUVoltageValue(v.toFloat());
        };
        p.getFn = [this](){
            device->getUVoltageValue();
        };
    }

    {
        auto &p = params->getParamRef("overVoltageValue");
        p.setFn = [this](const QVariant& v){
            return device->setOVoltageValue(v.toFloat());
        };
        p.getFn = [this](){
            device->getOVoltageValue();
        };
    }

    {
        auto &p = params->getParamRef("overCurrentValue");
        p.setFn = [this](const QVariant& v){
            return device->setOCurrentValue(v.toInt());
        };
        p.getFn = [this](){
            device->getOCurrentValue();
        };
    }

    {
        auto &p = params->getParamRef("bdSize");
        p.setFn = nullptr;
        p.getFn = [this](){
            device->getBDSize();
        };
    }

    /**************************************************************
     * LOAD
     **************************************************************/

    {
        auto &p = params->getParamRef("loadCurrent");
        p.setFn = [this](const QVariant& v){
            return device->setLoadCurrent(v.toInt());
        };
        p.getFn = [this](){
            device->getLoadCurrent();
        };
    }

    /**************************************************************
     * CHARGER
     **************************************************************/

    {
        auto &p = params->getParamRef("chargerCurrent");
        p.setFn = [this](const QVariant& v){
            return device->setChargerCurrent(v.toInt());
        };
        p.getFn = [this](){
            device->getChargerCurrent();
        };
    }

    {
        auto &p = params->getParamRef("chargerTermVoltage");
        p.setFn = [this](const QVariant& v){
            return device->setChargerTermVoltage(v.toFloat());
        };
        p.getFn = [this](){
            device->getChargerTermVoltage();
        };
    }

    /**************************************************************
     * ADC
     **************************************************************/

    {
        auto &p = params->getParamRef("adcResolution");
        p.setFn = [this](const QVariant& v){
            return device->setResolution(static_cast<device_adc_resolution_t>(v.toInt()));
        };
        p.getFn = [this](){
            device->getResolution();
        };
    }

    /**************************************************************
     * CALIBRATION (ReadOnly / handled via batch command)
     **************************************************************/

    {
        auto &p = params->getParamRef("adcVRef");
        p.setFn = nullptr;
        p.getFn = nullptr;
    }

    {
        auto &p = params->getParamRef("adcVOff");
        p.setFn = nullptr;
        p.getFn = nullptr;
    }

    {
        auto &p = params->getParamRef("adcVCor");
        p.setFn = nullptr;
        p.getFn = nullptr;
    }

    {
        auto &p = params->getParamRef("adcVCOffset");
        p.setFn = nullptr;
        p.getFn = nullptr;
    }

    {
        auto &p = params->getParamRef("adcCCor");
        p.setFn = nullptr;
        p.getFn = nullptr;
    }

    /**************************************************************
     * CHARGER
     **************************************************************/
    {
        auto &p = params->getParamRef("chargerHWSerial");
        p.setFn = nullptr;
        p.getFn = [this](){
            device->getChargerHWSerial();
        };
    }

    {
        auto &p = params->getParamRef("chargerFWVersion");
        p.setFn = nullptr;
        p.getFn = [this](){
            device->getChargerFWVersion();
        };
    }
    {
        auto &p = params->getParamRef("chargerChargeCurrent");
        p.setFn = [this](const QVariant& v){
            return device->setChargerCurrent(v.toInt());
        };
        p.getFn = [this](){
            device->getChargerCurrent();
        };
    }

    {
        auto &p = params->getParamRef("chargerTermCurrent");

        p.setFn = [this](const QVariant& v){
            int current = v.toInt();
            int currentId;

            switch(current)
            {
                case 0:
                    currentId = 0;
                    break;

                case 5:
                    currentId = 1;
                    break;

                case 10:
                    currentId = 2;
                    break;

                case 20:
                    currentId = 3;
                    break;

                default:
                    return false;
            }

            return device->setChargerTermCurrent(currentId);
        };

        p.getFn = [this](){
            device->getChargerTermCurrent();
        };
    }

    {
        auto &p = params->getParamRef("chargerMaxChargeCurrent");

        p.setFn = [this](const QVariant& v){
            int current = v.toInt();
            int currentId;

            switch(current)
            {
                case 50:
                    currentId = 0;
                    break;

                case 100:
                    currentId = 1;
                    break;

                case 200:
                    currentId = 2;
                    break;

                case 300:
                    currentId = 3;
                    break;

                case 400:
                    currentId = 4;
                    break;

                case 500:
                    currentId = 5;
                    break;

                case 700:
                    currentId = 6;
                    break;

                case 1100:
                    currentId = 7;
                    break;

                default:
                    return false;
            }

            return device->setChargerMaxChargingCurrent(currentId);
        };

        p.getFn = [this](){
            device->getChargerMaxChargingCurrent();
        };
    }

    {
        auto &p = params->getParamRef("chargerTermVoltage");
        p.setFn = [this](const QVariant& v){
            return device->setChargerTermVoltage(v.toFloat());
        };
        p.getFn = [this](){
            device->getChargerTermVoltage();
        };
    }

    {
        auto &p = params->getParamRef("chargerHWSerial");
        p.setFn = nullptr;
        p.getFn = [this](){
            device->getChargerHWSerial();
        };
    }

    {
        auto &p = params->getParamRef("chargerFWVersion");
        p.setFn = nullptr;
        p.getFn = [this](){
            device->getChargerFWVersion();
        };
    }
}
DeviceContainer::~DeviceContainer()
{
    if(timer)
        timer->stop();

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

    if(batteryParamsWnd)
    {
        batteryParamsWnd->close();
        batteryParamsWnd->deleteLater();
        batteryParamsWnd = nullptr;
    }
}

bool DeviceContainer::getDeviceName(QString *name)
{
    QString deviceName;
    device->getName(&deviceName);
    *name = deviceName;
    return true;
}

Device *DeviceContainer::getDevice()
{
    return device;
}

DeviceWnd *DeviceContainer::getDeviceWnd()
{
    return deviceWnd;
}

QDockWidget *DeviceContainer::getDock()
{
    return m_dock;
}

void DeviceContainer::onDeviceControlLinkDisconnected()
{
    log->printLogMessage("Device control link disconnected", LOG_MESSAGE_TYPE_WARNING);
    deviceWnd->setDeviceNetworkState(DEVICE_STATE_DISCONNECTED);
}

void DeviceContainer::onDeviceControlLinkConnected()
{
    log->printLogMessage("Device control link established", LOG_MESSAGE_TYPE_INFO);
    deviceWnd->setDeviceNetworkState(DEVICE_STATE_CONNECTED);

    if(device->isStreamLinkConfigured())
    {
        if(device->recreateStreamLink())
        {
            log->printLogMessage("Stream link re-established after reconnect. Start acquisition to resume streaming", LOG_MESSAGE_TYPE_INFO);
            deviceWnd->setDeviceInterfaceSelectionState(DEVICE_INTERFACE_SELECTION_STATE_SELECTED);
            if(device->reestablishStatusLink())
            {
                log->printLogMessage("Status link re-established after reconnect", LOG_MESSAGE_TYPE_INFO);
            }
            else
            {
                log->printLogMessage("Unable to re-establish status link after reconnect", LOG_MESSAGE_TYPE_WARNING);
            }
        }
        else
        {
            log->printLogMessage("Unable to re-establish stream link after reconnect", LOG_MESSAGE_TYPE_ERROR);
        }
    }
}

void DeviceContainer::onDeviceWndChDschProgramInfo(QString info)
{
    /* Persist the cycle program into the top-level profile OpenEPT.txt so the
       Data Analyzer can map each Cycle<N> directory to its parameters. Written
       directly (not via fileProcessing, whose target is re-pointed per cycle). */
    if(!consumptionProfileNameSet)
    {
        log->printLogMessage("Cycle program not recorded: no consumption profile set", LOG_MESSAGE_TYPE_WARNING);
        return;
    }

    QString deviceName;
    device->getName(&deviceName);
    QString wsPath = m_AppParamsRef->getParamValue("workspacePath");
    QString path = wsPath + "/" + deviceName + "/" + consumptionProfileName + "/OpenEPT.txt";

    QFile f(path);
    if(!f.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Append))
    {
        log->printLogMessage("Unable to write cycle program to " + path, LOG_MESSAGE_TYPE_ERROR);
        return;
    }
    QTextStream out(&f);
    out << info;
    f.close();

    log->printLogMessage("Cycle program recorded to profile OpenEPT.txt", LOG_MESSAGE_TYPE_INFO);
}

void DeviceContainer::onDeviceStatusLinkStale()
{
    log->printLogMessage("Status link stale: no keepalive/traffic within watchdog window - link may be down (auto-reconnecting on device)", LOG_MESSAGE_TYPE_WARNING);
}

void DeviceContainer::onDeviceStatusLinkNewDeviceAdded(QString aDeviceIP)
{
    log->printLogMessage("Status link successfully establish with device(IP: " + aDeviceIP + ")", LOG_MESSAGE_TYPE_INFO);
}

void DeviceContainer::onDeviceStatusLinkNewMessageReceived(QString aDeviceIP, QString aMessage)
{
    if(aMessage.startsWith("dut info", Qt::CaseInsensitive))
    {
        log->printLogMessage(aMessage.mid(QString("dut info").length()).trimmed(), LOG_MESSAGE_TYPE_INFO, LOG_MESSAGE_DEVICE_TYPE_DEVICE, LOG_MESSAGE_CATEGORY_DUT_INFO);
    }
    else
    {
        log->printLogMessage("New message received from device (IP: " + aDeviceIP + ") :\" " + aMessage + "\"", LOG_MESSAGE_TYPE_INFO, LOG_MESSAGE_DEVICE_TYPE_DEVICE);
    }
}

void DeviceContainer::onDeviceWndClosed()
{
    emit sigDeviceClosed(this);
}

void DeviceContainer::onDeviceWndSaveToFileChanged(bool saveToFile)
{
    globalSaveToFileEnabled = saveToFile;
    writeSamplesToFileEnabled = globalSaveToFileEnabled;
    consumptionProfileName = "";
    consumptionProfileNameSet = false;
    consumptionProfileNameExists = false;
}

void DeviceContainer::onDeviceWndEPEnable(bool aEpEnabled)
{
    epEnabled = aEpEnabled;

    bool ok = device->setEPEnable(epEnabled);

    logResult(ok,
              "EP state successfully set",
              "Unable to set EP state");
}

void DeviceContainer::onDeviceWndMaxNumberOfBuffersChanged(unsigned int maxNumber)
{
    bool ok = device->setDataProcessingMaxNumberOfBuffers(maxNumber);

    logResult(ok,
              "Max number of buffers successfully configured",
              "Unable to configure max number of buffers");
}


void DeviceContainer::onDeviceWndConsumptionProfileNameChanged(QString aConsumptionProfileName)
{
    QString fullPath;
    QString deviceName;
    if(consumptionProfileName == aConsumptionProfileName)
    {
        log->printLogMessage("Consumption profile " + consumptionProfileName+ " already exists", LOG_MESSAGE_TYPE_ERROR);
        return;
    }
    if(!device->getName(&deviceName))
    {
        log->printLogMessage("Unable to obtain device name", LOG_MESSAGE_TYPE_ERROR);
    }
    consumptionProfileName = aConsumptionProfileName ;
    consumptionProfileNameSet = true;
    if(!createSubDir(deviceName + "/" + consumptionProfileName, fullPath) )
    {
        log->printLogMessage("Consumption profile " + consumptionProfileName+ " already exists", LOG_MESSAGE_TYPE_WARNING);
        fileProcessing->open(FILEPROCESSING_TYPE_SAMPLES, fullPath);
        fileProcessing->setSamplesFileHeader("Voltage and Current samples");
        fileProcessing->setConsumptionFileHeader("Consumption samples");
        fileProcessing->setSummaryFileHeader("Acquisition info");
        fileProcessing->setEPFileHeader("Energy point info");
        consumptionProfileNameExists = true;
        return;
    }
    if(fileProcessing->open(FILEPROCESSING_TYPE_SAMPLES, fullPath))
    {
        log->printLogMessage("Directory for new consumption profile " + consumptionProfileName + " succesfully created", LOG_MESSAGE_TYPE_INFO);
        fileProcessing->setSamplesFileHeader("Voltage and Current samples");
        fileProcessing->setConsumptionFileHeader("Consumption samples");
        fileProcessing->setSummaryFileHeader("Acquisition info");
        fileProcessing->setEPFileHeader("Energy point info");
        consumptionProfileNameExists = false;
    }
    else
    {
        log->printLogMessage("Unable to open samples log file (Path = " + consumptionProfileName + ")", LOG_MESSAGE_TYPE_ERROR);
    }
}

void DeviceContainer::onDeviceWndProfileAnalysisTypeChanged(QString analysisType, QString batteryName, QString batteryCapacity)
{
    /*The type is only remembered here and written at the end of the summary file after the
      acquisition stop, so it keeps the structure: acquisition info, separator, then the
      analysis type block*/
    profileAnalysisType = analysisType;
    profileBatteryName = batteryName;
    profileBatteryCapacity = batteryCapacity;
    profileTypeWritten = false;
}

void DeviceContainer::writeProfileAnalysisType()
{
    if(profileAnalysisType.isEmpty() || profileTypeWritten) return;

    /*After a separator so the analysis type block stays apart from the acquisition info*/
    fileProcessing->appendSummaryFile("-------");
    fileProcessing->appendSummaryFile("Analysis Type: " + profileAnalysisType);

    if(profileAnalysisType == "Battery")
    {
        fileProcessing->appendSummaryFile("Battery: " + profileBatteryName);
        fileProcessing->appendSummaryFile("Battery capacity [mAh]: " + profileBatteryCapacity);
    }

    profileTypeWritten = true;
}

void DeviceContainer::onDeviceWndLoadStatusChanged(bool status)
{
    bool ok = device->setLoadStatus(status);

    if(ok)
        deviceWnd->setLoadState(status);

    logResult(ok,
              "Load status successfully set",
              "Unable to set load status");
}

void DeviceContainer::onDeviceWndPPathStatusChanged(bool status)
{
    bool ok = device->setPPathStatus(status);

    if(ok)
        deviceWnd->setPPathState(status);

    logResult(ok,
              "PPath status successfully set",
              "Unable to set PPath status");
}

void DeviceContainer::onDeviceWndBatteryStatusChanged(bool status)
{
    bool ok = device->setBatStatus(status);

    if(ok)
        deviceWnd->setBatState(status);

    logResult(ok,
              "Battery status successfully set",
              "Unable to set Battery status");
}

void DeviceContainer::refreshProtectionStatuses()
{
    /* The reset edge should raise a status-link notification, but that can be
       missed or left stale. Query the actual protection states from the device
       so the GUI reflects what is really active after a reset. */
    device->getUVoltageStatus();
    device->getOVoltageStatus();
    device->getOCurrentStatus();
}

void DeviceContainer::onDeviceWndResetProtection()
{
    bool ok = device->latchTrigger();

    logResult(ok,
              "Protection reset successfully executed",
              "Unable to reset protection");

    refreshProtectionStatuses();
}

void DeviceContainer::onConsoleWndMessageRcvd(QString msg)
{
    /* call device funtion sendControl Msg -> */
    device->sendControlMsg(msg);
}

void DeviceContainer::onDeviceHandleControlMsgResponse(QString msg, bool exeStatus)
{
    /* call deviceWnd function with recieved msg from FW <- */
    deviceWnd->printConsoleMsg(msg, exeStatus);
}



void DeviceContainer::onDeviceWndSamplesNoChanged(unsigned int newSamplesNo)
{
    bool ok = device->setSamplesNo(newSamplesNo);

    logResult(ok,
              QString::number(newSamplesNo) + " successfully set",
              "Unable to set samples number");
}


void DeviceContainer::onDeviceWndSamplingPeriodChanged(QString time)
{
    bool ok = device->setSamplingPeriod(time);

    /*Everything that maps a marker to a sample works with the sampling period, so it
      is read back from the device after every change*/
    if(ok) device->getSamplingPeriod(NULL);

    logResult(ok,
              "Sampling time successfully set: " + time,
              "Unable to set sampling time");
}

void DeviceContainer::onDeviceWndInterfaceChanged(QString interfaceIp)
{
    int streamID = -1;
    if(!device->createStreamLink(interfaceIp,&streamID))
    {
        log->printLogMessage("Unable to create stream link: ", LOG_MESSAGE_TYPE_ERROR);
        deviceWnd->setDeviceInterfaceSelectionState(DEVICE_INTERFACE_SELECTION_STATE_UNDEFINED);
    }
    else
    {
        log->printLogMessage("Stream link ( sid="+ QString::number(streamID) + " ) successfully created: ", LOG_MESSAGE_TYPE_INFO);
        if(!device->establishEPLink(interfaceIp))
        {
            log->printLogMessage("Unable to create ep link: ", LOG_MESSAGE_TYPE_ERROR);
        }
        else
        {
            log->printLogMessage("Ep link ( port="+ QString::number(8000) + " ) successfully created: ", LOG_MESSAGE_TYPE_INFO);
        }
        deviceWnd->setDeviceInterfaceSelectionState(DEVICE_INTERFACE_SELECTION_STATE_SELECTED);
        device->acquireDeviceConfiguration(DEVICE_ADC_EXTERNAL);
        if(!device->establishStatusLink(interfaceIp))
        {
            log->printLogMessage("Unable to create status link: ", LOG_MESSAGE_TYPE_ERROR);
        }
        else
        {
            log->printLogMessage("Status link ( port="+ device->parameters()->getParamValue("statusLinkPort") + " ) successfully created: ", LOG_MESSAGE_TYPE_INFO);
        }
    }
}


void DeviceContainer::onDeviceWndAcquisitionStart()
{
    if(globalSaveToFileEnabled && (!consumptionProfileNameSet))
    {
        QMessageBox msgBox;
        msgBox.setWindowIcon(QIcon(QPixmap(":/images/NewSet/stopHand.png")));
        msgBox.setWindowTitle("Error: Unable to start Acquisition");
        msgBox.setText("Set consumption profile name or disable \"Save to file\"");
        msgBox.exec();
        return;
    }
    if(globalSaveToFileEnabled && consumptionProfileNameExists)
    {
        QMessageBox msgBox;
        msgBox.setWindowIcon(QIcon(QPixmap(":/images/NewSet/stopHand.png")));
        msgBox.setWindowTitle("Warning: Consumption profile already exists");
        msgBox.setInformativeText("Consumption profile already exists. Continuing will overwrite previous data. Do you want to proceed?");
        msgBox.setStandardButtons(QMessageBox::Ok | QMessageBox::Cancel);
        msgBox.setDefaultButton(QMessageBox::Cancel);
        int ret = msgBox.exec();

        switch (ret) {
        case QMessageBox::Ok:
            fileProcessing->reOpenFiles();
            consumptionProfileNameExists = false;
            break;
        case QMessageBox::Cancel:
            return;
        default:
            return;
        }
    }
    if(!device->acquisitionStart())
    {
        log->printLogMessage("Unable to start acquistion", LOG_MESSAGE_TYPE_ERROR);
    }
    else
    {
        log->printLogMessage("Acquisition successfully started", LOG_MESSAGE_TYPE_INFO);
        deviceWnd->setDeviceAcqState(DEVICE_ACQ_ACTIVE);
        if(globalSaveToFileEnabled)
        {
            fileProcessing->appendSummaryFile("EP Enabled: " + QString::number(epEnabled));
            fileProcessing->appendSummaryFile("Acquisiton start: " + QDateTime::currentDateTime().toString());

            QDateTime now = QDateTime::currentDateTime();
            fileProcessing->appendSummaryFile("Acquisition start ISO: " + now.toOffsetFromUtc(now.offsetFromUtc()).toString(Qt::ISODate));
            fileProcessing->appendSummaryFile("OpenEPT version: " + QString(APP_VERSION));
            fileProcessing->appendSummaryFile("Directory structure version: " + QString(DEVICECONTAINER_DIR_STRUCTURE_VERSION));

            QString deviceName;
            device->getName(&deviceName);
            fileProcessing->appendSummaryFile("Acquisition platform: EPP");
            fileProcessing->appendSummaryFile("Device name: " + deviceName);

            QString fwVersion = device->parameters()->getParamVariant("fwVersion").toString();
            if(!fwVersion.isEmpty()) fileProcessing->appendSummaryFile("Firmware version: " + fwVersion);

            if(samplingPeriodMs > 0)
            {
                fileProcessing->appendSummaryFile("Sampling period [ms]: " + QString::number(samplingPeriodMs, 'f', 6));
                fileProcessing->appendSummaryFile("Sampling rate [Hz]: " + QString::number(1000.0 / samplingPeriodMs, 'f', 3));
            }
        }
    }
}

void DeviceContainer::onDeviceWndAcquisitionStop()
{
    if(!device->acquisitionStop())
    {
        log->printLogMessage("Unable to stop acquistion", LOG_MESSAGE_TYPE_ERROR);
    }
    else
    {
        log->printLogMessage("Acquisition successfully stoped", LOG_MESSAGE_TYPE_INFO);
        if(globalSaveToFileEnabled && (consumptionProfileNameExists == false))
        {
            fileProcessing->appendSummaryFile("Acquisiton stop: " + QDateTime::currentDateTime().toString());
            {
                QDateTime now = QDateTime::currentDateTime();
                fileProcessing->appendSummaryFile("Acquisition stop ISO: " + now.toOffsetFromUtc(now.offsetFromUtc()).toString(Qt::ISODate));
            }
            writeProfileAnalysisType();
            consumptionProfileNameExists = true;
        }
        deviceWnd->setDeviceAcqState(DEVICE_ACQ_PAUSE);
    }
}

void DeviceContainer::onDeviceWndAcquisitionPause()
{
    if(!device->acquisitionPause())
    {
        log->printLogMessage("Unable to pause acquistion", LOG_MESSAGE_TYPE_ERROR);
    }
    else
    {
        log->printLogMessage("Acquisition successfully paused", LOG_MESSAGE_TYPE_INFO);
          if(globalSaveToFileEnabled && (consumptionProfileNameExists == false))
        {
            fileProcessing->appendSummaryFile("Acquisiton stop: " + QDateTime::currentDateTime().toString());
            {
                QDateTime now = QDateTime::currentDateTime();
                fileProcessing->appendSummaryFile("Acquisition stop ISO: " + now.toOffsetFromUtc(now.offsetFromUtc()).toString(Qt::ISODate));
            }
            writeProfileAnalysisType();
            consumptionProfileNameExists = true;
        }
        deviceWnd->setDeviceAcqState(DEVICE_ACQ_PAUSE);
    }
}

void DeviceContainer::onDeviceWndAcquisitionRefresh()
{
    device->acquireDeviceConfiguration();
}



void DeviceContainer::onDeviceSamplingPeriodObtained(QString stime)
{
    bool ok = deviceWnd->setSamplingPeriod(stime);

    /*Device reports the sampling period in microseconds*/
    samplingPeriodMs = stime.toDouble() / 1000.0;
    batteryParamsExtraction->setSamplingPeriod(samplingPeriodMs);

    log->printLogMessage("Battery parameters: sampling period " + QString::number(samplingPeriodMs, 'f', 4) + " ms",
                         LOG_MESSAGE_TYPE_INFO);

    logResult(ok,
              "Sampling time successfully obtained and presented",
              "Unable to present sampling time");
}
void DeviceContainer::onDeviceConfigUpdate(QMap<QString, QString> changedFields)
{
    auto params = device->parameters();
    bool status = true;
    for(auto it = changedFields.begin(); it != changedFields.end(); ++it)
    {
        const QString &key = it.key();
        const QString &value = it.value();

        if(!params->hasParam(key))
        {
            log->printLogMessage("Unknown param: " + key, LOG_MESSAGE_TYPE_WARNING);
            continue;
        }

        auto &param = params->getParamRef(key);

        if(param.setFn)
        {
            param.setFn(value);
        }
        else
        {
            log->printLogMessage("No setFn for param: " + key, LOG_MESSAGE_TYPE_WARNING);
            status = false;
        }
    }
    deviceWnd->setConfigurationAppliedStatus(status);
}

void DeviceContainer::onDeviceConfigGet()
{
    device->acquireDeviceConfiguration();
    deviceWnd->setConfigurationAppliedStatus(true);
}

void DeviceContainer::onDeviceConfigStore()
{
    bool ok = device->storeParam();

    logResult(ok,
              "Parameter stored to FS",
              "Unable to store parameters");

}

void DeviceContainer::onDeviceReset()
{
    bool ok = device->reset();

    log->printLogMessage("Reset device ...", LOG_MESSAGE_TYPE_WARNING);

    if(timer)
        timer->stop();

    emit sigDeviceClosed(this);   // 🔥 SAMO OVO

    return;
}

void DeviceContainer::onDeviceBDChunkRead(float percentage)
{
    deviceWnd->setConfigurationBDProgressStatus(percentage, "Reading BD content ...");
}

void DeviceContainer::onDeviceBDChunkWrite(float percentage)
{
    deviceWnd->setConfigurationBDProgressStatus(percentage, "Writting BD content ...");
}
void DeviceContainer::onDeviceSamplingTimeChanged(double value)
{
    deviceWnd->setStatisticsSamplingTime(value);
}



void DeviceContainer::onDeviceWndLoadCurrentSetStatus(bool status)
{
    QString statusStr = status ? "Enabled" : "Disabled";

    bool ok = device->setDACStatus(status);

    if(ok)
        deviceWnd->setLoadCurrentStatus(status);

    logResult(ok,
              "DAC status successfully set: " + statusStr,
              "Unable to set DAC status");
}

void DeviceContainer::onDeviceWndChargingCurrentSetValue(unsigned int current)
{
    bool ok = device->setChargerCurrent(current);

    logResult(ok,
              "Charging current successfully set: " + QString::number(current) + " [mA]",
              "Unable to set Charging current");
}

void DeviceContainer::onDeviceWndChargingTermCurrentSetValue(unsigned int current)
{
    int currentId;

    switch(current)
    {
        case 0:
            currentId = 0;
            break;

        case 5:
            currentId = 1;
            break;

        case 10:
            currentId = 2;
            break;

        case 20:
            currentId = 3;
            break;

        default:
            logResult(false, "", "Unable to set Charging termination current");
            return;
    }

    bool ok = device->setChargerTermCurrent(currentId);

    logResult(ok,
              "Charging termination current successfully set: " + QString::number(current) + " [%]",
              "Unable to set Charging termination current");
}

void DeviceContainer::onDeviceWndChargingTermVoltageSetValue(float voltage)
{
    bool ok = device->setChargerTermVoltage(voltage);

    logResult(ok,
              "Charging termination voltage successfully set: " + QString::number(voltage, 'g', 3) + " [V]",
              "Unable to set Charging termination voltage");
}

void DeviceContainer::onDeviceWndChargingCurrentSetStatus(bool status)
{
    QString statusStr = status ? "Enabled" : "Disabled";

    bool ok = device->setChargerStatus(status);

    if(ok)
        deviceWnd->setChargingCurrentStatus(status);

    if(chargeMarkersEnabled && !chdischInitActive)
    {
        if(status)
        {
            if(!chargeMarkerActive)
            {
                chargeMarkerActive = true;
                chargeMarkerStartPlaced = false;
                chargeMarkerCharge = 0;
            }
        }
        else if(chargeMarkerActive)
        {
            chargeMarkerActive = false;
            if(chargeMarkerStartPlaced)
            {
                deviceWnd->plotConsumptionEBPWithName(0, chargeMarkerLastKey, "Charge End");
                if(writeSamplesToFileEnabled) fileProcessing->appendEPQueued("Charge End", (int)chargeMarkerLastKey);
                log->printLogMessage("Charge markers: " + QString::number(qAbs(chargeMarkerCharge), 'f', 3) +
                                     " mAh charged into the battery", LOG_MESSAGE_TYPE_INFO);

                batteryparams_charge_cycle_t chargeCycle;
                chargeCycleCounter++;
                chargeCycle.index = chargeCycleCounter;
                chargeCycle.startKey = chargeMarkerStartKey;
                chargeCycle.endKey = chargeMarkerLastKey;
                chargeCycle.capacity = qAbs(chargeMarkerCharge);
                chargeCyclesBuffer.append(chargeCycle);
                if(batteryParamsWnd != NULL) batteryParamsWnd->onChargeCycleFinished(chargeCycle);
            }
        }
    }

    logResult(ok,
              "Charger status successfully set: " + statusStr,
              "Unable to set Charger status");
}

void DeviceContainer::onDeviceWndChargeMarkersEnabled(bool enabled)
{
    chargeMarkersEnabled = enabled;
    if(enabled)
    {
        chargeCyclesBuffer.clear();
        chargeCycleCounter = 0;
    }
    else
    {
        chargeMarkerActive = false;
        chargeMarkerStartPlaced = false;
        chargeMarkerCharge = 0;
    }
}

void DeviceContainer::onDeviceWndChDschSaveToFileChanged(bool saveToFile)
{

    if(!globalSaveToFileEnabled)
    {
        log->printLogMessage("Global save to file option is not enabled", LOG_MESSAGE_TYPE_ERROR);
        return;
    }
    if(!consumptionProfileNameSet)
    {
        log->printLogMessage("Unable to enable write to file. Please set profile name ", LOG_MESSAGE_TYPE_ERROR);
        return;
    }
    chDschSaveToFileEnabled = saveToFile;
    writeSamplesToFileEnabled = globalSaveToFileEnabled && chDschSaveToFileEnabled;

    log->printLogMessage("Write samples to file set to: " + QString(writeSamplesToFileEnabled ? "Enabled": "Disabled"), LOG_MESSAGE_TYPE_INFO);

}

void DeviceContainer::onDeviceWndChDschAcqControl(int action, int cycleNumber)
{
    /* Timed per-cycle file separation driven by EnergyControlWnd:
       action 0 = pause acquisition, 1 = stop + create Cycles/Cycle<N> + open,
       2 = start acquisition. Markers are untouched. The acquisition pause/stop/
       start always runs; only the new-directory/file step needs a profile. */
    switch(action)
    {
    case 0: /* pause - emulate the Pause button */
        if(deviceWnd) deviceWnd->onPauseAcquisition();
        log->printLogMessage("Cycle " + QString::number(cycleNumber) + ": acquisition paused (as Pause button)", LOG_MESSAGE_TYPE_INFO);
        break;

    case 1: /* stop (emulate Stop button: clears charts/markers) + new directory */
    {
        if(deviceWnd) deviceWnd->onStopAcquisiton();
        if(device) device->drainAcquisitionPipeline();
        log->printLogMessage("Cycle " + QString::number(cycleNumber) + ": acquisition stopped (as Stop button, buffer/markers cleared)", LOG_MESSAGE_TYPE_INFO);

        if(!consumptionProfileNameSet)
        {
            log->printLogMessage("Cycle " + QString::number(cycleNumber) + ": no consumption profile set, cannot create per-cycle directory. Set a profile name and enable Save to file.", LOG_MESSAGE_TYPE_WARNING);
            break;
        }

        QString fullPath;
        QString deviceName;
        device->getName(&deviceName);
        /* cycleNumber == 0 is the uncounted Init phase -> its own "Init" folder. */
        QString subDir = (cycleNumber == 0)
            ? (deviceName + "/" + consumptionProfileName + "/Init")
            : (deviceName + "/" + consumptionProfileName + "/Cycles/Cycle" + QString::number(cycleNumber));
        if(!createSubDir(subDir, fullPath))
        {
            log->printLogMessage("Unable to create directory for cycle " + QString::number(cycleNumber), LOG_MESSAGE_TYPE_WARNING);
        }
        prvCycleRollPending = true;
        prvCycleRollPath = fullPath;
        prvCycleRollNumber = cycleNumber;
        if(device) device->armCounterRoll();
        log->printLogMessage("Cycle " + QString::number(cycleNumber) + " data directory created: " + subDir + " (file roll pending counter reset)", LOG_MESSAGE_TYPE_INFO);
        /* Fresh directory for this cycle -> the Start below must not prompt an
           overwrite dialog. */
        consumptionProfileNameExists = false;
        break;
    }

    case 2: /* start - emulate the Start button */
        if(deviceWnd) deviceWnd->onStartAcquisition();
        log->printLogMessage("Cycle " + QString::number(cycleNumber) + ": acquisition started (as Start button)", LOG_MESSAGE_TYPE_INFO);
        break;

    default:
        break;
    }
}

void DeviceContainer::onAcquisitionCounterReset()
{
    if(!prvCycleRollPending) return;
    prvCycleRollPending = false;

    if(!fileProcessing->open(FILEPROCESSING_TYPE_SAMPLES, prvCycleRollPath))
    {
        log->printLogMessage("Unable to open samples log file for cycle " + QString::number(prvCycleRollNumber), LOG_MESSAGE_TYPE_ERROR);
    }
    else
    {
        log->printLogMessage("Cycle " + QString::number(prvCycleRollNumber) + ": file roll performed on counter reset", LOG_MESSAGE_TYPE_INFO);
    }
}

void DeviceContainer::onDeviceWndChDschInitActive(bool active)
{
    /* The init step is uncounted and must carry its own "Init Start/Init Stop"
       markers instead of the charge/discharge ones, and must not be counted as
       a charge cycle. */
    chdischInitActive = active;

    if(active)
    {
        initMarkerActive = true;
        initMarkerStartPlaced = false;
        initMarkerLastKey = 0;
    }
    else if(initMarkerActive)
    {
        initMarkerActive = false;
        if(initMarkerStartPlaced)
        {
            deviceWnd->plotConsumptionEBPWithName(0, initMarkerLastKey, "Init Stop");
            if(writeSamplesToFileEnabled) fileProcessing->appendEPQueued("Init Stop", (int)initMarkerLastKey);
        }
    }
}

void DeviceContainer::onDeviceWndChDschDischargeActive(bool active)
{
    /* Explicit "Discharge Start"/"Discharge Stop" markers for the cycle's
       discharge step. */
    if(active)
    {
        if(!dischargeMarkerActive)
        {
            dischargeMarkerActive = true;
            dischargeMarkerStartPlaced = false;
            dischargeMarkerLastKey = 0;
        }
    }
    else if(dischargeMarkerActive)
    {
        dischargeMarkerActive = false;
        if(dischargeMarkerStartPlaced)
        {
            deviceWnd->plotConsumptionEBPWithName(0, dischargeMarkerLastKey, "Discharge Stop");
            if(writeSamplesToFileEnabled) fileProcessing->appendEPQueued("Discharge Stop", (int)dischargeMarkerLastKey);
        }
    }
}

void DeviceContainer::onDeviceWndGetBDContent()
{
    QString content;
    bool exeStatus = device->getBDFContentFull(&content);
    logResult(exeStatus,
              "Full external memory block device content read",
              "Unable to read full  memory block device content");

    if(exeStatus)
    {
        deviceWnd->setBDContent(content);
        deviceWnd->setConfigurationBDProgressStatus(100.0, "BD Read Successfully");
    }
}

void DeviceContainer::onDeviceWndSetBDContent(QByteArray content)
{
    bool exeStatus = device->setBDFContent(&content);
    logResult(exeStatus,
              "Block device content set",
              "Unable to set memory block content");
    if(exeStatus)
    {
        deviceWnd->setConfigurationBDProgressStatus(100.0, "BD Written Successfully");
    }
}

void DeviceContainer::onDeviceWndBDFormat()
{
    bool exeStatus = device->BDFormat();
    logResult(exeStatus,
               "Block device formated sucesfully",
               "Unable to format block device");

}

void DeviceContainer::onDeviceWndChargerGetBDContent()
{

    QString content;
    bool exeStatus = device->getChargerBDContentFull(&content);
    logResult(exeStatus,
              "Full charger memory content read",
              "Unable to read charger memory ");

    if(exeStatus)
    {
        deviceWnd->setChargerBDContent(content);
        deviceWnd->setConfigurationChargerBDProgressStatus(100.0, "BD Read Successfully");
    }
}

void DeviceContainer::onDeviceWndChargerSetBDContent(QByteArray content)
{
    bool exeStatus = device->setChargerBDContent(&content);
    logResult(exeStatus,
              "Block device content set",
              "Unable to set memory block content");
    if(exeStatus)
    {
        deviceWnd->setConfigurationBDProgressStatus(100.0, "BD Written Successfully");
    }
}

void DeviceContainer::onDeviceWndChargerBDFormat()
{

}

void DeviceContainer::onDeviceAcquisitonStarted()
{
    elapsedTime = 0;
    timer->start(1000);
    batteryParamsExtraction->onReset();

}

void DeviceContainer::onDeviceAcquisitonStopped()
{
    elapsedTime = 0;
    timer->stop();
    deviceWnd->setStatisticsElapsedTime(elapsedTime);
}

void DeviceContainer::onTimeout()
{
    elapsedTime += 1;
    deviceWnd->setStatisticsElapsedTime(elapsedTime);
}

void DeviceContainer::onDeviceNewVoltageCurrentSamplesReceived(QVector<double> voltage, QVector<double> current, QVector<double> voltageKeys, QVector<double> currentKeys)
{
    deviceWnd->plotVoltageValues(voltage, voltageKeys);
    deviceWnd->plotCurrentValues(current, currentKeys);
    batteryParamsExtraction->onNewSamplesReceived(voltage, current, voltageKeys, currentKeys);

    if(!voltageKeys.isEmpty()) batParamLastSampleKey = voltageKeys.last();

    batParamRegionTrackProcess(current, currentKeys);

    if(uVoltageThreshold > 0 && !voltage.isEmpty())
    {
        double minVoltage = voltage[0];
        for(int i = 1; i < voltage.size(); i++) if(voltage[i] < minVoltage) minVoltage = voltage[i];

        if(minVoltage > uVoltageThreshold)
        {
            uvWatchHandled = false;
        }
        else if(!uVoltageActive && !uvWatchActive && !uvWatchHandled)
        {
            uvWatchActive = true;
            uvWatchPhase = 0;
            log->printLogMessage("Under voltage threshold reached in the measurement, waiting for the device to report under voltage...",
                                 LOG_MESSAGE_TYPE_WARNING);
            uvWatchTimer->start(DEVICECONTAINER_UV_WATCH_GRACE_MS);
        }
    }

    /*Averaged voltage belongs to a running battery parameters wave, outside of it
      there is nothing to relax and the trace would only clutter the plot*/
    if((batParamRelaxRunning || batParamUVFinal) && (batParamRelaxFilter > 0))
    {
        QVector<double> averaged;

        batParamAverageProcess(voltage, voltageKeys, &averaged);
        deviceWnd->plotVoltageAverageValues(averaged, voltageKeys);
        batParamRelaxationSamplesProcess(averaged, voltageKeys);
    }
    else
    {
        batParamRelaxationSamplesProcess(voltage, voltageKeys);
    }
    if(chargeMarkerActive)
    {
        for(int i = 0; i < current.size() && i < currentKeys.size(); i++)
        {
            if(!chargeMarkerStartPlaced)
            {
                chargeMarkerStartKey = currentKeys[i];
                chargeMarkerLastKey = currentKeys[i];
                chargeMarkerStartPlaced = true;
                deviceWnd->plotConsumptionEBPWithName(0, chargeMarkerStartKey, "Charge Start");
                if(writeSamplesToFileEnabled) fileProcessing->appendEPQueued("Charge Start", (int)chargeMarkerStartKey);
                continue;
            }
            chargeMarkerCharge += current[i] * (currentKeys[i] - chargeMarkerLastKey) / 3600000.0;
            chargeMarkerLastKey = currentKeys[i];
        }
    }

    if(initMarkerActive)
    {
        for(int i = 0; i < currentKeys.size(); i++)
        {
            if(!initMarkerStartPlaced)
            {
                initMarkerLastKey = currentKeys[i];
                initMarkerStartPlaced = true;
                deviceWnd->plotConsumptionEBPWithName(0, initMarkerLastKey, "Init Start");
                if(writeSamplesToFileEnabled) fileProcessing->appendEPQueued("Init Start", (int)initMarkerLastKey);
                continue;
            }
            initMarkerLastKey = currentKeys[i];
        }
    }

    if(dischargeMarkerActive)
    {
        for(int i = 0; i < currentKeys.size(); i++)
        {
            if(!dischargeMarkerStartPlaced)
            {
                dischargeMarkerLastKey = currentKeys[i];
                dischargeMarkerStartPlaced = true;
                deviceWnd->plotConsumptionEBPWithName(0, dischargeMarkerLastKey, "Discharge Start");
                if(writeSamplesToFileEnabled) fileProcessing->appendEPQueued("Discharge Start", (int)dischargeMarkerLastKey);
                continue;
            }
            dischargeMarkerLastKey = currentKeys[i];
        }
    }

    if(writeSamplesToFileEnabled)
    {
        fileProcessing->appendSampleDataQueued(voltage, voltageKeys, current, currentKeys);
    }
}

void DeviceContainer::onDeviceNewConsumptionDataReceived(QVector<double> consumption, QVector<double> keys, dataprocessing_consumption_mode_t mode)
{
    deviceWnd->plotConsumptionValues(consumption, keys);
    if(writeSamplesToFileEnabled)
    {
        fileProcessing->appendConsumptionQueued(consumption, keys);
    }
}

void DeviceContainer::onDeviceNewStatisticsReceived(dataprocessing_dev_info_t voltageStat, dataprocessing_dev_info_t currentStat, dataprocessing_dev_info_t consumptionStat)
{
    device_stat_info statInfo;
    statInfo.voltageAvg = voltageStat.average;
    statInfo.voltageMax = voltageStat.max;
    statInfo.voltageMin = voltageStat.min;
    statInfo.currentAvg = currentStat.average;
    statInfo.currentMax = currentStat.max;
    statInfo.currentMin = currentStat.min;
    statInfo.consumptionAvg = consumptionStat.average;
    statInfo.consumptionMax = consumptionStat.max;
    statInfo.consumptionMin = consumptionStat.min;
    deviceWnd->showStatistic(statInfo);
}

void DeviceContainer::onDeviceNewSamplesBuffersProcessingStatistics(double dropRate, unsigned int dropPacketsNo, unsigned int fullReceivedBuffersNo, unsigned int lastBufferID, unsigned short ebp)
{
    deviceWnd->setStatisticsData(dropRate, dropPacketsNo, fullReceivedBuffersNo, lastBufferID);
}

void DeviceContainer::onDeviceNewEBP(QVector<double> ebpValues, QVector<double> keys)
{
    //deviceWnd->plotAppendConsumptionEBP(ebpValues, keys);
}

void DeviceContainer::onDeviceNewEBPFull(double value, double key, QString name)
{
    deviceWnd->plotConsumptionEBPWithName(value, key, name);
    batteryParamsExtraction->onNewMarkerReceived(value, key, name);
    if(writeSamplesToFileEnabled)
    {
        fileProcessing->appendEPQueued(name, key);
    }
    log->printLogMessage(name + " (value: " + QString::number(value) + ", key: " + QString::number(key) + ")", LOG_MESSAGE_TYPE_INFO, LOG_MESSAGE_DEVICE_TYPE_DEVICE, LOG_MESSAGE_CATEGORY_ENERGY_POINT);

    checkAcquisitionPauseMarker(name);
    batParamRelaxationMarkerProcess(name, key);
}

void DeviceContainer::onDeviceWndBatParamRelaxationChanged(bool enabled, double thresholdMv, double windowS, double filterMs)
{
    batParamRelaxEnabled = enabled;
    batParamRelaxThreshold = thresholdMv / 1000.0;
    batParamRelaxWindow = windowS * 1000.0;
    batParamRelaxFilter = filterMs;

    batParamRelaxationReset();
    deviceWnd->enableVoltageAveragePlot(false);

    /*Load tab drives the procedure, so the analysis works with the same relaxation
      parameters the pause was cut with*/
    batteryparams_settings_t settings = batteryParamsExtraction->getSettings();

    settings.relaxationThreshold = thresholdMv;
    settings.relaxationWindow = windowS;
    settings.relaxationFilter = filterMs;

    /*The Load tab relaxation mode is the single source of truth: "Until dV/dt"
      fits the RC model up to the relaxation point, "Fixed pause" up to the pause end*/
    settings.fitEnd = enabled ? BATTERYPARAMS_FIT_END_RELAXATION : BATTERYPARAMS_FIT_END_PAUSE;

    batteryParamsExtraction->setSettings(settings);

    if(batteryParamsWnd != NULL) batteryParamsWnd->setSettings(settings);

    if(!enabled) return;

    log->printLogMessage("Battery parameters: relaxation ends on " + QString::number(thresholdMv) +
                          " mV in " + QString::number(windowS) + " s, voltage averaged over " + QString::number(filterMs) +
                         " ms, runs until under voltage protection",
                         LOG_MESSAGE_TYPE_INFO);
}

void DeviceContainer::onDeviceWndBatParamExtractionRunning(bool running)
{
    batParamExtractionRunning = running;
    if(batteryParamsWnd != NULL) batteryParamsWnd->setExtractionRunning(running);
}

void DeviceContainer::batParamAverageProcess(QVector<double> voltage, QVector<double> voltageKeys, QVector<double> *averaged)
{
    if(averaged != NULL) averaged->clear();

    for(int i = 0; i < voltage.size() && i < voltageKeys.size(); i++)
    {
        batParamAverageKeys.append(voltageKeys[i]);
        batParamAverageVoltage.append(voltage[i]);
        batParamAverageSum += voltage[i];

        while((batParamAverageFirst < (batParamAverageKeys.size() - 1)) &&
              ((batParamAverageKeys.last() - batParamAverageKeys[batParamAverageFirst]) > batParamRelaxFilter))
        {
            batParamAverageSum -= batParamAverageVoltage[batParamAverageFirst];
            batParamAverageFirst++;
        }

        if(averaged != NULL)
        {
            averaged->append(batParamAverageSum / (double)(batParamAverageKeys.size() - batParamAverageFirst));
        }
    }

    /*Only the samples inside the filter window matter, the rest is dropped so that a
      long measurement does not keep growing the buffer*/
    if(batParamAverageFirst > 0)
    {
        batParamAverageKeys.remove(0, batParamAverageFirst);
        batParamAverageVoltage.remove(0, batParamAverageFirst);
        batParamAverageFirst = 0;
    }
}

void DeviceContainer::onBatParamCycleFinished(batteryparams_cycle_t cycle)
{
    log->printLogMessage("Battery parameters: cycle " + QString::number(cycle.index) + " extracted, R = " +
                         (cycle.resistanceValid ? QString::number(cycle.resistance * 1000.0, 'f', 1) + " mOhm" : QString("n/a")) +
                         ", relaxed " + (cycle.relaxationReached ? QString("yes") : QString("no")),
                         LOG_MESSAGE_TYPE_INFO);
}

void DeviceContainer::batParamRelaxationReset()
{
    batParamRelaxCheckKey = 0;
    batParamAverageSum = 0;
    batParamAverageFirst = 0;
    batParamAverageKeys.clear();
    batParamAverageVoltage.clear();
    batParamRelaxPassesDone = 0;
    batParamRelaxPauseActive = false;
    batParamRelaxRunning = false;
    batParamRelaxRestarting = false;
    batParamUVFinal = false;
    batParamRelaxKeys.clear();
    batParamRelaxVoltage.clear();

    batParamDischargedmAh = 0;
    batParamTrackLastKey = 0;
}

void DeviceContainer::batParamRelaxationMarkerProcess(QString name, double key)
{
    Q_UNUSED(key);

    if(!batParamRelaxEnabled || !batParamRelaxRunning) return;

    if(name.trimmed().compare(BATTERYPARAMS_DEFAULT_PAUSE_START_MARKER, Qt::CaseInsensitive) == 0)
    {
        batParamRelaxPauseActive = true;
        batParamRelaxKeys.clear();
        batParamRelaxVoltage.clear();
        batParamRelaxCheckKey = 0;
        return;
    }

    if(name.trimmed().compare(BATTERYPARAMS_DEFAULT_PAUSE_END_MARKER, Qt::CaseInsensitive) == 0)
    {
        batParamRelaxPauseActive = false;
        batParamRelaxKeys.clear();
        batParamRelaxVoltage.clear();
        batParamRelaxCheckKey = 0;
        return;
    }
}

void DeviceContainer::batParamRelaxationSamplesProcess(QVector<double> voltage, QVector<double> voltageKeys)
{
    int relaxPosition;

    if(!batParamRelaxEnabled || !(batParamRelaxRunning || batParamUVFinal) || !batParamRelaxPauseActive) return;
    if(batParamRelaxThreshold <= 0 || batParamRelaxWindow <= 0) return;

    for(int i = 0; i < voltage.size() && i < voltageKeys.size(); i++)
    {
        batParamRelaxKeys.append(voltageKeys[i]);
        batParamRelaxVoltage.append(voltage[i]);
    }

    if(batParamRelaxKeys.size() < 2) return;

    /*Whole pause is kept, the relaxation point can lie far behind the newest sample.
      A long pause is still bounded so that a stuck measurement cannot eat the memory*/
    if(batParamRelaxKeys.size() > DEVICECONTAINER_RELAX_SAMPLES_MAX)
    {
        int excess = batParamRelaxKeys.size() - DEVICECONTAINER_RELAX_SAMPLES_MAX;
        batParamRelaxKeys.remove(0, excess);
        batParamRelaxVoltage.remove(0, excess);
    }

    /*Evaluating the whole pause on every packet would be wasted work, the pause is
      minutes long and the search is done over a growing array*/
    if((batParamRelaxKeys.last() - batParamRelaxCheckKey) < DEVICECONTAINER_RELAX_CHECK_PERIOD) return;

    batParamRelaxCheckKey = batParamRelaxKeys.last();

    /*Same search the analysis uses, so the relaxation point reported in the battery
      parameters window is the one the pause was ended on*/
    relaxPosition = BatteryParamsExtraction::relaxationPositionGet(batParamRelaxKeys, batParamRelaxVoltage,
                                                                   0, batParamRelaxKeys.size() - 1,
                                                                   batParamRelaxThreshold, batParamRelaxWindow);

    if(relaxPosition < 0) return;

    log->printLogMessage("Battery parameters: relaxed at " + QString::number(batParamRelaxKeys[relaxPosition] / 1000.0, 'f', 3) + " s",
                         LOG_MESSAGE_TYPE_INFO);

    batParamRelaxationFinish(batParamRelaxKeys.last());
}

void DeviceContainer::batParamRelaxationFinish(double key)
{
    QString marker = BATTERYPARAMS_DEFAULT_PAUSE_END_MARKER;

    batParamRelaxPauseActive = false;
    batParamRelaxKeys.clear();
    batParamRelaxVoltage.clear();
    batParamRelaxCheckKey = 0;

    /*The device is stopped in the middle of the pause chunk, so it never sends the
      pause end marker. The marker is created here instead, at the moment the voltage
      settled, so that the extraction and the stored energy point file stay complete*/
    deviceWnd->plotConsumptionEBPWithName(0, key, marker);
    batteryParamsExtraction->onNewMarkerReceived(0, key, marker);
    if(writeSamplesToFileEnabled) fileProcessing->appendEPQueued(marker, (int)key);

    if(batParamUVFinal)
    {
        batParamUVFinal = false;
        batParamRelaxRunning = false;
        deviceWnd->enableVoltageAveragePlot(false);
        log->printLogMessage("Battery parameters: last cycle completed, battery relaxed after under voltage, monitoring stopped",
                             LOG_MESSAGE_TYPE_INFO, LOG_MESSAGE_DEVICE_TYPE_DEVICE, LOG_MESSAGE_CATEGORY_ENERGY_POINT);
        return;
    }

    log->printLogMessage("Battery parameters: pass " + QString::number(batParamRelaxPassesDone + 1) + " relaxed, pause ended early",
                         LOG_MESSAGE_TYPE_INFO, LOG_MESSAGE_DEVICE_TYPE_DEVICE, LOG_MESSAGE_CATEGORY_ENERGY_POINT);

    batParamRelaxRestarting = true;
    if(!device->setLoadWaveState(false))
    {
        log->printLogMessage("Unable to stop load wave", LOG_MESSAGE_TYPE_ERROR);
        batParamRelaxRestarting = false;
        return;
    }

    batParamRelaxationNextPass();
}

void DeviceContainer::batParamRelaxationNextPass()
{
    batParamRelaxRestarting = false;
    batParamRelaxPassesDone++;

    /*The pause has ended, so the state of charge boundary nominated earlier is applied
      now, before the next pass starts. The new region carries its own pulse, pause and
      relaxation criterion, which is loaded in place of the previous wave*/
    if((batParamPendingRegion >= 0) && (batParamPendingRegion != batParamCurrentRegion))
    {
        Waveform regionWave = batParamBuildRegionWave(batParamPendingRegion);

        if(regionWave.chunks.size() > 0)
        {
            if(device->setLoadWave(regionWave))
            {
                batParamApplyRegionRelax(batParamPendingRegion);
                batParamCurrentRegion = batParamPendingRegion;
                log->printLogMessage("Battery parameters: switched to state of charge region " +
                                     QString::number(batParamRegions[batParamCurrentRegion].socHigh) + "-" +
                                     QString::number(batParamRegions[batParamCurrentRegion].socLow) + " %",
                                     LOG_MESSAGE_TYPE_INFO, LOG_MESSAGE_DEVICE_TYPE_DEVICE, LOG_MESSAGE_CATEGORY_ENERGY_POINT);
            }
            else
            {
                log->printLogMessage("Unable to load the wave for the new state of charge region", LOG_MESSAGE_TYPE_ERROR);
            }
        }
    }

    batParamUpdateLiveStatus();

    /*Procedure has no pass count, it runs until the battery hits the under voltage
      protection and the protection stops the wave*/
    if(!device->setLoadWaveState(true))
    {
        batParamRelaxRunning = false;
        deviceWnd->enableVoltageAveragePlot(false);
        deviceWnd->loadWaveStopped();
        log->printLogMessage("Unable to start next battery parameters pass", LOG_MESSAGE_TYPE_ERROR);
    }
}

void DeviceContainer::batParamRegionTrackInit(Waveform wave)
{
    batParamBaseWave = wave;
    batParamRegions = wave.batRegions;
    batParamGuardMs = (wave.chunks.size() > 0) ? (double)wave.chunks[0].duration : 0;
    batParamDischargedmAh = 0;
    batParamTrackLastKey = 0;

    /*The procedure starts at the top of charge, so the highest region boundary is the
      starting state of charge and the first loaded pass already belongs to it*/
    batParamSocStart = 100;
    for(int i = 0; i < batParamRegions.size(); i++)
    {
        if(batParamRegions[i].socHigh > batParamSocStart) batParamSocStart = batParamRegions[i].socHigh;
    }
    if(!batParamRegions.isEmpty()) batParamSocStart = batParamRegions[0].socHigh;

    batParamCurrentRegion = batParamRegionForSoc(batParamSocStart);
    batParamPendingRegion = batParamCurrentRegion;
}

int DeviceContainer::batParamRegionForSoc(double soc)
{
    for(int i = 0; i < batParamRegions.size(); i++)
    {
        /*The upper boundary is inclusive so the starting state of charge lands in the
          top region, the lower boundary is exclusive so a boundary value moves on*/
        if((soc <= batParamRegions[i].socHigh) && (soc > batParamRegions[i].socLow)) return i;
    }

    /*Below the lowest boundary the last region keeps running until under voltage*/
    if(!batParamRegions.isEmpty() && (soc <= batParamRegions.last().socLow)) return batParamRegions.size() - 1;

    return batParamCurrentRegion;
}

Waveform DeviceContainer::batParamBuildRegionWave(int index)
{
    Waveform wave = batParamBaseWave;
    waveform_chunk_t pulseHead = Waveform::chunkDefault();
    waveform_chunk_t pulse = Waveform::chunkDefault();
    waveform_chunk_t pauseHead = Waveform::chunkDefault();
    waveform_chunk_t pause = Waveform::chunkDefault();
    waveform_batregion_t region;
    double capacity = batParamBaseWave.batCapacity;
    double pulseDuration;
    double pauseDuration;
    double guard = batParamGuardMs;

    if((index < 0) || (index >= batParamRegions.size())) return wave;

    region = batParamRegions[index];

    if((capacity <= 0) || (region.accuracy <= 0) || (region.amplitude <= 0)) return wave;

    pulseDuration = (capacity * region.accuracy / 100.0) / region.amplitude * 3600000.0;
    pauseDuration = region.pause;

    if((pulseDuration <= guard) || (pauseDuration <= guard)) return wave;

    wave.chunks.clear();
    wave.batRelaxThreshold = region.relaxThreshold;
    wave.batRelaxWindow = region.relaxWindow;
    wave.batRelaxFilter = region.relaxFilter;

    pulseHead.value = (unsigned int)region.amplitude;
    pulseHead.duration = (unsigned int)guard;
    pulseHead.repetitions = 1;
    pulseHead.lastInGroup = false;

    pulse.value = pulseHead.value;
    pulse.duration = (unsigned int)qRound(pulseDuration - guard);
    pulse.repetitions = 1;
    pulse.lastInGroup = false;
    pulse.marker = "Pulse Start, Pulse End";
    pulse.markerPos = "s,e";

    pauseHead.value = 0;
    pauseHead.duration = (unsigned int)guard;
    pauseHead.repetitions = 1;
    pauseHead.lastInGroup = false;

    pause.value = 0;
    pause.duration = (unsigned int)qRound(pauseDuration - guard);
    pause.repetitions = 1;
    pause.lastInGroup = true;
    pause.marker = "Pause Start, Pause End";
    pause.markerPos = "s,e";

    wave.chunks.append(pulseHead);
    wave.chunks.append(pulse);
    wave.chunks.append(pauseHead);
    wave.chunks.append(pause);

    return wave;
}

void DeviceContainer::batParamApplyRegionRelax(int index)
{
    if((index < 0) || (index >= batParamRegions.size())) return;

    batParamRelaxThreshold = batParamRegions[index].relaxThreshold / 1000.0;
    batParamRelaxWindow = batParamRegions[index].relaxWindow * 1000.0;
    batParamRelaxFilter = batParamRegions[index].relaxFilter;
}

void DeviceContainer::batParamUpdateLiveStatus()
{
    double capacity = batParamBaseWave.batCapacity;
    double soc;
    double amplitude;
    double pauseMs;
    double socHigh;
    double socLow;
    QString nextText;
    int cur = batParamCurrentRegion;

    if(batteryParamsWnd == NULL) return;
    if(!batParamExtractionRunning) { batteryParamsWnd->clearLiveStatus(); return; }

    soc = (capacity > 0) ? (batParamSocStart - (batParamDischargedmAh / capacity * 100.0)) : batParamSocStart;

    if((cur >= 0) && (cur < batParamRegions.size()))
    {
        amplitude = batParamRegions[cur].amplitude;
        pauseMs = batParamRegions[cur].pause;
        socHigh = batParamRegions[cur].socHigh;
        socLow = batParamRegions[cur].socLow;
    }
    else
    {
        amplitude = (batParamBaseWave.chunks.size() > 1) ? batParamBaseWave.chunks[1].value : 0;
        pauseMs = batParamBaseWave.chunks.size() > 3 ?
                  (batParamBaseWave.chunks[2].duration + batParamBaseWave.chunks[3].duration) : 0;
        socHigh = 100;
        socLow = 0;
    }

    if((cur >= 0) && (cur + 1 < batParamRegions.size()))
    {
        int n = cur + 1;
        nextText = "region " + QString::number(batParamRegions[n].socHigh, 'f', 0) + "-" +
                   QString::number(batParamRegions[n].socLow, 'f', 0) + " %, amplitude " +
                   QString::number(batParamRegions[n].amplitude, 'f', 0) + " mA, pause " +
                   QString::number(batParamRegions[n].pause / 1000.0, 'f', 1) + " s (applied after the next pause end)";
    }
    else
    {
        nextText = "last region, runs until under voltage protection";
    }

    batteryParamsWnd->setLiveStatus(amplitude, pauseMs, batParamRelaxEnabled, socHigh, socLow, soc, nextText);
}

void DeviceContainer::batParamRegionTrackProcess(QVector<double> current, QVector<double> currentKeys)
{
    double capacity = batParamBaseWave.batCapacity;
    double soc;
    int region;

    if(!batParamExtractionRunning || capacity <= 0) return;

    for(int i = 0; i < current.size() && i < currentKeys.size(); i++)
    {
        if(batParamTrackLastKey == 0) batParamTrackLastKey = currentKeys[i];

        /*Charge pulled by the pulse, the pause current is near zero so it adds nothing*/
        batParamDischargedmAh += qAbs(current[i]) * (currentKeys[i] - batParamTrackLastKey) / 3600000.0;
        batParamTrackLastKey = currentKeys[i];
    }

    if(batParamRegions.size() >= 2)
    {
        soc = batParamSocStart - (batParamDischargedmAh / capacity * 100.0);

        region = batParamRegionForSoc(soc);

        /*Crossing a boundary only nominates the next region, the switch itself is applied
          at the end of the running pass so the current pulse and pause stay intact*/
        if(region != batParamCurrentRegion) batParamPendingRegion = region;
    }

    batParamUpdateLiveStatus();
}

void DeviceContainer::checkAcquisitionPauseMarker(QString name)
{
    auto params = device->parameters();
    if(params == NULL) return;
    if(params->getParamVariant("acqStopOnMarkerEnabled").toBool() == false) return;

    QString pauseMarker = params->getParamValue("acqStopOnMarkerName").trimmed();
    if(pauseMarker.isEmpty()) return;
    if(name.trimmed().compare(pauseMarker, Qt::CaseInsensitive) != 0) return;

    log->printLogMessage("Pause marker \"" + pauseMarker + "\" received, pausing acquisition", LOG_MESSAGE_TYPE_INFO);

    onDeviceWndAcquisitionPause();

    QMessageBox msgBox;
    msgBox.setWindowIcon(QIcon(QPixmap(":/images/NewSet/pause.png")));
    msgBox.setWindowTitle("Acquisition paused");
    msgBox.setText("Acquisition paused because marker \"" + pauseMarker + "\" was detected.");
    msgBox.exec();
}

void DeviceContainer::onDeviceMeasurementEnergyFlowStatusChanged(charginganalysis_status_t status)
{
    QString msg = "Charging status changed to ";
    QString wndMsg;
    switch(status)
    {
    case CHARGINGANALYSIS_STATUS_UNKNOWN:
        msg += "Uknown";
        wndMsg = "Uknown";
        break;
    case CHARGINGANALYSIS_STATUS_IDLE:
        msg += "Idle";
        wndMsg = "Idle";
        break;
    case CHARGINGANALYSIS_STATUS_CHARGING:
        msg += "Charging";
        wndMsg = "Charging";
        break;
    case CHARGINGANALYSIS_STATUS_DISCHARGING:
        msg += "Discharging";
        wndMsg = "Discharging";
        break;

    }
    deviceWnd->setChargingStatus(wndMsg);
    log->printLogMessage(msg, LOG_MESSAGE_TYPE_INFO);
}

void DeviceContainer::onDeviceWndCalibrationUpdated()
{
    bool ok;

    device->calibrationUpdated();

    /*Voltage and current calibration parameters are used by the application itself,
      but the load DAC offset is applied on the device, so every update has to be
      sent there as well*/
    ok = device->setCalParam();

    logResult(ok,
              "Calibration parameters successfully applied on device",
              "Unable to apply calibration parameters on device");
}

void DeviceContainer::onDeviceWndAutoCalApply()
{
    /*Recompute the increments so the live measurement reflects the parameter the
      wizard just changed*/
    device->calibrationUpdated();
}

void DeviceContainer::onDeviceWndAutoCalSetLoadCurrent(int mA)
{
    device->setLoadCurrent(mA);
}

void DeviceContainer::onDeviceWndAutoCalSetLoadEnabled(bool enabled)
{
    bool ok;

    if(enabled)
    {
        /*A protection can latch while the source is being connected, so it is reset
          before the load is enabled instead of refusing the calibration*/
        if(uVoltageActive || oVoltageActive || oCurrentActive)
        {
            device->latchTrigger();
            uVoltageActive = false;
            oVoltageActive = false;
            oCurrentActive = false;
            deviceWnd->autoCalibrationLog("Protection was active, latch reset");
        }
    }

    /*Load output is driven directly here, not through the energy control window, so
      the calibration does not depend on the energy control working mode. The load
      stage is off by default, so it is enabled together with the DAC*/
    if(enabled)
    {
        bool loadOk = device->setLoadStatus(true);
        bool dacOk = device->setDACStatus(true);

        ok = loadOk && dacOk;
        if(ok) deviceWnd->autoCalibrationLog("Load and DAC enabled");
        deviceWnd->autoCalibrationLoadEnableResult(ok);
    }
    else
    {
        device->setDACStatus(false);
        device->setLoadStatus(false);
        ok = true;
    }
}

void DeviceContainer::onDeviceWndAutoCalResetProtection()
{
    device->latchTrigger();
    deviceWnd->autoCalibrationLog("Protection latch reset requested");
    refreshProtectionStatuses();
}

void DeviceContainer::onDeviceWndCalibrationStoreRequest()
{
    bool ok = device->setCalParam();
    bool ok2 = device->storeParam();
    logResult(ok && ok2,
              "Calibration parameters sucesfully updated and stored on device",
              "Unable to update calibration parameters");
}


void DeviceContainer::onDeviceLoadStateObtained(bool state)
{
    bool ok = deviceWnd->setLoadState(state);

    logResult(ok,
              "Load state successfully obtained and presented",
              "Unable to obtain load state");
}

void DeviceContainer::onDeviceBatStateObtained(bool state)
{
    bool ok = deviceWnd->setBatState(state);

    logResult(ok,
              "Battery state successfully obtained and presented",
              "Unable to obtain battery state");
}

void DeviceContainer::onDevicePPathStateObtained(bool state)
{
    bool ok = deviceWnd->setPPathState(state);

    logResult(ok,
              "PPath state successfully obtained and presented",
              "Unable to obtain PPath state");
}

void DeviceContainer::onDeviceChargerStateObtained(bool state)
{
    bool ok = deviceWnd->setChargerState(state);

    logResult(ok,
              "Charger state successfully obtained and presented",
              "Unable to obtain charger state");
}

void DeviceContainer::onDeviceDACStateObtained(bool state)
{
    bool ok = deviceWnd->setDACState(state);

    logResult(ok,
              "DAC state successfully obtained and presented",
              "Unable to obtain DAC state");
}

void DeviceContainer::onDeviceLoadCurrentObtained(int current)
{
    bool ok = deviceWnd->setLoadCurrent(current);

    logResult(ok,
              "Load current successfully obtained and presented",
              "Unable to obtain load current");
}

void DeviceContainer::onDeviceUVoltageObtained(bool state)
{
    uVoltageActive = state;

    if(state)
    {
        uvWatchActive = false;
        uvWatchHandled = true;
        uvWatchTimer->stop();
    }

    if(state && batParamRelaxEnabled && batParamRelaxRunning && !batParamUVFinal)
    {
        batParamUVFinal = true;

        if(!batParamRelaxPauseActive)
        {
            double key = batParamLastSampleKey;

            deviceWnd->plotConsumptionEBPWithName(0, key, BATTERYPARAMS_DEFAULT_PULSE_END_MARKER);
            batteryParamsExtraction->onNewMarkerReceived(0, key, BATTERYPARAMS_DEFAULT_PULSE_END_MARKER);
            if(writeSamplesToFileEnabled) fileProcessing->appendEPQueued(BATTERYPARAMS_DEFAULT_PULSE_END_MARKER, (int)key);

            deviceWnd->plotConsumptionEBPWithName(0, key, BATTERYPARAMS_DEFAULT_PAUSE_START_MARKER);
            batteryParamsExtraction->onNewMarkerReceived(0, key, BATTERYPARAMS_DEFAULT_PAUSE_START_MARKER);
            if(writeSamplesToFileEnabled) fileProcessing->appendEPQueued(BATTERYPARAMS_DEFAULT_PAUSE_START_MARKER, (int)key);

            batParamRelaxPauseActive = true;
            batParamRelaxKeys.clear();
            batParamRelaxVoltage.clear();
            batParamRelaxCheckKey = 0;
        }

        log->printLogMessage("Battery parameters: last cycle, discharge stopped by under voltage, waiting for the battery to relax",
                             LOG_MESSAGE_TYPE_INFO, LOG_MESSAGE_DEVICE_TYPE_DEVICE, LOG_MESSAGE_CATEGORY_ENERGY_POINT);
    }

    if(state) deviceWnd->autoCalibrationLog("Under voltage protection tripped");
    bool ok = deviceWnd->setUVoltageIndication(state);

    logResult(ok,
              "Under Voltage protection state successfully obtained and presented",
              "Unable to obtain Under Voltage protection state");
}

void DeviceContainer::onDeviceChargerConnectionStatusOntained(bool state)
{
    deviceWnd->setChargerConnectionStatus(state);

    if(state == true)
    {
        log->printLogMessage("Charger connected", LOG_MESSAGE_TYPE_INFO);
        /* This slot can run inside the status-link socket read handler. Issuing
         * blocking control-link reads from there is re-entrant and unreliable,
         * so defer the parameter pull to a clean event-loop turn (and give the
         * charger-on-EPP a moment to become ready). */
        QTimer::singleShot(200, this, [this](){ refreshChargerParameters(3); });
    }
    else
    {
        log->printLogMessage("Charger disconnected", LOG_MESSAGE_TYPE_WARNING);
    }

}

void DeviceContainer::refreshChargerParameters(int retriesLeft)
{
    /* Pull the latest charger parameters from the device. Each getter emits an
     * "obtained" signal that populates the charger tab; on failure it returns
     * false and leaves the field untouched, so retry a few times because the
     * charger may not answer immediately after it is first detected. */
    bool ok = true;
    ok &= device->getChargerCurrent();
    ok &= device->getChargerTermCurrent();
    ok &= device->getChargerTermVoltage();
    ok &= device->getChargerMaxChargingCurrent();
    device->getChargerFWVersion();
    device->getChargerHWSerial();

    if(!ok && retriesLeft > 0)
    {
        log->printLogMessage("Charger parameters not ready yet, retrying...", LOG_MESSAGE_TYPE_WARNING);
        QTimer::singleShot(500, this, [this, retriesLeft](){ refreshChargerParameters(retriesLeft - 1); });
    }
}

void DeviceContainer::onDeviceOVoltageObtained(bool state)
{
    oVoltageActive = state;
    if(state) deviceWnd->autoCalibrationLog("Over voltage protection tripped");
    bool ok = deviceWnd->setOVoltageIndication(state);

    logResult(ok,
              "Over Voltage protection state successfully obtained and presented",
              "Unable to obtain Over Voltage protection state");
}

void DeviceContainer::onDeviceOCurrentObtained(bool state)
{
    oCurrentActive = state;
    if(state) deviceWnd->autoCalibrationLog("Over current protection tripped");
    bool ok = deviceWnd->setOCurrentIndication(state);

    logResult(ok,
              "Over Current protection state successfully obtained and presented",
              "Unable to obtain Over Current protection state");
}

void DeviceContainer::onUvWatchTimeout()
{
    if(!uvWatchActive) return;

    if(uVoltageActive)
    {
        uvWatchActive = false;
        uvWatchHandled = true;
        return;
    }

    if(uvWatchPhase == 0)
    {
        uvWatchPhase = 1;
        uvWatchPollsLeft = DEVICECONTAINER_UV_WATCH_POLLS;
        log->printLogMessage("Under voltage not reported in time, polling the device for the under voltage state...",
                             LOG_MESSAGE_TYPE_WARNING);
    }

    /*Synchronous poll: getUVoltageStatus emits sigUVoltageObtained, which runs the
      normal under voltage handling if the device reports it*/
    device->getUVoltageStatus();

    if(uVoltageActive)
    {
        uvWatchActive = false;
        uvWatchHandled = true;
        log->printLogMessage("Under voltage detected by polling and handled as a normal under voltage event",
                             LOG_MESSAGE_TYPE_INFO);
        return;
    }

    uvWatchPollsLeft--;

    if(uvWatchPollsLeft <= 0)
    {
        uvWatchActive = false;
        uvWatchHandled = true;
        log->printLogMessage("Under voltage reached in the measurement but the device did not report it after several checks!",
                             LOG_MESSAGE_TYPE_ERROR);
        QMessageBox::warning(NULL, "Under voltage",
                             "The measured voltage reached the under voltage threshold, but the device did not report under voltage after several checks.\n\nUnder voltage may have been reached but was not detected.");
        return;
    }

    uvWatchTimer->start(DEVICECONTAINER_UV_WATCH_POLL_MS);
}

void DeviceContainer::onDeviceUVoltageValueObtained(float value)
{
    uVoltageThreshold = value;

    bool ok = deviceWnd->setUVoltageValue(value);

    logResult(ok,
              "Under Voltage value successfully obtained and presented",
              "Unable to obtain Under Voltage value");
}

void DeviceContainer::onDeviceOVoltageValueObtained(float value)
{
    bool ok = deviceWnd->setOVoltageValue(value);

    logResult(ok,
              "Over Voltage value successfully obtained and presented",
              "Unable to obtain Over Voltage value");
}

void DeviceContainer::onDeviceOCurrentValueObtained(int value)
{
    bool ok = deviceWnd->setOCurrentValue(value);

    logResult(ok,
              "Over Current value successfully obtained and presented",
              "Unable to obtain Over Current value");
}

void DeviceContainer::onDeviceBDSizeObtained(int value)
{
    bool ok = deviceWnd->setBDSize(value);

    logResult(ok,
              "Block Device Size successfully obtained and presented",
              "Unable to obtain Block Device Size");
}

void DeviceContainer::onDeviceChargingDone()
{
    bool ok = deviceWnd->chargingDone();

    logResult(ok,
              "Charging completed successfully",
              "Unable to process charging done event");
}

void DeviceContainer::onDeviceChargerCurrentObtained(int current)
{
    bool ok = deviceWnd->setChargerCurrent(current);

    logResult(ok,
              "Charge current successfully obtained and presented",
              "Unable to obtain charge current");
}

void DeviceContainer::onDeviceChargerTermCurrentObtained(int current)
{
    bool ok = deviceWnd->setChargerTermCurrent(current);

    logResult(ok,
              "Charge termination current successfully obtained and presented",
              "Unable to obtain charge termination current");
}

void DeviceContainer::onDeviceChargerTermVoltageObtained(float voltage)
{
    bool ok = deviceWnd->setChargerTermVoltage(voltage);

    logResult(ok,
              "Charge termination voltage successfully obtained and presented",
              "Unable to obtain charge termination voltage");
}
void DeviceContainer::onDeviceChargerMaxCurrentObtained(int current)
{
    bool ok = deviceWnd->setChargerMaxCurrent(current);

    logResult(ok,
              "Charger max current successfully obtained and presented",
              "Unable to obtain charger max current");
}
void DeviceContainer::onDeviceChargerHWSerialObtained(QString serial)
{
    bool ok = deviceWnd->setChargerHWSerial(serial);

    logResult(ok,
              "Charger serial number obtained and presented",
              "Unable to obtain charger serial number");
}

void DeviceContainer::onDeviceChargerFWVersionObtained(QString serial)
{
    bool ok = deviceWnd->setChargerFWSerial(serial);

    logResult(ok,
              "Charger fw version successfully obtained and presented",
              "Unable to obtain charger fw version");
}

void DeviceContainer::onDeviceWndLoadWaveSet(Waveform wave)
{
    bool ok = device->setLoadWave(wave);

    logResult(ok,
              "Load wave \"" + wave.name + "\" successfully set (" + QString::number(wave.chunks.size()) + " chunks)",
              "Unable to set load wave \"" + wave.name + "\"");

    if(wave.batParam) batParamRegionTrackInit(wave);
}

void DeviceContainer::onBatParamSettingsChanged(batteryparams_settings_t settings)
{
    batteryParamsExtraction->setSettings(settings);
}

void DeviceContainer::onDeviceWndBatParamCapacityChanged(double capacity)
{
    batteryparams_settings_t settings = batteryParamsExtraction->getSettings();

    settings.capacity = capacity;
    batteryParamsExtraction->setSettings(settings);

    if(batteryParamsWnd != NULL) batteryParamsWnd->setSettings(settings);
}

void DeviceContainer::onDeviceWndBatParamProcedureActive(bool active)
{
    batParamProcedureActive = active;
}

void DeviceContainer::onDeviceWndBatParamViewRequested()
{
    if(!batParamExtractionRunning && !batParamProcedureActive)
    {
        QMessageBox::warning(NULL, "Battery parameters",
                             "Unsupported mode.\n\nThe battery parameters view is available while the battery parameter extraction runs:\nLoad in \"Bat Param Extraction\" mode, or Charge/Discharge discharging in that mode.");
        return;
    }

    if(batteryParamsWnd == NULL)
    {
        batteryParamsWnd = new BatteryParamsWnd();
        batteryParamsWnd->setAttribute(Qt::WA_QuitOnClose, false);
        batteryParamsWnd->setProfileName(consumptionProfileName);
        batteryParamsWnd->setSettings(batteryParamsExtraction->getSettings());

        connect(batteryParamsExtraction, &BatteryParamsExtraction::sigCycleStarted,
                batteryParamsWnd, &BatteryParamsWnd::onCycleStarted, Qt::QueuedConnection);
        connect(batteryParamsExtraction, &BatteryParamsExtraction::sigCycleFinished,
                batteryParamsWnd, &BatteryParamsWnd::onCycleFinished, Qt::QueuedConnection);
        connect(batteryParamsWnd, &BatteryParamsWnd::sigSettingsChanged,
                this, &DeviceContainer::onBatParamSettingsChanged);

        batteryParamsWnd->setExtractionRunning(batParamExtractionRunning);

        /*Window is usually opened while the procedure already runs, so the cycles
          extracted before it existed are handed over*/
        QVector<batteryparams_cycle_t> collected = batteryParamsExtraction->getCycles();

        for(int i = 0; i < collected.size(); i++)
        {
            batteryParamsWnd->onCycleFinished(collected[i]);
        }

        batteryParamsWnd->addChargeCycles(chargeCyclesBuffer);
    }

    batteryParamsWnd->show();
    batteryParamsWnd->raise();
    batteryParamsWnd->activateWindow();

    batParamUpdateLiveStatus();
}

void DeviceContainer::onDeviceWndLoadWaveSetStatus(bool status)
{
    QString statusStr = status ? "Started" : "Stopped";

    bool ok = device->setLoadWaveState(status);

    if(ok && (status || !batParamUVFinal))
    {
        batParamRelaxationReset();
        batParamRelaxRunning = (status && batParamRelaxEnabled);
        deviceWnd->enableVoltageAveragePlot(batParamRelaxRunning && (batParamRelaxFilter > 0));
    }

    if(ok && status)
    {
        batteryParamsExtraction->onReset();
        if(batteryParamsWnd != NULL)
        {
            batteryParamsWnd->setProfileName(consumptionProfileName);
            batteryParamsWnd->onClear();
            batteryParamsWnd->addChargeCycles(chargeCyclesBuffer);
        }
    }

    if(ok)
        deviceWnd->setLoadCurrentStatus(status);

    logResult(ok,
              "Load wave " + statusStr,
              "Unable to " + QString(status ? "start" : "stop") + " load wave");
}

void DeviceContainer::onDeviceLoadWaveStopped()
{
    bool ok;

    if(batParamRelaxRestarting) return;
    if(batParamUVFinal) return;

    if(batParamRelaxEnabled && batParamRelaxRunning)
    {
        log->printLogMessage("Battery parameters: pass " + QString::number(batParamRelaxPassesDone + 1) + " finished on maximum pause",
                             LOG_MESSAGE_TYPE_INFO);
        batParamRelaxPauseActive = false;
        batParamRelaxationNextPass();
        return;
    }

    ok = deviceWnd->loadWaveStopped();

    logResult(ok,
              "Load wave completed",
              "Unable to process load wave stopped event");
}

void DeviceContainer::onDeviceWndLoadWaveClear()
{
    bool ok = device->clearLoadWave();

    logResult(ok,
              "Load wave cleared",
              "Unable to clear load wave");
}

void DeviceContainer::onDeviceWndLoadCurrentSetValue(unsigned int current)
{
    bool ok = device->setLoadCurrent(current);

    logResult(ok,
              "Load current successfully set: [" + QString::number(current) + " mA]",
              "Unable to set load current");
}


bool DeviceContainer::createSubDir(const QString &subDirName, QString &fullPath) {
    QString wsPath = m_AppParamsRef->getParamValue("workspacePath");
    QDir dir(wsPath);

    fullPath = wsPath + "/" + subDirName;

    // Check if the main directory exists
    if (!dir.exists()) return false;

    // Check if the subdirectory already exists
    if (dir.exists(subDirName)) return false;

    // Try to create the subdirectory
    if (!dir.mkpath(subDirName)) return false;

    return true;
}

void DeviceContainer::logResult(bool status, const QString &successMsg, const QString &errorMsg)
{
    if(status)
        log->printLogMessage(successMsg, LOG_MESSAGE_TYPE_INFO);
    else
        log->printLogMessage(errorMsg, LOG_MESSAGE_TYPE_ERROR);
}
