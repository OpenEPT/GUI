#ifndef DEVICE_H
#define DEVICE_H

#include <QObject>
#include <QString>
#include <QTimer>
#include "Links/controllink.h"
#include "Links/statuslink.h"
#include "Links/streamlink.h"
#include "Processing/dataprocessing.h"
#include "Links/edlink.h"
#include "Processing/epprocessing.h"
#include "Processing/calibrationdata.h"
#include "Processing/charginganalysis.h"
#include "Processing/Parameters/deviceparameters.h"
#include "Processing/Parameters/applicationparameters.h"
#include "Processing/waveform.h"

/* Resolution sample time offset based on STM32H755ZI offset */
#define     DEVICE_ADC_RESOLUTION_16BIT_STIME_OFFSET    8.5
#define     DEVICE_ADC_RESOLUTION_14BIT_STIME_OFFSET    7.5
#define     DEVICE_ADC_RESOLUTION_12BIT_STIME_OFFSET    6.5
#define     DEVICE_ADC_RESOLUTION_10BIT_STIME_OFFSET    5.5
#define     DEVICE_ADC_TIMER_INPUT_CLK                  200000000 //Hz
#define     DEVICE_ADC_DEFAULT_SAMPLING_PERIOD          0.000001 //s


typedef enum{
    DEVICE_ADC_UNKNOWN                 = 0,
    DEVICE_ADC_INTERNAL                = 1,
    DEVICE_ADC_EXTERNAL                = 2
}device_adc_t;

typedef enum{
    DEVICE_ADC_RESOLUTION_UKNOWN       = 1,
    DEVICE_ADC_RESOLUTION_16BIT        = 16,
    DEVICE_ADC_RESOLUTION_14BIT        = 14,
    DEVICE_ADC_RESOLUTION_12BIT        = 12,
    DEVICE_ADC_RESOLUTION_10BIT        = 10
}device_adc_resolution_t;

typedef enum{
    DEVICE_ADC_SAMPLING_TIME_UKNOWN   = 0,
    DEVICE_ADC_SAMPLING_TIME_1C5      = 1,
    DEVICE_ADC_SAMPLING_TIME_2C5      = 2,
    DEVICE_ADC_SAMPLING_TIME_8C5      = 8,
    DEVICE_ADC_SAMPLING_TIME_16C5     = 16,
    DEVICE_ADC_SAMPLING_TIME_32C5     = 32,
    DEVICE_ADC_SAMPLING_TIME_64C5     = 64,
    DEVICE_ADC_SAMPLING_TIME_387C5    = 387,
    DEVICE_ADC_SAMPLING_TIME_810C5    = 810
}device_adc_ch_sampling_time_t;

typedef enum{
    DEVICE_ADC_CLOCK_DIV_UKNOWN        = 0,
    DEVICE_ADC_CLOCK_DIV_1             = 1,
    DEVICE_ADC_CLOCK_DIV_2             = 2,
    DEVICE_ADC_CLOCK_DIV_4             = 4,
    DEVICE_ADC_CLOCK_DIV_6             = 6,
    DEVICE_ADC_CLOCK_DIV_8             = 8,
    DEVICE_ADC_CLOCK_DIV_10            = 10,
    DEVICE_ADC_CLOCK_DIV_12            = 12,
    DEVICE_ADC_CLOCK_DIV_16            = 16,
    DEVICE_ADC_CLOCK_DIV_32            = 32,
    DEVICE_ADC_CLOCK_DIV_64            = 64,
    DEVICE_ADC_CLOCK_DIV_128           = 128,
    DEVICE_ADC_CLOCK_DIV_256           = 256
}device_adc_clock_div_t;

typedef enum{
    DEVICE_ADC_AVERAGING_UKNOWN        = 0,
    DEVICE_ADC_AVERAGING_DISABLED      = 1,
    DEVICE_ADC_AVERAGING_2             = 2,
    DEVICE_ADC_AVERAGING_4             = 4,
    DEVICE_ADC_AVERAGING_8             = 8,
    DEVICE_ADC_AVERAGING_16            = 16,
    DEVICE_ADC_AVERAGING_32            = 32,
    DEVICE_ADC_AVERAGING_64            = 64,
    DEVICE_ADC_AVERAGING_128           = 128,
    DEVICE_ADC_AVERAGING_256           = 256,
    DEVICE_ADC_AVERAGING_512           = 512,
    DEVICE_ADC_AVERAGING_1024          = 1024
}device_adc_averaging_t;

class Device : public QObject
{
    Q_OBJECT
public:
    explicit Device(QObject *parent = nullptr, ApplicationParameters* params=nullptr, unsigned int deviceID=0);
    ~Device();

    DeviceParameters *parameters() const;
    bool        acquisitionStart();
    bool        acquisitionStop();
    void        drainAcquisitionPipeline();
    void        armCounterRoll();
    bool        acquisitionPause();
    bool        setName(QString aNewDeviceName);
    bool        getName(QString* aDeviceName);
    bool        getDeviceNameFromDevice();
    void        controlLinkAssign(ControlLink* link);
    bool        establishStatusLink(QString ip);
    void        controlLinkReconnect();
    bool        createStreamLink(QString ip, int* id);
    bool        recreateStreamLink();
    bool        reestablishStatusLink();
    bool        isStreamLinkConfigured();
    void        closeConnection();
    void        epLinkServerCreate();
    void        statusLinkServerCreate();
    bool        establishEPLink(QString ip);
    void        sendControlMsg(QString msg);
    bool        setADC(device_adc_t aAdc);
    bool        setEPEnable(bool aEPEnable);
    bool        setResolution(device_adc_resolution_t resolution);
    bool        getResolution(device_adc_resolution_t* resolution = NULL);    
    bool        setSamplesNo(unsigned int aSamplesNo);
    void        syncSamplesNoFromParameters();
    bool        setClockDiv(device_adc_clock_div_t clockDiv);
    bool        getClockDiv(device_adc_clock_div_t* clockDiv = NULL);
    bool        setChSampleTime(device_adc_ch_sampling_time_t sampleTime);
    bool        getChSampleTime(device_adc_ch_sampling_time_t* sampleTime=NULL);
    bool        setAvrRatio(device_adc_averaging_t averagingRatio);
    bool        getAvrRatio(device_adc_averaging_t* averagingRatio=NULL);
    bool        setSamplingPeriod(QString time);
    bool        getSamplingPeriod(QString* time = NULL);

    bool        getCalParam();
    bool        setCalParam();
    bool        storeParam();
    bool        reset();

    bool        getGainParam();
    bool        getShuntParam();

    bool        getMAC();
    bool        setDeviceIp(QString value);
    bool        getDeviceIp();
    bool        setDeviceNetmask(QString value);
    bool        getDeviceNetmask();
    bool        setDeviceGateway(QString value);
    bool        getDeviceGateway();
    bool        getHWSerial();
    bool        getSWSerial();

    bool        setVOffset(QString off);
    bool        getVOffset(QString* off=NULL);
    bool        setCOffset(QString off);
    bool        getCOffset(QString* off=NULL);

    bool        setUVoltageValue(float value);
    bool        getUVoltageValue(float* value = nullptr);

    bool        setOVoltageValue(float value);
    bool        getOVoltageValue(float* value = nullptr);

    bool        setOCurrentValue(int value);
    bool        getOCurrentValue(int* value = nullptr);

    bool        getBDSize(int* value=nullptr);
    bool        getBDFContentFull(QString* content);
    bool        setBDFContent(QByteArray* content);
    bool        BDFormat();


    bool        getChargerBDContentFull(QString* content);
    bool        setChargerBDContent(QByteArray* content);


    bool        getADCInputClk(QString* clk = NULL);
    double      obtainSamplingTime();    //This function determine time interval from start of until the acquisition end. Dont mix it with acquisiton (sampling) period
    bool        acquireDeviceConfiguration(device_adc_t aAdc = DEVICE_ADC_INTERNAL);

    bool        setDataProcessingMaxNumberOfBuffers(unsigned int maxNumber);
    bool        setDataProcessingConsumptionType(dataprocessing_consumption_mode_t aConsumptionMode);
    bool        setDataProcessingMeasurementType(dataprocessing_measurement_mode_t aMeasurementMode);

    CalibrationData* getCalibrationData();
    void        calibrationUpdated();

    bool        getChargerConnectionStatus(bool* status = NULL);

    bool        setPPathStatus(bool status);
    bool        getPPathStatus(bool* status = NULL);
    bool        setBatStatus(bool status);
    bool        getBatStatus(bool* status= NULL);
    bool        setDACStatus(bool status);
    bool        getDACStatus(bool* status= NULL);
    bool        setLoadStatus(bool status);
    bool        getLoadStatus(bool* status= NULL);
    bool        setLoadCurrent(int current);
    bool        getLoadCurrent(int* current= NULL);
    bool        setLoadWave(Waveform wave);
    bool        setLoadWaveState(bool active);
    bool        clearLoadWave();
    bool        setChargerStatus(bool status);
    bool        getChargerStatus(bool* status= NULL);
    bool        setChargerCurrent(int current);
    bool        getChargerCurrent(int* current= NULL);
    bool        setChargerTermCurrent(int current);
    bool        getChargerTermCurrent(int* current= NULL);
    bool        setChargerMaxChargingCurrent(int current);
    bool        getChargerMaxChargingCurrent(int* current= NULL);
    bool        setChargerTermVoltage(float voltage);
    bool        getChargerTermVoltage(float* voltage= NULL);
    bool        getChargerHWSerial(QString* serial= NULL);
    bool        getChargerFWVersion(QString* version= NULL);
    bool        getChargerRegister(int reg, int* value = NULL);
    bool        setChargerRegister(int reg, int value);
    int         getChargerEepromSize();
    bool        readChargerEeprom(QByteArray* out);
    bool        writeChargerEeprom(const QByteArray& data);
    bool        formatChargerEeprom();
    bool        storeChargerConfig();
    bool        startChargerVoltageStream();
    bool        stopChargerVoltageStream();
    bool        getChargerVCal(double* gain);
    bool        setChargerVCal(double gain);
    bool        latchTrigger();
    bool        getUVoltageStatus(bool* status = NULL);
    bool        getOVoltageStatus(bool* status = NULL);
    bool        getOCurrentStatus(bool* status = NULL);


signals:
    void        sigBDChunkRead(float percentage);
    void        sigBDChunkWrite(float percentage);
    void        sigControlLinkConnected();
    void        sigControlLinkDisconnected();
    void        sigStatusLinkNewDeviceAdded(QString aDeviceIP);
    void        sigStatusLinkNewMessageReceived(QString aDeviceIP, QString aMessage);
    void        sigStatusLinkStale();
    void        sigStatusLinkRecovered();
    void        sigNewResponseReceived(QString response, bool executionStatus);

    void        sigResolutionObtained(QString resolution);
    void        sigChSampleTimeObtained(QString chstime);
    void        sigSampleTimeObtained(QString stime);

    void        sigCalParamObtained(float vref, float voff, float vcor, float coff, float ccor);
    void        sigShuntParamObtained(float shunt);
    void        sigGainParamObtained(float gain);

    void        sigMACObtained(QString mac);
    void        sigHWSerialObtained(QString serial);
    void        sigSWSerialObtained(QString version);



    void        sigClockDivObtained(QString clkDiv);
    void        sigAdcInputClkObtained(QString inClk);
    void        sigCOffsetObtained(QString coffset);
    void        sigVOffsetObtained(QString voffset);
    void        sigChargerConnectionStatusObtained(bool status);
    void        sigPPathStateObtained(bool  state);
    void        sigLoadStateObtained(bool  state);
    void        sigBatStateObtained(bool  state);
    void        sigDACStateObtained(bool  state);
    void        sigChargerStateObtained(bool  state);
    void        sigUVoltageObtained(bool  state);
    void        sigOVoltageObtained(bool  state);
    void        sigOCurrentObtained(bool  state);
    void        sigUVoltageValueObtained(float value);
    void        sigOVoltageValueObtained(float value);
    void        sigOCurrentValueObtained(int value);
    void        sigBDSizeObtained(int value);
    void        sigSamplesNoObained(unsigned int samplesNo);
    void        sigChargingDone();
    void        sigLoadWaveStopped();

    void        sigLoadCurrentObtained(int  current);

    void        sigChargerCurrentObtained(int  current);
    void        sigChargerTermCurrentObtained(int  current);
    void        sigChargerMaxChargingCurrentObtained(int  current);
    void        sigChargerTermVoltageObtained(float  voltage);


    void        sigChargerHWSerialObtained(QString  serial);
    void        sigChargerFWVersionObtained(QString  serial);
    void        sigChargerModeObtained(QString  mode);
    void        sigChargerVoltageObtained(double voltageV, quint16 rawAdc);
    void        sigChargerStatusObtained(int stat0);


    void        sigAvgRatio(QString voffset);
    void        sigSamplingTimeChanged(double value);
    void        sigVoltageCurrentSamplesReceived(QVector<double> voltage, QVector<double> current, QVector<double> voltageKeys, QVector<double> currentKeys);
    void        sigNewConsumptionDataReceived(QVector<double> consumption, QVector<double> keys, dataprocessing_consumption_mode_t mode);
    void        sigNewStatisticsReceived(dataprocessing_dev_info_t voltageStat, dataprocessing_dev_info_t currentStat, dataprocessing_dev_info_t consumptioStat);
    void        sigNewSamplesBuffersProcessingStatistics(double dropRate,  unsigned int dropPacketsNo, unsigned int fullReceivedBuffersNo, unsigned int lastBufferID, unsigned short ebp);
    void        sigNewEBP(QVector<double> ebpValues, QVector<double> ebpKeys);
    void        sigNewEBPFull(double value, double key, QString name);
    void        sigAcqusitionStarted();
    void        sigAcqusitionStopped();
    void        sigAcquisitionCounterReset();
    void        sigChargingStatusChanged(charginganalysis_status_t status);
public slots:
    void        onControlLinkConnected();
    void        onControlLinkDisconnected();
    void        onControlLinkAsyncMessage(QString message);

private slots:
    void        onStatusLinkNewDeviceAdded(QString aDeviceIP);
    void        onStatusLinkNewMessageReceived(QString aDeviceIP, QString aMessage);
    void        onStatusKeepaliveTimeout();
    void        onEPLinkNewDeviceAdded(QString aDeviceIP);
    void        onEPLinkNewMessageReceived(QString aDeviceIP, QString aMessage);
    void        onNewVoltageCurrentSamplesReceived(QVector<double> voltage, QVector<double> current, QVector<double> voltageKeys, QVector<double> currentKeys);
    void        onNewSamplesBuffersProcessingStatistics(double dropRate,  unsigned int dropPacketsNo, unsigned int fullReceivedBuffersNo, unsigned int lastBufferID, unsigned short ebp);
    void        onNewConsumptionDataReceived(QVector<double> consumption, QVector<double> keys, dataprocessing_consumption_mode_t mode);
    void        onNewStatisticsReceived(dataprocessing_dev_info_t voltageStat, dataprocessing_dev_info_t currentStat, dataprocessing_dev_info_t consumptioStat);
    void        onNewEBP(QVector<double> ebpValues, QVector<double> ebpKeys);
    void        onNewEBPFull(double value, double key, QString name);
    void        onChargingStatusChanged(charginganalysis_status_t status);
private:
    //QString                         deviceName;
    int                             deviceIDDynamic;
    double                          samplingPeriod;                //ms
    device_adc_resolution_t         adcResolution;
    device_adc_ch_sampling_time_t   adcChSamplingTime;
    device_adc_clock_div_t          adcClockingDiv;
    device_adc_averaging_t          adcAveraging;
    device_adc_t                    adc;
    double                          adcInputClkValue;

    double                          adcResolutionSampleTimeOffset;
    double                          adcSampleTimeOffset;
    double                          adcSampleTime;                  //s

    ControlLink*                    controlLink;
    StatusLink*                     statusLink;
    StreamLink*                     streamLink;
    QString                         streamInterfaceIp;
    QTimer*                         statusKeepaliveWatchdog = nullptr;
    bool                            statusKeepaliveStaleReported = false;
    EDLink*                         energyPointLink;
    DataProcessing*                 dataProcessing;
    ChargingAnalysis*               chargingAnalysis;
    EPProcessing*                   energyPointProcessing;
    QString                         voltageOffset;
    QString                         currentOffset;
    QString                         adcInputClk;

    bool                            ppathState;
    bool                            loadState;
    int                             loadValue;
    bool                            dacState;
    bool                            batState;
    bool                            chargerState;
    bool                            chargerConnectionStatus;
    bool                            uvoltage;
    bool                            ovoltage;
    bool                            ocurrent;


    int                            chargerCurrent; //mA
    int                            chargerTermCurrent; //%
    float                          chargerTermVoltage; //V

    /*This should be removed when stream link is defined*/
    //int                             streamID;

    /**/
    bool                            epEnabled;

    double                          computeFittedValue(double x);
    double                          computeFittedValueInverse(double x);

    /**/
    unsigned int                    samplesNo;

    /**/
    DeviceParameters                *m_params;
    ApplicationParameters           *m_AppParams;

};

#endif // DEVICE_H
