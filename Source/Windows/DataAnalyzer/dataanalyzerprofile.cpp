#include "dataanalyzerprofile.h"
#include "Windows/Device/profiletypedialog.h"
#include "publishdatasetwnd.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QDockWidget>
#include <QDialog>
#include <QDialogButtonBox>
#include <QListWidget>
#include <QLabel>
#include <QPushButton>
#include <QFileDialog>
#include <QMessageBox>
#include <QDateTime>
#include <QFile>
#include <QTextStream>
#include <QApplication>
#include <QDir>
#include <QProgressDialog>
#include <QJsonObject>
#include <QJsonDocument>
#include <QtConcurrent>
#include <QFuture>
#include <QFutureWatcher>
#include <algorithm>

#define DATAANALYZER_CHARGE_OCV_POINTS 500

static bool prvBuildChargeOcvCurve(const QVector<double> &V, const QVector<double> &C, const QVector<double> &Ck,
                                   const QVector<QPair<QString, int>> &markers, double capacity,
                                   QVector<double> *soc, QVector<double> *val, double *mean)
{
    soc->clear();
    val->clear();

    double chStart = -1, chEnd = -1;
    for(int i = 0; i < markers.size(); i++)
    {
        QString n = markers[i].first.trimmed();
        if(n == "Charge Start")
        {
            if(chStart < 0 || markers[i].second < chStart) chStart = markers[i].second;
        }
    }
    if(chStart < 0) return false;
    for(int i = 0; i < markers.size(); i++)
    {
        QString n = markers[i].first.trimmed();
        if(n == "Charge End" && markers[i].second > chStart)
        {
            if(chEnd < 0 || markers[i].second < chEnd) chEnd = markers[i].second;
        }
    }
    if(chEnd <= chStart) return false;

    double total = 0;
    int first = -1, last = -1;
    for(int ss = 1; ss < Ck.size() && ss < C.size(); ss++)
    {
        if(Ck[ss] < chStart) continue;
        if(Ck[ss] > chEnd) break;
        if(first < 0) first = ss;
        last = ss;
        total += qAbs(C[ss]) * (Ck[ss] - Ck[ss - 1]) / 3600000.0;
    }
    if(first < 0 || last <= first || total <= 0) return false;

    double cap = (capacity > 0) ? capacity : total;
    int step = (last - first + 1) / DATAANALYZER_CHARGE_OCV_POINTS;
    if(step < 1) step = 1;

    double q = 0, vSum = 0;
    int vCount = 0;
    for(int ss = first; ss <= last && ss < V.size(); ss++)
    {
        q += qAbs(C[ss]) * (Ck[ss] - Ck[ss - 1]) / 3600000.0;
        vSum += V[ss];
        vCount++;
        if(((ss - first) % step) == 0 || ss == last)
        {
            double socValue = 100.0 * (1.0 - (total - q) / cap);
            if(socValue < 0) socValue = 0;
            if(socValue > 100) socValue = 100;
            soc->append(socValue);
            val->append(V[ss]);
        }
    }
    if(vCount == 0) return false;
    if(mean) *mean = vSum / vCount;
    return true;
}

#define PLOT_MINIMUM_SIZE_HEIGHT 100
#define PLOT_MINIMUM_SIZE_WIDTH 500

DataAnalyzerProfile::DataAnalyzerProfile(QString aWsDirPath, QString aProfileName, QWidget *parent) :
    QWidget(parent)
{
    QFont defaultFont("Arial", 10);
    QVBoxLayout *mainLayout = new QVBoxLayout(this);

    setFont(defaultFont);
    mainLayout->setContentsMargins(2, 2, 2, 2);

    wsDirPath = aWsDirPath;
    profileName = aProfileName;
    epEnabledFlag = false;
    graphLoad = false;
    progressDialog = NULL;
    statisticsProgressDialog = NULL;

    QString analysisType = getValueForKey(parseSummaryFile(wsDirPath + "/" + profileName + "/OpenEPT.txt"), "Analysis Type");
    bool isBattery = (analysisType == "Battery");
    bool isConsumption = (analysisType == "Consumption");
    bool typed = isBattery || isConsumption;

    plotsToolBar = new QToolBar(this);
    plotsToolBar->setIconSize(QSize(24, 24));

    /*Save and the profile type (gear) stay on the left*/
    QAction *saveAllPlotsAction = plotsToolBar->addAction(QIcon(QPixmap(":/images/NewSet/save.png")), "Save all plots");
    saveAllPlotsAction->setToolTip("Save Voltage, Current and Consumption plots (current view) to a folder");
    connect(saveAllPlotsAction, SIGNAL(triggered(bool)), this, SLOT(onSaveAllPlots()));

    QAction *profileTypeAction = plotsToolBar->addAction(QIcon(QPixmap(":/images/NewSet/setting.png")), "Profile type");
    profileTypeAction->setToolTip("Edit the analysis type of this profile (Battery / Consumption / Other) and the battery name and capacity");
    connect(profileTypeAction, SIGNAL(triggered(bool)), this, SLOT(onEditProfileType()));

    QAction *publishAction = plotsToolBar->addAction(QIcon(QPixmap(":/images/NewSet/publish.png")), "Publish / Zip");
    publishAction->setToolTip("Fill dataset metadata and package the measurement into a .zip for publishing");
    connect(publishAction, SIGNAL(triggered(bool)), this, SLOT(onPublishDataset()));

    /*Spacer pushes the analysis specific icon to the right*/
    QWidget *toolBarSpacer = new QWidget(plotsToolBar);
    toolBarSpacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    plotsToolBar->addWidget(toolBarSpacer);

    /*Only the icon matching the profile type is shown: the battery analyzer for a battery
      profile, the consumption statistics for a consumption profile, both for an untyped one*/
    QAction *genStatisticsAction = plotsToolBar->addAction(QIcon(QPixmap(":/images/main.png")), "Gen statistics");
    genStatisticsAction->setToolTip("Generate consumption statistics for segments between \"<name> Start\" and \"<name> Stop\" markers");
    genStatisticsAction->setVisible(!typed || isConsumption);
    connect(genStatisticsAction, SIGNAL(triggered(bool)), this, SLOT(onGenerateStatistics()));

    QAction *batteryAnalyzerAction = plotsToolBar->addAction(QIcon(QPixmap(":/images/NewSet/battery.png")), "Battery analyzer");
    batteryAnalyzerAction->setToolTip("Extract battery parameters from \"Pulse Start / Pulse End / Pause Start / Pause End\" marker cycles");
    batteryAnalyzerAction->setVisible(!typed || isBattery);
    connect(batteryAnalyzerAction, SIGNAL(triggered(bool)), this, SLOT(onBatteryAnalyzer()));

    detachAction = plotsToolBar->addAction(QIcon(QPixmap(":/images/NewSet/expand.png")), "Attach");
    detachAction->setToolTip("Show this profile back as a tab of the Data Analyzer");
    detachAction->setVisible(false);
    connect(detachAction, SIGNAL(triggered(bool)), this, SLOT(onDetachClicked()));
    mainLayout->addWidget(plotsToolBar);

    statisticsWnd = new DataAnalyzerStatisticsWnd();
    batteryParamsWnd = NULL;
    statisticsThread = new QThread(this);
    statisticsWorker = new DataAnalyzerStatisticsWorker();
    statisticsWorker->moveToThread(statisticsThread);
    statisticsThread->setObjectName("OpenEPT - Data Analyzer statistics");
    connect(this, SIGNAL(sigComputeStatistics(QVector<double>,QVector<double>,QVector<double>,QVector<double>,QVector<QPair<QString, int>>)),
            statisticsWorker, SLOT(onComputeStatistics(QVector<double>,QVector<double>,QVector<double>,QVector<double>,QVector<QPair<QString, int>>)), Qt::QueuedConnection);
    connect(statisticsWorker, SIGNAL(sigStatisticsFinished(QVector<dataanalyzer_segment_stat_t>,QVector<dataanalyzer_point_marker_t>,dataanalyzer_segment_stat_t,QStringList)),
            this, SLOT(onStatisticsFinished(QVector<dataanalyzer_segment_stat_t>,QVector<dataanalyzer_point_marker_t>,dataanalyzer_segment_stat_t,QStringList)), Qt::QueuedConnection);
    connect(statisticsWorker, SIGNAL(sigStatisticsProgress(int,QString)), this, SLOT(onStatisticsProgress(int,QString)), Qt::QueuedConnection);
    connect(statisticsWnd, SIGNAL(sigSegmentSelected(QString,int,int)), this, SLOT(onStatisticsSegmentSelected(QString,int,int)));
    connect(statisticsWnd, SIGNAL(sigMarkerVisibilityChanged(QVector<dataanalyzer_segment_stat_t>,QVector<bool>)), this, SLOT(onStatisticsMarkerVisibilityChanged(QVector<dataanalyzer_segment_stat_t>,QVector<bool>)));
    statisticsThread->start();

    mainWindow = new QMainWindow(this);
    mainWindow->setWindowFlags(Qt::Widget);
    mainWindow->setDockNestingEnabled(true);
    mainLayout->addWidget(mainWindow);

    createVoltageSubWin();
    createCurrentSubWin();
    createConsumptionSubWin();

    thread = new QThread(this);
    dataProcesingClass = new DataAnalyzerWorker();
    dataProcesingClass->moveToThread(thread);
    thread->setObjectName("OpenEPT - Data Analyzer");

    connect(this, SIGNAL(processVolCurConRequest(QString,QString)),
            dataProcesingClass, SLOT(processVoltCurConData(QString,QString)), Qt::QueuedConnection);
    connect(dataProcesingClass, SIGNAL(processingVolCurConFinished(QVector<QVector<double>>, QVector<QVector<double>>)),
            this, SLOT(processingVolCurConDone(QVector<QVector<double>>, QVector<QVector<double>>)), Qt::QueuedConnection);
    connect(this, SIGNAL(processEPRequest(QString,QString)),
            dataProcesingClass, SLOT(processEPData(QString,QString)), Qt::QueuedConnection);
    connect(dataProcesingClass, SIGNAL(processingEPFinished(QVector<QPair<QString, int>>)),
            this, SLOT(processingEPDone(QVector<QPair<QString, int>>)), Qt::QueuedConnection);
    connect(dataProcesingClass, SIGNAL(progressUpdated(int)),
            this, SLOT(updateProgress(int)), Qt::QueuedConnection);
    connect(dataProcesingClass, SIGNAL(updateProgressText(QString)),
            this, SLOT(updateProgressText(QString)), Qt::QueuedConnection);

    thread->start();
}

DataAnalyzerProfile::~DataAnalyzerProfile()
{
    statisticsThread->quit();
    statisticsThread->wait();
    thread->quit();
    thread->wait();
    delete statisticsWorker;
    delete dataProcesingClass;
    delete statisticsWnd;
}

QString DataAnalyzerProfile::getProfileName()
{
    return profileName;
}

void DataAnalyzerProfile::setDetached(bool detached)
{
    detachAction->setVisible(detached);
}

void DataAnalyzerProfile::onDetachClicked()
{
    emit sigDockStateToggleRequested();
}

void DataAnalyzerProfile::createVoltageSubWin()
{
    QDockWidget *dockWidget = new QDockWidget("Voltage", this);
    QWidget *contentWidget = new QWidget;
    QVBoxLayout *layout = new QVBoxLayout(contentWidget);

    dockWidget->setAllowedAreas(Qt::AllDockWidgetAreas);
    layout->setContentsMargins(2, 2, 2, 2);

    voltageChart             = new Plot(PLOT_MINIMUM_SIZE_WIDTH/2, PLOT_MINIMUM_SIZE_HEIGHT, false);
    voltageChart->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    voltageChart->setTitle("Voltage");
    voltageChart->setYLabel("[V]");
    voltageChart->setXLabel("[ms]");

    layout->addWidget(voltageChart);
    contentWidget->setLayout(layout);
    dockWidget->setWidget(contentWidget);
    mainWindow->addDockWidget(Qt::LeftDockWidgetArea, dockWidget);
    dockWidget->setFeatures(QDockWidget::DockWidgetClosable | QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
}

void DataAnalyzerProfile::createCurrentSubWin()
{
    QDockWidget *dockWidget = new QDockWidget("Current", this);
    QWidget *contentWidget = new QWidget;
    QVBoxLayout *layout = new QVBoxLayout(contentWidget);

    dockWidget->setAllowedAreas(Qt::AllDockWidgetAreas);
    layout->setContentsMargins(2, 2, 2, 2);

    currentChart             = new Plot(PLOT_MINIMUM_SIZE_WIDTH/2, PLOT_MINIMUM_SIZE_HEIGHT, false);
    currentChart->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    currentChart->setTitle("Current");
    currentChart->setYLabel("[mA]");
    currentChart->setXLabel("[ms]");

    layout->addWidget(currentChart);
    contentWidget->setLayout(layout);
    dockWidget->setWidget(contentWidget);
    mainWindow->addDockWidget(Qt::LeftDockWidgetArea, dockWidget);
    dockWidget->setFeatures(QDockWidget::DockWidgetClosable | QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
}

void DataAnalyzerProfile::createConsumptionSubWin()
{
    QDockWidget *dockWidget = new QDockWidget("Consumption", this);
    QWidget *contentWidget = new QWidget;
    QVBoxLayout *layout = new QVBoxLayout(contentWidget);

    dockWidget->setAllowedAreas(Qt::AllDockWidgetAreas);
    layout->setContentsMargins(2, 2, 2, 2);

    consumptionChart             = new Plot(PLOT_MINIMUM_SIZE_WIDTH/2, PLOT_MINIMUM_SIZE_HEIGHT, false);
    consumptionChart->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    consumptionChart->setTitle("Consumption");
    consumptionChart->setYLabel("[mA]");
    consumptionChart->setXLabel("[ms]");

    connect(voltageChart, SIGNAL(sigXRangeChanged(QCPRange)), this, SLOT(onPlotXRangeChanged(QCPRange)));
    connect(currentChart, SIGNAL(sigXRangeChanged(QCPRange)), this, SLOT(onPlotXRangeChanged(QCPRange)));
    connect(consumptionChart, SIGNAL(sigXRangeChanged(QCPRange)), this, SLOT(onPlotXRangeChanged(QCPRange)));

    layout->addWidget(consumptionChart);
    contentWidget->setLayout(layout);
    dockWidget->setWidget(contentWidget);
    mainWindow->addDockWidget(Qt::LeftDockWidgetArea, dockWidget);
    dockWidget->setFeatures(QDockWidget::DockWidgetClosable | QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
}

void DataAnalyzerProfile::onPlotXRangeChanged(QCPRange range)
{
    Plot *source = qobject_cast<Plot*>(sender());
    Plot *plots[3] = {voltageChart, currentChart, consumptionChart};

    for(int i = 0; i < 3; i++)
    {
        if(plots[i] == source) continue;
        plots[i]->setXRangeSynced(range);
    }
}

void DataAnalyzerProfile::startLoading()
{
    QString summaryFilePath = wsDirPath + "/" + profileName + "/OpenEPT.txt";
    QVector<QPair<QString, QString>>    summaryInfo = parseSummaryFile(summaryFilePath);
    QString epEnabled   = getValueForKey(summaryInfo, "EP Enabled");

    epEnabledFlag = (epEnabled == "1");

    if(epEnabledFlag)
    {
        dataProcesingClass->setLimits(3);
    }
    else
    {
        dataProcesingClass->setLimits(2);
    }

    progressDialog = new QProgressDialog("Loading Data... ", "Cancel", 0, 100, this);
    progressDialog->setWindowModality(Qt::WindowModal);
    progressDialog->setMinimumDuration(0);
    progressDialog->setAutoClose(true);
    progressDialog->setWindowFlags(Qt::Dialog | Qt::CustomizeWindowHint | Qt::WindowTitleHint);
    progressDialog->setWindowTitle("Load OpenEPT Data");
    progressDialog->show();

    emit processVolCurConRequest(wsDirPath, profileName);
}

void DataAnalyzerProfile::processingVolCurConDone(QVector<QVector<double> > vc, QVector<QVector<double> > cons)
{
    if(graphLoad)
    {
        voltageChart->clear();
        currentChart->clear();
        consumptionChart->clear();
        graphLoad = false;
    }

    voltageChart->setData(vc[0],vc[1]);
    currentChart->setData(vc[2],vc[3]);
    consumptionChart->setData(cons[0], cons[1]);

    loadedVoltage = vc[0];
    loadedVoltageKeys = vc[1];
    loadedCurrent = vc[2];
    loadedCurrentKeys = vc[3];
    loadedMarkers.clear();

    graphLoad = true;

    /*The energy points are parsed in parallel with the voltage, current and consumption,
      so they are not requested again here. When they are enabled the EP finished handler
      closes the dialog, otherwise it is closed now*/
    if(!epEnabledFlag)
    {
        if(progressDialog) progressDialog->close();
    }
}

void DataAnalyzerProfile::saveBatterySettings(const batteryparams_settings_t &settings)
{
    QJsonObject obj;
    obj["relaxationThreshold"] = settings.relaxationThreshold;
    obj["relaxationWindow"] = settings.relaxationWindow;
    obj["relaxationFilter"] = settings.relaxationFilter;
    obj["model"] = (int)settings.model;
    obj["fitEnd"] = (int)settings.fitEnd;
    obj["tauGridPoints"] = settings.tauGridPoints;
    obj["tauSeparation"] = settings.tauSeparation;
    obj["capacity"] = settings.capacity;
    obj["initialSoc"] = settings.initialSoc;
    obj["plotDecimation"] = settings.plotDecimation;
    obj["ocvWindow"] = settings.ocvWindow;
    obj["fitAverageWindow"] = settings.fitAverageWindow;

    QFile file(wsDirPath + "/" + profileName + "/batteryparams.json");
    if(file.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        file.write(QJsonDocument(obj).toJson(QJsonDocument::Indented));
        file.close();
    }
}

bool DataAnalyzerProfile::loadBatterySettings(batteryparams_settings_t *settings)
{
    if(settings == NULL) return false;

    QFile file(wsDirPath + "/" + profileName + "/batteryparams.json");
    if(!file.open(QIODevice::ReadOnly)) return false;

    QByteArray data = file.readAll();
    file.close();

    QJsonParseError error;
    QJsonDocument doc = QJsonDocument::fromJson(data, &error);
    if(error.error != QJsonParseError::NoError || !doc.isObject()) return false;

    QJsonObject obj = doc.object();
    batteryparams_settings_t loaded = BatteryParamsExtraction::settingsDefault();

    loaded.relaxationThreshold = obj.value("relaxationThreshold").toDouble(loaded.relaxationThreshold);
    loaded.relaxationWindow = obj.value("relaxationWindow").toDouble(loaded.relaxationWindow);
    loaded.relaxationFilter = obj.value("relaxationFilter").toDouble(loaded.relaxationFilter);
    loaded.model = (batteryparams_model_t)obj.value("model").toInt((int)loaded.model);
    loaded.fitEnd = (batteryparams_fit_end_t)obj.value("fitEnd").toInt((int)loaded.fitEnd);
    loaded.tauGridPoints = obj.value("tauGridPoints").toInt(loaded.tauGridPoints);
    loaded.tauSeparation = obj.value("tauSeparation").toDouble(loaded.tauSeparation);
    loaded.capacity = obj.value("capacity").toDouble(loaded.capacity);
    loaded.initialSoc = obj.value("initialSoc").toDouble(loaded.initialSoc);
    loaded.plotDecimation = obj.value("plotDecimation").toInt(loaded.plotDecimation);
    loaded.ocvWindow = obj.value("ocvWindow").toInt(loaded.ocvWindow);
    loaded.fitAverageWindow = obj.value("fitAverageWindow").toInt(loaded.fitAverageWindow);

    *settings = loaded;
    return true;
}

void DataAnalyzerProfile::onBatterySettingsChanged(batteryparams_settings_t settings)
{
    saveBatterySettings(settings);

    /*Keep the declared capacity in the profile in sync with the one used for the analysis*/
    if(settings.capacity > 0) setDeclaredCapacity(settings.capacity);
}

void DataAnalyzerProfile::setDeclaredCapacity(double capacity)
{
    QString summaryPath = wsDirPath + "/" + profileName + "/OpenEPT.txt";
    QFile file(summaryPath);
    QStringList lines;

    if(file.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        QTextStream in(&file);
        while(!in.atEnd()) lines << in.readLine();
        file.close();
    }

    QString capacityLine = "Battery capacity [mAh]: " + QString::number(capacity);
    bool replaced = false;

    for(int i = 0; i < lines.size(); i++)
    {
        if(lines[i].trimmed().startsWith("Battery capacity [mAh]:"))
        {
            lines[i] = capacityLine;
            replaced = true;
            break;
        }
    }

    /*If the profile had no declared capacity yet, it is added together with the type block*/
    if(!replaced)
    {
        bool hasType = false;
        for(int i = 0; i < lines.size(); i++)
            if(lines[i].trimmed().startsWith("Analysis Type:")) { hasType = true; break; }

        while(!lines.isEmpty() && lines.last().trimmed().isEmpty()) lines.removeLast();

        if(!hasType)
        {
            lines << "-------";
            lines << "Analysis Type: Battery";
        }
        lines << capacityLine;
    }

    if(file.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate))
    {
        QTextStream out(&file);
        for(const QString &line : lines) out << line << "\n";
        file.close();
    }
}

void DataAnalyzerProfile::onBatteryPointsStored(QVector<QPair<QString, double>> cycleMarkers)
{
    /*Every pulse/pause marker is replaced with the current set reported by the
      battery parameters window, so moved points, newly completed cycles and removed
      cycles are all reflected. Markers that do not belong to a cycle (for example the
      charge markers) are kept as they were*/
    QVector<QPair<QString, int>> rebuilt;

    for(int i = 0; i < loadedMarkers.size(); i++)
    {
        QString name = loadedMarkers[i].first.trimmed();
        if(name == BATTERYPARAMS_DEFAULT_PULSE_START_MARKER ||
           name == BATTERYPARAMS_DEFAULT_PULSE_END_MARKER ||
           name == BATTERYPARAMS_DEFAULT_PAUSE_START_MARKER ||
           name == BATTERYPARAMS_DEFAULT_PAUSE_END_MARKER) continue;
        rebuilt.append(loadedMarkers[i]);
    }

    for(int i = 0; i < cycleMarkers.size(); i++)
        rebuilt.append(qMakePair(cycleMarkers[i].first, (int)qRound(cycleMarkers[i].second)));

    std::sort(rebuilt.begin(), rebuilt.end(), [](const QPair<QString, int> &a, const QPair<QString, int> &b){
        return a.second < b.second;
    });

    loadedMarkers = rebuilt;

    QString epPath;
    if(prvCurrentMcIndex >= 0 && prvCurrentMcIndex < prvMcCycles.size())
        epPath = prvMultiCycle.cycleDirPath(prvMcCycles[prvCurrentMcIndex].index) + "/ep.csv";
    else
        epPath = wsDirPath + "/" + profileName + "/ep.csv";
    QStringList headerLines;
    QFile in(epPath);

    if(in.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        while(!in.atEnd())
        {
            QString line = QString::fromUtf8(in.readLine());
            QString trimmed = line.trimmed();
            int comma = trimmed.lastIndexOf(',');
            bool isData = false;

            if(comma >= 0)
            {
                bool ok;
                trimmed.mid(comma + 1).trimmed().toInt(&ok);
                isData = ok;
            }

            if(isData) break;

            while(line.endsWith('\n') || line.endsWith('\r')) line.chop(1);
            headerLines.append(line);
        }
        in.close();
    }

    if(headerLines.isEmpty()) headerLines.append("Energy point info");

    QFile out(epPath);
    if(out.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
    {
        QTextStream ts(&out);
        for(int i = 0; i < headerLines.size(); i++) ts << headerLines[i] << "\n";
        for(int i = 0; i < loadedMarkers.size(); i++) ts << loadedMarkers[i].first << "," << loadedMarkers[i].second << "\n";
        out.close();
    }

    applyMarkersToPlots(loadedMarkers);
}

void DataAnalyzerProfile::processingEPDone(QVector<QPair<QString, int> > epData)
{
    loadedMarkers = epData;
    consumptionChart->scatterAddGraph();
    voltageChart->scatterAddGraph();
    currentChart->scatterAddGraph();
    applyMarkersToPlots(epData);
    if(progressDialog) progressDialog->close();
}

void DataAnalyzerProfile::updateProgress(int percentage)
{
    if(progressDialog == NULL) return;
    progressDialog->setValue(percentage);
    if(percentage >= 100) progressDialog->close();
}

void DataAnalyzerProfile::updateProgressText(QString text)
{
    if(progressDialog == NULL) return;
    progressDialog->setLabelText(text);
}

void DataAnalyzerProfile::onGenerateStatistics()
{
    if(!graphLoad)
    {
        QMessageBox::warning(this, "Statistics", "No consumption profile loaded");
        return;
    }
    if(loadedMarkers.isEmpty())
    {
        QMessageBox::warning(this, "Statistics", "Loaded profile has no energy point markers (\"<name> Start\" / \"<name> Stop\" pairs are required)");
        return;
    }

    if(statisticsProgressDialog == NULL)
    {
        statisticsProgressDialog = new QProgressDialog("Generating statistics... ", QString(), 0, 100, this);
        statisticsProgressDialog->setWindowModality(Qt::WindowModal);
        statisticsProgressDialog->setMinimumDuration(0);
        statisticsProgressDialog->setAutoClose(false);
        statisticsProgressDialog->setAutoReset(false);
        statisticsProgressDialog->setWindowFlags(Qt::Dialog | Qt::CustomizeWindowHint | Qt::WindowTitleHint);
        statisticsProgressDialog->setWindowTitle("Consumption statistics");
    }
    statisticsProgressDialog->setLabelText("Generating statistics... ");
    statisticsProgressDialog->setValue(0);
    statisticsProgressDialog->show();

    emit sigComputeStatistics(loadedVoltage, loadedVoltageKeys, loadedCurrent, loadedCurrentKeys, loadedMarkers);
}

void DataAnalyzerProfile::onBatteryAnalyzer()
{
    if(MultiCycleProfile::isMultiCycle(wsDirPath + "/" + profileName))
    {
        prvStartMultiCycleBattery();
        return;
    }

    if(!graphLoad)
    {
        QMessageBox::warning(this, "Battery analyzer", "No consumption profile loaded");
        return;
    }

    QStringList requiredMarkers;
    requiredMarkers << BATTERYPARAMS_DEFAULT_PULSE_START_MARKER
                    << BATTERYPARAMS_DEFAULT_PULSE_END_MARKER
                    << BATTERYPARAMS_DEFAULT_PAUSE_START_MARKER
                    << BATTERYPARAMS_DEFAULT_PAUSE_END_MARKER;

    for(int i = 0; i < requiredMarkers.size(); i++)
    {
        bool found = false;

        for(int j = 0; j < loadedMarkers.size(); j++)
        {
            if(loadedMarkers[j].first.trimmed() != requiredMarkers[i]) continue;
            found = true;
            break;
        }

        if(found) continue;

        QMessageBox::warning(this, "Battery analyzer",
                             "Loaded profile has no \"" + requiredMarkers[i] + "\" marker.\n"
                             "Battery parameters can be extracted only from a profile recorded with "
                             "the \"Bat Param Extraction\" load mode.");
        return;
    }

    prvEnsureBatteryWindow();
    batteryParamsWnd->setMultiCycleMode(false);
    prvRunBatteryExtractionOnLoaded(false);
}

void DataAnalyzerProfile::prvEnsureBatteryWindow()
{
    if(batteryParamsWnd != NULL) return;

    batteryParamsWnd = new BatteryParamsWnd();
    batteryParamsWnd->setAttribute(Qt::WA_QuitOnClose, false);
    connect(batteryParamsWnd, &BatteryParamsWnd::sigPointsStored, this, &DataAnalyzerProfile::onBatteryPointsStored);
    connect(batteryParamsWnd, &BatteryParamsWnd::sigSettingsChanged, this, &DataAnalyzerProfile::onBatterySettingsChanged);
    connect(batteryParamsWnd, &BatteryParamsWnd::sigCycleSelectionChanged, this, &DataAnalyzerProfile::onBatteryCycleSelected);
    connect(batteryParamsWnd, &BatteryParamsWnd::sigFullMarkersSaved, this, &DataAnalyzerProfile::onBatteryFullMarkersSaved);
    connect(batteryParamsWnd, &BatteryParamsWnd::sigMultiCycleAnalysisRequested, this, &DataAnalyzerProfile::onMultiCycleAnalysis);
}

multicycle_summary_t DataAnalyzerProfile::prvAnalyzeCycleSummary(int listIndex)
{
    multicycle_summary_t s;
    s.index = prvMcCycles[listIndex].index;
    s.hasParams = false;
    s.capacity = 0;
    s.hasOcv = false; s.meanOcv = 0;
    s.hasChargeOcv = false; s.meanChargeOcv = 0;
    s.hasR0 = false; s.meanR0 = 0;
    s.hasR1 = false; s.meanR1 = 0;
    s.hasR2 = false; s.meanR2 = 0;
    s.hasRtotal = false; s.meanRtotal = 0;
    s.hasC1 = false; s.meanC1 = 0;
    s.hasC2 = false; s.meanC2 = 0;
    s.hasCharge = false; s.chargeCapacity = 0;
    s.hasDischarge = false; s.dischargeCapacity = 0;

    if(dataProcesingClass == NULL) return s;

    QString dir = prvMultiCycle.cycleDirPath(s.index);
    QVector<QVector<double>> vc = dataProcesingClass->parseVCData(dir + "/vc.csv");
    if(vc.size() < 4) return s;

    QVector<double> &V = vc[0];
    QVector<double> &Vk = vc[1];
    QVector<double> &C = vc[2];
    QVector<double> &Ck = vc[3];

    long maxKey = MultiCycleProfile::cycleMaxKey(dir);
    QStringList warn;
    QVector<QPair<QString, int>> markers = MultiCycleProfile::loadCycleMarkers(dir, maxKey, &warn);

    batteryparams_settings_t settings = BatteryParamsExtraction::settingsDefault();
    {
        QVector<QPair<QString, QString>> summaryInfo = parseSummaryFile(wsDirPath + "/" + profileName + "/OpenEPT.txt");
        double capacity = getValueForKey(summaryInfo, "Battery capacity [mAh]").toDouble();
        batteryparams_settings_t saved;
        if(loadBatterySettings(&saved)) settings = saved;
        if(capacity > 0) settings.capacity = capacity;
    }
    s.capacity = settings.capacity;

    BatteryParamsExtraction ex;
    ex.setSettings(settings);
    ex.setAnalysisDeferred(true);
    ex.onReset();
    ex.setCaptureIncomplete(true);
    ex.onNewSamplesReceived(V, C, Vk, Ck);
    for(int i = 0; i < markers.size(); i++)
        ex.onNewMarkerReceived(0, markers[i].second, markers[i].first.trimmed());
    ex.flushIncompleteCycle();

    QVector<batteryparams_cycle_t> cyc = ex.getCycles();

    double r0Sum = 0, ocvSum = 0, r1Sum = 0, c1Sum = 0, r2Sum = 0, c2Sum = 0, rtotSum = 0;
    int r0Count = 0, ocvCount = 0, r1Count = 0, r2Count = 0, rtotCount = 0;
    for(int i = 0; i < cyc.size(); i++)
    {
        batteryparams_cycle_t c = cyc[i];
        BatteryParamsExtraction::analyzeCycle(&c, settings);

        multicycle_point_t p;
        p.soc = c.soc;
        p.ocvValid = c.relaxationReached; p.ocv = c.ocv;
        p.r0Valid = c.resistanceValid; p.r0 = c.resistance;
        p.r1Valid = c.r1Valid; p.r1 = c.r1; p.c1 = c.c1;
        p.r2Valid = c.r2Valid; p.r2 = c.r2; p.c2 = c.c2;
        s.points.append(p);

        if(p.r0Valid)  { r0Sum += p.r0; r0Count++; }
        if(p.ocvValid) { ocvSum += p.ocv; ocvCount++; }
        if(p.r1Valid)  { r1Sum += p.r1; c1Sum += p.c1; r1Count++; }
        if(p.r2Valid)  { r2Sum += p.r2; c2Sum += p.c2; r2Count++; }
        if(p.r0Valid && p.r1Valid && p.r2Valid) { rtotSum += p.r0 + p.r1 + p.r2; rtotCount++; }
    }
    if(r0Count > 0)   { s.meanR0 = r0Sum / r0Count; s.hasR0 = true; s.hasParams = true; }
    if(ocvCount > 0)  { s.meanOcv = ocvSum / ocvCount; s.hasOcv = true; s.hasParams = true; }
    if(r1Count > 0)   { s.meanR1 = r1Sum / r1Count; s.meanC1 = c1Sum / r1Count; s.hasR1 = true; s.hasC1 = true; s.hasParams = true; }
    if(r2Count > 0)   { s.meanR2 = r2Sum / r2Count; s.meanC2 = c2Sum / r2Count; s.hasR2 = true; s.hasC2 = true; s.hasParams = true; }
    if(rtotCount > 0) { s.meanRtotal = rtotSum / rtotCount; s.hasRtotal = true; }

    {
        double chargeStartKey = -1;
        double cap = 0;
        bool found = false;
        for(int i = 0; i < markers.size(); i++)
        {
            QString n = markers[i].first.trimmed();
            if(n == "Charge Start") chargeStartKey = markers[i].second;
            else if(n == "Charge End" && chargeStartKey >= 0)
            {
                double chargeEndKey = markers[i].second;
                double c0 = 0;
                for(int ss = 1; ss < Ck.size() && ss < C.size(); ss++)
                {
                    if(Ck[ss] < chargeStartKey) continue;
                    if(Ck[ss] > chargeEndKey) break;
                    c0 += C[ss] * (Ck[ss] - Ck[ss - 1]) / 3600000.0;
                }
                cap += qAbs(c0);
                found = true;
                chargeStartKey = -1;
            }
        }
        if(found) { s.hasCharge = true; s.chargeCapacity = cap; }
    }

    {
        double meanCharge = 0;
        if(prvBuildChargeOcvCurve(V, C, Ck, markers, settings.capacity, &s.chargeOcvSoc, &s.chargeOcvVal, &meanCharge))
        {
            s.meanChargeOcv = meanCharge;
            s.hasChargeOcv = true;
            s.hasParams = true;
        }
    }

    {
        double dStart = -1, dEnd = -1;
        for(int i = 0; i < markers.size(); i++)
        {
            QString n = markers[i].first.trimmed();
            if(n == "Discharge Start")
            {
                if(dStart < 0) dStart = markers[i].second;
            }
            else if((n == "Discharge Stop" || n == "Discharge End") && dStart >= 0 && markers[i].second > dStart)
            {
                dEnd = markers[i].second;
                break;
            }
        }
        if(dStart >= 0 && dEnd > dStart)
        {
            double cap = 0;
            for(int ss = 1; ss < Ck.size() && ss < C.size(); ss++)
            {
                if(Ck[ss] < dStart) continue;
                if(Ck[ss] > dEnd) break;
                cap += qAbs(C[ss]) * (Ck[ss] - Ck[ss - 1]) / 3600000.0;
            }
            s.hasDischarge = true;
            s.dischargeCapacity = cap;
        }
    }

    return s;
}

void DataAnalyzerProfile::onPublishDataset()
{
    PublishDatasetWnd dialog(wsDirPath + "/" + profileName, this);
    dialog.exec();
}

void DataAnalyzerProfile::onMultiCycleAnalysis()
{
    if(prvMcCycles.isEmpty()) return;

    QDialog dialog(this);
    dialog.setWindowTitle("Multicycle analysis - select cycles");
    QVBoxLayout *layout = new QVBoxLayout(&dialog);
    layout->addWidget(new QLabel("Select the cycles to include:", &dialog));

    QListWidget *list = new QListWidget(&dialog);
    for(int i = 0; i < prvMcCycles.size(); i++)
    {
        QListWidgetItem *item = new QListWidgetItem(QString("Cycle %1").arg(prvMcCycles[i].index), list);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(Qt::Checked);
    }
    layout->addWidget(list);

    QHBoxLayout *selLayout = new QHBoxLayout();
    QPushButton *selAll = new QPushButton("Select all", &dialog);
    QPushButton *selNone = new QPushButton("Clear", &dialog);
    selLayout->addWidget(selAll);
    selLayout->addWidget(selNone);
    selLayout->addStretch();
    layout->addLayout(selLayout);

    QDialogButtonBox *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    layout->addWidget(box);

    connect(box, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(selAll, &QPushButton::clicked, [list](){ for(int i = 0; i < list->count(); i++) list->item(i)->setCheckState(Qt::Checked); });
    connect(selNone, &QPushButton::clicked, [list](){ for(int i = 0; i < list->count(); i++) list->item(i)->setCheckState(Qt::Unchecked); });

    if(dialog.exec() != QDialog::Accepted) return;

    QVector<int> selected;
    for(int i = 0; i < list->count(); i++)
        if(list->item(i)->checkState() == Qt::Checked) selected.append(i);

    if(selected.isEmpty())
    {
        QMessageBox::warning(this, "Multicycle analysis", "No cycles selected.");
        return;
    }

    QProgressDialog progress(QString("Analyzing %1 cycles in parallel...").arg(selected.size()), QString(), 0, selected.size(), this);
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(0);
    progress.setValue(0);

    disconnect(dataProcesingClass, SIGNAL(progressUpdated(int)), this, SLOT(updateProgress(int)));

    QFutureWatcher<multicycle_summary_t> watcher;
    connect(&watcher, &QFutureWatcher<multicycle_summary_t>::progressValueChanged,
            &progress, &QProgressDialog::setValue);

    std::function<multicycle_summary_t(int)> worker =
        [this](int listIndex){ return prvAnalyzeCycleSummary(listIndex); };
    watcher.setFuture(QtConcurrent::mapped(selected, worker));

    while(watcher.isRunning())
    {
        QApplication::processEvents(QEventLoop::WaitForMoreEvents);
    }

    QVector<multicycle_summary_t> summaries = watcher.future().results().toVector();
    progress.close();

    connect(dataProcesingClass, SIGNAL(progressUpdated(int)), this, SLOT(updateProgress(int)), Qt::QueuedConnection);

    if(multiCycleAnalysisWnd == NULL)
    {
        multiCycleAnalysisWnd = new MultiCycleAnalysisWnd();
        multiCycleAnalysisWnd->setAttribute(Qt::WA_QuitOnClose, false);
    }
    multiCycleAnalysisWnd->setSummaries(summaries);
    multiCycleAnalysisWnd->show();
    multiCycleAnalysisWnd->raise();
    multiCycleAnalysisWnd->activateWindow();
}

void DataAnalyzerProfile::prvStartMultiCycleBattery()
{
    QString profileDir = wsDirPath + "/" + profileName;
    prvMultiCycle.load(profileDir);
    prvMcCycles = prvMultiCycle.cycles();

    if(prvMcCycles.isEmpty())
    {
        QMessageBox::warning(this, "Battery analyzer", "No cycles were found under this profile's \"Cycles\" directory.");
        return;
    }

    prvEnsureBatteryWindow();

    QStringList labels;
    int firstExtraction = -1;

    for(int i = 0; i < prvMcCycles.size(); i++)
    {
        QString dir = prvMultiCycle.cycleDirPath(prvMcCycles[i].index);
        long maxKey = MultiCycleProfile::cycleMaxKey(dir);
        QVector<QPair<QString, int>> markers = MultiCycleProfile::loadCycleMarkers(dir, maxKey, NULL);
        multicycle_marker_summary_t summary = MultiCycleProfile::markerSummary(markers);

        QString type = summary.hasPulsePause ? "extraction" : (summary.hasCharge ? "charge-only" : "other");
        if(summary.hasPulsePause && firstExtraction < 0) firstExtraction = i;

        QString profile = prvMcCycles[i].dischargeProfile;
        labels << QString("Cycle %1 - %2%3")
                   .arg(prvMcCycles[i].index)
                   .arg(type)
                   .arg(profile.isEmpty() ? QString() : QString(" (%1)").arg(profile));
    }

    int initial = firstExtraction >= 0 ? firstExtraction : 0;

    batteryParamsWnd->setMultiCycleMode(true);
    batteryParamsWnd->setCycleList(labels, initial);

    onBatteryCycleSelected(initial);
}

bool DataAnalyzerProfile::prvLoadCycleSamplesAndMarkers(int listIndex, QStringList *warnings)
{
    if(listIndex < 0 || listIndex >= prvMcCycles.size()) return false;
    if(dataProcesingClass == NULL) return false;

    QString dir = prvMultiCycle.cycleDirPath(prvMcCycles[listIndex].index);

    QProgressDialog loadDlg(QString("Loading cycle %1 samples...").arg(prvMcCycles[listIndex].index),
                            QString(), 0, 0, this);
    loadDlg.setWindowModality(Qt::WindowModal);
    loadDlg.setMinimumDuration(0);
    loadDlg.setWindowTitle("Battery analyzer");
    loadDlg.setValue(0);
    QApplication::processEvents();

    QVector<QVector<double>> vc = dataProcesingClass->parseVCData(dir + "/vc.csv");
    if(vc.size() < 4)
    {
        loadDlg.close();
        return false;
    }

    loadedVoltage = vc[0];
    loadedVoltageKeys = vc[1];
    loadedCurrent = vc[2];
    loadedCurrentKeys = vc[3];
    graphLoad = true;

    long maxKey = MultiCycleProfile::cycleMaxKey(dir);
    loadedMarkers = MultiCycleProfile::loadCycleMarkers(dir, maxKey, warnings);

    loadDlg.close();
    return true;
}

void DataAnalyzerProfile::onBatteryCycleSelected(int listIndex)
{
    if(listIndex < 0 || listIndex >= prvMcCycles.size()) return;

    QStringList warnings;
    if(!prvLoadCycleSamplesAndMarkers(listIndex, &warnings))
    {
        QMessageBox::warning(this, "Battery analyzer", "Unable to load data for the selected cycle.");
        return;
    }

    prvCurrentMcIndex = listIndex;
    prvRunBatteryExtractionOnLoaded(true);
    batteryParamsWnd->setFullCycleData(loadedVoltage, loadedVoltageKeys, loadedCurrent, loadedCurrentKeys, loadedMarkers);

    if(!warnings.isEmpty())
    {
        QMessageBox::warning(this, "Battery analyzer",
                             "Marker anomalies were detected and corrected while loading this cycle:\n\n- "
                             + warnings.join("\n- "));
    }
}

void DataAnalyzerProfile::onBatteryFullMarkersSaved(QVector<QPair<QString, int>> markers)
{
    if(prvCurrentMcIndex < 0 || prvCurrentMcIndex >= prvMcCycles.size()) return;

    QString epPath = prvMultiCycle.cycleDirPath(prvMcCycles[prvCurrentMcIndex].index) + "/ep.csv";

    QFile out(epPath);
    if(out.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
    {
        QTextStream ts(&out);
        ts << "Energy point info\n";
        ts << "------------\n";
        for(int i = 0; i < markers.size(); i++)
            ts << markers[i].first << "," << markers[i].second << "\n";
        out.close();
    }
    else
    {
        QMessageBox::warning(this, "Battery analyzer", "Unable to write markers to " + epPath);
        return;
    }

    loadedMarkers = markers;
    prvRunBatteryExtractionOnLoaded(true);
    batteryParamsWnd->setFullCycleData(loadedVoltage, loadedVoltageKeys, loadedCurrent, loadedCurrentKeys, loadedMarkers);

    QMessageBox::information(this, "Battery analyzer", "Markers saved to the cycle and parameters re-extracted.");
}

void DataAnalyzerProfile::prvRunBatteryExtractionOnLoaded(bool allowNoPulse)
{
    BatteryParamsExtraction extraction;

    {
        QVector<QPair<QString, QString>> summaryInfo = parseSummaryFile(wsDirPath + "/" + profileName + "/OpenEPT.txt");
        double capacity = getValueForKey(summaryInfo, "Battery capacity [mAh]").toDouble();
        batteryparams_settings_t settings = extraction.getSettings();

        batteryparams_settings_t saved;
        if(loadBatterySettings(&saved)) settings = saved;

        if(capacity > 0) settings.capacity = capacity;

        extraction.setSettings(settings);
    }

    batteryParamsWnd->setProfileName(profileName);
    batteryParamsWnd->setSettings(extraction.getSettings());
    batteryParamsWnd->onClear();

    extraction.setAnalysisDeferred(true);

    int detectedCycleNo = 0;
    for(int i = 0; i < loadedMarkers.size(); i++)
    {
        if(loadedMarkers[i].first.trimmed() != BATTERYPARAMS_DEFAULT_PULSE_START_MARKER) continue;
        detectedCycleNo++;
    }

    QProgressDialog progressDialog(QString("%1 cycles detected\nReading samples...").arg(detectedCycleNo),
                                   QString(), 0, loadedMarkers.size() + 1, this);

    progressDialog.setWindowModality(Qt::WindowModal);
    progressDialog.setMinimumDuration(0);
    progressDialog.setAutoClose(false);
    progressDialog.setAutoReset(false);
    progressDialog.setWindowFlags(Qt::Dialog | Qt::CustomizeWindowHint | Qt::WindowTitleHint);
    progressDialog.setWindowTitle("Battery analyzer");
    progressDialog.setMinimumWidth(320);
    progressDialog.setValue(0);
    QApplication::processEvents();

    extraction.onReset();
    extraction.setCaptureIncomplete(true);
    extraction.onNewSamplesReceived(loadedVoltage, loadedCurrent, loadedVoltageKeys, loadedCurrentKeys);

    progressDialog.setValue(1);
    QApplication::processEvents();

    for(int i = 0; i < loadedMarkers.size(); i++)
    {
        QString marker = loadedMarkers[i].first.trimmed();

        if(marker == BATTERYPARAMS_DEFAULT_PAUSE_END_MARKER)
        {
            progressDialog.setLabelText(QString("%1 cycles detected\nSplitting cycle %2 of %1...")
                                        .arg(detectedCycleNo)
                                        .arg(extraction.getCycles().size() + 1));
            QApplication::processEvents();
        }

        extraction.onNewMarkerReceived(0, loadedMarkers[i].second, marker);

        progressDialog.setValue(i + 2);
        QApplication::processEvents();
    }

    extraction.flushIncompleteCycle();

    int cycleNo = extraction.getCycles().size();

    if(cycleNo == 0 && !allowNoPulse)
    {
        progressDialog.close();
        QMessageBox::warning(this, "Battery analyzer", "No complete pulse/pause cycle found in the loaded profile");
        return;
    }

    progressDialog.setRange(0, cycleNo > 0 ? cycleNo : 1);
    progressDialog.setValue(0);

    batteryParamsWnd->addCycles(extraction.getCycles(), &progressDialog);

    progressDialog.close();

    {
        QVector<batteryparams_charge_cycle_t> chargeCycles;
        unsigned int chargeIndex = 0;
        double chargeStartKey = -1;

        for(int i = 0; i < loadedMarkers.size(); i++)
        {
            QString name = loadedMarkers[i].first.trimmed();

            if(name == "Charge Start")
            {
                chargeStartKey = loadedMarkers[i].second;
            }
            else if(name == "Charge End" && chargeStartKey >= 0)
            {
                double chargeEndKey = loadedMarkers[i].second;
                double capacity = 0;

                for(int s = 1; s < loadedCurrentKeys.size() && s < loadedCurrent.size(); s++)
                {
                    if(loadedCurrentKeys[s] < chargeStartKey) continue;
                    if(loadedCurrentKeys[s] > chargeEndKey) break;
                    capacity += loadedCurrent[s] * (loadedCurrentKeys[s] - loadedCurrentKeys[s - 1]) / 3600000.0;
                }

                batteryparams_charge_cycle_t chargeCycle;
                chargeIndex++;
                chargeCycle.index = chargeIndex;
                chargeCycle.startKey = chargeStartKey;
                chargeCycle.endKey = chargeEndKey;
                chargeCycle.capacity = qAbs(capacity);
                chargeCycles.append(chargeCycle);
                chargeStartKey = -1;
            }
        }

        if(!chargeCycles.isEmpty()) batteryParamsWnd->addChargeCycles(chargeCycles);
    }

    {
        QVector<double> chargeOcvSoc, chargeOcvVal;
        double meanCharge = 0;
        if(prvBuildChargeOcvCurve(loadedVoltage, loadedCurrent, loadedCurrentKeys, loadedMarkers,
                                  extraction.getSettings().capacity, &chargeOcvSoc, &chargeOcvVal, &meanCharge))
            batteryParamsWnd->setChargeOcvCurve(chargeOcvSoc, chargeOcvVal);
        else
            batteryParamsWnd->setChargeOcvCurve(QVector<double>(), QVector<double>());
    }

    batteryParamsWnd->show();
    batteryParamsWnd->raise();
    batteryParamsWnd->activateWindow();
}

void DataAnalyzerProfile::onStatisticsProgress(int percentage, QString text)
{
    if(statisticsProgressDialog == NULL) return;
    statisticsProgressDialog->setLabelText(text);
    statisticsProgressDialog->setValue(percentage);
}

void DataAnalyzerProfile::onStatisticsFinished(QVector<dataanalyzer_segment_stat_t> stats, QVector<dataanalyzer_point_marker_t> points, dataanalyzer_segment_stat_t total, QStringList warnings)
{
    if(statisticsProgressDialog != NULL) statisticsProgressDialog->hide();

    if(stats.isEmpty() && points.isEmpty() && warnings.isEmpty())
    {
        QMessageBox::information(this, "Statistics", "No \"<name> Start\" / \"<name> Stop\" marker pairs found");
        return;
    }
    statisticsWnd->setStatistics(profileName, stats, points, total, warnings);
    statisticsWnd->show();
    statisticsWnd->raise();
    statisticsWnd->activateWindow();
}

void DataAnalyzerProfile::applyMarkersToPlots(QVector<QPair<QString, int>> markers)
{
    consumptionChart->scatterClearMarkers();
    voltageChart->scatterClearMarkers();
    currentChart->scatterClearMarkers();

    consumptionChart->scatterAddAllDataWithName(markers);
    voltageChart->scatterAddAllDataWithName(markers);
    currentChart->scatterAddAllDataWithName(markers);
}

void DataAnalyzerProfile::onStatisticsMarkerVisibilityChanged(QVector<dataanalyzer_segment_stat_t> segments, QVector<bool> expanded)
{
    QVector<QPair<QString, int>> visibleMarkers;

    if(!graphLoad) return;

    for(int i = 0; i < loadedMarkers.size(); i++)
    {
        QString name = loadedMarkers[i].first.trimmed();
        int index = loadedMarkers[i].second;
        int owner = -1;

        for(int k = 0; k < segments.size(); k++)
        {
            if(index < segments[k].startIndex || index > segments[k].endIndex) continue;
            if(name.compare(segments[k].name + " Start", Qt::CaseInsensitive) != 0 &&
               name.compare(segments[k].name + " Stop", Qt::CaseInsensitive) != 0) continue;
            owner = k;
            break;
        }

        if(owner < 0)
        {
            for(int k = 0; k < segments.size(); k++)
            {
                if(index < segments[k].startIndex || index > segments[k].endIndex) continue;
                if(owner < 0 || (segments[k].endIndex - segments[k].startIndex) < (segments[owner].endIndex - segments[owner].startIndex))
                {
                    owner = k;
                }
            }
        }

        if(owner >= 0 && expanded.value(owner, true) == false) continue;

        visibleMarkers.append(loadedMarkers[i]);
    }

    applyMarkersToPlots(visibleMarkers);
}

void DataAnalyzerProfile::onStatisticsSegmentSelected(QString name, int startIndex, int endIndex)
{
    double min;
    double max;

    Q_UNUSED(name);

    if(!graphLoad) return;
    if(startIndex < 0 || endIndex >= loadedVoltageKeys.size() || endIndex <= startIndex) return;

    min = loadedVoltageKeys[startIndex];
    max = loadedVoltageKeys[endIndex];
    voltageChart->zoomToKeyRange(min, max);
    currentChart->zoomToKeyRange(min, max);
    consumptionChart->zoomToKeyRange(min, max);

    window()->raise();
    window()->activateWindow();
}

void DataAnalyzerProfile::onSaveAllPlots()
{
    Plot *plots[3] = {voltageChart, currentChart, consumptionChart};
    QString defaultDir = wsDirPath;
    QString dir;
    QString prefix;
    QString timeStamp = QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss");
    QStringList failed;

    if(!graphLoad)
    {
        QMessageBox::warning(this, "Save plots", "No consumption profile loaded");
        return;
    }
    if(!profileName.isEmpty())
    {
        defaultDir = wsDirPath + "/" + profileName;
    }

    dir = QFileDialog::getExistingDirectory(this, "Select folder for plot images", defaultDir);
    if(dir.isEmpty()) return;

    prefix = profileName.isEmpty() ? "profile" : profileName.section('/', -1).toLower().replace(' ', '_');

    for(int i = 0; i < 3; i++)
    {
        QString base = dir + "/oept_" + prefix + "_" + plots[i]->getTitle().toLower().replace(' ', '_') + "_" + timeStamp;
        if(!plots[i]->saveImageToFile(base + ".png")) failed << base + ".png";
        if(!plots[i]->saveImageToFile(base + ".svg")) failed << base + ".svg";
    }

    if(!failed.isEmpty())
    {
        QMessageBox::warning(this, "Save plots", "Unable to save:\n" + failed.join("\n"));
    }
}

void DataAnalyzerProfile::onEditProfileType()
{
    QString summaryPath = wsDirPath + "/" + profileName + "/OpenEPT.txt";
    QVector<QPair<QString, QString>> info = parseSummaryFile(summaryPath);

    ProfileTypeDialog dialog(this);
    dialog.setValues(getValueForKey(info, "Analysis Type"),
                     getValueForKey(info, "Battery"),
                     getValueForKey(info, "Battery capacity [mAh]"));

    if(dialog.exec() != QDialog::Accepted) return;

    QFile file(summaryPath);
    QStringList lines;

    if(file.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        QTextStream in(&file);
        while(!in.atEnd()) lines << in.readLine();
        file.close();
    }

    /*Only the existing analysis type block (its separator and its lines) is dropped, the
      acquisition info and its header separator above are left untouched, then a fresh block
      is appended below*/
    int blockStart = -1;
    for(int i = 0; i < lines.size(); i++)
    {
        if(lines[i].trimmed().startsWith("Analysis Type:")) { blockStart = i; break; }
    }

    QStringList kept = lines;
    if(blockStart >= 0)
    {
        /*Include the separator line right before the block if there is one*/
        QString before = (blockStart > 0) ? lines[blockStart - 1].trimmed() : QString();
        if(!before.isEmpty() && (before.count('-') == before.size())) blockStart--;

        while(kept.size() > blockStart) kept.removeLast();
    }

    while(!kept.isEmpty() && kept.last().trimmed().isEmpty()) kept.removeLast();

    kept << "-------";
    kept << "Analysis Type: " + dialog.analysisType();
    if(dialog.analysisType() == "Battery")
    {
        kept << "Battery: " + dialog.batteryName();
        kept << "Battery capacity [mAh]: " + dialog.batteryCapacity();
    }

    if(file.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate))
    {
        QTextStream out(&file);
        for(const QString &line : kept) out << line << "\n";
        file.close();

        /*The declared capacity is kept in sync with the battery parameters settings*/
        if(dialog.analysisType() == "Battery")
        {
            bool ok;
            double capacity = dialog.batteryCapacity().toDouble(&ok);
            if(ok && (capacity > 0))
            {
                batteryparams_settings_t settings;
                if(!loadBatterySettings(&settings)) settings = BatteryParamsExtraction::settingsDefault();
                settings.capacity = capacity;
                saveBatterySettings(settings);
                if(batteryParamsWnd != NULL) batteryParamsWnd->setSettings(settings);
            }
        }

        QMessageBox::information(this, "Profile type", "Profile type updated");
    }
    else
    {
        QMessageBox::warning(this, "Profile type", "Unable to write OpenEPT.txt");
    }
}

QString DataAnalyzerProfile::getValueForKey(const QVector<QPair<QString, QString>> &parsedData, const QString &key)
{
    for(const auto &pair : parsedData)
    {
        if(pair.first == key) return pair.second;
    }
    return "";
}

QVector<QPair<QString, QString>> DataAnalyzerProfile::parseSummaryFile(const QString &filePath)
{
    QVector<QPair<QString, QString>> data;

    QFile file(filePath);
    if(!file.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        qWarning() << "Failed to open file:" << filePath;
        return data;
    }

    QTextStream in(&file);

    in.readLine();
    in.readLine();

    while(!in.atEnd())
    {
        QString line = in.readLine().trimmed();
        if(line.isEmpty()) continue;

        QStringList parts = line.split(":", Qt::SkipEmptyParts);
        if(parts.size() == 2)
        {
            data.append(qMakePair(parts[0].trimmed(), parts[1].trimmed()));
        }
    }

    file.close();
    return data;
}
