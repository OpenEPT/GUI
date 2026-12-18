#ifndef DATAPROCESSING_H
#define DATAPROCESSING_H

#include <QObject>
#include <QThread>
#include "fftw/fftw3.h"
#include "calibrationdata.h"


#define DATAPROCESSING_DEFAULT_NUMBER_OF_BUFFERS        100
#define DATAPROCESSING_DEFAULT_SAMPLES_BUFFER_SIZE      500
#define DATAPROCESSING_DEFAULT_SAMPLE_SIZE              2
#define DATAPROCESSING_DEFAULT_ADC_VOLTAGE_REF          8.179
#define DATAPROCESSING_DEFAULT_ADC_VOLTAGE_K            1.327
#define DATAPROCESSING_DEFAULT_ADC_VOLTAGE_OFF          0
#define DATAPROCESSING_DEFAULT_SHUNT                    0.045
#define DATAPROCESSING_DEFAULT_GAIN                     9.37
#define DATAPROCESSING_DEFAULT_CURRENT_K                1
#define DATAPROCESSING_DEFAULT_CURRENT_OFF              1.63265
#define DATAPROCESSING_DEFAULT_FILTERING_ENABLE         0

typedef enum
{
    DATAPROCESSING_ACQUISITION_STATUS_ACTIVE,
    DATAPROCESSING_ACQUISITION_STATUS_INACTIVE
}dataprocessing_acquisition_status_t;

typedef enum
{
    DATAPROCESSING_CONSUMPTION_MODE_UNDEF,
    DATAPROCESSING_CONSUMPTION_MODE_CURRENT,
    DATAPROCESSING_CONSUMPTION_MODE_CUMULATIVE
}dataprocessing_consumption_mode_t;

typedef enum
{
    DATAPROCESSING_MEASUREMENT_MODE_UNDEF,
    DATAPROCESSING_MEASUREMENT_MODE_VOLTAGE,
    DATAPROCESSING_MEASUREMENT_MODE_CURRENT
}dataprocessing_measurement_mode_t;

typedef enum
{
    DATAPROCESSING_DEVICE_MODE_INT,
    DATAPROCESSING_DEVICE_MODE_EXT
}dataprocessing_device_mode_t;

typedef struct
{
    double average;
    double max;
    double min;
}dataprocessing_dev_info_t;

Q_DECLARE_METATYPE(dataprocessing_consumption_mode_t);
Q_DECLARE_METATYPE(dataprocessing_dev_info_t);


class DataProcessing : public QObject
{
    Q_OBJECT
public:
    explicit                            DataProcessing(QObject *parent = nullptr);
    void                                setDeviceMode(dataprocessing_device_mode_t mode);
    bool                                setNumberOfBuffersToCollect(unsigned int numberOfBaffers);
    bool                                setSamplesBufferSize(unsigned int size);
    bool                                setSamplingPeriod(double aSamplingPeriod);                  //us
    bool                                setSamplingTime(double aSamplingTime);                      //us
    bool                                setResolution(double aResolution);
    bool                                setSamplesNo(unsigned int aSamplesNo);
    bool                                setConsumptionMode(dataprocessing_consumption_mode_t aConsumptionMode);
    bool                                setMeasurementMode(dataprocessing_measurement_mode_t aMeasurementMode);

    bool                                setAcquisitionStatus(dataprocessing_acquisition_status_t aAcquisitionStatus);
    dataprocessing_acquisition_status_t getAcquisitionStatus();

    CalibrationData*                    getCalibrationData();
    bool                                setCalibrationData(float vref, float voff, float vcor, float coff, float ccor);
    bool                                setShunt(float shunt);
    bool                                setGain(float gain);

    void                                calibrationDataUpdated();

signals:
    void                                sigNewVoltageCurrentSamplesReceived(QVector<double> voltage, QVector<double> current, QVector<double> voltageKeys, QVector<double> currentKeys);
    void                                sigNewConsumptionDataReceived(QVector<double> consumption, QVector<double> keys, dataprocessing_consumption_mode_t consumptionMode);
    void                                sigSamplesBufferReceiveStatistics(double dropRate, unsigned int dopPacketsNo, unsigned int fullPacketCounter, unsigned int lastPacketID, unsigned short ebp);
    void                                sigSignalStatistics(dataprocessing_dev_info_t voltage, dataprocessing_dev_info_t current, dataprocessing_dev_info_t consumption);
    void                                sigAverageValues(double current, double voltage);
    void                                sigEBP(QVector<double> ebpValues, QVector<double> ebpKeys);
    void                                sigEBPValue(unsigned int ebpID, double ebpValues, double ebpKeys);
    void                                sigAcquisitionCounterReset();

public slots:
    void                                onNewSampleBufferReceived(QVector<double> rawData, int packetID,int magic);
    void                                armCounterRoll();

private:
    void                                initBuffers();
    void                                initStatData();
    void                                initVoltageBuffer();
    void                                initFFTBuffer();
    void                                initCurrentBuffer();
    void                                initConsumptionBuffer();
    void                                initKeyBuffer();
    void                                initEBPBuffer();
    void                                processSignalWithFFT(const QVector<double> &inputSignal, double threshold, QVector<double> &outputSignal, QVector<double>& amplitudeSpectrum, double sampling_time_ms, QVector<double>& frequencies, QVector<double> &minmax);
    void                                signalFFT(const QVector<double>& inputSignal, fftw_complex* fftOutput, QVector<double>& amplitudeSpectrum, double sampling_time_ms, QVector<double>& frequencies);

    /* Stream link received data in separate worker thread*/
    QThread                             *dataProcessingThread;

    /* */
    unsigned int                        currentNumberOfBuffers;
    unsigned int                        lastBufferUsedPositionIndex;
    unsigned int                        receivedPacketCounter;      //During one session
    unsigned int                        lastReceivedPacketID;
    unsigned int                        dropPacketsNo;          //Number of dropped packets
    unsigned int                        ebpNo;                  //Number of energy breakPoint
    bool                                firstPacketReceived;    //
    bool                                prvRollArmed;
    int                                 prvRollPrevId;

    /* */
    double                              samplingPeriod;         //ms
    double                              samplingTime;           //ms
    double                              voltageInc;
    double                              currentInc;
    double                              adcResolution;

    /* */
    unsigned int                        maxNumberOfBuffers;
    unsigned int                        samplesBufferSize;

    /* */
    QVector<double>                     voltageDataCollected;
    QVector<double>                     fftDataCollectedVoltage;
    QVector<double>                     fftDataCollectedCurrent;
    QVector<double>                     voltageDataCollectedFiltered;
    QVector<double>                     currentDataCollected;
    QVector<double>                     currentDataCollectedFiltered;
    QVector<double>                     currentConsumptionDataCollected;
    QVector<double>                     cumulativeConsumptionDataCollected;
    double                              lastCumulativeCurrentConsumptionValue;
    QVector<double>                     voltageKeysDataCollected;
    QVector<double>                     currentKeysDataCollected;
    QVector<double>                     consumptionKeysDataCollected;
    QVector<double>                     fftKeysDataCollected;
    QVector<bool>                       ebpFlags;
    QVector<double>                     ebpValue;
    QVector<double>                     ebpValueKey;

    dataprocessing_dev_info_t           voltageStat;
    dataprocessing_dev_info_t           currentStat;
    dataprocessing_dev_info_t           consumptionStat;

    double                              maxVoltageF;
    double                              maxCurrentF;
    double                              minVoltageF;
    double                              minCurrentF;
    QVector<double>                     minMax;
    bool                                filteringEnable;

    /**/
    double                              adcVoltageRef;
    double                              adcVoltageK;
    double                              adcVOltageOff;
    double                              adcCurrentK;
    double                              adcCurrentOff;


    /**/
    dataprocessing_acquisition_status_t acquisitionStatus;
    dataprocessing_consumption_mode_t   consumptionMode;
    dataprocessing_measurement_mode_t   measurementMode;
    dataprocessing_device_mode_t        deviceMode;

    /**/
    CalibrationData                     *calData;

    /**/
    unsigned int                        samplesNo;

};

#endif // DATAPROCESSING_H
