#ifndef ENERGYCONTROLWND_H
#define ENERGYCONTROLWND_H

#include <QWidget>
#include <QTabWidget>
#include <QString>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMap>
#include <QTimeEdit>
#include <QPushButton>
#include <QComboBox>
#include <QTextEdit>
#include <QTimer>
#include <QMessageBox>
#include <QInputDialog>
#include <QRadioButton>
#include <QButtonGroup>
#include <QCheckBox>
#include <QSpinBox>
#include <QTableWidget>
#include <QFileDialog>
#include "Processing/waveform.h"


#define ENTRY_LABEL_WIDTH 180
#define ENTRY_EDIT_WIDTH  120
#define ENTRY_UNIT_WIDTH  60
#define ENTRY_ROW_HEIGHT  28
#define BUTTON_WIDTH  100
#define INDICATOR_WIDTH 30
#define BUTTON_HEIGHT 28


typedef struct {
    double socHigh;
    double socLow;
    double accuracy;
    double amplitude;
    double pause;
    double relaxThreshold;
    double relaxWindow;
    double relaxFilter;
} batparams_region_t;

enum LoadMode {
    LoadModeStatic = 0,
    LoadModeStandardWave,
    LoadModeCustomWave,
    LoadModeBatParamExtraction
};

enum Mode {
    ModeUknown,
    ModeLoad,
    ModeCharge,
    ModeChDisch
};


enum ChargingState {
    Discharge,
    Charge,
    Relax,
    Unknown1
};

enum ConfigurationState {
    Ongoing,
    Configured
};

enum ChDschState {
    ChDschUnknown = 0,
    ChDschDischarge,
    ChDschCharge,
    ChDschDischargeRelax,
    ChDschChargeRelax
};

enum StepStatus {
    StepUnknown = 0,
    StepOngoing,
    StepDone
};

struct ChDschCycleStep {
    ChDschState state;
    StepStatus status;
};

struct ChDschCycleDef {
    int     chargeCurrent;      // mA
    double  termVoltage;        // V
    int     termCurrent;        // % (0 = Disabled, 5, 10, 20)
    QString chargeRelax;        // "hh:mm:ss"
    QString dischargeProfile;   // library wave name
    QString dischargeRelax;     // "hh:mm:ss"
    int     repeat;             // number of times this cycle repeats
};

namespace Ui {
class EnergyControlWnd;
}

class EnergyControlWnd : public QWidget
{
    Q_OBJECT

public:
    explicit EnergyControlWnd(QWidget *parent = nullptr);

    Mode getMode();

    void chargerConnectionStatusSet(bool connected);

    void underVoltageStatusSet(bool enabled);
    void overVoltageStatusSet(bool enabled);
    void overCurrentStatusSet(bool enabled);


    void loadStatusSet(bool enabled);
    void pPathStatusSet(bool enabled);
    void batteryStatusSet(bool enabled);

    // Load tab
    void loadCurrentSet(int current);
    bool loadCurrentStatusSet(bool status);
    LoadMode loadModeGet();
    Waveform loadActiveWaveGet();
    bool loadWaveStopped();
    void epEnabledStatusSet(bool enabled);

    // Charger tab
    void chargerCurrentSet(int current);
    void chargerTermVoltageSet(float voltage);
    void chargerTermCurrentSet(int current);
    bool chargerCurrentStatusSet(bool status);
    void chargingDone();

    void chargerFWVersionSet(const QString& name);
    void chargerSerialNumberSet(const QString& serial);
    void chargerMaxCurrentSet(int current);

    // Charge/Discharge tab
    void chdischDischargeCurrentSet(int current);
    void chdischChargeCurrentSet(int current);
    void chdischDischargeRelaxTimeSet(const QTime &time);
    void chdischChargeRelaxTimeSet(const QTime &time);
    void chdischDischargeRelaxDone();
    void chdischChargeRelaxDone();
    bool chdischStartStatusSet(bool status, ChDschState state);

    void setChargingState(ChargingState state);
    void setConfigurationState(ConfigurationState state);



    ~EnergyControlWnd();

signals:
    void sigLoadStatusChanged(bool status);
    void sigPPathStatusChanged(bool status);
    void sigBatteryStatusChanged(bool status);

    void sigLoadCurrentChanged(unsigned int current);
    void sigLoadCurrentStatusChanged(bool start);
    void sigLoadWaveChanged(Waveform wave);
    void sigLoadWaveStatusChanged(bool start);
    void sigLoadWaveClear();
    void sigBatParamExtractionRunning(bool running);
    void sigBatParamViewRequested();
    void sigBatParamProcedureActive(bool active);
    void sigBatParamCapacityChanged(double capacity);
    void sigBatParamRelaxationChanged(bool enabled, double thresholdMv, double windowS, double filterMs);
    void sigChargeMarkersEnabled(bool enabled);

    void sigChargingCurrentChanged(unsigned int newCurrent);
    void sigChargingTermVoltageChanged(float newVoltage);
    void sigChargingTermCurrentChanged(unsigned int newTermCurrent);
    void sigChargingCurrentStatusChanged(bool start);

    void sigChDschWriteToFileToogled(bool state);
    void sigChDschAcqControl(int action, int cycleNumber);
    void sigChDschProgramInfo(QString info);
    void sigChDschTimingInfo(QString line);
    void sigChDschInitActive(bool active);
    void sigChDschDischargeActive(bool active);

    void sigResetProtection();

private slots:
    void onLoadModeChanged(const QString &mode);
    void onStdWaveParamChanged();
    void onWaveLibraryChanged();
    void onCustomWaveLibrarySelected(int index);
    void onCustomWaveLoadFile();
    void onCustomWaveExportFile();
    void onCustomWaveAddRow();
    void onCustomWaveRemoveRow();
    void onCustomWaveClear();
    void onLoadWaveSave();
    void onCustomWaveDeleteFromLibrary();
    void onCustomWaveTableChanged();
    void onBatParamChanged();
    void onBatParamAddRegion();
    void onBatParamRemoveRegion();
    void onBatParamClearRegions();
    void onBatParamLibrarySelected(int index);
    void onBatParamLibraryDelete();

    void onLoadStatusChanged();
    void onPPathStatusChanged();
    void onBatteryStatusChanged();

    void onLoadSet();
    void onLoadStartStop();
    void onLoadWaveClear();
    void onDischargeTimerTimeout();

    void onChargerEntryChanged(const QString &);
    void onChargingConfigSet();
    void onChargingTimerTimeout();
    void onChargingStartStop();

    void onChDschDischargeRelaxTick();
    void onChDschChargeRelaxTick();
    void onChDschChargingTimerTimeout();
    void onChDschDischargeTimerTimeout();
    void onChdischDirectionChanged();
    void onChdischInitToggled(bool enabled);
    void onChdischUseCycleTableToggled(bool enabled);
    void onChdischWriteEachCycleToggled(bool enabled);
    void onChdischAddCycleRowClicked();
    void onChdischRemoveCycleRowClicked();
    void onChdischCycleTableChanged();
    void onChdischCycleRollTick();
    void onChDschProfileChanged(const QString &profile);
    void onChDschConfigSet();
    void onChDschNextStep();
    void onChDschStartStop();
    void onChDschWriteToFileToogled();


    void onResetProtection();

private:
    Ui::EnergyControlWnd *ui;

    Mode                        mode;

    QMap<QString, QLineEdit*> chargerInfoEdits;
    QMap<QString, QLineEdit*> loadEntryEdits;
    QMap<QString, QTimeEdit*> loadTimeEdits;
    QMap<QString, QPushButton*> loadButtons;
    QMap<QString, QComboBox*> loadComboBoxEdits;
    QMap<QString, QTextEdit*> loadTextEdits;

    QMap<QString, QLineEdit*> chargerEntryEdits;
    QComboBox *chargerTermCurrentCombo;
    bool chargerTermCurrentChanged;
    QMap<QString, QTimeEdit*> chargerTimeEdits;
    QMap<QString, QPushButton*> chargerButtons;
    QMap<QString, bool> chargerEntryChanged;

    QMap<QString, QLineEdit*> chdischEntryEdits;
    QMap<QString, QTimeEdit*> chdischTimeEdits;
    QMap<QString, QPushButton*> chdischButtons;
    QMap<QString, QButtonGroup*> chdischDirectionGroups;
    QMap<QString, QCheckBox*> chdischCheckBox;
    QMap<QString, QCheckBox*> chdischWriteToFileCheckBox;
    QMap<QString, QComboBox*> chdischComboBoxEdits;
    QWidget  *chdischStaticProfileWidget;
    QWidget  *chdischLibraryProfileWidget;
    Waveform  chdischActiveWave;

    QMap<QString, QLabel*>      statusIndicators;
    QMap<QString, QPushButton*> statusControlButtons;
    QMap<QString, QLabel*>      statusControlLabels;


    QMap<QString, QPushButton*> protectionButtons;

    QLabel *configurationStatus;
    QLabel *chargingStatus;

    QWidget *loadCurrentWidget;             // for Static mode
    QWidget *standardWaveWidget;            // for Standard wave mode
    QWidget *customWaveWidget;              // for Custom wave mode
    QWidget *batParamWidget;                // for Battery parameter extraction mode
    QTableWidget *customWaveTable;
    QComboBox *customWaveLibraryCombo;
    QComboBox *batParamLibraryCombo;
    QPushButton *batParamLibraryDeleteButton;
    QLineEdit *customWaveNameEdit;
    QLabel   *stdWaveInfoLabel;
    QLabel   *customWaveInfoLabel;
    QTableWidget *batParamTable;
    QPushButton  *batParamAddRegionButton;
    QPushButton  *batParamRemoveRegionButton;
    QPushButton  *batParamClearRegionButton;
    QPushButton  *batParamViewButton;
    QComboBox    *batParamRelaxCombo;
    QLabel   *batParamInfoLabel;
    QMap<QString, QPushButton*> customWaveButtons;
    Waveform  loadActiveWave;
    bool      epEnabled;
    bool      customWaveTableUpdating;

    bool chargerConnected;

    bool loadStatus;
    bool ppathStatus;
    bool battStatus;

    bool uVoltage;
    bool oVoltage;
    bool oCurrent;

    QTabWidget *tabWidget;

    unsigned int staticLoadCurrent;
    bool         loadStartStopStatus;
    QTimer*      dischargeTimer;
    QWidget*     loadTab;


    unsigned int staticChargingCurrent;
    unsigned int staticChargingTermCurrent;
    float        staticChargingTermVoltage;
    bool         chargingStartStopStatus;
    QTimer*      chargeTimer;
    QWidget*     chargerTab;

    QTimer      *chdischChargeRelaxTimer = nullptr;
    QTime        chdischChargeRelaxRemaining;
    QTimer      *chdischDischargeRelaxTimer = nullptr;
    QTime        chdischDischargeRelaxRemaining;
    unsigned int chdischCurrentStepIndex;
    int          chdischCyclesTotal;
    int          chdischCyclesDone;
    bool         chdischStartStopStatus;
    ChDschCycleStep chdischCycleStartStep;
    ChDschCycleStep chdischCycleSteps[4];
    bool         chdischInitEnabled;
    bool         chdischInitActive;
    ChDschState  chdischInitState;
    QLabel*      chdischInitLabel = nullptr;
    QLabel*      chdischInitArrow = nullptr;

    QTableWidget* chdischCycleTable = nullptr;
    bool         chdischUseCycleTable = false;
    bool         chdischWriteEachCycleSeparate = true;
    QVector<ChDschCycleDef> chdischProgram;
    int          chdischProgramRowIndex = 0;
    int          chdischProgramRepeatDone = 0;
    int          chdischGlobalCycleNo = 0;
    QTimer*      chdischCycleRollTimer = nullptr;
    int          chdischRollPhase = 0;
    int          chdischRollCycleNo = 0;
    bool         chdischRollForInit = false;
    int          chdischCycleRollDelayMs = 0;
    QSpinBox*    chdischRollDelaySpin = nullptr;
    QLabel*      chdischCycleStatusLabel = nullptr;
    QMap<QString, QLabel*> chdischCycleDirectionLabels;
    QTimer*      chdischChargeTimer;
    QTimer*      chdischDischargeTimer;
    QWidget*     chdischTab;

    bool         waveMarkersConfirm(Waveform wave);
    void         loadStopRequest();
    Waveform     buildStandardWave();
    Waveform     buildCustomWave();
    Waveform     buildBatParamWave();
    bool         batParamCompute(batparams_region_t region, unsigned int *pulseDuration, int *repetitions, QString *error);
    batparams_region_t batParamRegion0();
    bool         batParamRelaxationEnabled();
    void         updateBatParamInfo();
    void         fillCustomWaveTable(Waveform wave);
    QTableWidget* createWaveTable(bool editable);
    void         batParamRegionsInit();
    void         batParamAddRegionRow(batparams_region_t region);
    QVector<batparams_region_t> batParamRegionsGet();
    void         fillWaveTable(QTableWidget *table, Waveform wave);
    void         addWaveTableRow(QTableWidget *table, waveform_chunk_t chunk, int row);
    void         addCustomWaveTableRow(waveform_chunk_t chunk, int row);
    QTableWidgetItem* createCustomWaveTableItem(QString text);
    QString      getCustomWaveTableText(int row, int column);
    void         refreshCustomWaveLibraryCombo();
    QString      getCustomWaveLibraryName(int index);
    void         refreshBatParamLibraryCombo();
    void         loadBatParamWaveToUi(Waveform wave);
    void         updateStdWaveInfo();
    void         updateCustomWaveInfo();
    QPushButton* createSmallButton(const QString& text, QHBoxLayout* layout);
    QHBoxLayout* createEntryRow(const QString& entryName, const QString& unit, QMap<QString, QLineEdit*>& entryMap);
    QHBoxLayout* createTimeEntryRow(const QString &entryName,QMap<QString, QTimeEdit*> &entryMap, bool enabled=true, bool readOnly=false);
    QHBoxLayout* createButtonRow(const QString& entryName, const QString& displayName, QMap<QString, QPushButton*>& buttonMap);
    QHBoxLayout* createSectionHeader(const QString &title);
    QHBoxLayout* createIndicationStatusRow(const QString &entryName,const QString &statusText,QMap<QString, QLabel*> &statusMap);
    QHBoxLayout* createDropBoxEntry(const QString& entryName, const QStringList& values, QMap<QString, QComboBox*>& comboMap);
    QVBoxLayout* createQTextEditRow(const QString &entryName, QMap<QString, QTextEdit*> &entryMap);
    QHBoxLayout* createControlRow(const QString& entryName, const QString& labelPrefix, QMap<QString, QPushButton*>& buttonMap);
    QVBoxLayout* createRadioButtonRow(const QString &groupName,int count,const QStringList &names, QMap<QString, QButtonGroup*> &radioGroups);
    QHBoxLayout* createCheckButtonRow(const QString& entryName, QMap<QString, QCheckBox*>& checkBoxMap);
    QHBoxLayout* createCheckBoxesRow(int count, const QStringList& checkBoxNames, QMap<QString, QCheckBox*>& checkBoxMap);
    QHBoxLayout* createCycleDirectionStatusRow();
    void         setTabControlsEnabled(QWidget *tab, bool enabled);
    void         setTabColor(QTabWidget *tabWidget, QWidget *tab, bool enabled);
    void         chDischStartDischargeRelaxTimeout();
    void         chDischStartChargeRelaxTimeout();
    void         chdischResetCycles();
    void         assignCycleStatusRowDirection(const ChDschCycleStep steps[4]);
    void         chdischCycleStepDone(ChDschState step);
    int          chdischStateToIndex(ChDschState step);
    void         chdischCycleStepOngoing(ChDschState step);
    void         chdischUpdateCycleStatusSteps(const ChDschCycleStep steps[4]);
    bool         chdischDoneCurrentStep();
    LoadMode     chdischDischargeProfileGet();
    bool         chdischDischargeProfileValid();
    bool         chdischDischargeIsBatParam();
    void         chdischDischargeStart();
    void         chdischDischargeStop();
    void         chdischRefreshLibraryCombo();
    bool         chdischMoveToNextStep();
    void         chdischStartStep();
    void         chdischInitDone();
    void         chdischUpdateInitLabel(StepStatus status);
    void         chdischCycleCompleted();
    QWidget*     createCycleTableWidget();
    void         chdischAddCycleRow(int chargeCurrent, double termVoltage, int termCurrent, const QString& chargeRelax, const QString& profile, const QString& dischargeRelax, int repeat);
    void         chdischRefreshCycleTableNumbers();
    void         chdischRefreshCycleTableProfiles();
    void         chdischBuildProgramFromTable();
    void         chdischApplyCycleParams(const ChDschCycleDef& def);
    void         chdischBeginCountedCycle();
    void         chdischStartCycleStepsNow();
    void         chdischStartInitAction();
    void         chdischSetCycleStatus(const QString& text);
    void         chdischSaveProgramToSettings();
    void         chdischLoadProgramFromSettings();
    QString      chdischProgramInfoString();

};

#endif // ENERGYCONTROLWND_H
