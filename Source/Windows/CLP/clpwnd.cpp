#include "clpwnd.h"
#include "ui_clpwnd.h"
#include "Windows/Console/consolewnd.h"
#include "Windows/Device/profiletypedialog.h"
#include <QFileDialog>
#include <QNetworkInterface>
#include <QOpenGLWidget>
#include <QSettings>
//#include <QDebug>

/*TODO: Declare this in config file*/
#define PLOT_MINIMUM_SIZE_WIDTH     200
#define PLOT_MINIMUM_SIZE_HEIGHT    100
#define PLOTS_LAYOUT_SETTINGS_KEY   "CLPWnd/plotsLayout2x2"   /* new key: a saved 3-plot layout would misplace the SoC dock */

/* Live display window: how much of the most recent data is kept on screen while
 * tracking (same mechanism as EPP's Plot::trackWindowMs). This is NOT "Max Num
 * of Packets" - that only controls how many packets are accumulated per update. */
#define CLP_PLOT_WINDOW_MS          10000.0


CLPWnd::CLPWnd(QWidget *parent) :
    QWidget(parent),
    ui(new Ui::CLPWnd)
{

    QFont appFont = this->font();  // Get the default font
    appFont.setPointSize(10);    // Set font size to 14 (or any desired size)
    this->setFont(appFont);
    ui->setupUi(this);

    /* CLP has no energy point: remove the "Enable EP" control from the main window. */
    ui->EPControlEnableCheb->setVisible(false);
    ui->EPControlLabe->setVisible(false);

    networkInterfacesNames = new QStringList();
    *networkInterfacesNames << "";

    QList<QNetworkInterface> interfaces = QNetworkInterface::allInterfaces();

    foreach(QNetworkInterface a, interfaces)
    {
        QList<QNetworkAddressEntry> allEntries = a.addressEntries();
        if(a.flags() & QNetworkInterface::IsUp){
            qDebug() << "Interface Name:" << a.name();
            QNetworkAddressEntry entry;
            foreach (entry, allEntries) {
                if( entry.ip().protocol() == QAbstractSocket::IPv4Protocol){
                    *networkInterfacesNames <<   "<" + a.name() + ">:" + entry.ip().toString();
                }
            }
        }
    }

    ui->streamServerInterfComb->addItems(*networkInterfacesNames);


    configurationWnd        = NULL;
    dataAnalyzer            = new DataStatistics();
    energyControlWnd        = new EnergyControlWnd();

    connect(energyControlWnd, SIGNAL(sigLoadStatusChanged(bool)), this, SLOT(onLoadStatusChanged(bool)));
    connect(energyControlWnd, SIGNAL(sigPPathStatusChanged(bool)), this, SLOT(onPPathStatusChanged(bool)));
    connect(energyControlWnd, SIGNAL(sigBatteryStatusChanged(bool)), this, SLOT(onBatteryStatusChanged(bool)));
    connect(energyControlWnd, SIGNAL(sigResetProtection()), this, SLOT(onResetProtection()));
    connect(energyControlWnd, SIGNAL(sigLoadCurrentStatusChanged(bool)), this, SLOT(onLoadCurrentStatusChanged(bool)));
    connect(energyControlWnd, SIGNAL(sigLoadCurrentChanged(unsigned int)), this, SLOT(onLoadCurrentChanged(unsigned int)));
    connect(energyControlWnd, &EnergyControlWnd::sigLoadWaveChanged, this, &CLPWnd::onLoadWaveChanged);
    connect(energyControlWnd, &EnergyControlWnd::sigLoadWaveStatusChanged, this, &CLPWnd::onLoadWaveStatusChanged);
    connect(energyControlWnd, &EnergyControlWnd::sigBatParamViewRequested, this, &CLPWnd::sigBatParamViewRequested);
    connect(energyControlWnd, &EnergyControlWnd::sigBatParamProcedureActive, this, &CLPWnd::sigBatParamProcedureActive);
    connect(energyControlWnd, &EnergyControlWnd::sigBatParamCapacityChanged, this, &CLPWnd::sigBatParamCapacityChanged);
    connect(energyControlWnd, &EnergyControlWnd::sigBatParamRelaxationChanged, this, &CLPWnd::sigBatParamRelaxationChanged);
    connect(energyControlWnd, &EnergyControlWnd::sigBatParamExtractionRunning, this, &CLPWnd::sigBatParamExtractionRunning);
    connect(energyControlWnd, &EnergyControlWnd::sigChargeMarkersEnabled, this, &CLPWnd::sigChargeMarkersEnabled);
    connect(energyControlWnd, &EnergyControlWnd::sigLoadWaveClear, this, &CLPWnd::sigLoadWaveClear);
    connect(energyControlWnd, SIGNAL(sigChargingCurrentStatusChanged(bool)), this, SLOT(onChargingCurrentStatusChanged(bool)));
    connect(energyControlWnd, SIGNAL(sigChargingCurrentChanged(unsigned int)), this, SLOT(onChargingCurrentChanged(unsigned int)));
    connect(energyControlWnd, SIGNAL(sigChargingTermCurrentChanged(unsigned int)), this, SLOT(onChargingTermCurrentChanged(unsigned int)));
    connect(energyControlWnd, SIGNAL(sigChargingTermVoltageChanged(float)), this, SLOT(onChargingTermVoltageChanged(float)));
    connect(energyControlWnd, SIGNAL(sigChDschWriteToFileToogled(bool)), this, SLOT(onChDschSaveToFileChanged(bool)));



    connect(ui->advanceOptionPusb, SIGNAL(clicked(bool)), this, SLOT(onAdvanceConfigurationButtonPressed(bool)));

    voltageChart             = new Plot(PLOT_MINIMUM_SIZE_WIDTH/2, PLOT_MINIMUM_SIZE_HEIGHT);
    voltageChart->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    voltageChart->setTitle("Voltage");
    voltageChart->setYLabel("[V]");
    voltageChart->setXLabel("[ms]");
    voltageChart->scatterAddGraph();
    /* Make plot for consumption presentation */
    currentChart         = new Plot(PLOT_MINIMUM_SIZE_WIDTH/2, PLOT_MINIMUM_SIZE_HEIGHT);
    currentChart->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    currentChart->setTitle("Current");
    currentChart->setYLabel("[mA]");
    currentChart->setXLabel("[ms]");

    currentChart->scatterAddGraph();


    consumptionChart         = new Plot(PLOT_MINIMUM_SIZE_WIDTH/2, PLOT_MINIMUM_SIZE_HEIGHT);
    consumptionChart->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    consumptionChart->setTitle("Consumption");
    consumptionChart->setYLabel("[mAh]");
    consumptionChart->setXLabel("[ms]");

    consumptionChart->scatterAddGraph();

    /* Battery state of charge, from the battery-state channel */
    socChart                 = new Plot(PLOT_MINIMUM_SIZE_WIDTH/2, PLOT_MINIMUM_SIZE_HEIGHT);
    socChart->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    socChart->setTitle("State of Charge");
    socChart->setYLabel("[%]");
    socChart->setXLabel("[ms]");

    socChart->scatterAddGraph();

    /* Live display window width (N last samples shown), independent of
     * "Max Num of Packets". Same tracking-window mechanism as the EPP device. */
    voltageChart->setTrackingWindow(CLP_PLOT_WINDOW_MS);
    currentChart->setTrackingWindow(CLP_PLOT_WINDOW_MS);
    consumptionChart->setTrackingWindow(CLP_PLOT_WINDOW_MS);
    socChart->setTrackingWindow(CLP_PLOT_WINDOW_MS);

    ui->maxNumOfPacketsLine->setText(QString::number(1));      /* default: 1 packet per plot update */
    ui->statisticsPacketCounterLabe2->setText(QString::number(0));
    ui->statisticsDropRateProb->setValue(0);
    ui->statisticsSamplingPeriodLabe2->setText(QString::number(1000));
    ui->statisticsSamplingTimeLabe2->setText(QString::number(1000));
    ui->samplingPeriodLine->setText(QString::number(1000));    /* default sampling period: 1000 ms */
    ui->transmissionPeriodLine->setText(QString::number(1000)); /* default transmission period: 1000 ms */



    setStatisticsElapsedTime(0);


    setDeviceNetworkState(DEVICE_STATE_UNDEFINED);

    consoleWnd  = new ConsoleWnd();
    /* CLP supports only its own command set - do not offer EPP/charger commands. */
    consoleWnd->setCommandList(QStringList{
        "",
        "device hello",
        "device ping",
        "device setname",
        "device reset",
        "device diode state set",
        "device diode state get",
        "device stream create",
        "device stream start",
        "device stream stop",
        "device stream period set",
        "device stream transmission set",
        "device ina reg read"
    });

    calibrationWnd = new CalibrationWnd();
    autoCalibrationWnd = new AutoCalibrationWnd();

    createPlotsArea();

    connect(ui->saveToFileCheb, SIGNAL(stateChanged(int)), this, SLOT(onSaveToFileChanged(int)));
    connect(ui->EPControlEnableCheb, SIGNAL(stateChanged(int)), this, SLOT(onEPEnableChanged(int)));
    energyControlWnd->epEnabledStatusSet(ui->EPControlEnableCheb->isChecked());
    connect(ui->consNamePusb, SIGNAL(clicked(bool)), this, SLOT(onSetConsumptionName()));
    connect(ui->startPusb, SIGNAL(clicked(bool)), this, SLOT(onStartAcquisition()));
    connect(ui->pausePusb, SIGNAL(clicked(bool)), this, SLOT(onPauseAcquisition()));
    connect(ui->stopPusb, SIGNAL(clicked(bool)), this, SLOT(onStopAcquisiton()));
    connect(ui->refreshPusb, SIGNAL(clicked(bool)), this, SLOT(onRefreshAcquisiton()));
    connect(ui->ConsolePusb, SIGNAL(clicked(bool)), this, SLOT(onConsolePressed()));
    connect(ui->DataStatisticsPushb, SIGNAL(clicked(bool)), this, SLOT(onDataAnalyzerPressed()));
    connect(ui->BatteryParamsPushb, &QPushButton::clicked, this, &CLPWnd::sigBatParamViewRequested);

    connect(ui->samplingPeriodLine,     SIGNAL(returnPressed()),                    this, SLOT(onSamplingPeriodChanged()));
    connect(ui->transmissionPeriodLine, SIGNAL(returnPressed()),                    this, SLOT(onTransmissionPeriodChanged()));
    connect(ui->streamServerInterfComb, SIGNAL(currentTextChanged(QString)),        this, SLOT(onInterfaceChanged(QString)));
    connect(ui->maxNumOfPacketsLine,    SIGNAL(editingFinished()),                  this, SLOT(onMaxNumberOfBuffersChanged()));
    /* "Samples No" is not supported on the CLP - the control is removed. */



    connect(consoleWnd, SIGNAL(sigControlMsgSend(QString)), this, SLOT(onNewControlMsgRcvd(QString)));

    connect(calibrationWnd, SIGNAL(sigCalibrationDataUpdated()), this, SLOT(onCalibrationUpdated()));
    connect(calibrationWnd, SIGNAL(sigCalibrationStoreRequest()), this, SLOT(onCalibrationStoreRequest()));
    connect(calibrationWnd, &CalibrationWnd::sigStartAutoCalibration, this, &CLPWnd::onStartAutoCalibration);
    connect(autoCalibrationWnd, &AutoCalibrationWnd::sigApplyCalibration, this, &CLPWnd::sigAutoCalApplyCalibration);
    connect(autoCalibrationWnd, &AutoCalibrationWnd::sigSetLoadCurrent, this, &CLPWnd::sigAutoCalSetLoadCurrent);
    connect(autoCalibrationWnd, &AutoCalibrationWnd::sigSetLoadEnabled, this, &CLPWnd::sigAutoCalSetLoadEnabled);
    connect(autoCalibrationWnd, &AutoCalibrationWnd::sigResetProtection, this, &CLPWnd::sigAutoCalResetProtection);
    connect(autoCalibrationWnd, &AutoCalibrationWnd::sigCalibrationFinished, this, [this](bool){ calibrationWnd->showWnd(); });

    connect(ui->dischargeControlPusb1, SIGNAL(clicked(bool)), this, SLOT(onCalibrationButtonPressed(bool)));
    connect(ui->dischargeControlPusb2, SIGNAL(clicked(bool)), this, SLOT(onEnenergyControlButtonPressed(bool)));

    /* ---- CLP has far fewer controls than an EPP: keep Sampling Period and
       Max Num of Packets, but remove Samples No and hide load/battery. ---- */
    ui->samplingPeriodLabe->setText("Sampling Period [ms]");
    ui->samplesNoLabe->setVisible(false);
    ui->samplesNoLine->setVisible(false);
    ui->BatteryParamsLabel->setVisible(false);
    ui->BatteryParamsPushb->setVisible(false);
    ui->dischargeControlLabe->setVisible(false);
    ui->dischargeControlPusb2->setVisible(false);

    setDeviceInterfaceSelectionState(DEVICE_INTERFACE_SELECTION_STATE_UNDEFINED);
}

void    CLPWnd::onNewControlMsgRcvd(QString text)
{
    /* emit signal to deviceContrainer -> */
    emit sigNewControlMessageRcvd(text);
}

void CLPWnd::onPlotScatterNameAndKey(QString name, double key)
{
    emit sigScatterNameAndKey(name, key);
}

void CLPWnd::onCalibrationUpdated()
{
    emit sigCalibrationUpdated();
}

void CLPWnd::onCalibrationStoreRequest()
{
    emit sigCalibrationStoreRequest();
}

void CLPWnd::onSetConsumptionName()
{
    QString name = ui->consNameLine->text().trimmed();
    if(name.isEmpty()) return;

    ProfileTypeDialog dialog(this);
    if(dialog.exec() != QDialog::Accepted) return;

    emit sigConsumptionProfileNameChanged(name);
    emit sigProfileAnalysisTypeChanged(dialog.analysisType(), dialog.batteryName(), dialog.batteryCapacity());
}

void CLPWnd::onInterfaceChanged(QString interfaceInfo)
{
    QString ip;
    QStringList interfaceInfoParts;
    interfaceInfoParts = interfaceInfo.split(":");
    ip = interfaceInfoParts[1];
    emit sigNewInterfaceSelected(ip);
}

void CLPWnd::onAdvConfigurationChanged(QVariant aConfig)
{
    emit sigAdvConfigurationChanged(aConfig);
}

void CLPWnd::onAdvConfigurationReqested(void)
{
    emit sigAdvConfigurationReqested();
}

void CLPWnd::onMaxNumberOfBuffersChanged()
{
    QString maxNumberOfSamplesBuffers = ui->maxNumOfPacketsLine->text();
    m_param->setParamValue("maxNumberOfBuffers", maxNumberOfSamplesBuffers);
    emit sigMaxNumberOfBuffersChanged(maxNumberOfSamplesBuffers.toInt());

}

void CLPWnd::onEPEnableChanged(int value)
{
    energyControlWnd->epEnabledStatusSet(ui->EPControlEnableCheb->isChecked());
    emit sigEPEnable(ui->EPControlEnableCheb->isChecked());
}

void CLPWnd::onLoadCurrentStatusChanged(bool newState)
{
    emit sigLoadCurrentStatusChanged(newState);
}

void CLPWnd::onLoadCurrentChanged(unsigned int current)
{
    emit sigLoadCurrentChanged(current);
}

void CLPWnd::onLoadWaveChanged(Waveform wave)
{
    emit sigLoadWaveChanged(wave);
}

void CLPWnd::onLoadWaveStatusChanged(bool newState)
{
    emit sigLoadWaveStatusChanged(newState);
}

void CLPWnd::onChargingCurrentStatusChanged(bool newState)
{
    emit sigChargingCurrentStatusChanged(newState);
}

void CLPWnd::onChargingCurrentChanged(unsigned int current)
{
    emit sigChargingCurrentChanged(current);
}

void CLPWnd::onChargingTermCurrentChanged(unsigned int current)
{
    emit sigChargingTermCurrentChanged(current);
}

void CLPWnd::onChargingTermVoltageChanged(float voltage)
{
    emit sigChargingTermVoltageChanged(voltage);
}

void CLPWnd::onLoadStatusChanged(bool status)
{
    emit sigLoadStatusChanged(status);
}

void CLPWnd::onPPathStatusChanged(bool status)
{
    emit sigPPathStatusChanged( status);
}

void CLPWnd::onBatteryStatusChanged(bool status)
{

    emit sigBatteryStatusChanged(status);
}

void CLPWnd::onResetProtection()
{
    emit sigResetProtection();
}

void CLPWnd::onConsumptionProfileNameChanged()
{
}


void CLPWnd::onSamplingPeriodChanged()
{
    QString time = ui->samplingPeriodLine->text();
    m_param->setParamValue("samplingPeriod", time);
    ui->statisticsSamplingPeriodLabe2->setText(time);
    ui->statisticsSamplingTimeLabe2->setText(time);
    emit sigSamplingPeriodChanged(time);
}

void CLPWnd::onTransmissionPeriodChanged()
{
    QString period = ui->transmissionPeriodLine->text();
    emit sigTransmissionPeriodChanged(period);
}

void CLPWnd::onSamplesNoChanged()
{
    unsigned int samplesNo = ui->samplesNoLine->text().toUInt();
    if(samplesNo > 250)
    {
        samplesNo = 250;
        ui->samplesNoLine->setText(QString::number(250));
    }
    if(samplesNo < 1)
    {
        samplesNo = 1;
        ui->samplesNoLine->setText(QString::number(1));
    }
    //advanceConfigurationWnd->setSamplingTime(time);
    //ui->statisticsSamplingPeriodLabe2->setText(time);
    m_param->setParamValue("streamPacketSize", QString::number(samplesNo));
    emit sigSamplesNoChanged(samplesNo);
}


void CLPWnd::showSubWindow(QWidget* wnd)
{
    if(wnd == NULL) return;
    if(wnd->isMinimized())
    {
        wnd->setWindowState((wnd->windowState() & ~Qt::WindowMinimized) | Qt::WindowActive);
    }
    wnd->show();
    wnd->raise();
    wnd->activateWindow();
}

void CLPWnd::closeSubWindows()
{
    if(configurationWnd) configurationWnd->close();
    if(consoleWnd) consoleWnd->close();
    if(energyControlWnd) energyControlWnd->close();
    if(calibrationWnd) calibrationWnd->close();
    if(autoCalibrationWnd) autoCalibrationWnd->close();
    if(dataAnalyzer) dataAnalyzer->close();
}

void    CLPWnd::onAdvanceConfigurationButtonPressed(bool pressed)
{
    Q_UNUSED(pressed);
    showSubWindow(configurationWnd);
    /* Populate the fields from the device when the window is opened. */
    emit sigDeviceConfigGet();
}

void CLPWnd::onCalibrationButtonPressed(bool pressed)
{
    calibrationWnd->showWnd();
    showSubWindow(calibrationWnd);
}

void CLPWnd::onStartAutoCalibration()
{
    /*startCalibration asks for the reference and shows the window itself, so it is
      not forced open when the user cancels the reference prompt*/
    autoCalibrationWnd->setAcquisitionActive(acqState == DEVICE_ACQ_ACTIVE);
    autoCalibrationWnd->startCalibration();
}

void CLPWnd::forwardCalibrationStatistics(double voltageAvg, double currentAvg)
{
    autoCalibrationWnd->onNewStatistics(voltageAvg, currentAvg);
}

void CLPWnd::setAutoCalibrationLoadDisabled(bool disabled)
{
    autoCalibrationWnd->setLoadDisabled(disabled);
}

void CLPWnd::autoCalibrationLoadEnableResult(bool ok)
{
    autoCalibrationWnd->onLoadEnableResult(ok);
}

void CLPWnd::autoCalibrationLog(QString message)
{
    autoCalibrationWnd->appendLog(message);
}

void CLPWnd::onEnenergyControlButtonPressed(bool pressed)
{
    showSubWindow(energyControlWnd);
}

void CLPWnd::onSaveToFileChanged(int value)
{
    if(value == Qt::Checked)
    {
        const QString defaultName =
            QDateTime::currentDateTime().toString("yyyy_MM_dd_HH_mm");

        ui->consNamePusb->setEnabled(true);
        ui->consNameLab->setEnabled(true);
        ui->consNameLine->setEnabled(true);
        ui->consNameLine->setPlaceholderText("Set Consumption Name");

        if(ui->consNameLine->text().isEmpty())
        {
            ui->consNameLine->setText(defaultName);
        }

        emit sigSaveToFileEnabled(true);
    }
    else
    {
        ui->consNamePusb->setEnabled(false);
        ui->consNameLab->setEnabled(false);
        ui->consNameLine->setEnabled(false);
        ui->consNameLine->clear();
        ui->consNameLine->setPlaceholderText("Enable \"Save to file\"");

        emit sigSaveToFileEnabled(false);
    }
}

void CLPWnd::onChDschSaveToFileChanged(bool state)
{
    emit sigChDschSaveToFileToggled(state);
}

void CLPWnd::onConfWndGetBDContent()
{
    emit sigReadFullBDContent();
}

void CLPWnd::onConfWndSetBDContent(QByteArray content)
{
    emit sigSetBDContent(content);
}

void CLPWnd::onConfWndBDFormat()
{
    emit sigBDFormat();
}

void CLPWnd::onChargerConfWndGetBDContent()
{
    emit sigChargerReadFullBDContent();
}

void CLPWnd::onChargerConfWndSetBDContent(QByteArray content)
{
    emit sigChargerSetBDContent(content);
}

void CLPWnd::onChargerConfWndBDFormat()
{
    emit sigChargerBDFormat();
}

void CLPWnd::onConsolePressed()
{
    showSubWindow(consoleWnd);
}

void CLPWnd::onDataAnalyzerPressed()
{
    showSubWindow(dataAnalyzer);
}

void CLPWnd::onStartAcquisition()
{
    emit sigStartAcquisition();
}

void CLPWnd::onPauseAcquisition()
{
    emit sigPauseAcquisition();
}

void CLPWnd::onStopAcquisiton()
{
    voltageChart->clear();
    currentChart->clear();
    consumptionChart->clear();
    socChart->clear();
    emit sigStopAcquisition();
}

void CLPWnd::onRefreshAcquisiton()
{
    emit sigRefreshAcquisition();
}

void CLPWnd::setDeviceStateDisconnected()
{
    ui->startPusb->setEnabled(false);
    ui->stopPusb->setEnabled(false);
    ui->pausePusb->setEnabled(false);
    ui->refreshPusb->setEnabled(false);
    ui->dischargeControlPusb1->setEnabled(false);
    ui->dischargeControlPusb2->setEnabled(false);
    ui->deviceConnectedLabe->setText("Disconnected");
    ui->deviceConnectedLabe->setStyleSheet("QLabel { background-color : red; color : black; }");
}

void CLPWnd::setDeviceStateConnected()
{
    ui->startPusb->setEnabled(true);
    ui->stopPusb->setEnabled(true);
    ui->pausePusb->setEnabled(true);
    ui->refreshPusb->setEnabled(true);
    ui->dischargeControlPusb1->setEnabled(true);
    ui->dischargeControlPusb2->setEnabled(true);
    ui->deviceConnectedLabe->setText("Connected");
    ui->deviceConnectedLabe->setStyleSheet("QLabel { background-color : green; color : black; }");
}
void    CLPWnd::closeEvent(QCloseEvent *event)
{
    savePlotsLayout();
    closeSubWindows();
    emit sigWndClosed();
}

void CLPWnd::onDeviceConfigSet(QMap<QString, QString> changedFields)
{
    emit sigDeviceConfigSet(changedFields);
}

void CLPWnd::onDeviceConfigGet()
{
    emit sigDeviceConfigGet();
}

void CLPWnd::onDeviceConfigStore()
{
    emit sigDeviceConfigStore();
}

void CLPWnd::onDeviceReset()
{
    emit sigDeviceReset();
}


CLPWnd::~CLPWnd()
{
    closeSubWindows();
    delete configurationWnd;
    delete consoleWnd;
    delete energyControlWnd;
    delete calibrationWnd;
    delete dataAnalyzer;
    delete ui;
}

void CLPWnd::createPlotsArea()
{
    plotsArea = new QMainWindow(this);
    plotsArea->setWindowFlags(Qt::Widget);
    plotsArea->setDockNestingEnabled(true);
    plotsArea->setDockOptions(QMainWindow::AnimatedDocks | QMainWindow::AllowNestedDocks | QMainWindow::AllowTabbedDocks);
    plotsArea->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    plotsArea->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(plotsArea, SIGNAL(customContextMenuRequested(QPoint)), this, SLOT(onPlotsAreaContextMenu(QPoint)));

    QWidget *central = new QWidget(plotsArea);
    central->setMaximumSize(0, 0);
    plotsArea->setCentralWidget(central);
    central->hide();

    voltageDock     = createPlotDock("Voltage", voltageChart);
    currentDock     = createPlotDock("Current", currentChart);
    consumptionDock = createPlotDock("Consumption", consumptionChart);
    socDock         = createPlotDock("State of Charge", socChart);

    /* 2 x 2 grid, all the same size: voltage | current on top, consumption | SoC below */
    plotsArea->addDockWidget(Qt::TopDockWidgetArea, voltageDock);
    plotsArea->splitDockWidget(voltageDock, currentDock, Qt::Horizontal);
    plotsArea->addDockWidget(Qt::BottomDockWidgetArea, consumptionDock);
    plotsArea->splitDockWidget(consumptionDock, socDock, Qt::Horizontal);
    plotsArea->resizeDocks(QList<QDockWidget*>() << voltageDock << consumptionDock, QList<int>() << 1 << 1, Qt::Vertical);
    plotsArea->resizeDocks(QList<QDockWidget*>() << voltageDock << currentDock, QList<int>() << 1 << 1, Qt::Horizontal);
    plotsArea->resizeDocks(QList<QDockWidget*>() << consumptionDock << socDock, QList<int>() << 1 << 1, Qt::Horizontal);

    plotsDefaultLayout = plotsArea->saveState();

    ui->topVerlGraphsVerl->addWidget(plotsArea);

    logArea = new QMainWindow(this);
    logArea->setWindowFlags(Qt::Widget);
    logArea->setDockOptions(QMainWindow::AnimatedDocks);
    logArea->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    logArea->setMinimumHeight(120);
    logArea->setMaximumHeight(220);
    QWidget *logCentral = new QWidget(logArea);
    logCentral->setMaximumSize(0, 0);
    logArea->setCentralWidget(logCentral);
    logCentral->hide();
    logDock = new LogDockWidget("Log", logArea);
    logArea->addDockWidget(Qt::BottomDockWidgetArea, logDock);
    if(ui->loggingQpte->parentWidget() != NULL && ui->loggingQpte->parentWidget()->layout() != NULL)
    {
        ui->loggingQpte->parentWidget()->layout()->replaceWidget(ui->loggingQpte, logArea);
    }
    ui->loggingQpte->hide();

    connect(this, SIGNAL(windowTitleChanged(QString)), this, SLOT(onWindowTitleChanged(QString)));

    connect(voltageChart, SIGNAL(sigXRangeChanged(QCPRange)), this, SLOT(onPlotXRangeChanged(QCPRange)));
    connect(currentChart, SIGNAL(sigXRangeChanged(QCPRange)), this, SLOT(onPlotXRangeChanged(QCPRange)));
    connect(consumptionChart, SIGNAL(sigXRangeChanged(QCPRange)), this, SLOT(onPlotXRangeChanged(QCPRange)));
    connect(socChart, SIGNAL(sigXRangeChanged(QCPRange)), this, SLOT(onPlotXRangeChanged(QCPRange)));

    restorePlotsLayout();
}

PlotDockWidget* CLPWnd::createPlotDock(QString aTitle, Plot* plot)
{
    PlotDockWidget *dock = new PlotDockWidget(aTitle, plotsArea);
    dock->setWidget(plot);
    connect(dock, SIGNAL(sigMaximizeToggled(PlotDockWidget*,bool)), this, SLOT(onPlotDockMaximizeToggled(PlotDockWidget*,bool)));
    return dock;
}

void CLPWnd::onPlotDockMaximizeToggled(PlotDockWidget* dock, bool maximized)
{
    PlotDockWidget *docks[CLP_PLOT_COUNT] = {voltageDock, currentDock, consumptionDock, socDock};

    for(int i = 0; i < CLP_PLOT_COUNT; i++)
    {
        if(docks[i] == dock) continue;

        if(maximized)
        {
            plotsDockVisibleBeforeMaximize[i] = docks[i]->isVisible();
            docks[i]->hide();
            docks[i]->setMaximized(false);
        }
        else
        {
            if(plotsDockVisibleBeforeMaximize[i])
            {
                docks[i]->show();
            }
        }
    }
}

void CLPWnd::onPlotXRangeChanged(QCPRange range)
{
    Plot *source = qobject_cast<Plot*>(sender());
    Plot *plots[CLP_PLOT_COUNT] = {voltageChart, currentChart, consumptionChart, socChart};

    for(int i = 0; i < CLP_PLOT_COUNT; i++)
    {
        if(plots[i] == source) continue;
        plots[i]->setXRangeSynced(range);
    }
}

void CLPWnd::onPlotsAreaContextMenu(const QPoint& pos)
{
    QMenu *menu = plotsArea->createPopupMenu();
    if(menu == NULL)
    {
        menu = new QMenu(this);
    }
    menu->addSeparator();
    menu->addAction("Reset plots layout", this, SLOT(onPlotsLayoutReset()));
    menu->exec(plotsArea->mapToGlobal(pos));
    delete menu;
}

void CLPWnd::onPlotsLayoutReset()
{
    PlotDockWidget *docks[CLP_PLOT_COUNT] = {voltageDock, currentDock, consumptionDock, socDock};

    for(int i = 0; i < CLP_PLOT_COUNT; i++)
    {
        docks[i]->setMaximized(false);
        docks[i]->setFloating(false);
        docks[i]->show();
    }
    plotsArea->restoreState(plotsDefaultLayout);
}

void CLPWnd::onWindowTitleChanged(const QString& title)
{
    voltageDock->setDeviceName(title);
    currentDock->setDeviceName(title);
    consumptionDock->setDeviceName(title);
    socDock->setDeviceName(title);
}

void CLPWnd::savePlotsLayout()
{
    QSettings settings;
    settings.setValue(PLOTS_LAYOUT_SETTINGS_KEY, plotsArea->saveState());
}

void CLPWnd::restorePlotsLayout()
{
    QSettings settings;
    QByteArray state = settings.value(PLOTS_LAYOUT_SETTINGS_KEY).toByteArray();
    if(state.isEmpty()) return;
    if(!plotsArea->restoreState(state))
    {
        plotsArea->restoreState(plotsDefaultLayout);
    }
}

QPlainTextEdit *CLPWnd::getLogWidget()
{
    return logDock->getTextWidget();
}

LogDockWidget *CLPWnd::getLogDock()
{
    return logDock;
}

void CLPWnd::setParameters(DeviceParameters *params)
{
    configurationWnd = new ConfigurationWnd(0, params);
    m_param = params;
    ui->maxNumOfPacketsLine->setText(params->getParamValue("maxNumberOfBuffers"));

    /* CLP advance settings: show the KeepAlive packets group and relay changes. */
    configurationWnd->enableKeepAliveGroup(true);
    connect(configurationWnd,
            &ConfigurationWnd::sigKeepAliveConfigChanged,
            this,
            &CLPWnd::sigKeepAliveConfigChanged);

    connect(configurationWnd,
            &ConfigurationWnd::sigDeviceConfigSet,
            this,
            &CLPWnd::onDeviceConfigSet);

    connect(configurationWnd,
            &ConfigurationWnd::sigDeviceConfigAcquireRequest,
            this,
            &CLPWnd::onDeviceConfigGet);

    connect(configurationWnd,
            &ConfigurationWnd::sigResetDevice,
            this,
            &CLPWnd::onDeviceReset);

    connect(configurationWnd,
            &ConfigurationWnd::sigDeviceConfigStore,
            this,
            &CLPWnd::onDeviceConfigStore);

    connect(configurationWnd,
            &ConfigurationWnd::sigBDContentGetRequest,
            this,
            &CLPWnd::onConfWndGetBDContent);

    connect(configurationWnd,
            &ConfigurationWnd::sigBDContentSetRequest,
            this,
            &CLPWnd::onConfWndSetBDContent);

    connect(configurationWnd,
            &ConfigurationWnd::sigBDFormatRequest,
            this,
            &CLPWnd::onConfWndBDFormat);

    connect(configurationWnd,
            &ConfigurationWnd::sigChargerBDContentGetRequest,
            this,
            &CLPWnd::onChargerConfWndGetBDContent);

    connect(configurationWnd,
            &ConfigurationWnd::sigChargerBDContentSetRequest,
            this,
            &CLPWnd::onChargerConfWndSetBDContent);

    connect(configurationWnd,
            &ConfigurationWnd::sigChargerBDFormatRequest,
            this,
            &CLPWnd::onChargerConfWndBDFormat);


    connect(this, &QObject::destroyed,
            configurationWnd, &QObject::deleteLater);


}

void CLPWnd::setDeviceNetworkState(device_state_t aDeviceState)
{
    deviceState = aDeviceState;
    switch(deviceState)
    {
    case DEVICE_STATE_UNDEFINED:
        setDeviceStateDisconnected();
        break;
    case DEVICE_STATE_CONNECTED:
        setDeviceStateConnected();
        break;
    case DEVICE_STATE_DISCONNECTED:
        setDeviceStateDisconnected();
        break;
    }
}

void CLPWnd::setDeviceAcqState(device_acq_mode_t aAcqState)
{
    acqState = aAcqState;
    switch(acqState)
    {
    case DEVICE_ACQ_ACTIVE:
        ui->EPControlEnableCheb->setEnabled(false);
        ui->samplingPeriodLine->setEnabled(false);
        ui->transmissionPeriodLine->setEnabled(false);
        ui->advanceOptionPusb->setEnabled(false);
        ui->maxNumOfPacketsLine->setEnabled(false);
        ui->ConsolePusb->setEnabled(true);
        ui->DataStatisticsPushb->setEnabled(true);
        ui->saveToFileCheb->setEnabled(false);
        ui->dischargeControlPusb1->setEnabled(true);
        ui->dischargeControlPusb2->setEnabled(true);
        ui->consNamePusb->setEnabled(true);
        ui->samplesNoLine->setEnabled(false);
        ui->streamServerInterfComb->setEnabled(false);
        ui->startPusb->setEnabled(false);
        ui->stopPusb->setEnabled(true);
        ui->pausePusb->setEnabled(true);
        break;
    case DEVICE_ACQ_PAUSE:
    case DEVICE_ACQ_UNDEFINED:
        ui->EPControlEnableCheb->setEnabled(true);
        ui->samplingPeriodLine->setEnabled(true);
        ui->transmissionPeriodLine->setEnabled(true);
        ui->advanceOptionPusb->setEnabled(true);
        ui->maxNumOfPacketsLine->setEnabled(true);
        ui->ConsolePusb->setEnabled(true);
        ui->DataStatisticsPushb->setEnabled(true);
        ui->saveToFileCheb->setEnabled(true);
        ui->dischargeControlPusb1->setEnabled(true);
        ui->dischargeControlPusb2->setEnabled(true);
        ui->consNamePusb->setEnabled(true);
        ui->samplesNoLine->setEnabled(true);
        ui->streamServerInterfComb->setEnabled(false);
        ui->startPusb->setEnabled(true);
        ui->stopPusb->setEnabled(true);
        ui->pausePusb->setEnabled(false);
        break;
    }
}

void CLPWnd::printConsoleMsg(QString msg, bool exeStatus)
{
    /* call consoleWnd print Message to display recieved msg form FW <- */
    consoleWnd->printMessage(msg, exeStatus);
}

void CLPWnd::setDeviceInterfaceSelectionState(device_interface_selection_state_t selectionState)
{
    switch(selectionState)
    {
    case DEVICE_INTERFACE_SELECTION_STATE_UNDEFINED:
        ui->EPControlEnableCheb->setEnabled(false);
        ui->samplingPeriodLine->setEnabled(false);
        ui->transmissionPeriodLine->setEnabled(false);
        ui->advanceOptionPusb->setEnabled(false);
        ui->maxNumOfPacketsLine->setEnabled(false);
        ui->ConsolePusb->setEnabled(false);
        ui->DataStatisticsPushb->setEnabled(false);
        ui->saveToFileCheb->setEnabled(false);
        ui->dischargeControlPusb1->setEnabled(false);
        ui->dischargeControlPusb2->setEnabled(false);
        ui->consNamePusb->setEnabled(false);
        ui->samplesNoLine->setEnabled(false);
        ui->streamServerInterfComb->setEnabled(true);
        ui->startPusb->setEnabled(false);
        ui->pausePusb->setEnabled(false);
        ui->stopPusb->setEnabled(false);
        ui->refreshPusb->setEnabled(false);
        break;
    case DEVICE_INTERFACE_SELECTION_STATE_SELECTED:
        ui->EPControlEnableCheb->setEnabled(true);
        ui->samplingPeriodLine->setEnabled(true);
        ui->transmissionPeriodLine->setEnabled(true);
        ui->samplesNoLine->setEnabled(true);
        ui->ConsolePusb->setEnabled(true);
        ui->DataStatisticsPushb->setEnabled(true);
        ui->advanceOptionPusb->setEnabled(true);
        ui->maxNumOfPacketsLine->setEnabled(true);
        ui->saveToFileCheb->setEnabled(true);
        ui->dischargeControlPusb1->setEnabled(true);
        ui->dischargeControlPusb2->setEnabled(true);
        ui->consNamePusb->setEnabled(true);
        ui->streamServerInterfComb->setEnabled(false);
        ui->startPusb->setEnabled(true);
        ui->pausePusb->setEnabled(true);
        ui->stopPusb->setEnabled(true);
        ui->refreshPusb->setEnabled(true);
        break;
    }
    interfaceState = selectionState;
}




bool CLPWnd::setSamplingPeriod(QString stime)
{
    configurationWnd->setParamValue("samplingPeriod", stime);
    ui->samplingPeriodLine->setText(stime);
    ui->statisticsSamplingPeriodLabe2->setText(stime);
    ui->statisticsSamplingTimeLabe2->setText(stime);
    return true;
}

bool CLPWnd::setTransmissionPeriod(QString period)
{
    ui->transmissionPeriodLine->setText(period);
    return true;
}

bool CLPWnd::setLoadState(bool state)
{
    energyControlWnd->loadStatusSet(state);
    return true;
}

bool CLPWnd::setPPathState(bool state)
{

    energyControlWnd->pPathStatusSet(state);
    return true;
}

bool CLPWnd::setBatState(bool state)
{
    energyControlWnd->batteryStatusSet(state);
    return true;
}

bool CLPWnd::setDACState(bool state)
{
    return true;
}

bool CLPWnd::setChargerState(bool state)
{
    return true;
}

bool CLPWnd::setSaveToFileState(bool state)
{
    return true;
}

void CLPWnd::setChargerConnectionStatus(bool status)
{
    energyControlWnd->chargerConnectionStatusSet(status);
}

void CLPWnd::setLoadCurrentStatus(bool state)
{
    autoCalibrationWnd->setLoadDisabled(!state);
    energyControlWnd->loadCurrentStatusSet(state);
}

bool CLPWnd::setLoadCurrent(int current)
{
    energyControlWnd->loadCurrentSet(current);
    return true;
}

void CLPWnd::setChargingCurrentStatus(bool state)
{
    energyControlWnd->chargerCurrentStatusSet(state);
}

bool CLPWnd::setUVoltageIndication(bool state)
{
    energyControlWnd->underVoltageStatusSet(state);
    return true;
}

bool CLPWnd::setOVoltageIndication(bool state)
{
    energyControlWnd->overVoltageStatusSet(state);
    return true;
}

bool CLPWnd::setOCurrentIndication(bool state)
{
    energyControlWnd->overCurrentStatusSet(state);
    return true;
}

bool CLPWnd::setUVoltageValue(float value)
{

    configurationWnd->setParamValue("underVoltageValue", QString::number(value));
    return true;
}

bool CLPWnd::setOVoltageValue(float value)
{
    configurationWnd->setParamValue("overVoltageValue", QString::number(value));
    return true;
}

bool CLPWnd::setOCurrentValue(int value)
{
    configurationWnd->setParamValue("overCurrentValue", QString::number(value));
    return true;
}


bool CLPWnd::setBDSize(int value)
{
    configurationWnd->setParamValue("bdSize", QString::number(value));
    return true;
}

bool CLPWnd::setBDContent(QString content)
{
    configurationWnd->setBDContent(content);
    return true;
}

bool CLPWnd::setChargerBDContent(QString content)
{
    configurationWnd->setChargerBDContent(content);
    return true;
}

bool CLPWnd::setChargerCurrent(int current)
{
    energyControlWnd->chargerCurrentSet(current);
    energyControlWnd->chdischChargeCurrentSet(current);

    configurationWnd->setParamValue("chargerChargeCurrent", QString::number(current));
    return true;
}

bool CLPWnd::setChargerTermCurrent(int current)
{
    int currentPercent = 0;

    switch(current)
    {
        case 0:
            currentPercent = 0;
            break;

        case 1:
            currentPercent = 5;
            break;

        case 2:
            currentPercent = 10;
            break;

        case 3:
            currentPercent = 20;
            break;

        default:
            return false;
    }

    energyControlWnd->chargerTermCurrentSet(currentPercent);
    configurationWnd->setParamValue("chargerTermCurrent", QString::number(currentPercent));

    return true;
}

bool CLPWnd::setChargerTermVoltage(float voltage)
{
    energyControlWnd->chargerTermVoltageSet(voltage);

    configurationWnd->setParamValue("chargerTermVoltage", QString::number(voltage));
    return true;
}

bool CLPWnd::setChargerMaxCurrent(int current)
{
    int currentMa = 0;

    switch(current)
    {
        case 0:
            currentMa = 50;
            break;

        case 1:
            currentMa = 100;
            break;

        case 2:
            currentMa = 200;
            break;

        case 3:
            currentMa = 300;
            break;

        case 4:
            currentMa = 400;
            break;

        case 5:
            currentMa = 500;
            break;

        case 6:
            currentMa = 700;
            break;

        case 7:
            currentMa = 1100;
            break;

        default:
            return false;
    }

    configurationWnd->setParamValue("chargerMaxChargeCurrent", QString::number(currentMa));

    energyControlWnd->chargerMaxCurrentSet(currentMa);

    return true;
}

bool CLPWnd::setChargerHWSerial(QString serial)
{
    configurationWnd->setParamValue("chargerSerial", serial);
    energyControlWnd->chargerSerialNumberSet(serial);
    return true;
}

bool CLPWnd::setChargerFWSerial(QString serial)
{
    configurationWnd->setParamValue("chargerFwVersion", serial);
    energyControlWnd->chargerFWVersionSet(serial);
    return true;
}

bool CLPWnd::chargingDone()
{
    energyControlWnd->chargingDone();
    return true;
}

bool CLPWnd::loadWaveStopped()
{
    return energyControlWnd->loadWaveStopped();
}

bool CLPWnd::setChargingStatus(QString status)
{
    if(status == "Charging")
    {
        energyControlWnd->setChargingState(Charge);
    }
    else if(status == "Discharging")
    {
        energyControlWnd->setChargingState(Discharge);
    }
    else if(status == "Idle")
    {
        energyControlWnd->setChargingState(Relax);
    }
    else
    {
        energyControlWnd->setChargingState(Unknown1);
    }
    return true;
}

void CLPWnd::setStatisticsData(double dropRate, unsigned int dropPacketsNo, unsigned int fullReceivedBuffersNo, unsigned int lastBufferID)
{
    ui->statisticsPacketCounterLabe2->setText(QString::number(fullReceivedBuffersNo));
    ui->statisticsDropRateNoLabe->setText(QString::number(dropPacketsNo));
    ui->statisticsDropRateProb->setValue(dropRate);
}

void CLPWnd::setStatisticsSamplingTime(double stime)
{
    ui->statisticsSamplingTimeLabe2->setText(QString::number(stime, 'f', 6));
}

void CLPWnd::setStatisticsElapsedTime(int elapsedTime)
{
    int hours = elapsedTime / 3600;
    int minutes = (elapsedTime % 3600) / 60;
    int seconds = elapsedTime % 60;

    ui->statisticsAcquisitionDurationValueLabe->setText(QString("%1:%2:%3")
                                                            .arg(hours, 2, 10, QChar('0'))
                                                            .arg(minutes, 2, 10, QChar('0'))
                                                        .arg(seconds, 2, 10, QChar('0')));
}

void CLPWnd::setConfigurationAppliedStatus(bool status)
{
    configurationWnd->setConfigurationAppliedStatus(status);
}

void CLPWnd::setConfigurationBDProgressStatus(int percentage, QString status)
{
    configurationWnd->setBDProgress(percentage, status);
}

void CLPWnd::setConfigurationChargerBDProgressStatus(int percentage, QString status)
{
    configurationWnd->setChargerBDProgress(percentage, status);
}



bool CLPWnd::plotVoltageValues(QVector<double> values, QVector<double> keys)
{
    voltageChart->appendData(values, keys);
    return true;
}

bool CLPWnd::plotVoltageAverageValues(QVector<double> values, QVector<double> keys)
{
    voltageChart->appendAverageData(values, keys);
    return true;
}

void CLPWnd::enableVoltageAveragePlot(bool enable)
{
    if(enable) voltageChart->averageAddGraph();
    else voltageChart->clearAverageData();
}

bool CLPWnd::plotCurrentValues(QVector<double> values, QVector<double> keys)
{
    currentChart->appendData(values, keys);
    return true;
}

bool CLPWnd::plotConsumptionValues(QVector<double> values, QVector<double> keys)
{
    consumptionChart->appendData(values, keys);
    return true;
}

bool CLPWnd::plotSocValues(QVector<double> values, QVector<double> keys)
{
    socChart->appendData(values, keys);
    return true;
}

bool CLPWnd::plotConsumptionEBP(QVector<double> values, QVector<double> keys)
{
    if(values.size() > 0)
    {
        consumptionChart->scatterAddData(values, keys);
    }
    return true;
}

bool CLPWnd::plotConsumptionEBPWithName(double value, double key, QString name)
{
    consumptionChart->scatterAddDataWithName(value, key, name);
    currentChart->scatterAddDataWithName(value, key, name);
    voltageChart->scatterAddDataWithName(value, key, name);
    socChart->scatterAddDataWithName(value, key, name);
    return true;
}

bool CLPWnd::showStatistic(device_stat_info statInfo)
{
    autoCalibrationWnd->onNewStatistics(statInfo.voltageAvg, statInfo.currentAvg);
    dataAnalyzer->setVoltageStatisticInfo(statInfo.voltageAvg, statInfo.voltageMax, statInfo.voltageMin);
    dataAnalyzer->setCurrentStatisticInfo(statInfo.currentAvg, statInfo.currentMax, statInfo.currentMin);
    dataAnalyzer->setConsumptionStatisticInfo(statInfo.consumptionAvg, statInfo.consumptionMax, statInfo.consumptionMin);
    return true;
}

bool CLPWnd::setWorkingSpaceDir(QString aWsPath)
{
    wsPath = aWsPath;
    ui->consNameLine->setText(wsPath);
    return true;
}

void CLPWnd::setCalibrationData(CalibrationData *data)
{
    calibrationWnd->setCalibrationData(data);
    autoCalibrationWnd->setCalibrationData(data);
}
