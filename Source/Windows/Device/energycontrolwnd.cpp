#include "energycontrolwnd.h"
#include <limits.h>
#include "ui_energycontrolwnd.h"

#include <QTabBar>
#include <QPushButton>
#include <QMdiSubWindow>
#include <QMdiArea>
#include <QHeaderView>
#include <QAbstractItemView>
#include <QTableWidget>
#include <QSettings>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QCheckBox>
#include <QTimeEdit>
#include <QScrollArea>
#include <QGuiApplication>
#include <QScreen>

/* sigChDschAcqControl actions */
#define CHDSCH_ACQ_PAUSE   0
#define CHDSCH_ACQ_STOPDIR 1
#define CHDSCH_ACQ_START   2

EnergyControlWnd::EnergyControlWnd(QWidget *parent) :
    QWidget(parent),
    ui(new Ui::EnergyControlWnd)
{
    staticLoadCurrent = 100;
    staticChargingCurrent = 100;
    loadStartStopStatus = false;
    chargingStartStopStatus = false;
    chdischStartStopStatus = false;
    chdischCurrentStepIndex = 0;
    mode = ModeUknown;
    chdischCycleSteps[0].state = ChDschUnknown;
    chdischCycleSteps[1].state = ChDschUnknown;
    chdischCycleSteps[2].state = ChDschUnknown;
    chdischCycleSteps[3].state = ChDschUnknown;
    chdischInitEnabled = false;
    chdischInitActive = false;
    chdischInitState = ChDschUnknown;
    chdischCycleRollTimer = new QTimer(this);
    chdischCycleRollTimer->setSingleShot(true);
    connect(chdischCycleRollTimer, &QTimer::timeout, this, &EnergyControlWnd::onChdischCycleRollTick);

    uVoltage = false;
    oVoltage = false;
    oCurrent = false;

    // Main layout
    QVBoxLayout *mainLayout = new QVBoxLayout(this);

    // Tab widget
    tabWidget = new QTabWidget(this);
    tabWidget->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    // Stretch tab bar to fill width
    QTabBar *tabBar = tabWidget->tabBar();
    tabBar->setExpanding(true);
    tabBar->setUsesScrollButtons(false);

    // -------- Load Tab --------
    loadTab = new QWidget(this);
    QVBoxLayout *loadLayout = new QVBoxLayout(loadTab);


    // Top layout (configurable entries and controls)
    QVBoxLayout *loadTopLayout = new QVBoxLayout();
    // Section label with horizontal lines
    loadTopLayout->addLayout(createSectionHeader("Parameters"));
    QStringList loadTypes = {"Static", "Standard Wave", "Custom Wave", "Bat Param Extraction"};
    QHBoxLayout *loadModeRow = createDropBoxEntry("Mode", loadTypes, loadComboBoxEdits);
    batParamViewButton = new QPushButton("Battery params", this);
    batParamViewButton->setFixedHeight(BUTTON_HEIGHT);
    batParamViewButton->setMinimumWidth(BUTTON_WIDTH);
    batParamViewButton->setToolTip("Open real time battery parameters view.\nAvailable while the wave is running");
    batParamViewButton->setEnabled(false);
    batParamViewButton->setVisible(false);
    loadButtons.insert("BatParamView", batParamViewButton);
    loadModeRow->addWidget(batParamViewButton);
    loadTopLayout->addLayout(loadModeRow);

    connect(batParamViewButton, &QPushButton::clicked, this, &EnergyControlWnd::sigBatParamViewRequested);
    connect(loadComboBoxEdits["Mode"], &QComboBox::currentTextChanged,this, &EnergyControlWnd::onLoadModeChanged);

    // --- Static mode widget ---
    loadCurrentWidget = new QWidget(this);
    QVBoxLayout *staticLayout = new QVBoxLayout(loadCurrentWidget);
    staticLayout->setContentsMargins(0, 0, 0, 0);
    staticLayout->addLayout(createEntryRow("Current", "mA", loadEntryEdits));
    loadEntryEdits["Current"]->setText(QString::number(staticLoadCurrent));
    staticLayout->addSpacerItem(new QSpacerItem(0, 0, QSizePolicy::Minimum, QSizePolicy::Expanding));
    loadTopLayout->addWidget(loadCurrentWidget);

    // --- Standard wave mode widget ---
    standardWaveWidget = new QWidget(this);
    QVBoxLayout *stdWaveLayout = new QVBoxLayout(standardWaveWidget);
    stdWaveLayout->setContentsMargins(0, 0, 0, 0);
    stdWaveLayout->addLayout(createDropBoxEntry("Wave", Waveform::standardTypeNames(), loadComboBoxEdits));
    loadComboBoxEdits["Wave"]->setToolTip("Ramp: 0->A rise\nSawtooth: A->0 fall\nTriangle: rise then fall\nSquare: A / 0\nSine: 0..A");
    stdWaveLayout->addLayout(createEntryRow("Amplitude", "mA", loadEntryEdits));
    stdWaveLayout->addLayout(createEntryRow("Period", "ms", loadEntryEdits));
    stdWaveLayout->addLayout(createEntryRow("Points", "", loadEntryEdits));
    stdWaveLayout->addLayout(createEntryRow("Repetitions", "-1=inf", loadEntryEdits));
    loadEntryEdits["Amplitude"]->setText("1000");
    loadEntryEdits["Period"]->setText("20");
    loadEntryEdits["Points"]->setText("20");
    loadEntryEdits["Repetitions"]->setText("-1");
    stdWaveInfoLabel = new QLabel(this);
    stdWaveInfoLabel->setStyleSheet("color: gray;");
    QHBoxLayout *stdWaveSaveRow = new QHBoxLayout();
    QPushButton *stdSaveWaveButton = createSmallButton("Save wave", stdWaveSaveRow);
    stdSaveWaveButton->setToolTip("Save wave to library for later use");
    loadButtons.insert("SaveStdWave", stdSaveWaveButton);
    stdWaveSaveRow->addWidget(stdWaveInfoLabel, 1);
    stdWaveLayout->addLayout(stdWaveSaveRow);
    connect(stdSaveWaveButton, &QPushButton::clicked, this, &EnergyControlWnd::onLoadWaveSave);
    stdWaveLayout->addSpacerItem(new QSpacerItem(0, 0, QSizePolicy::Minimum, QSizePolicy::Expanding));
    standardWaveWidget->setVisible(false);
    loadTopLayout->addWidget(standardWaveWidget);

    connect(loadComboBoxEdits["Wave"], &QComboBox::currentTextChanged, this, &EnergyControlWnd::onStdWaveParamChanged);
    connect(loadEntryEdits["Amplitude"], &QLineEdit::textChanged, this, &EnergyControlWnd::onStdWaveParamChanged);
    connect(loadEntryEdits["Period"], &QLineEdit::textChanged, this, &EnergyControlWnd::onStdWaveParamChanged);
    connect(loadEntryEdits["Points"], &QLineEdit::textChanged, this, &EnergyControlWnd::onStdWaveParamChanged);
    connect(loadEntryEdits["Repetitions"], &QLineEdit::textChanged, this, &EnergyControlWnd::onStdWaveParamChanged);

    // --- Custom wave mode widget ---
    customWaveTableUpdating = false;
    epEnabled = false;
    customWaveWidget = new QWidget(this);
    QVBoxLayout *customWaveLayout = new QVBoxLayout(customWaveWidget);
    customWaveLayout->setContentsMargins(0, 0, 0, 0);

    // Library selection + name
    QHBoxLayout *libRow = new QHBoxLayout();
    QLabel *libLabel = new QLabel("Library", this);
    libLabel->setFixedSize(ENTRY_LABEL_WIDTH, ENTRY_ROW_HEIGHT);
    customWaveLibraryCombo = new QComboBox(this);
    customWaveLibraryCombo->setFixedHeight(ENTRY_ROW_HEIGHT);
    customWaveLibraryCombo->setMinimumWidth(ENTRY_EDIT_WIDTH + ENTRY_UNIT_WIDTH);
    libRow->addWidget(libLabel);
    libRow->addWidget(customWaveLibraryCombo, 1);
    customWaveButtons["DeleteFromLibrary"] = createSmallButton("Delete", libRow);
    customWaveLayout->addLayout(libRow);

    QHBoxLayout *nameRow = new QHBoxLayout();
    QLabel *nameLabel = new QLabel("Wave name", this);
    nameLabel->setFixedSize(ENTRY_LABEL_WIDTH, ENTRY_ROW_HEIGHT);
    customWaveNameEdit = new QLineEdit(this);
    customWaveNameEdit->setFixedHeight(ENTRY_ROW_HEIGHT);
    customWaveNameEdit->setPlaceholderText("Custom wave name");
    nameRow->addWidget(nameLabel);
    nameRow->addWidget(customWaveNameEdit, 1);
    customWaveLayout->addLayout(nameRow);

    QHBoxLayout *repetitionsRow = createEntryRow("Wave Repetitions", "-1=inf", loadEntryEdits);
    loadEntryEdits["Wave Repetitions"]->setText("-1");
    customWaveInfoLabel = new QLabel(this);
    customWaveInfoLabel->setStyleSheet("color: gray;");
    repetitionsRow->insertWidget(3, customWaveInfoLabel);
    customWaveLayout->addLayout(repetitionsRow);

    // File / table manipulation buttons
    QHBoxLayout *fileRow = new QHBoxLayout();
    customWaveButtons["LoadFile"]   = createSmallButton("Load file", fileRow);
    customWaveButtons["ExportFile"] = createSmallButton("Export file", fileRow);
    customWaveButtons["SaveWave"]   = createSmallButton("Save wave", fileRow);
    customWaveButtons["SaveWave"]->setToolTip("Save wave to library for later use");
    fileRow->addStretch();
    customWaveButtons["AddRow"]     = createSmallButton("Add chunk", fileRow);
    customWaveButtons["RemoveRow"]  = createSmallButton("Remove chunk", fileRow);
    customWaveButtons["Clear"]      = createSmallButton("Clear", fileRow);
    customWaveLayout->addLayout(fileRow);

    customWaveTable = createWaveTable(true);
    customWaveLayout->addWidget(customWaveTable, 1);

    customWaveWidget->setVisible(false);
    loadTopLayout->addWidget(customWaveWidget);

    connect(customWaveLibraryCombo, QOverload<int>::of(&QComboBox::activated), this, &EnergyControlWnd::onCustomWaveLibrarySelected);
    connect(customWaveButtons["DeleteFromLibrary"], &QPushButton::clicked, this, &EnergyControlWnd::onCustomWaveDeleteFromLibrary);
    connect(customWaveButtons["LoadFile"], &QPushButton::clicked, this, &EnergyControlWnd::onCustomWaveLoadFile);
    connect(customWaveButtons["ExportFile"], &QPushButton::clicked, this, &EnergyControlWnd::onCustomWaveExportFile);
    connect(customWaveButtons["SaveWave"], &QPushButton::clicked, this, &EnergyControlWnd::onLoadWaveSave);
    connect(customWaveButtons["AddRow"], &QPushButton::clicked, this, &EnergyControlWnd::onCustomWaveAddRow);
    connect(customWaveButtons["RemoveRow"], &QPushButton::clicked, this, &EnergyControlWnd::onCustomWaveRemoveRow);
    connect(customWaveButtons["Clear"], &QPushButton::clicked, this, &EnergyControlWnd::onCustomWaveClear);
    connect(customWaveTable, &QTableWidget::itemChanged, this, &EnergyControlWnd::onCustomWaveTableChanged);
    connect(&WaveformLibrary::instance(), &WaveformLibrary::sigLibraryChanged, this, &EnergyControlWnd::onWaveLibraryChanged);

    // --- Battery parameter extraction mode widget ---
    batParamRelaxCombo = NULL;
    batParamWidget = new QWidget(this);
    QVBoxLayout *batParamLayout = new QVBoxLayout(batParamWidget);
    batParamLayout->setContentsMargins(0, 0, 0, 0);

    QHBoxLayout *batParamLibRow = new QHBoxLayout();
    QLabel *batParamLibLabel = new QLabel("Library", this);
    batParamLibLabel->setFixedSize(ENTRY_LABEL_WIDTH, ENTRY_ROW_HEIGHT);
    batParamLibraryCombo = new QComboBox(this);
    batParamLibraryCombo->setFixedHeight(ENTRY_ROW_HEIGHT);
    batParamLibraryCombo->setMinimumWidth(ENTRY_EDIT_WIDTH + ENTRY_UNIT_WIDTH);
    batParamLibraryCombo->setToolTip("Saved battery parameter waves. Select one to load its settings back into the fields and the region table.");
    batParamLibRow->addWidget(batParamLibLabel);
    batParamLibRow->addWidget(batParamLibraryCombo, 1);
    batParamLibraryDeleteButton = createSmallButton("Delete", batParamLibRow);
    batParamLayout->addLayout(batParamLibRow);

    connect(batParamLibraryCombo, QOverload<int>::of(&QComboBox::activated), this, &EnergyControlWnd::onBatParamLibrarySelected);
    connect(batParamLibraryDeleteButton, &QPushButton::clicked, this, &EnergyControlWnd::onBatParamLibraryDelete);

    batParamLayout->addLayout(createEntryRow("Battery Capacity", "mAh", loadEntryEdits));
    batParamLayout->addLayout(createEntryRow("Marker Guard", "ms", loadEntryEdits));

    QHBoxLayout *batParamRelaxRow = new QHBoxLayout();
    QLabel *batParamRelaxLabel = new QLabel("Relaxation", this);
    batParamRelaxLabel->setFixedSize(ENTRY_LABEL_WIDTH, ENTRY_ROW_HEIGHT);
    batParamRelaxCombo = new QComboBox(this);
    batParamRelaxCombo->addItem("Fixed pause");
    batParamRelaxCombo->addItem("Until dV/dt");
    batParamRelaxCombo->setFixedHeight(ENTRY_ROW_HEIGHT);
    batParamRelaxCombo->setToolTip("Fixed pause: every pause lasts exactly the pause duration.\nUntil dV/dt: the pause ends as soon as the voltage settles, pause duration is then the maximum");
    batParamRelaxRow->addWidget(batParamRelaxLabel);
    batParamRelaxRow->addWidget(batParamRelaxCombo);
    batParamRelaxRow->addStretch();
    batParamLayout->addLayout(batParamRelaxRow);

    loadEntryEdits["Battery Capacity"]->setText("500");
    loadEntryEdits["Marker Guard"]->setText("1");
    loadEntryEdits["Battery Capacity"]->setToolTip("Nominal battery capacity");
    loadEntryEdits["Marker Guard"]->setToolTip("Distance between a current step and the marker that follows it.\nKeeps every marker inside a settled level instead of on the step itself.\nMust cover the load response time, a few sample periods at least");

    batParamInfoLabel = new QLabel(this);
    batParamInfoLabel->setStyleSheet("color: gray;");
    QHBoxLayout *batParamSaveRow = new QHBoxLayout();
    QPushButton *batParamSaveWaveButton = createSmallButton("Save wave", batParamSaveRow);
    batParamSaveWaveButton->setToolTip("Save generated wave to library for later use");
    loadButtons.insert("SaveBatParamWave", batParamSaveWaveButton);
    batParamSaveRow->addWidget(batParamInfoLabel, 1);
    batParamAddRegionButton = createSmallButton("Add Region", batParamSaveRow);
    batParamRemoveRegionButton = createSmallButton("Remove Region", batParamSaveRow);
    batParamClearRegionButton = createSmallButton("Clear", batParamSaveRow);
    batParamLayout->addLayout(batParamSaveRow);
    connect(batParamSaveWaveButton, &QPushButton::clicked, this, &EnergyControlWnd::onLoadWaveSave);
    connect(batParamAddRegionButton, &QPushButton::clicked, this, &EnergyControlWnd::onBatParamAddRegion);
    connect(batParamRemoveRegionButton, &QPushButton::clicked, this, &EnergyControlWnd::onBatParamRemoveRegion);
    connect(batParamClearRegionButton, &QPushButton::clicked, this, &EnergyControlWnd::onBatParamClearRegions);

    batParamTable = new QTableWidget(0, 8, this);
    QStringList batParamRegionHeader;
    batParamRegionHeader << "SoC hi [%]" << "SoC lo [%]" << "Acc [%]" << "Amp [mA]"
                         << "Pause [ms]" << "R thr [mV]" << "R win [s]" << "R filt [ms]";
    batParamTable->setHorizontalHeaderLabels(batParamRegionHeader);
    batParamTable->horizontalHeader()->setMinimumSectionSize(40);
    batParamTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    batParamTable->horizontalHeader()->setStretchLastSection(true);
    batParamTable->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    batParamTable->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    batParamTable->verticalHeader()->setDefaultSectionSize(22);
    batParamTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    batParamTable->setMinimumHeight(140);
    batParamTable->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    batParamTable->setToolTip("Extraction regions over the state of charge. Each row is a SoC range with its own accuracy, amplitude, pause and relaxation.\nThe region matching the current state of charge is used for the next pulse.\nColumns: SoC high %, SoC low %, accuracy %, amplitude mA, pause ms, relax threshold mV, relax window s, relax filter ms.");
    batParamLayout->addWidget(batParamTable, 1);

    batParamRegionsInit();

    batParamWidget->setVisible(false);
    loadTopLayout->addWidget(batParamWidget);

    connect(loadEntryEdits["Battery Capacity"], &QLineEdit::textChanged, this, &EnergyControlWnd::onBatParamChanged);
    connect(loadEntryEdits["Marker Guard"], &QLineEdit::textChanged, this, &EnergyControlWnd::onBatParamChanged);
    connect(batParamTable, &QTableWidget::cellChanged, this, &EnergyControlWnd::onBatParamChanged);
    connect(batParamRelaxCombo, SIGNAL(currentIndexChanged(int)), this, SLOT(onBatParamChanged()));

    refreshCustomWaveLibraryCombo();
    refreshBatParamLibraryCombo();
    updateStdWaveInfo();
    updateCustomWaveInfo();
    updateBatParamInfo();

    /*IThis should always be visible*/
    loadTopLayout->addLayout(createButtonRow("Set", "Set", loadButtons));
    // Start/Stop row: "Clear wave" on the left (sends "device wave clear"), Start/Stop on the right
    QHBoxLayout *startStopRow = createButtonRow("StartStop", "Start", loadButtons);
    QPushButton *clearWaveButton = new QPushButton("Clear wave", this);
    clearWaveButton->setObjectName("ClearWaveButton");
    clearWaveButton->setFixedSize(BUTTON_WIDTH, BUTTON_HEIGHT);
    clearWaveButton->setToolTip("Remove wave loaded on device");
    loadButtons.insert("ClearWave", clearWaveButton);
    startStopRow->insertWidget(0, clearWaveButton);
    loadTopLayout->addLayout(startStopRow);
    connect(clearWaveButton, &QPushButton::clicked, this, &EnergyControlWnd::onLoadWaveClear);



    connect(loadButtons["Set"], &QPushButton::clicked, this, &EnergyControlWnd::onLoadSet);
    connect(loadButtons["StartStop"], &QPushButton::clicked, this, &EnergyControlWnd::onLoadStartStop);

    dischargeTimer = new QTimer(this);
    dischargeTimer->setInterval(1000);
    connect(dischargeTimer, &QTimer::timeout, this, &EnergyControlWnd::onDischargeTimerTimeout);

    // Bottom layout (status information)
    QVBoxLayout *loadStatusLayout = new QVBoxLayout();
    loadStatusLayout->addLayout(createSectionHeader("Status"));

    // Create a horizontal layout inside the status section
    QHBoxLayout *statusRowLayout = new QHBoxLayout();

    // ----- Left side (start/stop times) -----
    QVBoxLayout *leftTimesLayout = new QVBoxLayout();
    leftTimesLayout->addLayout(createTimeEntryRow("Discharge Start Time", loadTimeEdits, false, true));
    leftTimesLayout->addLayout(createTimeEntryRow("Discharge Stop Time", loadTimeEdits, false, true));

    // Add left times layout to horizontal row
    statusRowLayout->addLayout(leftTimesLayout);

    // ----- Right side (duration) -----
    QVBoxLayout *rightDurationLayout = new QVBoxLayout();
    rightDurationLayout->addLayout(createTimeEntryRow("Discharge Duration", loadTimeEdits, false, true));

    // Add right layout to horizontal row
    statusRowLayout->addLayout(rightDurationLayout);

    // Add the assembled row into the main load status layout
    loadStatusLayout->addLayout(statusRowLayout);

    // Assemble both into the main load layout
    loadLayout->addLayout(loadTopLayout);
    loadLayout->addLayout(loadStatusLayout);


    loadTab->setLayout(loadLayout);
    {
        QScrollArea* loadScroll = new QScrollArea(this);
        loadScroll->setWidgetResizable(true);
        loadScroll->setWidget(loadTab);
        tabWidget->addTab(loadScroll, "Load");
    }

    // -------- Charger Tab --------
    chargerTab = new QWidget(this);
    QVBoxLayout *chargerLayout = new QVBoxLayout(chargerTab);

    // Top layout (configurable entries and controls)
    QVBoxLayout *chargerTopLayout = new QVBoxLayout();

    chargerTopLayout->addLayout(createSectionHeader("Charger Info"));

    chargerTopLayout->addLayout(createEntryRow("Charger FW Version", "", chargerInfoEdits));
    chargerTopLayout->addLayout(createEntryRow("Charger Serial Number", "", chargerInfoEdits));
    chargerTopLayout->addLayout(createEntryRow("Max Charging Current", "mA", chargerInfoEdits));

    chargerInfoEdits["Charger FW Version"]->setReadOnly(true);
    chargerInfoEdits["Charger Serial Number"]->setReadOnly(true);
    chargerInfoEdits["Max Charging Current"]->setReadOnly(true);

    QString infoStyle = "background-color: rgb(245,245,245);";

    chargerInfoEdits["Charger FW Version"]->setStyleSheet(infoStyle);
    chargerInfoEdits["Charger Serial Number"]->setStyleSheet(infoStyle);
    chargerInfoEdits["Max Charging Current"]->setStyleSheet(infoStyle);



    chargerTopLayout->addLayout(createSectionHeader("Parameters"));
    chargerTopLayout->addLayout(createEntryRow("Current", "mA", chargerEntryEdits));
    chargerTopLayout->addLayout(createEntryRow("Term Voltage", "V", chargerEntryEdits));
    QHBoxLayout *termCurrentRow = new QHBoxLayout();
    QLabel *termCurrentLabel = new QLabel("Term Current", this);
    termCurrentLabel->setObjectName("Term CurrentLabel");
    termCurrentLabel->setFixedSize(ENTRY_LABEL_WIDTH, ENTRY_ROW_HEIGHT);
    chargerTermCurrentCombo = new QComboBox(this);
    chargerTermCurrentCombo->setObjectName("Term CurrentComboBox");
    chargerTermCurrentCombo->setFixedSize(ENTRY_EDIT_WIDTH + ENTRY_UNIT_WIDTH, ENTRY_ROW_HEIGHT);
    chargerTermCurrentCombo->addItem("Disabled", 0);
    chargerTermCurrentCombo->addItem("5 %", 5);
    chargerTermCurrentCombo->addItem("10 %", 10);
    chargerTermCurrentCombo->addItem("20 %", 20);
    termCurrentRow->addWidget(termCurrentLabel);
    termCurrentRow->addWidget(chargerTermCurrentCombo);
    termCurrentRow->addSpacerItem(new QSpacerItem(0, 0, QSizePolicy::Expanding, QSizePolicy::Minimum));
    chargerTopLayout->addLayout(termCurrentRow);
    chargerTopLayout->addSpacerItem(new QSpacerItem(0, 0, QSizePolicy::Minimum, QSizePolicy::Expanding));
    chargerTopLayout->addLayout(createButtonRow("Set", "Set", chargerButtons));
    chargerTopLayout->addLayout(createButtonRow("StartStop", "Start", chargerButtons));

    chargeTimer = new QTimer(this);
    chargeTimer->setInterval(1000);
    connect(chargeTimer, &QTimer::timeout, this, &EnergyControlWnd::onChargingTimerTimeout);

    connect(chargerEntryEdits["Current"], &QLineEdit::textChanged, this, &EnergyControlWnd::onChargerEntryChanged);
    connect(chargerEntryEdits["Term Voltage"], &QLineEdit::textChanged, this, &EnergyControlWnd::onChargerEntryChanged);
    chargerTermCurrentChanged = false;
    connect(chargerTermCurrentCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int){ chargerTermCurrentChanged = true; });

    // Initialize all entries as "not changed"
    chargerEntryChanged["Current"] = false;
    chargerEntryChanged["Term Voltage"] = false;

    connect(chargerButtons["Set"], &QPushButton::clicked, this, &EnergyControlWnd::onChargingConfigSet);
    connect(chargerButtons["StartStop"], &QPushButton::clicked, this, &EnergyControlWnd::onChargingStartStop);

    // Bottom layout (status information)
    QVBoxLayout *chargerStatusLayout = new QVBoxLayout();
    chargerStatusLayout->addLayout(createSectionHeader("Status"));

    // Create a horizontal layout inside the charger status section
    QHBoxLayout *chargerStatusRowLayout = new QHBoxLayout();

    // ----- Left side (start/stop times) -----
    QVBoxLayout *chargerLeftTimesLayout = new QVBoxLayout();
    chargerLeftTimesLayout->addLayout(createTimeEntryRow("Charging Start Time", chargerTimeEdits, false, true));
    chargerLeftTimesLayout->addLayout(createTimeEntryRow("Charging Stop Time", chargerTimeEdits, false, true));

    // Add left times layout to horizontal row
    chargerStatusRowLayout->addLayout(chargerLeftTimesLayout);

    // ----- Right side (duration) -----
    QVBoxLayout *chargerRightDurationLayout = new QVBoxLayout();
    chargerRightDurationLayout->addLayout(createTimeEntryRow("Charging Duration", chargerTimeEdits, false, true));

    // Add right layout to horizontal row
    chargerStatusRowLayout->addLayout(chargerRightDurationLayout);

    // Add the assembled row into the main charger status layout
    chargerStatusLayout->addLayout(chargerStatusRowLayout);

    // Assemble both into the main charger layout
    chargerLayout->addLayout(chargerTopLayout);
    chargerLayout->addLayout(chargerStatusLayout);

    chargerTab->setLayout(chargerLayout);
    {
        QScrollArea* chargerScroll = new QScrollArea(this);
        chargerScroll->setWidgetResizable(true);
        chargerScroll->setWidget(chargerTab);
        tabWidget->addTab(chargerScroll, "Charger");
    }

    // -------- Charge/Discharge Tab --------
    chdischTab = new QWidget(this);
    QVBoxLayout *chdischLayout = new QVBoxLayout(chdischTab);


    // === Top layout (parameters + radio group) ===
    QVBoxLayout *chdischTopLayout = new QVBoxLayout();

    // --- Horizontal layout: left (entries) + right (radio group) ---
    QHBoxLayout *paramAndRadioRowLayout = new QHBoxLayout();

    // --- Left side: parameter entries ---
    QVBoxLayout *paramLeftLayout = new QVBoxLayout();
    paramLeftLayout->addLayout(createSectionHeader("Parameters"));

    QStringList dischargeProfiles = {"Static", "From Library"};
    paramLeftLayout->addLayout(createDropBoxEntry("Discharge Profile", dischargeProfiles, chdischComboBoxEdits));
    connect(chdischComboBoxEdits["Discharge Profile"], &QComboBox::currentTextChanged, this, &EnergyControlWnd::onChDschProfileChanged);

    chdischStaticProfileWidget = new QWidget(this);
    QVBoxLayout *chdischStaticProfileLayout = new QVBoxLayout(chdischStaticProfileWidget);
    chdischStaticProfileLayout->setContentsMargins(0, 0, 0, 0);
    chdischStaticProfileLayout->addLayout(createEntryRow("Discharge Current", "mA", chdischEntryEdits));
    paramLeftLayout->addWidget(chdischStaticProfileWidget);

    chdischLibraryProfileWidget = new QWidget(this);
    QVBoxLayout *chdischLibraryProfileLayout = new QVBoxLayout(chdischLibraryProfileWidget);
    chdischLibraryProfileLayout->setContentsMargins(0, 0, 0, 0);
    chdischLibraryProfileLayout->addLayout(createDropBoxEntry("Discharge Wave", QStringList(), chdischComboBoxEdits));
    chdischComboBoxEdits["Discharge Wave"]->view()->setMinimumWidth(2 * (ENTRY_EDIT_WIDTH + ENTRY_UNIT_WIDTH));
    connect(chdischComboBoxEdits["Discharge Wave"], &QComboBox::currentTextChanged, chdischComboBoxEdits["Discharge Wave"], &QComboBox::setToolTip);
    chdischLibraryProfileWidget->setVisible(false);
    paramLeftLayout->addWidget(chdischLibraryProfileWidget);
    chdischRefreshLibraryCombo();

    paramLeftLayout->addLayout(createTimeEntryRow("Discharge Relax Time", chdischTimeEdits));
    paramLeftLayout->addLayout(createEntryRow("Charge Current", "mA", chdischEntryEdits));
    paramLeftLayout->addLayout(createTimeEntryRow("Charge Relax Time", chdischTimeEdits));
    paramLeftLayout->addLayout(createEntryRow("Cycles", "", chdischEntryEdits));
    chdischEntryEdits["Cycles"]->setText("1");

    // --- Right side: radio buttons ("Start with") ---
    QVBoxLayout *paramRightLayout = new QVBoxLayout();
    paramRightLayout->addLayout(createSectionHeader("Energy Control"));
    QStringList radioNames = {"Discharge", "Charge"};
    paramRightLayout->addLayout(createRadioButtonRow("Start with", 2, radioNames, chdischDirectionGroups));
    paramRightLayout->addLayout(createCheckButtonRow("Init Step", chdischCheckBox));
    chdischCheckBox["Init Step"]->setToolTip("Optional uncounted initialization step that drives the battery to the start of the chosen direction (full for Charge, under-voltage for Discharge) before the counted cycles begin");
    paramRightLayout->addLayout(createCheckButtonRow("Write To File", chdischCheckBox));
    paramRightLayout->addLayout(createCheckButtonRow("Charge Markers", chdischCheckBox));
    chdischCheckBox["Charge Markers"]->setToolTip("Place Charge Start / Charge End markers and report the mAh charged into the battery between them");
    paramRightLayout->addStretch();

    connect(chdischCheckBox["Charge Markers"], &QCheckBox::toggled,
            this, &EnergyControlWnd::sigChargeMarkersEnabled);

    connect(chdischDirectionGroups["Start with"], QOverload<QAbstractButton *>::of(&QButtonGroup::buttonClicked),
            this, &EnergyControlWnd::onChdischDirectionChanged);
    connect(chdischCheckBox["Write To File"], &QCheckBox::toggled,
            this, &EnergyControlWnd::onChDschWriteToFileToogled);
    connect(chdischCheckBox["Init Step"], &QCheckBox::toggled,
            this, &EnergyControlWnd::onChdischInitToggled);

    // --- Combine left + right ---
    paramAndRadioRowLayout->addLayout(paramLeftLayout);
    paramAndRadioRowLayout->addLayout(paramRightLayout);
    paramAndRadioRowLayout->addStretch();

    // --- Add combined row to top layout ---
    chdischTopLayout->addLayout(paramAndRadioRowLayout);

    // --- Add buttons below ---
    chdischTopLayout->addLayout(createButtonRow("StartStop", "Start", chdischButtons));


    connect(chdischButtons["Set"], &QPushButton::clicked, this, &EnergyControlWnd::onChDschConfigSet);
    connect(chdischButtons["StartStop"], &QPushButton::clicked, this, &EnergyControlWnd::onChDschStartStop);


    // Bottom layout (status)
    QVBoxLayout *chdischStatusLayout = new QVBoxLayout();
    chdischStatusLayout->addLayout(createSectionHeader("Status"));

    // Create a horizontal layout inside the status section
    QHBoxLayout *chdischStatusRowLayout = new QHBoxLayout();

    // ----- Left side (start/stop times) -----
    QVBoxLayout *chdischLeftTimesLayout = new QVBoxLayout();
    chdischLeftTimesLayout->addLayout(createTimeEntryRow("Charge Start Time", chdischTimeEdits, false, true));
    chdischLeftTimesLayout->addLayout(createTimeEntryRow("Charge Stop Time", chdischTimeEdits, false, true));
    chdischLeftTimesLayout->addLayout(createTimeEntryRow("Discharge Start Time", chdischTimeEdits, false, true));
    chdischLeftTimesLayout->addLayout(createTimeEntryRow("Discharge Stop Time", chdischTimeEdits, false, true));

    // ----- Right side (duration and relax timeouts) -----
    QVBoxLayout *chdischRightDurationLayout = new QVBoxLayout();
    chdischRightDurationLayout->addLayout(createTimeEntryRow("Charge Duration", chdischTimeEdits, false, true));
    chdischRightDurationLayout->addLayout(createTimeEntryRow("Charge Relax Timeout", chdischTimeEdits, false, true));
    chdischRightDurationLayout->addLayout(createTimeEntryRow("Discharge Duration", chdischTimeEdits, false, true));
    chdischRightDurationLayout->addLayout(createTimeEntryRow("Discharge Relax Timeout", chdischTimeEdits, false, true));
    chdischRightDurationLayout->addStretch(); // Keep everything aligned to top

    // Assemble horizontal layout
    chdischStatusRowLayout->addLayout(chdischLeftTimesLayout);
    chdischStatusRowLayout->addLayout(chdischRightDurationLayout);

    // Add to main Charge/Discharge status layout
    chdischStatusLayout->addLayout(chdischStatusRowLayout);
    chdischStatusLayout->addLayout(createCycleDirectionStatusRow());
    QStringList checkBoxesName = {"1", "2", "3", "4"};
    chdischStatusLayout->addLayout(createCheckBoxesRow(4, checkBoxesName, chdischWriteToFileCheckBox));


    QHBoxLayout *nextButtonLayout = new QHBoxLayout(chdischTab);
    nextButtonLayout->addLayout(createButtonRow("NextStep", "Next", chdischButtons));
    chdischStatusLayout->addLayout(nextButtonLayout);

    chdischStatusLayout->addWidget(createCycleTableWidget());
    chdischLoadProgramFromSettings();

    chdischButtons["NextStep"]->setEnabled(false);
    connect(chdischButtons["NextStep"], &QPushButton::clicked, this, &EnergyControlWnd::onChDschNextStep);

    // Assemble both into main layout
    chdischLayout->addLayout(chdischTopLayout);
    chdischLayout->addLayout(chdischStatusLayout);

    chdischChargeTimer = new QTimer(this);
    chdischChargeTimer->setInterval(1000);
    connect(chdischChargeTimer, &QTimer::timeout, this, &EnergyControlWnd::onChDschChargingTimerTimeout);
    chdischDischargeTimer = new QTimer(this);
    chdischDischargeTimer->setInterval(1000);
    connect(chdischDischargeTimer, &QTimer::timeout, this, &EnergyControlWnd::onChDschDischargeTimerTimeout);


    chdischTab->setLayout(chdischLayout);
    {
        QScrollArea* chdischScroll = new QScrollArea(this);
        chdischScroll->setWidgetResizable(true);
        chdischScroll->setWidget(chdischTab);
        tabWidget->addTab(chdischScroll, "Charge/Discharge");
    }

    // Add tab widget to layout
    mainLayout->addWidget(tabWidget);

    // ----- Status Section Layout -----
    QVBoxLayout *statusSectionLayout = new QVBoxLayout();

    // ===== 1. Protections Section =====
    statusSectionLayout->addLayout(createSectionHeader("Protections"));
    QHBoxLayout *protectionRowLayout = new QHBoxLayout();
    protectionRowLayout->addLayout(createIndicationStatusRow("UnderVoltage", "Under Voltage", statusIndicators));
    protectionRowLayout->addLayout(createIndicationStatusRow("OverVoltage", "Over Voltage", statusIndicators));
    protectionRowLayout->addLayout(createIndicationStatusRow("OverCurrent", "Over Current", statusIndicators));
    statusSectionLayout->addLayout(protectionRowLayout);

    // Reset Protections Button
    statusSectionLayout->addLayout(createButtonRow("ResetProtection", "Reset", protectionButtons));
    connect(protectionButtons["ResetProtection"], &QPushButton::clicked, this, &EnergyControlWnd::onResetProtection);

    // ===== 2. Controls Section =====
    statusSectionLayout->addLayout(createSectionHeader("Controls"));
    QHBoxLayout *controlRowLayout = new QHBoxLayout();
    controlRowLayout->addLayout(createControlRow("LoadDisable", "Load", statusControlButtons));
    controlRowLayout->addLayout(createControlRow("PPathDisable", "PPath", statusControlButtons));
    controlRowLayout->addLayout(createControlRow("BatteryDisable", "Battery", statusControlButtons));
    statusSectionLayout->addLayout(controlRowLayout);

    connect(statusControlButtons["LoadDisable"], &QPushButton::clicked, this, &EnergyControlWnd::onLoadStatusChanged);
    connect(statusControlButtons["PPathDisable"], &QPushButton::clicked, this, &EnergyControlWnd::onPPathStatusChanged);
    connect(statusControlButtons["BatteryDisable"], &QPushButton::clicked, this, &EnergyControlWnd::onBatteryStatusChanged);

    // ===== 3. Charging Info Section (split into two horizontal panels) =====
    QHBoxLayout *chargingInfoLayout = new QHBoxLayout();

    // --- Left: Configuration Status ---
    QVBoxLayout *configStatusLayout = new QVBoxLayout();
    configStatusLayout->addLayout(createSectionHeader("Configuration Status"));
    configurationStatus = new QLabel("Configuration: Configured", this);
    configurationStatus->setMinimumHeight(ENTRY_ROW_HEIGHT);
    configStatusLayout->addWidget(configurationStatus);
    configStatusLayout->addSpacerItem(new QSpacerItem(0, 0, QSizePolicy::Minimum, QSizePolicy::Expanding));
    chargingInfoLayout->addLayout(configStatusLayout);

    // --- Right: Charging Status ---
    QVBoxLayout *chargingStatusLayout = new QVBoxLayout();
    chargingStatusLayout->addLayout(createSectionHeader("Charging Status"));
    chargingStatus = new QLabel("Charging state: Idle", this);
    chargingStatus->setMinimumHeight(ENTRY_ROW_HEIGHT);
    chargingStatusLayout->addWidget(chargingStatus);
    chargingStatusLayout->addSpacerItem(new QSpacerItem(0, 0, QSizePolicy::Minimum, QSizePolicy::Expanding));
    chargingInfoLayout->addLayout(chargingStatusLayout);

    // Add to status section
    statusSectionLayout->addLayout(chargingInfoLayout);

    // ===== Set Initial States =====
    setConfigurationState(Configured);
    setChargingState(Unknown1);

    // ----- Add status section to main layout -----
    mainLayout->addLayout(statusSectionLayout);

    /* The tab/scroll area takes all extra vertical space; the status section
       (Protections / Controls / Configuration / Charging status) stays pinned
       just below it and moves with the bottom edge on resize. */
    mainLayout->setStretchFactor(tabWidget, 1);

    chargerConnected = false;
    chargerConnectionStatusSet(false);

    /* Keep the window resizable and never larger than the screen. Tab contents
       live in scroll areas, so controls remain reachable at any window size. */
    setMinimumSize(420, 320);
    QSize hint = sizeHint();
    QSize avail(1000, 700);
    QScreen* scr = QGuiApplication::primaryScreen();
    if(scr) avail = scr->availableSize();
    int w = qMin(hint.width(),  (int)(avail.width()  * 0.9));
    int h = qMin(hint.height(), (int)(avail.height() * 0.9));
    resize(w, h);
}

Mode EnergyControlWnd::getMode()
{
    return mode;
}

void EnergyControlWnd::chargerConnectionStatusSet(bool connected)
{
    chargerConnected = connected;

    int chargerTabIndex = tabWidget->indexOf(chargerTab);
    int chdischTabIndex = tabWidget->indexOf(chdischTab);

    tabWidget->setTabEnabled(chargerTabIndex, connected);
    tabWidget->setTabEnabled(chdischTabIndex, connected);

    tabWidget->tabBar()->setTabTextColor(chargerTabIndex,
                                         connected ? Qt::black : Qt::gray);

    tabWidget->tabBar()->setTabTextColor(chdischTabIndex,
                                         connected ? Qt::black : Qt::gray);

    if(!connected)
    {
        if(chargingStartStopStatus)
        {
            emit sigChargingCurrentStatusChanged(false);
        }

        if(chdischStartStopStatus)
        {
            chdischStartStatusSet(false, ChDschUnknown);
        }
    }
}



QHBoxLayout* EnergyControlWnd::createEntryRow(const QString& entryName,
                                              const QString& unit,
                                              QMap<QString, QLineEdit*>& entryMap)
{
    QHBoxLayout *rowLayout = new QHBoxLayout();

    QLabel *label = new QLabel(entryName, this);
    label->setObjectName(entryName + "Label");
    label->setFixedSize(ENTRY_LABEL_WIDTH, ENTRY_ROW_HEIGHT);

    QLineEdit *valueEdit = new QLineEdit(this);
    valueEdit->setObjectName(entryName + "Value");
    valueEdit->setFixedSize(ENTRY_EDIT_WIDTH, ENTRY_ROW_HEIGHT);

    QString unitText = unit.isEmpty() ? "" : "[" + unit + "]";
    QLabel *unitLabel = new QLabel(unitText, this);
    unitLabel->setObjectName(entryName + "Unit");
    unitLabel->setFixedSize(ENTRY_UNIT_WIDTH, ENTRY_ROW_HEIGHT);

    // Register in provided map
    entryMap.insert(entryName, valueEdit);

    rowLayout->addWidget(label);
    rowLayout->addWidget(valueEdit);
    rowLayout->addWidget(unitLabel);
    rowLayout->addStretch();

    return rowLayout;
}
QHBoxLayout* EnergyControlWnd::createCheckButtonRow(const QString& entryName,
                                                    QMap<QString, QCheckBox*>& checkBoxMap)
{
    QHBoxLayout *rowLayout = new QHBoxLayout();

    QLabel *label = new QLabel(entryName, this);
    label->setObjectName(entryName + "Label");
    label->setFixedSize(ENTRY_LABEL_WIDTH, ENTRY_ROW_HEIGHT);

    QCheckBox *checkBox = new QCheckBox(this);
    checkBox->setObjectName(entryName + "CheckBox");
    checkBox->setFixedSize(ENTRY_EDIT_WIDTH, ENTRY_ROW_HEIGHT); // Same width as QLineEdit for layout consistency

    // Register in provided map
    checkBoxMap.insert(entryName, checkBox);

    rowLayout->addWidget(label);
    rowLayout->addWidget(checkBox);
    rowLayout->addStretch();

    return rowLayout;
}

QHBoxLayout* EnergyControlWnd::createCheckBoxesRow(int count, const QStringList& checkBoxNames, QMap<QString, QCheckBox*>& checkBoxMap)
{
    QHBoxLayout *layout = new QHBoxLayout();
    layout->setSpacing(0);  // Use manual spacers

    // Total max width
    const int totalTargetWidth = 2 * (ENTRY_LABEL_WIDTH + ENTRY_EDIT_WIDTH + ENTRY_UNIT_WIDTH);
    const int numSpacers = count - 1;
    const int checkboxWidth = totalTargetWidth / (count + numSpacers);
    const int spacerWidth = checkboxWidth;

    for (int i = 0; i < count; ++i) {
        QString key = checkBoxNames[i];

        // Create container widget to center checkbox inside fixed width
        QWidget *container = new QWidget(this);
        container->setFixedWidth(checkboxWidth);
        container->setFixedHeight(ENTRY_ROW_HEIGHT);

        QHBoxLayout *containerLayout = new QHBoxLayout(container);
        containerLayout->setContentsMargins(0, 0, 0, 0);
        containerLayout->setAlignment(Qt::AlignCenter);

        QCheckBox *checkBox = new QCheckBox(container);
        checkBox->setObjectName(key + "CheckBox");
        checkBox->setFixedSize(20, 20);  // fixed checkbox size
        checkBox->setVisible(false);
        checkBox->setEnabled(false);
        checkBox->setCheckState(Qt::Checked);
        containerLayout->addWidget(checkBox);

        checkBoxMap.insert(key, checkBox);
        layout->addWidget(container);

        if (i < count - 1) {
            QSpacerItem *spacer = new QSpacerItem(spacerWidth, 0, QSizePolicy::Fixed, QSizePolicy::Minimum);
            layout->addSpacerItem(spacer);
        }
    }

    layout->addStretch();
    return layout;
}

QHBoxLayout* EnergyControlWnd::createTimeEntryRow(const QString &entryName,
                                                  QMap<QString, QTimeEdit*> &entryMap,
                                                  bool enabled,
                                                  bool readOnly)
{
    QHBoxLayout *rowLayout = new QHBoxLayout();

    QLabel *label = new QLabel(entryName, this);
    label->setObjectName(entryName + "Label");
    label->setFixedSize(ENTRY_LABEL_WIDTH, ENTRY_ROW_HEIGHT);

    QTimeEdit *timeEdit = new QTimeEdit(this);
    timeEdit->setObjectName(entryName + "Time");
    timeEdit->setFixedSize(ENTRY_EDIT_WIDTH, ENTRY_ROW_HEIGHT);
    timeEdit->setDisplayFormat("hh:mm:ss");
    timeEdit->setEnabled(enabled);  // Set enabled/disabled state
    if(readOnly)
    {
        timeEdit->setButtonSymbols(QAbstractSpinBox::NoButtons);
        timeEdit->setStyleSheet("background-color: transparent; border: none;");
    }
    timeEdit->setReadOnly(readOnly);

    // Store in the map
    entryMap.insert(entryName, timeEdit);

    rowLayout->addWidget(label);
    rowLayout->addWidget(timeEdit);
    rowLayout->addSpacerItem(new QSpacerItem(0, 0, QSizePolicy::Expanding, QSizePolicy::Minimum));

    return rowLayout;
}
QHBoxLayout* EnergyControlWnd::createButtonRow(const QString& entryName, const QString& displayName, QMap<QString, QPushButton*>& buttonMap)
{
    QHBoxLayout *layout = new QHBoxLayout();

    QPushButton *button = new QPushButton(displayName, this);
    button->setObjectName(entryName + "Button");
    button->setFixedSize(BUTTON_WIDTH, BUTTON_HEIGHT);

    buttonMap.insert(entryName, button);

    layout->addStretch();
    layout->addWidget(button);

    return layout;
}
QHBoxLayout* EnergyControlWnd::createSectionHeader(const QString &title)
{
    QHBoxLayout *layout = new QHBoxLayout();

    QFrame *leftLine = new QFrame(this);
    leftLine->setFrameShape(QFrame::HLine);
    leftLine->setFrameShadow(QFrame::Sunken);
    leftLine->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);

    QLabel *label = new QLabel(title, this);
    label->setObjectName(title + "HeaderLabel");
    label->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Minimum); // 👈 Makes it minimal
    label->setStyleSheet("font-weight: bold; padding: 0 4px;");

    QFrame *rightLine = new QFrame(this);
    rightLine->setFrameShape(QFrame::HLine);
    rightLine->setFrameShadow(QFrame::Sunken);
    rightLine->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);

    layout->addWidget(leftLine);
    layout->addWidget(label);
    layout->addWidget(rightLine);

    return layout;
}
QHBoxLayout* EnergyControlWnd::createIndicationStatusRow(const QString &entryName,
                                                         const QString &statusText,
                                                         QMap<QString, QLabel*> &statusMap)
{
    QHBoxLayout *layout = new QHBoxLayout();

    const int circleSize = 32; // choose your desired circle diameter

    QLabel *indicatorLabel = new QLabel(this);
    indicatorLabel->setObjectName(entryName + "Indicator");
    indicatorLabel->setFixedSize(circleSize, circleSize);

    // Set to circular shape: radius = size / 2
    indicatorLabel->setStyleSheet(
        "background-color: rgba(128, 128, 128, 180);"
        "border-radius: 16px;"  // half of circleSize
        "border: 1px solid black;" // optional for visibility
    );

    // Align the circle vertically center
    layout->setAlignment(indicatorLabel, Qt::AlignVCenter);

    QLabel *statusLabel = new QLabel(statusText, this);
    statusLabel->setObjectName(entryName + "StatusText");
    statusLabel->setFixedSize(ENTRY_EDIT_WIDTH + ENTRY_UNIT_WIDTH, ENTRY_ROW_HEIGHT);

    layout->addWidget(indicatorLabel);
    layout->addWidget(statusLabel);
    layout->addSpacerItem(new QSpacerItem(0, 0, QSizePolicy::Expanding, QSizePolicy::Minimum));

    statusMap.insert(entryName, indicatorLabel);

    return layout;
}
QHBoxLayout* EnergyControlWnd::createDropBoxEntry(const QString& entryName,
                                                  const QStringList& values,
                                                  QMap<QString, QComboBox*>& comboMap)
{
    QHBoxLayout *rowLayout = new QHBoxLayout();

    QLabel *label = new QLabel(entryName, this);
    label->setObjectName(entryName + "Label");
    label->setFixedSize(ENTRY_LABEL_WIDTH, ENTRY_ROW_HEIGHT);

    QComboBox *comboBox = new QComboBox(this);
    comboBox->setObjectName(entryName + "ComboBox");
    comboBox->addItems(values);
    comboBox->setFixedSize(ENTRY_EDIT_WIDTH + ENTRY_UNIT_WIDTH, ENTRY_ROW_HEIGHT);  // fills both edit+unit space

    comboMap.insert(entryName, comboBox);

    rowLayout->addWidget(label);
    rowLayout->addWidget(comboBox);
    rowLayout->addSpacerItem(new QSpacerItem(0, 0, QSizePolicy::Expanding, QSizePolicy::Minimum));

    return rowLayout;
}

QVBoxLayout *EnergyControlWnd::createQTextEditRow(const QString &entryName, QMap<QString, QTextEdit *> &entryMap)
{
    QVBoxLayout *rowLayout = new QVBoxLayout();

    QLabel *label = new QLabel(entryName, this);
    label->setObjectName(entryName + "Label");
    label->setFixedSize(ENTRY_LABEL_WIDTH + ENTRY_EDIT_WIDTH + ENTRY_UNIT_WIDTH, ENTRY_ROW_HEIGHT); // span full width

    QTextEdit *textEdit = new QTextEdit(this);
    textEdit->setObjectName(entryName + "TextEdit");
    textEdit->setFixedHeight(80);  // Adjust as needed
    entryMap.insert(entryName, textEdit);

    rowLayout->addWidget(label);
    rowLayout->addWidget(textEdit);

    return rowLayout;
}

QHBoxLayout *EnergyControlWnd::createControlRow(const QString &entryName, const QString &labelPrefix, QMap<QString, QPushButton *> &buttonMap)
{
    QHBoxLayout *rowLayout = new QHBoxLayout();

    QPushButton *button = new QPushButton(this);
    button->setObjectName(entryName + "Button");
    button->setCheckable(true);
    button->setFixedSize(INDICATOR_WIDTH, ENTRY_ROW_HEIGHT);
    buttonMap.insert(entryName, button);

    QLabel *stateLabel = new QLabel(labelPrefix + " Enabled", this);
    stateLabel->setObjectName(entryName + "StateLabel");
    stateLabel->setFixedSize(ENTRY_EDIT_WIDTH + ENTRY_UNIT_WIDTH, ENTRY_ROW_HEIGHT);
    statusControlLabels.insert(entryName, stateLabel);

    // Prevent button from toggling itself on click
//    connect(button, &QPushButton::pressed, this, [=]() {
//        // Immediately revert its internal toggle — do not visually change state
//        button->setDown(false);
//    });

    rowLayout->addWidget(button);
    rowLayout->addWidget(stateLabel);
    rowLayout->addSpacerItem(new QSpacerItem(0, 0, QSizePolicy::Expanding, QSizePolicy::Minimum));

    return rowLayout;
}

QVBoxLayout* EnergyControlWnd::createRadioButtonRow(const QString &groupName,
                                                    int count,
                                                    const QStringList &names,
                                                    QMap<QString, QButtonGroup*> &radioGroups)
{
    const int MIN_ROW_WIDTH = ENTRY_LABEL_WIDTH + ENTRY_EDIT_WIDTH + ENTRY_UNIT_WIDTH;

    QVBoxLayout *layout = new QVBoxLayout();

    if (!groupName.isEmpty()) {
        QLabel *label = new QLabel(groupName, this);
        label->setMinimumWidth(MIN_ROW_WIDTH);
        label->setFixedHeight(ENTRY_ROW_HEIGHT);
        layout->addWidget(label);
    }

    QButtonGroup *buttonGroup = new QButtonGroup(this);
    buttonGroup->setExclusive(true);

    for (int i = 0; i < count && i < names.size(); ++i) {
        QRadioButton *radio = new QRadioButton(names[i], this);
        radio->setMinimumWidth(MIN_ROW_WIDTH);
        radio->setFixedHeight(ENTRY_ROW_HEIGHT);
        layout->addWidget(radio);
        buttonGroup->addButton(radio);
    }

    radioGroups[groupName] = buttonGroup;
    return layout;
}

QHBoxLayout* EnergyControlWnd::createCycleDirectionStatusRow()
{
    QHBoxLayout *layout = new QHBoxLayout();
    layout->setSpacing(0);

    // Calculate target width
    const int totalTargetWidth = 2 * (ENTRY_LABEL_WIDTH + ENTRY_EDIT_WIDTH + ENTRY_UNIT_WIDTH);
    const int totalElements = 4 + 3; // 4 labels + 3 arrows
    const int elementMinWidth = totalTargetWidth / totalElements;

    /* Optional, uncounted Init step shown before the counted cycle. */
    chdischInitLabel = new QLabel("Init", this);
    chdischInitLabel->setFixedHeight(ENTRY_ROW_HEIGHT);
    chdischInitLabel->setMinimumWidth(elementMinWidth);
    chdischInitLabel->setAlignment(Qt::AlignCenter);
    chdischInitLabel->setFrameShape(QFrame::StyledPanel);
    layout->addWidget(chdischInitLabel);

    chdischInitArrow = new QLabel("→", this);
    chdischInitArrow->setFixedHeight(ENTRY_ROW_HEIGHT);
    chdischInitArrow->setMinimumWidth(elementMinWidth);
    chdischInitArrow->setAlignment(Qt::AlignCenter);
    layout->addWidget(chdischInitArrow);

    chdischInitLabel->setVisible(false);
    chdischInitArrow->setVisible(false);

    for (int i = 1; i <= 4; ++i) {
        QString labelKey = QString("Step %1").arg(i);
        QLabel *label = new QLabel("?", this);
        label->setFixedHeight(ENTRY_ROW_HEIGHT);
        label->setMinimumWidth(elementMinWidth);
        label->setAlignment(Qt::AlignCenter);
        label->setFrameShape(QFrame::StyledPanel);
        chdischCycleDirectionLabels[labelKey] = label;
        layout->addWidget(label);

        if (i != 4) {
            QLabel *arrow = new QLabel("→", this);
            arrow->setFixedHeight(ENTRY_ROW_HEIGHT);
            arrow->setMinimumWidth(elementMinWidth);
            arrow->setAlignment(Qt::AlignCenter);
            layout->addWidget(arrow);
        }
    }

    layout->addStretch(); // Optional: push content to left
    return layout;
}


void EnergyControlWnd::setTabControlsEnabled(QWidget *tab, bool enabled)
{
    // Recursively find all child widgets
    const QList<QWidget*> children = tab->findChildren<QWidget*>();
    for (QWidget *child : children) {
        child->setEnabled(enabled);
    }
}

void EnergyControlWnd::setTabColor(QTabWidget *tabWidget, QWidget *tab, bool enabled)
{
    int tabIndex = tabWidget->indexOf(tab);
    if (tabIndex == -1)
        return; // Tab not found, do nothing

    QTabBar *tabBar = tabWidget->tabBar();

    if (enabled) {
        tabBar->setTabTextColor(tabIndex, QColor(Qt::blue)); // Set to blue or any color
    } else {
        tabBar->setTabTextColor(tabIndex, tabWidget->palette().color(QPalette::WindowText)); // Reset to default
    }
}

void EnergyControlWnd::chDischStartDischargeRelaxTimeout()
{
    // Read initial time from the "Discharge Relax Time" entry
    if (!chdischTimeEdits.contains("Discharge Relax Time") || !chdischTimeEdits.contains("Discharge Relax Timeout"))
        return;

    // Create timer if not created
    if (!chdischDischargeRelaxTimer) {
        chdischDischargeRelaxTimer = new QTimer(this);
        chdischDischargeRelaxTimer->setInterval(1000); // 1 second
        connect(chdischDischargeRelaxTimer, &QTimer::timeout, this, &EnergyControlWnd::onChDschDischargeRelaxTick);
    }

    if(chdischUseCycleTable && chdischProgramRowIndex < chdischProgram.size())
        chdischDischargeRelaxRemaining = QTime::fromString(chdischProgram[chdischProgramRowIndex].dischargeRelax, "hh:mm:ss");
    else
        chdischDischargeRelaxRemaining = chdischTimeEdits["Discharge Relax Time"]->time();
    chdischTimeEdits["Discharge Relax Timeout"]->setTime(chdischDischargeRelaxRemaining);

    chdischDischargeRelaxTimer->start();
}

void EnergyControlWnd::chDischStartChargeRelaxTimeout()
{
    // Read initial time from the "Charge Relax Time" entry
    if (!chdischTimeEdits.contains("Charge Relax Time") || !chdischTimeEdits.contains("Charge Relax Timeout"))
        return;

    // Create timer if not created
    if (!chdischChargeRelaxTimer) {
        chdischChargeRelaxTimer = new QTimer(this);
        chdischChargeRelaxTimer->setInterval(1000); // 1 second
        connect(chdischChargeRelaxTimer, &QTimer::timeout, this, &EnergyControlWnd::onChDschChargeRelaxTick);
    }

    if(chdischUseCycleTable && chdischProgramRowIndex < chdischProgram.size())
        chdischChargeRelaxRemaining = QTime::fromString(chdischProgram[chdischProgramRowIndex].chargeRelax, "hh:mm:ss");
    else
        chdischChargeRelaxRemaining = chdischTimeEdits["Charge Relax Time"]->time();
    chdischTimeEdits["Charge Relax Timeout"]->setTime(chdischChargeRelaxRemaining);

    chdischChargeRelaxTimer->start();
}

void EnergyControlWnd::chdischResetCycles()
{
    chdischCurrentStepIndex = 0;
    chdischCycleSteps[0].status= StepUnknown;
    chdischCycleSteps[1].status= StepUnknown;
    chdischCycleSteps[2].status= StepUnknown;
    chdischCycleSteps[3].status= StepUnknown;
    chdischCycleStartStep = chdischCycleSteps[0];
    chdischCycleStartStep.state = chdischInitState;
    chdischInitActive = false;
    chdischUpdateInitLabel(StepUnknown);
}

void EnergyControlWnd::assignCycleStatusRowDirection(const ChDschCycleStep steps[4])
{
    for (int i = 1; i <= 4; ++i) {
        QString labelKey = QString("Step %1").arg(i);
        if (!chdischCycleDirectionLabels.contains(labelKey))
            continue;

        QLabel *label = chdischCycleDirectionLabels[labelKey];
        ChDschState state = steps[i - 1].state;

        QString text;
        switch (state) {
            case ChDschDischarge:       text = "Discharge"; break;
            case ChDschCharge:          text = "Charge"; break;
            case ChDschDischargeRelax:  text = "DRelax"; break;
            case ChDschChargeRelax:     text = "CRelax"; break;
            default:                    text = "?"; break;
        }

        label->setText(text);

        QPalette palette = label->palette();
        palette.setColor(QPalette::WindowText, Qt::black);
        palette.setColor(QPalette::Window, QColor(192, 192, 192)); // light gray
        label->setAutoFillBackground(true);
        label->setPalette(palette);
    }
}

void EnergyControlWnd::chdischCycleStepDone(ChDschState step)
{
    int stepIndex = chdischStateToIndex(step);
    if (stepIndex == -1)
        return;

    QString labelKey = QString("Step %1").arg(stepIndex);
    if (!chdischCycleDirectionLabels.contains(labelKey))
        return;

    QLabel *label = chdischCycleDirectionLabels[labelKey];

    QPalette palette = label->palette();
    palette.setColor(QPalette::Window, QColor(0, 160, 0));  // Green
    palette.setColor(QPalette::WindowText, Qt::white);      // White text
    label->setAutoFillBackground(true);
    label->setPalette(palette);
}

int EnergyControlWnd::chdischStateToIndex(ChDschState state)
{
    for (int i = 0; i < 4; ++i) {
        if (chdischCycleSteps[i].state == state)
            return i + 1; // "Step 1" to "Step 4"
    }
    return -1;
}

void EnergyControlWnd::chdischCycleStepOngoing(ChDschState step)
{
    int stepIndex = chdischStateToIndex(step);
    if (stepIndex == -1)
        return;

    QString labelKey = QString("Step %1").arg(stepIndex);
    if (!chdischCycleDirectionLabels.contains(labelKey))
        return;

    QLabel *label = chdischCycleDirectionLabels[labelKey];

    QPalette palette = label->palette();
    palette.setColor(QPalette::Window, QColor(255, 215, 0));  // Yellow background (Gold)
    palette.setColor(QPalette::WindowText, Qt::black);        // Black text
    label->setAutoFillBackground(true);
    label->setPalette(palette);
}

void EnergyControlWnd::chdischUpdateCycleStatusSteps(const ChDschCycleStep steps[])
{
    for (int i = 0; i < 4; ++i) {
        chdischCycleSteps[i] = steps[i];

        switch (steps[i].status) {
            case StepDone:
                chdischCycleStepDone(steps[i].state);
                break;
            case StepOngoing:
                chdischCycleStepOngoing(steps[i].state);
                break;
            case StepUnknown:
            default:
                // reset to default gray background and black text
                int stepIndex = chdischStateToIndex(steps[i].state);
                if (stepIndex == -1) continue;

                {
                    QString labelKey = QString("Step %1").arg(stepIndex);
                    if (!chdischCycleDirectionLabels.contains(labelKey)) continue;

                    QLabel *label = chdischCycleDirectionLabels[labelKey];
                    QPalette palette = label->palette();
                    palette.setColor(QPalette::Window, QColor(192, 192, 192));  // Gray
                    palette.setColor(QPalette::WindowText, Qt::black);         // Black
                    label->setAutoFillBackground(true);
                    label->setPalette(palette);
                }
                break;
        }
    }
}

void EnergyControlWnd::chdischUpdateInitLabel(StepStatus status)
{
    if(chdischInitLabel == nullptr) return;

    QColor bg(192, 192, 192);
    QColor fg(Qt::black);

    switch(status)
    {
    case StepOngoing: bg = QColor(255, 215, 0); fg = Qt::black; break;
    case StepDone:    bg = QColor(0, 160, 0);   fg = Qt::white; break;
    case StepUnknown:
    default:          bg = QColor(192, 192, 192); fg = Qt::black; break;
    }

    QPalette palette = chdischInitLabel->palette();
    palette.setColor(QPalette::Window, bg);
    palette.setColor(QPalette::WindowText, fg);
    chdischInitLabel->setAutoFillBackground(true);
    chdischInitLabel->setPalette(palette);
}

bool EnergyControlWnd::chdischDoneCurrentStep()
{
    if(chdischCurrentStepIndex >= 4) return false;
    QTime now = QTime::currentTime();
    if(chdischCycleSteps[chdischCurrentStepIndex].state == ChDschCharge)
    {
        chdischChargeTimer->stop();
        chdischTimeEdits["Charge Stop Time"]->setEnabled(true);
        chdischTimeEdits["Charge Stop Time"]->setTime(now);
        emit sigChargingCurrentStatusChanged(false);
        emit sigChDschTimingInfo(QString("Cycle %1 charge: start %2 stop %3 duration %4")
                .arg(chdischGlobalCycleNo)
                .arg(chdischTimeEdits["Charge Start Time"]->time().toString("hh:mm:ss"))
                .arg(now.toString("hh:mm:ss"))
                .arg(chdischTimeEdits["Charge Duration"]->time().toString("hh:mm:ss")));
    }
    if(chdischCycleSteps[chdischCurrentStepIndex].state == ChDschDischarge)
    {
        chdischDischargeTimer->stop();
        chdischTimeEdits["Discharge Stop Time"]->setEnabled(true);
        chdischTimeEdits["Discharge Stop Time"]->setTime(now);
        chdischDischargeStop();
        emit sigChDschDischargeActive(false);
        emit sigChDschTimingInfo(QString("Cycle %1 discharge: start %2 stop %3 duration %4")
                .arg(chdischGlobalCycleNo)
                .arg(chdischTimeEdits["Discharge Start Time"]->time().toString("hh:mm:ss"))
                .arg(now.toString("hh:mm:ss"))
                .arg(chdischTimeEdits["Discharge Duration"]->time().toString("hh:mm:ss")));
    }
    if(chdischCycleSteps[chdischCurrentStepIndex].state == ChDschChargeRelax)
    {
        if(chdischChargeRelaxTimer) chdischChargeRelaxTimer->stop();
        emit sigChDschTimingInfo(QString("Cycle %1 charge relax: stop %2 duration %3")
                .arg(chdischGlobalCycleNo)
                .arg(now.toString("hh:mm:ss"))
                .arg(chdischTimeEdits["Charge Relax Time"]->time().toString("hh:mm:ss")));
    }
    if(chdischCycleSteps[chdischCurrentStepIndex].state == ChDschDischargeRelax)
    {
        if(chdischDischargeRelaxTimer) chdischDischargeRelaxTimer->stop();
        emit sigChDschTimingInfo(QString("Cycle %1 discharge relax: stop %2 duration %3")
                .arg(chdischGlobalCycleNo)
                .arg(now.toString("hh:mm:ss"))
                .arg(chdischTimeEdits["Discharge Relax Time"]->time().toString("hh:mm:ss")));
    }
    chdischCycleSteps[chdischCurrentStepIndex].status = StepDone;
    chdischUpdateCycleStatusSteps(chdischCycleSteps);
    return true;
}

bool EnergyControlWnd::chdischMoveToNextStep()
{
    if(chdischCycleSteps[chdischCurrentStepIndex].status != StepDone) return false;
    chdischCurrentStepIndex += 1;
    if(chdischCurrentStepIndex == 4)
    {
        chdischCycleCompleted();
        return true;
    }
    chdischStartStep();
    chdischCycleSteps[chdischCurrentStepIndex].status = StepOngoing;
    chdischUpdateCycleStatusSteps(chdischCycleSteps);
    return true;
}

void EnergyControlWnd::chdischStartStep()
{
    QTime now = QTime::currentTime();
    {
        if(chdischCycleSteps[chdischCurrentStepIndex].state == ChDschCharge)
        {
            chdischTimeEdits["Charge Start Time"]->setEnabled(true);
            chdischTimeEdits["Charge Start Time"]->setTime(now);
            chdischTimeEdits["Charge Duration"]->setEnabled(true);
            chdischTimeEdits["Charge Duration"]->setTime(QTime(0,0,0));
            if(!ppathStatus)
            {
                onPPathStatusChanged();
            }
            if(loadStatus)
            {
                onLoadStatusChanged();
            }
            if((uVoltage || oVoltage || oCurrent))
            {
                onResetProtection();
            }
            chdischChargeTimer->start();
            emit sigChargingCurrentStatusChanged(true);
        }
        if(chdischCycleSteps[chdischCurrentStepIndex].state == ChDschDischarge)
        {
            chdischTimeEdits["Discharge Start Time"]->setEnabled(true);
            chdischTimeEdits["Discharge Start Time"]->setTime(now);
            chdischTimeEdits["Discharge Duration"]->setEnabled(true);
            chdischTimeEdits["Discharge Duration"]->setTime(QTime(0,0,0));
            chdischDischargeTimer->start();
            if(!loadStatus)
            {
                onLoadStatusChanged();
            }
            if(!ppathStatus)
            {
                onPPathStatusChanged();
            }
            if((uVoltage || oVoltage || oCurrent))
            {
                onResetProtection();
            }
            chdischDischargeStart();
            emit sigChDschDischargeActive(true);
        }
        if(chdischCycleSteps[chdischCurrentStepIndex].state == ChDschChargeRelax)
        {
            if(loadStatus)
            {
                onLoadStatusChanged();
            }
            if(ppathStatus)
            {
                onPPathStatusChanged();
            }
            chdischTimeEdits["Charge Relax Timeout"]->setEnabled(true);
            chDischStartChargeRelaxTimeout();
        }
        if(chdischCycleSteps[chdischCurrentStepIndex].state == ChDschDischargeRelax)
        {
            if(loadStatus)
            {
                onLoadStatusChanged();
            }
            if(ppathStatus)
            {
                onPPathStatusChanged();
            }
            chdischTimeEdits["Discharge Relax Timeout"]->setEnabled(true);
            chDischStartDischargeRelaxTimeout();
        }
    }
}

void EnergyControlWnd::chdischInitDone()
{
    QTime now = QTime::currentTime();

    /* Stop the uncounted init action, then launch the counted cycle at step 0
       (the relax that follows the init). */
    if(chdischInitState == ChDschCharge)
    {
        chdischChargeTimer->stop();
        chdischTimeEdits["Charge Stop Time"]->setEnabled(true);
        chdischTimeEdits["Charge Stop Time"]->setTime(now);
        emit sigChargingCurrentStatusChanged(false);
    }
    else if(chdischInitState == ChDschDischarge)
    {
        chdischDischargeTimer->stop();
        chdischTimeEdits["Discharge Stop Time"]->setEnabled(true);
        chdischTimeEdits["Discharge Stop Time"]->setTime(now);
        chdischDischargeStop();
    }

    chdischInitActive = false;
    emit sigChDschInitActive(false);
    chdischUpdateInitLabel(StepDone);

    /* Record init timing into the current (Init) directory before the first
       cycle roll re-points the output. */
    emit sigChDschTimingInfo(QString("Init %1: stop %2")
            .arg(chdischInitState == ChDschCharge ? "charge" : "discharge")
            .arg(now.toString("hh:mm:ss")));

    if(chdischUseCycleTable)
    {
        /* First counted cycle: apply row params, roll the file, start steps. */
        chdischBeginCountedCycle();
        return;
    }

    chdischSetCycleStatus("Running");
    chdischCurrentStepIndex = 0;
    chdischStartStep();
    chdischCycleSteps[chdischCurrentStepIndex].status = StepOngoing;
    chdischUpdateCycleStatusSteps(chdischCycleSteps);
}

void EnergyControlWnd::chdischCycleCompleted()
{
    emit sigChDschTimingInfo(QString("Cycle %1 end: %2")
            .arg(chdischGlobalCycleNo).arg(QTime::currentTime().toString("hh:mm:ss")));
    if(chdischUseCycleTable)
    {
        chdischProgramRepeatDone += 1;

        /* More repetitions of the current table row. */
        if(chdischProgramRowIndex < chdischProgram.size() &&
           chdischProgramRepeatDone < chdischProgram[chdischProgramRowIndex].repeat)
        {
            chdischBeginCountedCycle();
            return;
        }

        /* Current row finished -> move to the next row. */
        chdischProgramRowIndex += 1;
        chdischProgramRepeatDone = 0;
        if(chdischProgramRowIndex < chdischProgram.size())
        {
            chdischBeginCountedCycle();
            return;
        }

        /* Whole program finished. */
        chdischStartStatusSet(false, ChDschUnknown);
        if(chdischCheckBox["Write To File"]->isChecked())
        {
            chdischCheckBox["Write To File"]->setChecked(false);
        }
        return;
    }

    chdischCyclesDone += 1;
    if(chdischCyclesDone < chdischCyclesTotal)
    {
        for(int i = 0; i < 4; i++)
        {
            chdischCycleSteps[i].status = StepUnknown;
        }
        chdischCurrentStepIndex = 0;
        chdischStartStep();
        chdischCycleSteps[chdischCurrentStepIndex].status = StepOngoing;
        chdischUpdateCycleStatusSteps(chdischCycleSteps);
        return;
    }
    chdischStartStatusSet(false, ChDschUnknown);
    if(chdischCheckBox["Write To File"]->isChecked())
    {
        chdischCheckBox["Write To File"]->setChecked(false);
    }

}
void EnergyControlWnd::loadStopRequest()
{
    /*Static mode drives the load current directly, every other mode runs a wave
      and has to be stopped through the wave state*/
    if(loadModeGet() == LoadModeStatic)
    {
        emit sigLoadCurrentStatusChanged(false);
        return;
    }

    emit sigLoadWaveStatusChanged(false);
}

void EnergyControlWnd::underVoltageStatusSet(bool enabled)
{
    QString color = enabled ? "rgba(255, 0, 0, 255)" : "rgba(128, 128, 128, 180)";
    statusIndicators["UnderVoltage"]->setStyleSheet(
        QString("background-color: %1; border-radius: 4px;").arg(color));
    uVoltage = enabled;
    switch(mode){
    case ModeLoad:
        if((uVoltage && loadStartStopStatus))
        {
            QMessageBox *msgBox = new QMessageBox(this);
            msgBox->setIcon(QMessageBox::Warning);
            msgBox->setWindowTitle("Warning");
            loadStopRequest();
            msgBox->setText("Load disabled due to under voltage protection");
            msgBox->setStandardButtons(QMessageBox::Ok);
            msgBox->show();
        }
        break;
    break;
    case ModeChDisch:
        if(chdischStartStopStatus && uVoltage && chdischInitActive && chdischInitState == ChDschDischarge)
        {
            chdischInitDone();
            break;
        }
        if(chdischStartStopStatus && uVoltage && chdischCycleSteps[chdischCurrentStepIndex].state == ChDschDischarge)
        {
            chdischDoneCurrentStep();
            chdischMoveToNextStep();
        }
        break;
    case ModeCharge:
        if((uVoltage && chargingStartStopStatus))
        {
            QMessageBox *msgBox = new QMessageBox(this);
            msgBox->setIcon(QMessageBox::Warning);
            msgBox->setWindowTitle("Warning");
                emit sigChargingCurrentStatusChanged(false);
                msgBox->setText("Charging disabled due to under voltage protection");
            msgBox->setStandardButtons(QMessageBox::Ok);
            msgBox->show();
        }
        break;
    case ModeUknown:
    default:
        //QMessageBox::warning(this, "Warning", "Working mode not supported");
        break;
    }

}

void EnergyControlWnd::overVoltageStatusSet(bool enabled)
{
    QString color = enabled ? "rgba(255, 0, 0, 255)" : "rgba(128, 128, 128, 180)";
    statusIndicators["OverVoltage"]->setStyleSheet(
        QString("background-color: %1; border-radius: 4px;").arg(color));
    oVoltage = enabled;
    if((oVoltage && loadStartStopStatus) || (oVoltage && chargingStartStopStatus))
    {
        QMessageBox *msgBox = new QMessageBox(this);
        msgBox->setIcon(QMessageBox::Warning);
        msgBox->setWindowTitle("Warning");
        if(loadStartStopStatus)
        {
            loadStopRequest();
            msgBox->setText("Load disabled due to over voltage protection");
        }
        if(chargingStartStopStatus)
        {
            emit sigChargingCurrentStatusChanged(false);
            msgBox->setText("Charging disabled due to over voltage protection");
        }
        msgBox->setStandardButtons(QMessageBox::Ok);
        msgBox->show();
    }
}

void EnergyControlWnd::overCurrentStatusSet(bool enabled)
{
    QString color = enabled ? "rgba(255, 0, 0, 255)" : "rgba(128, 128, 128, 180)";
    statusIndicators["OverCurrent"]->setStyleSheet(
        QString("background-color: %1; border-radius: 4px;").arg(color));

    oCurrent = enabled;
    if((oCurrent && loadStartStopStatus) || (oCurrent && chargingStartStopStatus))
    {
        QMessageBox *msgBox = new QMessageBox(this);
        msgBox->setIcon(QMessageBox::Warning);
        msgBox->setWindowTitle("Warning");
        if(loadStartStopStatus)
        {
            loadStopRequest();
            msgBox->setText("Load disabled due to over current protection");
        }
        if(chargingStartStopStatus)
        {
            emit sigChargingCurrentStatusChanged(false);
            msgBox->setText("Charging disabled due to over current protection");
        }
        msgBox->setStandardButtons(QMessageBox::Ok);
        msgBox->show();
    }
}
void EnergyControlWnd::loadStatusSet(bool enabled)
{
    loadStatus = enabled;
    statusControlButtons["LoadDisable"]->setChecked(enabled);
    statusControlLabels["LoadDisable"]->setText("Load " + QString(enabled ? "Enabled" : "Disabled"));
    if(!loadStatus && loadStartStopStatus)
    {
        loadStopRequest();
    }

    // Red background when disabled
    QString style = enabled ? "" : "background-color: blue;";
    statusControlButtons["LoadDisable"]->setStyleSheet(style);
}

void EnergyControlWnd::pPathStatusSet(bool enabled)
{
    ppathStatus = enabled;
    statusControlButtons["PPathDisable"]->setChecked(enabled);
    statusControlLabels["PPathDisable"]->setText("PPath " + QString(enabled ? "Enabled" : "Disabled"));
    if(!ppathStatus && loadStartStopStatus)
    {
        emit sigLoadCurrentStatusChanged(false);
    }

    QString style = enabled ? "" : "background-color: blue;";
    statusControlButtons["PPathDisable"]->setStyleSheet(style);
}

void EnergyControlWnd::batteryStatusSet(bool enabled)
{
    battStatus = enabled;
    statusControlButtons["BatteryDisable"]->setChecked(enabled);
    statusControlLabels["BatteryDisable"]->setText("Battery " + QString(enabled ? "Enabled" : "Disabled"));
    if(!battStatus && loadStartStopStatus)
    {
        emit sigLoadCurrentStatusChanged(false);
    }

    QString style = enabled ? "" : "background-color: blue;";
    statusControlButtons["BatteryDisable"]->setStyleSheet(style);
}

// Load tab
void EnergyControlWnd::loadCurrentSet(int current)
{
    loadEntryEdits["Current"]->setText(QString::number(current));
    chdischEntryEdits["Discharge Current"]->setText(QString::number(current));
}

bool EnergyControlWnd::loadCurrentStatusSet(bool status)
{
    QTime now = QTime::currentTime();
    switch(mode){
    case ModeLoad:
        if((uVoltage || oVoltage || oCurrent) && !loadStartStopStatus)
        {
            QMessageBox::warning(this, "Warning", "Unable to enable load. Please check protections!");
            return false;
        }
        loadStartStopStatus = status;
        loadButtons["Set"]->setEnabled(!loadStartStopStatus);
        emit sigBatParamExtractionRunning(status && (loadModeGet() == LoadModeBatParamExtraction));
        if(loadStartStopStatus)
        {
            loadButtons["StartStop"]->setText("Stop");
            loadTimeEdits["Discharge Start Time"]->setEnabled(true);
            loadTimeEdits["Discharge Start Time"]->setTime(now);
            loadTimeEdits["Discharge Stop Time"]->setTime(QTime(0,0,0));
            loadTimeEdits["Discharge Stop Time"]->setEnabled(false);
            loadEntryEdits["Current"]->setEnabled(false);
            loadComboBoxEdits["Mode"]->setEnabled(false);
            standardWaveWidget->setEnabled(false);
            customWaveWidget->setEnabled(false);
            batParamWidget->setEnabled(false);
            batParamViewButton->setEnabled(loadModeGet() == LoadModeBatParamExtraction);

            statusControlButtons["LoadDisable"]->setEnabled(false);
            statusControlButtons["PPathDisable"]->setEnabled(false);
            statusControlButtons["BatteryDisable"]->setEnabled(false);

            loadTimeEdits["Discharge Duration"]->setEnabled(true);
            loadTimeEdits["Discharge Duration"]->setTime(QTime(0,0,0));
            dischargeTimer->start();

            setTabColor(tabWidget, loadTab, true);
            setTabControlsEnabled(chargerTab, false);
            setTabControlsEnabled(chdischTab, false);
        }
        else
        {
            loadButtons["StartStop"]->setText("Start");
            loadTimeEdits["Discharge Start Time"]->setEnabled(true);
            loadTimeEdits["Discharge Stop Time"]->setEnabled(true);
            loadTimeEdits["Discharge Stop Time"]->setTime(now);
            loadEntryEdits["Current"]->setEnabled(true);
            loadComboBoxEdits["Mode"]->setEnabled(true);
            standardWaveWidget->setEnabled(true);
            customWaveWidget->setEnabled(true);
            batParamWidget->setEnabled(true);
            batParamViewButton->setEnabled(false);

            statusControlButtons["LoadDisable"]->setEnabled(true);
            statusControlButtons["PPathDisable"]->setEnabled(true);
            statusControlButtons["BatteryDisable"]->setEnabled(true);


            setTabColor(tabWidget, loadTab, false);
            setTabControlsEnabled(chargerTab, true);
            setTabControlsEnabled(chdischTab, true);

            dischargeTimer->stop();
        }
        return true;
    break;
    case ModeChDisch:
        //chdischStartStatusSet(true, ChDschDischarge);
        return true;
    break;
    case ModeUknown:
    case ModeCharge:
    default:
        QMessageBox::warning(this, "Warning", "Working mode not supported");
        return false;
    }

}

// Charger tab
void EnergyControlWnd::chargerCurrentSet(int current)
{
    chargerEntryEdits["Current"]->blockSignals(true);
    chargerEntryEdits["Current"]->setText(QString::number(current));
    chargerEntryEdits["Current"]->blockSignals(false);
}

void EnergyControlWnd::chargerTermVoltageSet(float voltage)
{
    chargerEntryEdits["Term Voltage"]->blockSignals(true);
    chargerEntryEdits["Term Voltage"]->setText(QString::number(voltage, 'f', 2));
    chargerEntryEdits["Term Voltage"]->blockSignals(false);
}

void EnergyControlWnd::chargerTermCurrentSet(int current)
{
    chargerTermCurrentCombo->blockSignals(true);
    int idx = chargerTermCurrentCombo->findData(current);
    if(idx >= 0) chargerTermCurrentCombo->setCurrentIndex(idx);
    chargerTermCurrentCombo->blockSignals(false);
}

bool EnergyControlWnd::chargerCurrentStatusSet(bool status)
{
    QTime now = QTime::currentTime();
    switch(mode){
    case ModeCharge:
        if((uVoltage || oVoltage || oCurrent) && !chargingStartStopStatus)
        {
            QMessageBox::warning(this, "Warning", "Unable to enable charging. Please check protections!");
            return false;
        }
        chargingStartStopStatus = status;
        chargerButtons["Set"]->setEnabled(!chargingStartStopStatus);
        if(chargingStartStopStatus)
        {
            chargerButtons["StartStop"]->setText("Stop");
            chargerTimeEdits["Charging Start Time"]->setEnabled(true);
            chargerTimeEdits["Charging Start Time"]->setTime(now);
            chargerTimeEdits["Charging Stop Time"]->setTime(QTime(0,0,0));
            chargerTimeEdits["Charging Stop Time"]->setEnabled(false);
            chargerEntryEdits["Current"]->setEnabled(false);
            chargerEntryEdits["Term Voltage"]->setEnabled(false);
            chargerTermCurrentCombo->setEnabled(false);

            statusControlButtons["LoadDisable"]->setEnabled(false);
            statusControlButtons["PPathDisable"]->setEnabled(false);
            statusControlButtons["BatteryDisable"]->setEnabled(false);

            chargerTimeEdits["Charging Duration"]->setEnabled(true);
            chargerTimeEdits["Charging Duration"]->setTime(QTime(0,0,0));
            chargeTimer->start();

            setTabControlsEnabled(loadTab, false);
            setTabControlsEnabled(chdischTab, false);
        }
        else
        {
            chargerButtons["StartStop"]->setText("Start");
            chargerTimeEdits["Charging Start Time"]->setEnabled(true);
            chargerTimeEdits["Charging Stop Time"]->setEnabled(true);
            chargerTimeEdits["Charging Stop Time"]->setTime(now);
            chargerEntryEdits["Current"]->setEnabled(true);
            chargerEntryEdits["Term Voltage"]->setEnabled(true);
            chargerTermCurrentCombo->setEnabled(true);

            statusControlButtons["LoadDisable"]->setEnabled(true);
            statusControlButtons["PPathDisable"]->setEnabled(true);
            statusControlButtons["BatteryDisable"]->setEnabled(true);

            chargeTimer->stop();

            setTabControlsEnabled(loadTab, true);
            setTabControlsEnabled(chdischTab, true);
        }
        return true;
    break;
    case ModeChDisch:
        //chdischStartStatusSet(true, ChDschCharge);
        return true;
    break;
    case ModeUknown:
    case ModeLoad:
    default:
        QMessageBox::warning(this, "Warning", "Working mode not supported");
        return false;
    }

}

void EnergyControlWnd::chargingDone()
{
    QMessageBox *msgBox = new QMessageBox(this);
    switch(mode){
    case ModeCharge:
        msgBox->setIcon(QMessageBox::Information);
        msgBox->setWindowTitle("Charging");
        msgBox->setText("Charging completed");
        if(chargingStartStopStatus)
        {
            emit sigChargingCurrentStatusChanged(false);
        }
        msgBox->setStandardButtons(QMessageBox::Ok);
        msgBox->show();
        chargerCurrentStatusSet(false);
        break;
    break;
    case ModeChDisch:
        if(chdischStartStopStatus && chdischInitActive && chdischInitState == ChDschCharge)
        {
            chdischInitDone();
            break;
        }
        if(chdischStartStopStatus && chdischCycleSteps[chdischCurrentStepIndex].state == ChDschCharge)
        {
            chdischDoneCurrentStep();
            chdischMoveToNextStep();
        }
        break;
    break;
    case ModeUknown:
    case ModeLoad:
    default:
        QMessageBox::warning(this, "Warning", "Working mode not supported");
        break;
    }

}

void EnergyControlWnd::chargerFWVersionSet(const QString& name)
{
    chargerInfoEdits["Charger FW Version"]->setText(name);
}

void EnergyControlWnd::chargerSerialNumberSet(const QString& serial)
{
    chargerInfoEdits["Charger Serial Number"]->setText(serial);
}

void EnergyControlWnd::chargerMaxCurrentSet(int current)
{
    chargerInfoEdits["Max Charging Current"]->setText(QString::number(current));
}

// Charge/Discharge tab
void EnergyControlWnd::chdischDischargeCurrentSet(int current)
{
    chdischEntryEdits["Discharge Current"]->setText(QString::number(current));
}

void EnergyControlWnd::chdischChargeCurrentSet(int current)
{
    chdischEntryEdits["Charge Current"]->setText(QString::number(current));
}
void EnergyControlWnd::chdischDischargeRelaxTimeSet(const QTime &time)
{
    chdischTimeEdits["Discharge Relax Time"]->setTime(time);
}
void EnergyControlWnd::chdischChargeRelaxTimeSet(const QTime &time)
{
    chdischTimeEdits["Charge Relax Time"]->setTime(time);
}

bool EnergyControlWnd::chdischStartStatusSet(bool status, ChDschState state)
{
    if((!((state == ChDschCharge) || (state == ChDschDischarge))) && status)
    {
        QMessageBox::warning(this, "Warning", "Unable to set requested starting mode");
        return false;
    }
    if((chdischCycleStartStep.state != state) && (status))
    {
        QMessageBox::warning(this, "Warning", "Obtained state diferent from starting state");
        return false;
    }
    if((uVoltage || oVoltage || oCurrent) && !chdischStartStopStatus)
    {
        QMessageBox::warning(this, "Warning", "Unable to enable Chr/Dsch process. Please check protections!");
        return false;
    }
    if((chdischCurrentStepIndex != 0 && status == true))
    {
        chdischResetCycles();
    }
    if(!((chdischCycleStartStep.state == ChDschCharge) || (chdischCycleStartStep.state == ChDschDischarge)))
    {
        QMessageBox::warning(this, "Warning", "Select Cycle Direction!");
        return false;
    }
    if(status && chdischUseCycleTable)
    {
        chdischBuildProgramFromTable();
        if(chdischProgram.isEmpty())
        {
            QMessageBox::warning(this, "Warning", "Cycle table is empty. Add at least one cycle or disable \"Use Cycle Table\".");
            return false;
        }
        /* Record the cycle program so the Data Analyzer can map each Cycle<N>
           directory to its parameters. */
        emit sigChDschProgramInfo(chdischProgramInfoString());
    }
    QTime now = QTime::currentTime();
    chdischStartStopStatus = status;
    if(chdischStartStopStatus)
    {
        chdischButtons["StartStop"]->setText("Stop");

        bool tableNoInit = chdischUseCycleTable && !chdischInitEnabled;

        if(chdischUseCycleTable)
        {
            chdischProgramRowIndex = 0;
            chdischProgramRepeatDone = 0;
            chdischGlobalCycleNo = 0;
            /* For the init case the init action (charge/discharge) runs first and
               should use row 0's parameters. For the no-init case the first
               counted cycle is launched via chdischBeginCountedCycle() below. */
            if(chdischInitEnabled) chdischApplyCycleParams(chdischProgram[0]);
        }

        /* Mark init active BEFORE the charge/discharge action starts so the init
           step carries only its own markers (no spurious Charge/Discharge Start). */
        if(chdischInitEnabled)
        {
            chdischInitActive = true;
            emit sigChDschInitActive(true);
            chdischSetCycleStatus("Init: running");
        }

        if(!tableNoInit)
        {
            /* In cycle-table + separate-file mode the init phase is recorded in
               its own "Init" directory: roll acquisition there first, then start
               the init action when the roll completes. Otherwise start now. */
            if(chdischInitEnabled && chdischUseCycleTable && chdischWriteEachCycleSeparate)
            {
                chdischRollForInit = true;
                chdischRollCycleNo = 0;   /* 0 => Init directory */
                chdischRollPhase = 0;
                chdischSetCycleStatus("Init: pausing acquisition, settling...");
                emit sigChDschAcqControl(CHDSCH_ACQ_PAUSE, 0);
                chdischCycleRollTimer->start(chdischCycleRollDelayMs);
            }
            else
            {
                chdischStartInitAction();
            }
        }
        chdischTimeEdits["Charge Stop Time"]->setTime(QTime(0,0,0));
        chdischTimeEdits["Charge Stop Time"]->setEnabled(false);
        chdischTimeEdits["Discharge Stop Time"]->setTime(QTime(0,0,0));
        chdischTimeEdits["Discharge Stop Time"]->setEnabled(false);

        chdischTimeEdits["Discharge Relax Time"]->setEnabled(false);
        chdischTimeEdits["Charge Relax Time"]->setEnabled(false);
        chdischComboBoxEdits["Discharge Profile"]->setEnabled(false);
        chdischComboBoxEdits["Discharge Wave"]->setEnabled(false);
        chdischEntryEdits["Discharge Current"]->setEnabled(false);
        chdischEntryEdits["Charge Current"]->setEnabled(false);
        chdischEntryEdits["Cycles"]->setEnabled(false);

        chdischCyclesTotal = chdischEntryEdits["Cycles"]->text().toInt();
        if(chdischCyclesTotal < 1) chdischCyclesTotal = 1;
        chdischCyclesDone = 0;

        statusControlButtons["LoadDisable"]->setEnabled(false);
        statusControlButtons["PPathDisable"]->setEnabled(false);
        statusControlButtons["BatteryDisable"]->setEnabled(false);

        if(chdischChargeRelaxTimer) chdischChargeRelaxTimer->stop();
        if(chdischDischargeRelaxTimer) chdischDischargeRelaxTimer->stop();

        chdischDischargeRelaxRemaining = chdischTimeEdits["Discharge Relax Time"]->time();

        chdischTimeEdits["Discharge Relax Timeout"]->setTime(chdischDischargeRelaxRemaining);
        chdischTimeEdits["Discharge Relax Timeout"]->setEnabled(false);

        chdischChargeRelaxRemaining = chdischTimeEdits["Charge Relax Time"]->time();

        chdischTimeEdits["Charge Relax Timeout"]->setTime(chdischChargeRelaxRemaining);
        chdischTimeEdits["Charge Relax Timeout"]->setEnabled(false);

        chdischButtons["NextStep"]->setEnabled(true);
        setTabControlsEnabled(loadTab, false);
        setTabControlsEnabled(chargerTab, false);

        if(chdischDischargeIsBatParam())
        {
            batParamViewButton->setVisible(false);
            batParamViewButton->setEnabled(true);
            emit sigBatParamProcedureActive(true);
        }

        if(chdischInitEnabled)
        {
            /* init active + marker already signaled before the action start */
            chdischUpdateInitLabel(StepOngoing);
            chdischUpdateCycleStatusSteps(chdischCycleSteps);
        }
        else if(tableNoInit)
        {
            chdischInitActive = false;
            chdischUpdateCycleStatusSteps(chdischCycleSteps);
            chdischBeginCountedCycle();
        }
        else
        {
            chdischInitActive = false;
            chdischCycleSteps[chdischCurrentStepIndex].status = StepOngoing;
            chdischUpdateCycleStatusSteps(chdischCycleSteps);
        }
    }
    else
    {
        chdischButtons["StartStop"]->setText("Start");
        if(chdischCycleSteps[chdischCurrentStepIndex].state == ChDschCharge)
        {
            chdischChargeTimer->stop();
            chdischTimeEdits["Charge Stop Time"]->setEnabled(true);
            chdischTimeEdits["Charge Stop Time"]->setTime(now);
            emit sigChargingCurrentStatusChanged(false);
        }
        if(chdischCycleSteps[chdischCurrentStepIndex].state == ChDschDischarge)
        {
            chdischDischargeTimer->stop();
            chdischTimeEdits["Discharge Stop Time"]->setEnabled(true);
            chdischTimeEdits["Discharge Stop Time"]->setTime(now);
            chdischDischargeStop();
        }
        if(chdischChargeRelaxTimer) chdischChargeRelaxTimer->stop();
        if(chdischDischargeRelaxTimer) chdischDischargeRelaxTimer->stop();

        chdischChargeRelaxRemaining = chdischTimeEdits["Charge Relax Time"]->time();
        chdischTimeEdits["Charge Relax Timeout"]->setTime(chdischChargeRelaxRemaining);
        chdischDischargeRelaxRemaining = chdischTimeEdits["Discharge Relax Time"]->time();
        chdischTimeEdits["Discharge Relax Timeout"]->setTime(chdischDischargeRelaxRemaining);

        chdischTimeEdits["Discharge Relax Time"]->setEnabled(true);
        chdischTimeEdits["Charge Relax Time"]->setEnabled(true);
        chdischComboBoxEdits["Discharge Profile"]->setEnabled(true);
        chdischComboBoxEdits["Discharge Wave"]->setEnabled(true);
        chdischEntryEdits["Discharge Current"]->setEnabled(true);
        chdischEntryEdits["Charge Current"]->setEnabled(true);
        chdischEntryEdits["Cycles"]->setEnabled(true);

        statusControlButtons["LoadDisable"]->setEnabled(true);
        statusControlButtons["PPathDisable"]->setEnabled(true);
        statusControlButtons["BatteryDisable"]->setEnabled(true);

        chdischButtons["NextStep"]->setEnabled(false);

        setTabControlsEnabled(loadTab, true);
        setTabControlsEnabled(chargerTab, true);

        batParamViewButton->setEnabled(false);
        batParamViewButton->setVisible(false);
        emit sigBatParamProcedureActive(false);

        if(chdischCurrentStepIndex < 4)
        {
            chdischCycleSteps[chdischCurrentStepIndex].status = StepDone;
            chdischUpdateCycleStatusSteps(chdischCycleSteps);
        }

        if(chdischCycleRollTimer) chdischCycleRollTimer->stop();
        chdischRollForInit = false;
        if(chdischInitActive) emit sigChDschInitActive(false);
        chdischInitActive = false;
        chdischUpdateInitLabel(StepUnknown);
        chdischSetCycleStatus("Idle");

    }
    return true;
}

void EnergyControlWnd::chdischDischargeRelaxDone()
{
    chdischDoneCurrentStep();
    chdischMoveToNextStep();
}

void EnergyControlWnd::chdischChargeRelaxDone()
{
    chdischDoneCurrentStep();
    chdischMoveToNextStep();
}

void EnergyControlWnd::setChargingState(ChargingState state)
{
    QString text, tooltip, color;

    switch (state) {
        case Discharge:
            text = "Charging state: Discharge";
            tooltip = "Battery discharging process is ongoing";
            color = "#D8BFD8"; // light purple
            break;
        case Charge:
            text = "Charging state: Charge";
            tooltip = "Battery is charging";
            color = "#90EE90"; // light green
            break;
        case Relax:
            text = "Charging state: Relax";
            tooltip = "Battery relaxing";
            color = "#FFFFE0"; // light yellow
            break;
        case Unknown1:
        default:
            text = "Charging state: Unknown";
            tooltip = "Start the measurement";
            color = "#FFB6C1"; // light red (pinkish)
            break;
    }

    chargingStatus->setText(text);
    chargingStatus->setToolTip(tooltip);
    chargingStatus->setStyleSheet(QString("background-color: %1; padding: 2px;").arg(color));
}
void EnergyControlWnd::setConfigurationState(ConfigurationState state)
{
    QString text, tooltip, color;

    switch (state) {
        case Ongoing:
            text = "Configuration: Ongoing";
            tooltip = "Configuration is sent to device but not confirmed";
            color = "#FFFFE0"; // light yellow
            break;
        case Configured:
        default:
            text = "Configuration: Configured";
            tooltip = "Configuration is sent to device";
            color = "#90EE90"; // light green
            break;
    }

    configurationStatus->setText(text);
    configurationStatus->setToolTip(tooltip);
    configurationStatus->setStyleSheet(QString("background-color: %1; padding: 2px;").arg(color));
}
EnergyControlWnd::~EnergyControlWnd()
{
    delete ui;
}

void EnergyControlWnd::onLoadModeChanged(const QString &mode)
{
    loadCurrentWidget->setVisible(mode == "Static");
    standardWaveWidget->setVisible(mode == "Standard Wave");
    customWaveWidget->setVisible(mode == "Custom Wave");
    batParamWidget->setVisible(mode == "Bat Param Extraction");
    batParamViewButton->setVisible(false);
}

LoadMode EnergyControlWnd::loadModeGet()
{
    QString mode = loadComboBoxEdits["Mode"]->currentText();
    if(mode == "Standard Wave") return LoadModeStandardWave;
    if(mode == "Custom Wave") return LoadModeCustomWave;
    if(mode == "Bat Param Extraction") return LoadModeBatParamExtraction;
    return LoadModeStatic;
}

Waveform EnergyControlWnd::loadActiveWaveGet()
{
    return loadActiveWave;
}

/* ---------------------------- Standard wave ---------------------------- */
Waveform EnergyControlWnd::buildStandardWave()
{
    Waveform wave;
    waveform_type_t type = Waveform::typeFromString(loadComboBoxEdits["Wave"]->currentText());
    unsigned int amplitude = loadEntryEdits["Amplitude"]->text().toUInt();
    unsigned int period = loadEntryEdits["Period"]->text().toUInt();
    unsigned int points = loadEntryEdits["Points"]->text().toUInt();
    int repetitions = loadEntryEdits["Repetitions"]->text().toInt();

    wave.generateStandard(type, amplitude, period, points, repetitions);
    return wave;
}

void EnergyControlWnd::updateStdWaveInfo()
{
    Waveform wave = buildStandardWave();
    if(!wave.isValid())
    {
        stdWaveInfoLabel->setText("Invalid parameters (period > 0, points >= 2)");
        return;
    }
    stdWaveInfoLabel->setText(QString::number(wave.chunks.size()) + " chunks, " +
                              QString::number(wave.chunks.first().duration) + " ms/chunk, " +
                              QString::number(wave.getTotalDuration()) + " ms per pass (max " +
                              QString::number(WAVEFORM_CHUNK_MAX_NO) + " chunks)");
}

void EnergyControlWnd::onStdWaveParamChanged()
{
    updateStdWaveInfo();
}

/* ----------------------------- Custom wave ----------------------------- */
QPushButton* EnergyControlWnd::createSmallButton(const QString& text, QHBoxLayout* layout)
{
    QPushButton *button = new QPushButton(text, this);
    button->setFixedHeight(BUTTON_HEIGHT);
    button->setMinimumWidth(BUTTON_WIDTH);
    layout->addWidget(button);
    return button;
}

void EnergyControlWnd::refreshCustomWaveLibraryCombo()
{
    QString current = customWaveLibraryCombo->currentText();
    QStringList userNames = WaveformLibrary::instance().getNames(WAVEFORM_ORIGIN_USER);
    QStringList stdNames = WaveformLibrary::instance().getNames(WAVEFORM_ORIGIN_STANDARD);
    int index;

    customWaveLibraryCombo->blockSignals(true);
    customWaveLibraryCombo->clear();
    customWaveLibraryCombo->addItem("<select from library>");
    for(int i = 0; i < userNames.size(); i++)
    {
        customWaveLibraryCombo->addItem(userNames[i]);
    }
    for(int i = 0; i < stdNames.size(); i++)
    {
        customWaveLibraryCombo->addItem("[std] " + stdNames[i]);
    }
    index = customWaveLibraryCombo->findText(current);
    if(index < 0) index = 0;
    customWaveLibraryCombo->setCurrentIndex(index);
    customWaveLibraryCombo->blockSignals(false);
}

QString EnergyControlWnd::getCustomWaveLibraryName(int index)
{
    QString name = customWaveLibraryCombo->itemText(index);
    if(name.startsWith("[std] "))
    {
        name = name.mid(6);
    }
    return name;
}

void EnergyControlWnd::onWaveLibraryChanged()
{
    refreshCustomWaveLibraryCombo();
    refreshBatParamLibraryCombo();
    chdischRefreshLibraryCombo();
}

void EnergyControlWnd::refreshBatParamLibraryCombo()
{
    QString current = batParamLibraryCombo->currentText();
    QList<Waveform> waves = WaveformLibrary::instance().getWaves();
    int index;

    batParamLibraryCombo->blockSignals(true);
    batParamLibraryCombo->clear();
    batParamLibraryCombo->addItem("<select from library>");
    for(int i = 0; i < waves.size(); i++)
    {
        if(!waves[i].batParam) continue;
        batParamLibraryCombo->addItem(waves[i].name);
    }
    index = batParamLibraryCombo->findText(current);
    if(index < 0) index = 0;
    batParamLibraryCombo->setCurrentIndex(index);
    batParamLibraryCombo->blockSignals(false);
}

void EnergyControlWnd::loadBatParamWaveToUi(Waveform wave)
{
    loadEntryEdits["Battery Capacity"]->setText(QString::number(wave.batCapacity));

    unsigned int guard = (wave.chunks.size() > 0) ? wave.chunks[0].duration : 1;
    loadEntryEdits["Marker Guard"]->setText(QString::number(guard));

    batParamRelaxCombo->setCurrentIndex(wave.batRelaxAdaptive ? 1 : 0);

    batparams_region_t region;
    region.socHigh = 100;
    region.socLow = 0;

    double amplitude = (wave.chunks.size() > 0) ? wave.chunks[0].value : 1000;
    double pulseDuration = (wave.chunks.size() > 1) ? (double)(wave.chunks[0].duration + wave.chunks[1].duration) : 0;
    double pauseDuration = (wave.chunks.size() > 3) ? (double)(wave.chunks[2].duration + wave.chunks[3].duration) : 1000;

    region.amplitude = amplitude;
    region.pause = pauseDuration;
    region.accuracy = (wave.batCapacity > 0) ? (pulseDuration * amplitude * 100.0 / (wave.batCapacity * 3600000.0)) : 1;
    region.relaxThreshold = wave.batRelaxThreshold;
    region.relaxWindow = wave.batRelaxWindow;
    region.relaxFilter = wave.batRelaxFilter;

    batParamTable->setRowCount(0);

    if(!wave.batRegions.isEmpty())
    {
        for(int i = 0; i < wave.batRegions.size(); i++)
        {
            batparams_region_t r;
            r.socHigh = wave.batRegions[i].socHigh;
            r.socLow = wave.batRegions[i].socLow;
            r.accuracy = wave.batRegions[i].accuracy;
            r.amplitude = wave.batRegions[i].amplitude;
            r.pause = wave.batRegions[i].pause;
            r.relaxThreshold = wave.batRegions[i].relaxThreshold;
            r.relaxWindow = wave.batRegions[i].relaxWindow;
            r.relaxFilter = wave.batRegions[i].relaxFilter;
            batParamAddRegionRow(r);
        }
    }
    else
    {
        batParamAddRegionRow(region);
    }

    updateBatParamInfo();
}

void EnergyControlWnd::onBatParamLibrarySelected(int index)
{
    Waveform wave;

    if(index <= 0) return;
    if(!WaveformLibrary::instance().get(batParamLibraryCombo->itemText(index), &wave)) return;
    if(!wave.batParam) return;

    loadBatParamWaveToUi(wave);
}

void EnergyControlWnd::onBatParamLibraryDelete()
{
    int index = batParamLibraryCombo->currentIndex();

    if(index <= 0) return;

    QString name = batParamLibraryCombo->itemText(index);
    if(QMessageBox::question(this, "Delete wave", "Delete \"" + name + "\" from the library?") != QMessageBox::Yes) return;

    WaveformLibrary::instance().remove(name);
}

QTableWidgetItem* EnergyControlWnd::createCustomWaveTableItem(QString text)
{
    QTableWidgetItem *item = new QTableWidgetItem(text);
    item->setTextAlignment(Qt::AlignCenter);
    return item;
}

QString EnergyControlWnd::getCustomWaveTableText(int row, int column)
{
    QTableWidgetItem *item = customWaveTable->item(row, column);
    if(item == NULL) return "";
    return item->text();
}

QTableWidget* EnergyControlWnd::createWaveTable(bool editable)
{
    QStringList header;
    QTableWidget *table;

    header << "Value [mA]" << "Dev [mA]" << "Dur [ms]" << "Dev [ms]" << "Rep" << "Last" << "Marker" << "Pos";
    table = new QTableWidget(0, 8, this);
    table->setHorizontalHeaderLabels(header);
    table->horizontalHeaderItem(1)->setToolTip("Value deviation [mA]");
    table->horizontalHeaderItem(2)->setToolTip("Chunk duration [ms]");
    table->horizontalHeaderItem(3)->setToolTip("Duration deviation [ms]");
    table->horizontalHeaderItem(4)->setToolTip("Chunk repetitions");
    table->horizontalHeaderItem(5)->setToolTip("Last chunk in group");
    table->horizontalHeaderItem(6)->setToolTip("Energy debugger marker name (optional)");
    table->horizontalHeaderItem(7)->setToolTip("Marker position: s = chunk start, e = chunk end, s,e = both (marker \"Start name, End name\")");
    /*Sections are stretched to the viewport, so the horizontal scroll bar is never
      needed. It has to stay off: with both scroll bars on demand the scroll area
      oscillates between showing and hiding them and the window locks up*/
    table->horizontalHeader()->setStretchLastSection(false);
    table->horizontalHeader()->setMinimumSectionSize(40);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    table->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    table->verticalHeader()->setDefaultSectionSize(22);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setMinimumHeight(100);
    table->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    if(!editable)
    {
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    }

    return table;
}

void EnergyControlWnd::addWaveTableRow(QTableWidget *table, waveform_chunk_t chunk, int row)
{
    QTableWidgetItem *lastInGroupItem;

    if(row < 0)
    {
        row = table->rowCount();
    }
    table->insertRow(row);
    table->setItem(row, 0, createCustomWaveTableItem(QString::number(chunk.value)));
    table->setItem(row, 1, createCustomWaveTableItem(QString::number(chunk.valueDev)));
    table->setItem(row, 2, createCustomWaveTableItem(QString::number(chunk.duration)));
    table->setItem(row, 3, createCustomWaveTableItem(QString::number(chunk.durationDev)));
    table->setItem(row, 4, createCustomWaveTableItem(QString::number(chunk.repetitions)));

    lastInGroupItem = new QTableWidgetItem();
    lastInGroupItem->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled | Qt::ItemIsSelectable);
    lastInGroupItem->setCheckState(chunk.lastInGroup ? Qt::Checked : Qt::Unchecked);
    lastInGroupItem->setTextAlignment(Qt::AlignCenter);
    table->setItem(row, 5, lastInGroupItem);
    table->setItem(row, 6, createCustomWaveTableItem(chunk.marker));
    table->setItem(row, 7, createCustomWaveTableItem(Waveform::chunkHasMarker(chunk) ? chunk.markerPos : ""));
}

void EnergyControlWnd::fillWaveTable(QTableWidget *table, Waveform wave)
{
    table->setRowCount(0);
    for(int i = 0; i < wave.chunks.size(); i++)
    {
        addWaveTableRow(table, wave.chunks[i], -1);
    }
}

void EnergyControlWnd::addCustomWaveTableRow(waveform_chunk_t chunk, int row)
{
    addWaveTableRow(customWaveTable, chunk, row);
}

void EnergyControlWnd::fillCustomWaveTable(Waveform wave)
{
    customWaveTableUpdating = true;
    customWaveTable->setRowCount(0);
    for(int i = 0; i < wave.chunks.size(); i++)
    {
        addCustomWaveTableRow(wave.chunks[i], -1);
    }
    customWaveTableUpdating = false;
    customWaveNameEdit->setText(wave.name);
    loadEntryEdits["Wave Repetitions"]->setText(QString::number(wave.repetitionCounter));
    updateCustomWaveInfo();
}

Waveform EnergyControlWnd::buildCustomWave()
{
    Waveform wave;
    QTableWidgetItem *lastInGroupItem;

    wave.name = customWaveNameEdit->text().trimmed();
    wave.type = WAVEFORM_TYPE_CUSTOM;
    wave.origin = WAVEFORM_ORIGIN_USER;
    wave.repetitionCounter = loadEntryEdits["Wave Repetitions"]->text().toInt();
    for(int row = 0; row < customWaveTable->rowCount(); row++)
    {
        waveform_chunk_t chunk = Waveform::chunkDefault();
        chunk.value = getCustomWaveTableText(row, 0).toUInt();
        chunk.valueDev = getCustomWaveTableText(row, 1).toUInt();
        chunk.duration = getCustomWaveTableText(row, 2).toUInt();
        chunk.durationDev = getCustomWaveTableText(row, 3).toUInt();
        chunk.repetitions = getCustomWaveTableText(row, 4).toInt();
        if(chunk.duration < 1) chunk.duration = 1;
        if(chunk.repetitions < 1) chunk.repetitions = 1;
        lastInGroupItem = customWaveTable->item(row, 5);
        chunk.lastInGroup = (lastInGroupItem != NULL) && (lastInGroupItem->checkState() == Qt::Checked);
        chunk.marker = getCustomWaveTableText(row, 6).trimmed();
        chunk.markerPos = getCustomWaveTableText(row, 7);
        if(chunk.marker.isEmpty())
        {
            chunk.markerPos = "";
        }
        else
        {
            chunk.markerPos = Waveform::chunkNormalizeMarkerPos(chunk.markerPos);
        }
        wave.chunks.append(chunk);
    }
    if(!wave.chunks.isEmpty())
    {
        wave.chunks.last().lastInGroup = true;
    }
    return wave;
}

void EnergyControlWnd::updateCustomWaveInfo()
{
    Waveform wave = buildCustomWave();
    customWaveInfoLabel->setText(QString::number(wave.chunks.size()) + " chunks, " +
                                 QString::number(wave.getTotalDuration()) + " ms per pass (max " +
                                 QString::number(WAVEFORM_CHUNK_MAX_NO) + " chunks)");
}

/* -------------------- Battery parameter extraction --------------------- */
batparams_region_t EnergyControlWnd::batParamRegion0()
{
    QVector<batparams_region_t> regions = batParamRegionsGet();
    if(!regions.isEmpty()) return regions[0];

    batparams_region_t region;
    region.socHigh = 100;
    region.socLow = 0;
    region.accuracy = 1;
    region.amplitude = 1000;
    region.pause = 1000;
    region.relaxThreshold = 5;
    region.relaxWindow = 60;
    region.relaxFilter = 1000;
    return region;
}

bool EnergyControlWnd::batParamCompute(batparams_region_t region, unsigned int *pulseDuration, int *repetitions, QString *error)
{
    bool capacityOk;
    double capacity = loadEntryEdits["Battery Capacity"]->text().toDouble(&capacityOk);
    double accuracy = region.accuracy;
    double current = region.amplitude;
    unsigned int pause = (unsigned int)region.pause;
    unsigned int guard = loadEntryEdits["Marker Guard"]->text().toUInt();
    double duration;

    if(!capacityOk || capacity <= 0)
    {
        if(error != NULL) *error = "Battery capacity must be greater than 0 mAh";
        return false;
    }
    if(accuracy <= 0 || accuracy > 100)
    {
        if(error != NULL) *error = "Region accuracy must be between 0 and 100 %";
        return false;
    }
    if(current <= 0)
    {
        if(error != NULL) *error = "Region amplitude must be greater than 0 mA";
        return false;
    }

    /*Charge extracted by a single pulse [mAh] divided by pulse current [mA] gives pulse duration in hours*/
    duration = (capacity * accuracy / 100.0) / current * 3600000.0;

    if(duration < 1.0)
    {
        if(error != NULL) *error = "Calculated pulse is shorter than 1 ms, decrease maximum current or increase accuracy";
        return false;
    }
    if(duration > (double)UINT_MAX)
    {
        if(error != NULL) *error = "Calculated pulse is too long, increase maximum current";
        return false;
    }

    if(guard < 1)
    {
        if(error != NULL) *error = "Marker guard must be at least 1 ms";
        return false;
    }
    if(duration <= (double)guard)
    {
        if(error != NULL) *error = "Calculated pulse is shorter than the marker guard, decrease maximum current or increase accuracy";
        return false;
    }
    if(pause <= guard)
    {
        if(error != NULL) *error = "Pause duration must be longer than the marker guard";
        return false;
    }

    if(pulseDuration != NULL) *pulseDuration = (unsigned int)qRound(duration);
    if(repetitions != NULL) *repetitions = qRound(100.0 / accuracy);

    return true;
}

Waveform EnergyControlWnd::buildBatParamWave()
{
    Waveform wave;
    waveform_chunk_t pulseHead = Waveform::chunkDefault();
    waveform_chunk_t pulse = Waveform::chunkDefault();
    waveform_chunk_t pauseHead = Waveform::chunkDefault();
    waveform_chunk_t pause = Waveform::chunkDefault();
    unsigned int pulseDuration;
    unsigned int pauseDuration;
    unsigned int guard;

    batparams_region_t region = batParamRegion0();

    if(!batParamCompute(region, &pulseDuration, NULL, NULL)) return wave;

    pauseDuration = (unsigned int)region.pause;
    guard = loadEntryEdits["Marker Guard"]->text().toUInt();

    wave.name = "BatParam " + loadEntryEdits["Battery Capacity"]->text() + "mAh " +
                QString::number(region.accuracy) + "%";
    wave.type = WAVEFORM_TYPE_CUSTOM;
    wave.origin = WAVEFORM_ORIGIN_USER;
    wave.batParam = true;
    wave.batCapacity = loadEntryEdits["Battery Capacity"]->text().toDouble();
    wave.batRelaxAdaptive = batParamRelaxationEnabled();
    wave.batRelaxThreshold = region.relaxThreshold;
    wave.batRelaxWindow = region.relaxWindow;
    wave.batRelaxFilter = region.relaxFilter;

    wave.batRegions.clear();
    QVector<batparams_region_t> regions = batParamRegionsGet();
    for(int i = 0; i < regions.size(); i++)
    {
        waveform_batregion_t r;
        r.socHigh = regions[i].socHigh;
        r.socLow = regions[i].socLow;
        r.accuracy = regions[i].accuracy;
        r.amplitude = regions[i].amplitude;
        r.pause = regions[i].pause;
        r.relaxThreshold = regions[i].relaxThreshold;
        r.relaxWindow = regions[i].relaxWindow;
        r.relaxFilter = regions[i].relaxFilter;
        wave.batRegions.append(r);
    }

    /*With the adaptive relaxation the device runs one pulse and one pause per pass,
      the application ends the pause as soon as the voltage settles and starts the
      next pass, so the repetitions are counted on the application side*/
    /*Procedure runs until the battery reaches the under voltage protection, the
      number of passes cannot be known in advance because the real capacity differs
      from the one written on the cell*/
    wave.repetitionCounter = batParamRelaxationEnabled() ? 1 : -1;

    /*Every level starts with an unmarked guard chunk, so all four markers land
      inside a settled level instead of on the current step itself. The load
      needs a few samples to reach the new level, and a marker placed on the
      step would still read the previous level*/
    pulseHead.value = (unsigned int)region.amplitude;
    pulseHead.duration = guard;
    pulseHead.repetitions = 1;
    pulseHead.lastInGroup = false;

    pulse.value = pulseHead.value;
    pulse.duration = pulseDuration - guard;
    pulse.repetitions = 1;
    pulse.lastInGroup = false;
    pulse.marker = "Pulse Start, Pulse End";
    pulse.markerPos = "s,e";

    pauseHead.value = 0;
    pauseHead.duration = guard;
    pauseHead.repetitions = 1;
    pauseHead.lastInGroup = false;

    pause.value = 0;
    pause.duration = pauseDuration - guard;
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

void EnergyControlWnd::batParamAddRegionRow(batparams_region_t region)
{
    int row = batParamTable->rowCount();

    batParamTable->blockSignals(true);
    batParamTable->insertRow(row);
    batParamTable->setItem(row, 0, new QTableWidgetItem(QString::number(region.socHigh)));
    batParamTable->setItem(row, 1, new QTableWidgetItem(QString::number(region.socLow)));
    batParamTable->setItem(row, 2, new QTableWidgetItem(QString::number(region.accuracy)));
    batParamTable->setItem(row, 3, new QTableWidgetItem(QString::number(region.amplitude)));
    batParamTable->setItem(row, 4, new QTableWidgetItem(QString::number(region.pause)));
    batParamTable->setItem(row, 5, new QTableWidgetItem(QString::number(region.relaxThreshold)));
    batParamTable->setItem(row, 6, new QTableWidgetItem(QString::number(region.relaxWindow)));
    batParamTable->setItem(row, 7, new QTableWidgetItem(QString::number(region.relaxFilter)));
    batParamTable->blockSignals(false);
}

void EnergyControlWnd::batParamRegionsInit()
{
    batParamTable->setRowCount(0);

    batparams_region_t region;
    region.socHigh = 100;
    region.socLow = 0;
    region.accuracy = 1;
    region.amplitude = 1000;
    region.pause = 1000;
    region.relaxThreshold = 5;
    region.relaxWindow = 60;
    region.relaxFilter = 1000;

    batParamAddRegionRow(region);
}

QVector<batparams_region_t> EnergyControlWnd::batParamRegionsGet()
{
    QVector<batparams_region_t> regions;

    for(int row = 0; row < batParamTable->rowCount(); row++)
    {
        batparams_region_t region;
        region.socHigh = batParamTable->item(row, 0) ? batParamTable->item(row, 0)->text().toDouble() : 0;
        region.socLow = batParamTable->item(row, 1) ? batParamTable->item(row, 1)->text().toDouble() : 0;
        region.accuracy = batParamTable->item(row, 2) ? batParamTable->item(row, 2)->text().toDouble() : 0;
        region.amplitude = batParamTable->item(row, 3) ? batParamTable->item(row, 3)->text().toDouble() : 0;
        region.pause = batParamTable->item(row, 4) ? batParamTable->item(row, 4)->text().toDouble() : 0;
        region.relaxThreshold = batParamTable->item(row, 5) ? batParamTable->item(row, 5)->text().toDouble() : 0;
        region.relaxWindow = batParamTable->item(row, 6) ? batParamTable->item(row, 6)->text().toDouble() : 0;
        region.relaxFilter = batParamTable->item(row, 7) ? batParamTable->item(row, 7)->text().toDouble() : 0;
        regions.append(region);
    }

    return regions;
}

void EnergyControlWnd::onBatParamAddRegion()
{
    int rows = batParamTable->rowCount();

    if(rows == 0)
    {
        batParamRegionsInit();
        return;
    }

    /*A new region continues the chain below the last one, so its upper boundary is the
      lower boundary of the last region and it reaches down to 0 %. The existing regions
      are left untouched, the user then edits the new lower boundary*/
    QVector<batparams_region_t> regions = batParamRegionsGet();
    batparams_region_t last = regions.last();

    batparams_region_t region = last;
    region.socHigh = last.socLow;
    region.socLow = 0;

    batParamAddRegionRow(region);
}

void EnergyControlWnd::onBatParamRemoveRegion()
{
    if(batParamTable->rowCount() <= 1) return;

    int row = batParamTable->currentRow();
    if(row < 0) row = batParamTable->rowCount() - 1;

    batParamTable->removeRow(row);
}

void EnergyControlWnd::onBatParamClearRegions()
{
    batParamRegionsInit();
    updateBatParamInfo();
}

void EnergyControlWnd::updateBatParamInfo()
{
    QString error;
    Waveform wave;
    unsigned int pulseDuration;

    if(!batParamCompute(batParamRegion0(), &pulseDuration, NULL, &error))
    {
        batParamInfoLabel->setText(error);
        return;
    }

    wave = buildBatParamWave();

    QString info = QString::number(pulseDuration) + " ms pulse, " +
                   QString::number(wave.getTotalDuration()) + " ms per pass";

    if(batParamRelaxationEnabled())
    {
        batparams_region_t region = batParamRegion0();
        info += " at most, pause ends on " + QString::number(region.relaxThreshold) +
                " mV in " + QString::number(region.relaxWindow) + " s";
    }

    if(batParamTable->rowCount() > 1) info += ", " + QString::number(batParamTable->rowCount()) + " SoC regions";

    info += ", runs until under voltage protection";

    batParamInfoLabel->setText(info);
}

bool EnergyControlWnd::batParamRelaxationEnabled()
{
    if(batParamRelaxCombo == NULL) return false;
    return batParamRelaxCombo->currentIndex() == 1;
}

void EnergyControlWnd::onBatParamChanged()
{
    updateBatParamInfo();
}

void EnergyControlWnd::onCustomWaveTableChanged()
{
    if(customWaveTableUpdating) return;
    updateCustomWaveInfo();
}

void EnergyControlWnd::onCustomWaveLibrarySelected(int index)
{
    Waveform wave;
    if(index <= 0) return;
    if(!WaveformLibrary::instance().get(getCustomWaveLibraryName(index), &wave)) return;
    fillCustomWaveTable(wave);
}

void EnergyControlWnd::onCustomWaveLoadFile()
{
    Waveform wave;
    QString error;
    QString path = QFileDialog::getOpenFileName(this, "Load wave file", QString(), "Wave files (*.txt *.wave);;All files (*)");
    if(path.isEmpty()) return;
    if(!wave.loadFromFile(path, &error))
    {
        QMessageBox::warning(this, "Load wave", error);
        return;
    }
    fillCustomWaveTable(wave);
    customWaveLibraryCombo->setCurrentIndex(0);
}

void EnergyControlWnd::onCustomWaveExportFile()
{
    Waveform wave = buildCustomWave();
    QString error;
    QString suggested;
    QString path;

    if(!wave.isValid())
    {
        QMessageBox::warning(this, "Export wave", "Wave table is empty");
        return;
    }
    suggested = wave.name.isEmpty() ? "wave.txt" : wave.name + ".txt";
    path = QFileDialog::getSaveFileName(this, "Export wave file", suggested, "Wave files (*.txt);;All files (*)");
    if(path.isEmpty()) return;
    if(!wave.saveToFile(path, &error))
    {
        QMessageBox::warning(this, "Export wave", error);
    }
}

void EnergyControlWnd::onCustomWaveAddRow()
{
    waveform_chunk_t chunk = Waveform::chunkDefault();
    int row = customWaveTable->currentRow();

    if(row >= 0)
    {
        /*Copy selected row as template and insert new row after it*/
        Waveform wave = buildCustomWave();
        chunk = wave.chunks[row];
        chunk.lastInGroup = false;
        row += 1;
    }
    addCustomWaveTableRow(chunk, row);
    updateCustomWaveInfo();
}

void EnergyControlWnd::onCustomWaveRemoveRow()
{
    QList<QTableWidgetSelectionRange> ranges = customWaveTable->selectedRanges();
    QList<int> rows;

    for(int i = 0; i < ranges.size(); i++)
    {
        for(int row = ranges[i].topRow(); row <= ranges[i].bottomRow(); row++)
        {
            if(!rows.contains(row))
            {
                rows.append(row);
            }
        }
    }
    if(rows.isEmpty() && customWaveTable->currentRow() >= 0)
    {
        rows.append(customWaveTable->currentRow());
    }

    /*Remove from bottom to top so remaining row indexes stay valid*/
    for(int row = customWaveTable->rowCount() - 1; row >= 0; row--)
    {
        if(rows.contains(row))
        {
            customWaveTable->removeRow(row);
        }
    }
    updateCustomWaveInfo();
}

void EnergyControlWnd::onCustomWaveClear()
{
    customWaveTable->setRowCount(0);
    updateCustomWaveInfo();
}

void EnergyControlWnd::onLoadWaveSave()
{
    Waveform wave;
    QString question;
    int index;

    switch(loadModeGet())
    {
    case LoadModeStandardWave:
        wave = buildStandardWave();
        if(!wave.isValid())
        {
            QMessageBox::warning(this, "Save wave", "Invalid wave parameters (period > 0, points >= 2)");
            return;
        }
        break;
    case LoadModeCustomWave:
        wave = buildCustomWave();
        if(wave.name.isEmpty())
        {
            QMessageBox::warning(this, "Save wave", "Please enter wave name");
            return;
        }
        if(!wave.isValid())
        {
            QMessageBox::warning(this, "Save wave", "Wave table is empty");
            return;
        }
        break;
    case LoadModeBatParamExtraction:
        {
            QString error;
            if(!batParamCompute(batParamRegion0(), NULL, NULL, &error))
            {
                QMessageBox::warning(this, "Save wave", error);
                return;
            }
        }
        wave = buildBatParamWave();
        {
            bool accepted = false;
            QString defaultName = wave.name;
            if(batParamLibraryCombo->currentIndex() > 0) defaultName = batParamLibraryCombo->currentText();
            QString name = QInputDialog::getText(this, "Save wave", "Wave name:",
                                                 QLineEdit::Normal, defaultName, &accepted);
            if(!accepted) return;
            name = name.trimmed();
            if(name.isEmpty())
            {
                QMessageBox::warning(this, "Save wave", "Please enter wave name");
                return;
            }
            wave.name = name;
        }
        break;
    case LoadModeStatic:
    default:
        return;
    }

    question = "Wave named \"" + wave.name + "\" will be saved for later use.";
    if(WaveformLibrary::instance().contains(wave.name))
    {
        question += "\nWave with the same name already exists and will be overwritten.";
    }
    question += "\nContinue?";
    if(QMessageBox::question(this, "Save wave", question) != QMessageBox::Yes) return;

    WaveformLibrary::instance().addOrReplace(wave);

    if(loadModeGet() == LoadModeCustomWave)
    {
        index = customWaveLibraryCombo->findText(wave.name);
        if(index >= 0)
        {
            customWaveLibraryCombo->setCurrentIndex(index);
        }
    }
}

void EnergyControlWnd::onCustomWaveDeleteFromLibrary()
{
    int index = customWaveLibraryCombo->currentIndex();
    QString name;

    if(index <= 0) return;
    name = getCustomWaveLibraryName(index);
    if(QMessageBox::question(this, "Delete wave", "Delete \"" + name + "\" from library?") != QMessageBox::Yes) return;
    WaveformLibrary::instance().remove(name);
}

void EnergyControlWnd::onLoadStatusChanged()
{
    statusControlButtons["LoadDisable"]->setChecked(!statusControlButtons["LoadDisable"]->isChecked());

    emit sigLoadStatusChanged(!loadStatus);
}

void EnergyControlWnd::onPPathStatusChanged()
{
    statusControlButtons["PPathDisable"]->setChecked(!statusControlButtons["PPathDisable"]->isChecked());

    emit sigPPathStatusChanged(!ppathStatus);
}

void EnergyControlWnd::onBatteryStatusChanged()
{
    statusControlButtons["BatteryDisable"]->setChecked(!statusControlButtons["BatteryDisable"]->isChecked());

    emit sigBatteryStatusChanged(!battStatus);
}

void EnergyControlWnd::onLoadSet()
{
    Waveform wave;

    switch(loadModeGet())
    {
    case LoadModeStatic:
        staticLoadCurrent = loadEntryEdits["Current"]->text().toInt();
        chdischDischargeCurrentSet(staticLoadCurrent);
        emit sigLoadCurrentChanged(staticLoadCurrent);
        break;
    case LoadModeStandardWave:
        wave = buildStandardWave();
        if(!wave.isValid())
        {
            QMessageBox::warning(this, "Warning", "Invalid wave parameters (period > 0, points >= 2)");
            return;
        }
        if(wave.chunks.size() > WAVEFORM_CHUNK_MAX_NO)
        {
            QMessageBox::warning(this, "Warning", "Wave exceeds maximum of " + QString::number(WAVEFORM_CHUNK_MAX_NO) + " chunks");
            return;
        }
        loadActiveWave = wave;
        emit sigLoadWaveChanged(wave);
        break;
    case LoadModeBatParamExtraction:
        {
            QString error;
            if(!batParamCompute(batParamRegion0(), NULL, NULL, &error))
            {
                QMessageBox::warning(this, "Warning", error);
                return;
            }
        }
        wave = buildBatParamWave();
        if(!waveMarkersConfirm(wave)) return;
        loadActiveWave = wave;
        {
            batparams_region_t region0 = batParamRegion0();
            emit sigBatParamCapacityChanged(loadEntryEdits["Battery Capacity"]->text().toDouble());
            emit sigBatParamRelaxationChanged(batParamRelaxationEnabled(),
                                              region0.relaxThreshold,
                                              region0.relaxWindow,
                                              region0.relaxFilter);
        }
        emit sigLoadWaveChanged(wave);
        break;
    case LoadModeCustomWave:
        wave = buildCustomWave();
        if(!wave.isValid())
        {
            QMessageBox::warning(this, "Warning", "Wave table is empty");
            return;
        }
        for(int i = 0; i < wave.chunks.size(); i++)
        {
            QString markerError;
            if(!Waveform::chunkMarkerValid(wave.chunks[i], &markerError))
            {
                QMessageBox::warning(this, "Warning", "Chunk " + QString::number(i + 1) + ": " + markerError);
                return;
            }
        }
        if(wave.chunks.size() > WAVEFORM_CHUNK_MAX_NO)
        {
            QMessageBox::warning(this, "Warning", "Wave exceeds maximum of " + QString::number(WAVEFORM_CHUNK_MAX_NO) + " chunks");
            return;
        }
        if(wave.name.isEmpty())
        {
            wave.name = "Unnamed custom wave";
        }
        if(!waveMarkersConfirm(wave)) return;
        loadActiveWave = wave;
        emit sigLoadWaveChanged(wave);
        break;
    }
}

void EnergyControlWnd::onLoadStartStop()
{
    if((uVoltage || oVoltage || oCurrent))
    {
        QMessageBox::warning(this, "Warning", "Unable to enable load. Please check protections!");
        return;
    }
    if(!loadStatus || !ppathStatus || !battStatus)
    {
        QMessageBox::warning(this, "Warning", "Load, PPath or Batt are disabled!");
        return;
    }
    mode = ModeLoad;
    if(loadModeGet() == LoadModeStatic)
    {
        emit sigLoadCurrentStatusChanged(!loadStartStopStatus);
    }
    else
    {
        if(!loadStartStopStatus && !loadActiveWave.isValid())
        {
            QMessageBox::warning(this, "Warning", "Wave is not set. Press Set first!");
            return;
        }
        emit sigLoadWaveStatusChanged(!loadStartStopStatus);
    }
}

/*Device reported that wave finished all repetitions: reset Start/Stop UI*/
void EnergyControlWnd::epEnabledStatusSet(bool enabled)
{
    epEnabled = enabled;
}

bool EnergyControlWnd::waveMarkersConfirm(Waveform wave)
{
    bool hasMarkers = false;

    for(int i = 0; i < wave.chunks.size(); i++)
    {
        if(Waveform::chunkHasMarker(wave.chunks[i]))
        {
            hasMarkers = true;
            break;
        }
    }
    if(!hasMarkers) return true;
    if(epEnabled) return true;

    return QMessageBox::warning(this, "Warning",
                                "Wave \"" + wave.name + "\" contains energy point markers, but \"Enable EP\" is not checked on device window.\n"
                                "Markers will not be received and shown on plots.\n\nContinue anyway?",
                                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes;
}

bool EnergyControlWnd::loadWaveStopped()
{
    switch(mode)
    {
    case ModeLoad:
        if(!loadStartStopStatus) return true;
        if(loadModeGet() == LoadModeStatic) return true;
        return loadCurrentStatusSet(false);
    case ModeChDisch:
        if(!chdischStartStopStatus) return true;
        if(chdischDischargeProfileGet() == LoadModeStatic) return true;
        if(chdischCycleSteps[chdischCurrentStepIndex].state != ChDschDischarge) return true;
        onChDschNextStep();
        return true;
    default:
        return true;
    }
}

void EnergyControlWnd::onLoadWaveClear()
{
    if(loadStartStopStatus && loadModeGet() != LoadModeStatic)
    {
        QMessageBox::warning(this, "Warning", "Stop the wave before clearing it");
        return;
    }
    loadActiveWave = Waveform();
    emit sigLoadWaveClear();
}

void EnergyControlWnd::onDischargeTimerTimeout()
{
    QTime startTime = loadTimeEdits["Discharge Start Time"]->time();
    QTime now = QTime::currentTime();

    int secondsElapsed = startTime.secsTo(now);
    if (secondsElapsed < 0)
        secondsElapsed = 0;

    QTime duration(0, 0, 0);
    duration = duration.addSecs(secondsElapsed);

    loadTimeEdits["Discharge Duration"]->setTime(duration);
}

void EnergyControlWnd::onChargerEntryChanged(const QString &)
{
    QLineEdit* senderEdit = qobject_cast<QLineEdit*>(sender());
    if (!senderEdit)
        return;

    for (const auto& key : chargerEntryEdits.keys()) {
        if (chargerEntryEdits[key] == senderEdit) {
            // Mark as changed
            chargerEntryChanged[key] = true;
            // Set text color to red
            QPalette palette = senderEdit->palette();
            palette.setColor(QPalette::Text, Qt::red);
            senderEdit->setPalette(palette);
            break;
        }
    }
}

void EnergyControlWnd::onChargingConfigSet()
{
    for (const auto& key : chargerEntryEdits.keys()) {
        if (chargerEntryChanged[key]) {
            QString text = chargerEntryEdits[key]->text();

            if (key == "Current") {
                bool ok = false;
                staticChargingCurrent = text.toInt(&ok);
                if (ok) {
                    chdischChargeCurrentSet(staticChargingCurrent);
                    emit sigChargingCurrentChanged(staticChargingCurrent);
                }
            }
            else if (key == "Term Voltage") {
                bool ok = false;
                staticChargingTermVoltage = text.toFloat(&ok);
                if (ok) {
                    emit sigChargingTermVoltageChanged(staticChargingTermVoltage);
                }
            }
            // After sending the signal, reset color and flag
            QPalette palette = chargerEntryEdits[key]->palette();
            palette.setColor(QPalette::Text, Qt::black);
            chargerEntryEdits[key]->setPalette(palette);

            chargerEntryChanged[key] = false;
        }
    }

    if (chargerTermCurrentChanged) {
        staticChargingTermCurrent = chargerTermCurrentCombo->currentData().toInt();
        emit sigChargingTermCurrentChanged(staticChargingTermCurrent);
        chargerTermCurrentChanged = false;
    }
}

void EnergyControlWnd::onChargingStartStop()
{
    if((uVoltage || oVoltage || oCurrent))
    {
        QMessageBox::warning(this, "Warning", "Unable to enable load. Please check protections!");
        return;
    }
    if(loadStatus)
    {
        QMessageBox::warning(this, "Warning", "Disable load");
        return;
    }
    mode = ModeCharge;
    emit sigChargingCurrentStatusChanged(!chargingStartStopStatus);
}

void EnergyControlWnd::onChDschDischargeRelaxTick()
{
    if (chdischDischargeRelaxRemaining == QTime(0, 0, 0)) {
        chdischDischargeRelaxTimer->stop();
        chdischDischargeRelaxDone();
        return;
    }
    chdischDischargeRelaxRemaining = chdischDischargeRelaxRemaining.addSecs(-1);
    chdischTimeEdits["Discharge Relax Timeout"]->setTime(chdischDischargeRelaxRemaining);
}

void EnergyControlWnd::onChDschChargeRelaxTick()
{
    if (chdischChargeRelaxRemaining == QTime(0, 0, 0)) {
        chdischChargeRelaxTimer->stop();
        chdischChargeRelaxDone();
        return;
    }

    chdischChargeRelaxRemaining = chdischChargeRelaxRemaining.addSecs(-1);
    chdischTimeEdits["Charge Relax Timeout"]->setTime(chdischChargeRelaxRemaining);
}

void EnergyControlWnd::onChDschChargingTimerTimeout()
{
    QTime startTime = chdischTimeEdits["Charge Start Time"]->time();
    QTime now = QTime::currentTime();

    int secondsElapsed = startTime.secsTo(now);
    if (secondsElapsed < 0)
        secondsElapsed = 0;

    QTime duration(0, 0, 0);
    duration = duration.addSecs(secondsElapsed);

    chdischTimeEdits["Charge Duration"]->setTime(duration);
}

void EnergyControlWnd::onChDschDischargeTimerTimeout()
{
    QTime startTime = chdischTimeEdits["Discharge Start Time"]->time();
    QTime now = QTime::currentTime();

    int secondsElapsed = startTime.secsTo(now);
    if (secondsElapsed < 0)
        secondsElapsed = 0;

    QTime duration(0, 0, 0);
    duration = duration.addSecs(secondsElapsed);

    chdischTimeEdits["Discharge Duration"]->setTime(duration);
}

void EnergyControlWnd::onChdischDirectionChanged()
{
    QButtonGroup *group = chdischDirectionGroups.value("Start with", nullptr);
    if (!group)
        return;

    QAbstractButton *selected = group->checkedButton();
    if (!selected)
        return;

    QString selectedText = selected->text();

    ChDschState dir, dirRelax, opp, oppRelax;
    if(selectedText == "Charge")
    {
        dir = ChDschCharge;      dirRelax = ChDschChargeRelax;
        opp = ChDschDischarge;   oppRelax = ChDschDischargeRelax;
    }
    else
    {
        dir = ChDschDischarge;   dirRelax = ChDschDischargeRelax;
        opp = ChDschCharge;      oppRelax = ChDschChargeRelax;
    }

    if(chdischInitEnabled)
    {
        /* Init performs 'dir' (uncounted) to bring the battery to the extreme.
           The counted cycle then starts at the relax that follows it. */
        chdischCycleSteps[0].state = dirRelax;
        chdischCycleSteps[1].state = opp;
        chdischCycleSteps[2].state = oppRelax;
        chdischCycleSteps[3].state = dir;
    }
    else
    {
        chdischCycleSteps[0].state = dir;
        chdischCycleSteps[1].state = dirRelax;
        chdischCycleSteps[2].state = opp;
        chdischCycleSteps[3].state = oppRelax;
    }
    for(int i = 0; i < 4; i++) chdischCycleSteps[i].status = StepUnknown;

    chdischInitState = dir;

    assignCycleStatusRowDirection(chdischCycleSteps);
    chdischCycleStartStep = chdischCycleSteps[0];
    chdischCycleStartStep.state = dir;

    if(chdischInitLabel) chdischInitLabel->setVisible(chdischInitEnabled);
    if(chdischInitArrow) chdischInitArrow->setVisible(chdischInitEnabled);
    chdischUpdateInitLabel(StepUnknown);
}

void EnergyControlWnd::onChdischInitToggled(bool enabled)
{
    chdischInitEnabled = enabled;
    onChdischDirectionChanged();
}

void EnergyControlWnd::onChDschConfigSet()
{

}

void EnergyControlWnd::onChDschNextStep()
{
    if(chdischInitActive)
    {
        chdischInitDone();
        return;
    }
    chdischDoneCurrentStep();
    chdischMoveToNextStep();
}

void EnergyControlWnd::onChDschStartStop()
{
    /* In cycle-table mode the discharge profile is taken per row from the
       library, so the top-form discharge profile is not validated here. */
    if(!chdischStartStopStatus && !chdischUseCycleTable && !chdischDischargeProfileValid()) return;
    mode = ModeChDisch;
    chdischStartStatusSet(!chdischStartStopStatus, chdischCycleStartStep.state);
}

void EnergyControlWnd::onChDschProfileChanged(const QString &profile)
{
    chdischStaticProfileWidget->setVisible(profile == "Static");
    chdischLibraryProfileWidget->setVisible(profile == "From Library");
}

LoadMode EnergyControlWnd::chdischDischargeProfileGet()
{
    if(chdischComboBoxEdits["Discharge Profile"]->currentText() == "From Library") return LoadModeCustomWave;
    return LoadModeStatic;
}

bool EnergyControlWnd::chdischDischargeIsBatParam()
{
    Waveform wave;
    if(chdischDischargeProfileGet() != LoadModeCustomWave) return false;
    if(!WaveformLibrary::instance().get(chdischComboBoxEdits["Discharge Wave"]->currentText(), &wave)) return false;
    return wave.batParam;
}

void EnergyControlWnd::chdischRefreshLibraryCombo()
{
    QString current = chdischComboBoxEdits["Discharge Wave"]->currentText();
    QStringList names = WaveformLibrary::instance().getNames();
    int index;

    chdischComboBoxEdits["Discharge Wave"]->blockSignals(true);
    chdischComboBoxEdits["Discharge Wave"]->clear();
    for(int i = 0; i < names.size(); i++)
    {
        chdischComboBoxEdits["Discharge Wave"]->addItem(names[i]);
    }
    index = chdischComboBoxEdits["Discharge Wave"]->findText(current);
    if(index < 0) index = 0;
    chdischComboBoxEdits["Discharge Wave"]->setCurrentIndex(index);
    chdischComboBoxEdits["Discharge Wave"]->blockSignals(false);
}

bool EnergyControlWnd::chdischDischargeProfileValid()
{
    Waveform wave;

    if(chdischDischargeProfileGet() == LoadModeStatic) return true;
    if(!WaveformLibrary::instance().get(chdischComboBoxEdits["Discharge Wave"]->currentText(), &wave))
    {
        QMessageBox::warning(this, "Warning", "Please select discharge wave from library");
        return false;
    }
    if(!wave.isValid())
    {
        QMessageBox::warning(this, "Warning", "Selected discharge wave is empty");
        return false;
    }
    return waveMarkersConfirm(wave);
}

void EnergyControlWnd::chdischDischargeStart()
{
    Waveform wave;

    if(chdischDischargeProfileGet() == LoadModeStatic)
    {
        emit sigLoadCurrentChanged(chdischEntryEdits["Discharge Current"]->text().toUInt());
        emit sigLoadCurrentStatusChanged(true);
        return;
    }

    if(!WaveformLibrary::instance().get(chdischComboBoxEdits["Discharge Wave"]->currentText(), &wave)) return;
    chdischActiveWave = wave;
    if(wave.batParam)
    {
        emit sigBatParamCapacityChanged(wave.batCapacity);
        emit sigBatParamRelaxationChanged(wave.batRelaxAdaptive, wave.batRelaxThreshold,
                                          wave.batRelaxWindow, wave.batRelaxFilter);
        emit sigBatParamExtractionRunning(true);
    }
    else
    {
        emit sigBatParamRelaxationChanged(false, 0, 0, 0);
        emit sigBatParamExtractionRunning(false);
    }
    emit sigLoadWaveChanged(wave);
    emit sigLoadWaveStatusChanged(true);
}

void EnergyControlWnd::chdischDischargeStop()
{
    if(chdischDischargeProfileGet() == LoadModeStatic)
    {
        emit sigLoadCurrentStatusChanged(false);
    }
    else
    {
        emit sigLoadWaveStatusChanged(false);
        if(chdischActiveWave.batParam)
        {
            emit sigBatParamExtractionRunning(false);
        }
    }
}

void EnergyControlWnd::onChDschWriteToFileToogled()
{
    bool checked = chdischCheckBox["Write To File"]->isChecked();
    for (QCheckBox *checkBox : chdischWriteToFileCheckBox) {
        if (checkBox)
        {
            checkBox->setVisible(checked);
            checkBox->setEnabled(checked);
        }
    }
    sigChDschWriteToFileToogled(checked);
}

void EnergyControlWnd::onChargingTimerTimeout()
{
    QTime startTime = chargerTimeEdits["Charging Start Time"]->time();
    QTime now = QTime::currentTime();

    int secondsElapsed = startTime.secsTo(now);
    if (secondsElapsed < 0)
        secondsElapsed = 0;

    QTime duration(0, 0, 0);
    duration = duration.addSecs(secondsElapsed);

    chargerTimeEdits["Charging Duration"]->setTime(duration);
}

void EnergyControlWnd::onResetProtection()
{
    emit sigResetProtection();
}

/* ===================== Charge/Discharge cycle program table ===================== */

QWidget* EnergyControlWnd::createCycleTableWidget()
{
    QWidget* container = new QWidget(this);
    QVBoxLayout* layout = new QVBoxLayout(container);
    layout->setContentsMargins(0, 0, 0, 0);

    QHBoxLayout* optionsRow = new QHBoxLayout();
    chdischCheckBox["Use Cycle Table"] = new QCheckBox("Use Cycle Table", this);
    chdischCheckBox["Write Each Cycle To Separate File"] = new QCheckBox("Write Each Cycle To Separate File", this);
    chdischCheckBox["Write Each Cycle To Separate File"]->setChecked(true);
    optionsRow->addWidget(chdischCheckBox["Use Cycle Table"]);
    optionsRow->addWidget(chdischCheckBox["Write Each Cycle To Separate File"]);
    optionsRow->addWidget(new QLabel("Cycle roll delay [s]:", this));
    chdischRollDelaySpin = new QSpinBox(this);
    chdischRollDelaySpin->setRange(0, 3600);
    chdischRollDelaySpin->setValue(0);
    chdischRollDelaySpin->setToolTip("Settle delay used around the per-cycle file roll (pause and settle). 0 = immediate.");
    optionsRow->addWidget(chdischRollDelaySpin);
    optionsRow->addStretch();
    layout->addLayout(optionsRow);

    chdischCycleTable = new QTableWidget(0, 8, this);
    QStringList headers = {"No", "Charge Current [mA]", "Term Voltage [V]", "Term Current", "Charge Relax [hh:mm:ss]", "Discharge Profile", "Discharge Relax [hh:mm:ss]", "Number of cycles"};
    chdischCycleTable->setHorizontalHeaderLabels(headers);
    chdischCycleTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    chdischCycleTable->verticalHeader()->setVisible(false);
    chdischCycleTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    chdischCycleTable->setSelectionMode(QAbstractItemView::SingleSelection);
    layout->addWidget(chdischCycleTable);

    QHBoxLayout* buttonsRow = new QHBoxLayout();
    chdischButtons["AddCycle"] = new QPushButton("Add Cycle", this);
    chdischButtons["RemoveCycle"] = new QPushButton("Remove Cycle", this);
    buttonsRow->addWidget(chdischButtons["AddCycle"]);
    buttonsRow->addWidget(chdischButtons["RemoveCycle"]);
    buttonsRow->addStretch();
    layout->addLayout(buttonsRow);

    chdischCycleStatusLabel = new QLabel("Idle", this);
    chdischCycleStatusLabel->setFrameShape(QFrame::StyledPanel);
    chdischCycleStatusLabel->setMinimumHeight(ENTRY_ROW_HEIGHT);
    layout->addWidget(chdischCycleStatusLabel);

    connect(chdischCheckBox["Use Cycle Table"], &QCheckBox::toggled, this, &EnergyControlWnd::onChdischUseCycleTableToggled);
    connect(chdischCheckBox["Write Each Cycle To Separate File"], &QCheckBox::toggled, this, &EnergyControlWnd::onChdischWriteEachCycleToggled);
    connect(chdischButtons["AddCycle"], &QPushButton::clicked, this, &EnergyControlWnd::onChdischAddCycleRowClicked);
    connect(chdischButtons["RemoveCycle"], &QPushButton::clicked, this, &EnergyControlWnd::onChdischRemoveCycleRowClicked);
    connect(chdischCycleTable, &QTableWidget::itemChanged, this, &EnergyControlWnd::onChdischCycleTableChanged);
    connect(chdischRollDelaySpin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int seconds){
        chdischCycleRollDelayMs = seconds * 1000;
        chdischSaveProgramToSettings();
    });

    return container;
}

void EnergyControlWnd::chdischAddCycleRow(int chargeCurrent, double termVoltage, int termCurrent, const QString& chargeRelax, const QString& profile, const QString& dischargeRelax, int repeat)
{
    if(chdischCycleTable == nullptr) return;

    int row = chdischCycleTable->rowCount();
    chdischCycleTable->insertRow(row);

    QTableWidgetItem* noItem = new QTableWidgetItem(QString::number(row + 1));
    noItem->setFlags(noItem->flags() & ~Qt::ItemIsEditable);
    noItem->setTextAlignment(Qt::AlignCenter);
    chdischCycleTable->setItem(row, 0, noItem);

    chdischCycleTable->setItem(row, 1, new QTableWidgetItem(QString::number(chargeCurrent)));
    chdischCycleTable->setItem(row, 2, new QTableWidgetItem(QString::number(termVoltage)));

    QComboBox* termCombo = new QComboBox(chdischCycleTable);
    termCombo->addItem("Disabled", 0);
    termCombo->addItem("5 %", 5);
    termCombo->addItem("10 %", 10);
    termCombo->addItem("20 %", 20);
    int termIdx = termCombo->findData(termCurrent);
    termCombo->setCurrentIndex(termIdx < 0 ? 0 : termIdx);
    connect(termCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int){ onChdischCycleTableChanged(); });
    chdischCycleTable->setCellWidget(row, 3, termCombo);

    QTimeEdit* chargeRelaxEdit = new QTimeEdit(chdischCycleTable);
    chargeRelaxEdit->setDisplayFormat("hh:mm:ss");
    chargeRelaxEdit->setTime(QTime::fromString(chargeRelax, "hh:mm:ss"));
    connect(chargeRelaxEdit, &QTimeEdit::timeChanged, this, [this](const QTime&){ onChdischCycleTableChanged(); });
    chdischCycleTable->setCellWidget(row, 4, chargeRelaxEdit);

    QComboBox* profileCombo = new QComboBox(chdischCycleTable);
    profileCombo->addItems(WaveformLibrary::instance().getNames());
    int profIdx = profileCombo->findText(profile);
    if(profIdx >= 0) profileCombo->setCurrentIndex(profIdx);
    connect(profileCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int){ onChdischCycleTableChanged(); });
    chdischCycleTable->setCellWidget(row, 5, profileCombo);

    QTimeEdit* dischargeRelaxEdit = new QTimeEdit(chdischCycleTable);
    dischargeRelaxEdit->setDisplayFormat("hh:mm:ss");
    dischargeRelaxEdit->setTime(QTime::fromString(dischargeRelax, "hh:mm:ss"));
    connect(dischargeRelaxEdit, &QTimeEdit::timeChanged, this, [this](const QTime&){ onChdischCycleTableChanged(); });
    chdischCycleTable->setCellWidget(row, 6, dischargeRelaxEdit);

    chdischCycleTable->setItem(row, 7, new QTableWidgetItem(QString::number(repeat)));
}

void EnergyControlWnd::chdischRefreshCycleTableNumbers()
{
    if(chdischCycleTable == nullptr) return;
    for(int row = 0; row < chdischCycleTable->rowCount(); row++)
    {
        QTableWidgetItem* item = chdischCycleTable->item(row, 0);
        if(item) item->setText(QString::number(row + 1));
    }
}

void EnergyControlWnd::chdischRefreshCycleTableProfiles()
{
    if(chdischCycleTable == nullptr) return;
    QStringList names = WaveformLibrary::instance().getNames();
    for(int row = 0; row < chdischCycleTable->rowCount(); row++)
    {
        QComboBox* combo = qobject_cast<QComboBox*>(chdischCycleTable->cellWidget(row, 5));
        if(!combo) continue;
        QString current = combo->currentText();
        combo->blockSignals(true);
        combo->clear();
        combo->addItems(names);
        int idx = combo->findText(current);
        if(idx >= 0) combo->setCurrentIndex(idx);
        combo->blockSignals(false);
    }
}

void EnergyControlWnd::chdischBuildProgramFromTable()
{
    chdischProgram.clear();
    if(chdischCycleTable == nullptr) return;

    for(int row = 0; row < chdischCycleTable->rowCount(); row++)
    {
        ChDschCycleDef def;
        def.chargeCurrent = chdischCycleTable->item(row, 1) ? chdischCycleTable->item(row, 1)->text().toInt() : 0;
        def.termVoltage   = chdischCycleTable->item(row, 2) ? chdischCycleTable->item(row, 2)->text().toDouble() : 0.0;

        QComboBox* termCombo = qobject_cast<QComboBox*>(chdischCycleTable->cellWidget(row, 3));
        def.termCurrent = termCombo ? termCombo->currentData().toInt() : 0;

        QTimeEdit* chargeRelaxEdit = qobject_cast<QTimeEdit*>(chdischCycleTable->cellWidget(row, 4));
        def.chargeRelax = chargeRelaxEdit ? chargeRelaxEdit->time().toString("hh:mm:ss") : QString("00:00:00");

        QComboBox* profileCombo = qobject_cast<QComboBox*>(chdischCycleTable->cellWidget(row, 5));
        def.dischargeProfile = profileCombo ? profileCombo->currentText() : QString();

        QTimeEdit* dischargeRelaxEdit = qobject_cast<QTimeEdit*>(chdischCycleTable->cellWidget(row, 6));
        def.dischargeRelax = dischargeRelaxEdit ? dischargeRelaxEdit->time().toString("hh:mm:ss") : QString("00:00:00");

        def.repeat = chdischCycleTable->item(row, 7) ? chdischCycleTable->item(row, 7)->text().toInt() : 1;
        if(def.repeat < 1) def.repeat = 1;

        chdischProgram.append(def);
    }
}

void EnergyControlWnd::chdischApplyCycleParams(const ChDschCycleDef& def)
{
    chdischEntryEdits["Charge Current"]->setText(QString::number(def.chargeCurrent));
    emit sigChargingCurrentChanged((unsigned int)def.chargeCurrent);
    emit sigChargingTermVoltageChanged((float)def.termVoltage);
    emit sigChargingTermCurrentChanged((unsigned int)def.termCurrent);

    /* Per-cycle relax times feed the global relax fields that the relax steps
       read when they start. */
    if(chdischTimeEdits.contains("Charge Relax Time"))
        chdischTimeEdits["Charge Relax Time"]->setTime(QTime::fromString(def.chargeRelax, "hh:mm:ss"));
    if(chdischTimeEdits.contains("Discharge Relax Time"))
        chdischTimeEdits["Discharge Relax Time"]->setTime(QTime::fromString(def.dischargeRelax, "hh:mm:ss"));

    /* Discharge profile comes from the library; force "From Library" mode and
       select the requested wave so the discharge step picks it up. */
    if(!def.dischargeProfile.isEmpty())
    {
        int pIdx = chdischComboBoxEdits["Discharge Profile"]->findText("From Library");
        if(pIdx >= 0) chdischComboBoxEdits["Discharge Profile"]->setCurrentIndex(pIdx);
        int wIdx = chdischComboBoxEdits["Discharge Wave"]->findText(def.dischargeProfile);
        if(wIdx >= 0) chdischComboBoxEdits["Discharge Wave"]->setCurrentIndex(wIdx);
    }
}

void EnergyControlWnd::chdischSetCycleStatus(const QString& text)
{
    if(chdischCycleStatusLabel) chdischCycleStatusLabel->setText(text);
}

void EnergyControlWnd::chdischStartInitAction()
{
    QTime now = QTime::currentTime();
    if(chdischCycleStartStep.state == ChDschCharge)
    {
        chdischTimeEdits["Charge Start Time"]->setEnabled(true);
        chdischTimeEdits["Charge Start Time"]->setTime(now);
        chdischTimeEdits["Discharge Start Time"]->setEnabled(false);
        chdischTimeEdits["Discharge Start Time"]->setTime(QTime(0,0,0));
        chdischTimeEdits["Charge Duration"]->setEnabled(true);
        chdischTimeEdits["Charge Duration"]->setTime(QTime(0,0,0));
        chdischTimeEdits["Discharge Duration"]->setEnabled(false);
        chdischTimeEdits["Discharge Duration"]->setTime(QTime(0,0,0));
        if(loadStatus)  onLoadStatusChanged();
        if(!ppathStatus) onPPathStatusChanged();
        emit sigChargingCurrentStatusChanged(true);
        chdischChargeTimer->start();
    }
    if(chdischCycleStartStep.state == ChDschDischarge)
    {
        chdischTimeEdits["Discharge Start Time"]->setEnabled(true);
        chdischTimeEdits["Discharge Start Time"]->setTime(now);
        chdischTimeEdits["Charge Start Time"]->setEnabled(false);
        chdischTimeEdits["Charge Start Time"]->setTime(QTime(0,0,0));
        chdischTimeEdits["Discharge Duration"]->setEnabled(true);
        chdischTimeEdits["Discharge Duration"]->setTime(QTime(0,0,0));
        chdischTimeEdits["Charge Duration"]->setEnabled(false);
        chdischTimeEdits["Charge Duration"]->setTime(QTime(0,0,0));
        if(!ppathStatus) onPPathStatusChanged();
        if(!loadStatus)
        {
            onLoadStatusChanged();
            //This is required because of hardware glitch
            onResetProtection();
        }
        chdischDischargeStart();
        chdischDischargeTimer->start();
    }
}

void EnergyControlWnd::chdischStartCycleStepsNow()
{
    emit sigChDschTimingInfo(QString("Cycle %1 start: %2")
            .arg(chdischGlobalCycleNo).arg(QTime::currentTime().toString("hh:mm:ss")));
    for(int i = 0; i < 4; i++) chdischCycleSteps[i].status = StepUnknown;
    chdischCurrentStepIndex = 0;
    chdischStartStep();
    chdischCycleSteps[chdischCurrentStepIndex].status = StepOngoing;
    chdischUpdateCycleStatusSteps(chdischCycleSteps);
}

void EnergyControlWnd::chdischBeginCountedCycle()
{
    /* Reset step bookkeeping immediately so no out-of-range index lingers while
       an (asynchronous) file roll is in progress. */
    for(int i = 0; i < 4; i++) chdischCycleSteps[i].status = StepUnknown;
    chdischCurrentStepIndex = 0;

    chdischGlobalCycleNo += 1;

    if(chdischUseCycleTable && chdischWriteEachCycleSeparate)
    {
        /* Timed file roll between cycles: pause -> settle -> stop+new dir ->
           settle -> start acquisition -> apply params -> start cycle steps.
           Driven by chdischCycleRollTimer / onChdischCycleRollTick. */
        chdischRollCycleNo = chdischGlobalCycleNo;
        chdischRollPhase = 0;
        chdischSetCycleStatus(QString("Cycle %1: pausing acquisition, settling...").arg(chdischRollCycleNo));
        emit sigChDschAcqControl(CHDSCH_ACQ_PAUSE, chdischRollCycleNo);
        chdischCycleRollTimer->start(chdischCycleRollDelayMs);
        return;
    }

    /* Single-file mode (or table disabled): no roll, no waits. */
    if(chdischUseCycleTable && chdischProgramRowIndex < chdischProgram.size())
    {
        chdischApplyCycleParams(chdischProgram[chdischProgramRowIndex]);
    }
    chdischSetCycleStatus(QString("Cycle %1: running").arg(chdischGlobalCycleNo));
    chdischStartCycleStepsNow();
}

void EnergyControlWnd::onChdischCycleRollTick()
{
    if(!chdischStartStopStatus) return;

    if(chdischRollPhase == 0)
    {
        /* Pause elapsed -> stop acquisition and create the new cycle directory. */
        chdischRollPhase = 1;
        chdischSetCycleStatus(QString("Cycle %1: stopping, creating directory, settling...").arg(chdischRollCycleNo));
        emit sigChDschAcqControl(CHDSCH_ACQ_STOPDIR, chdischRollCycleNo);
        chdischCycleRollTimer->start(chdischCycleRollDelayMs);
        return;
    }

    /* Settle elapsed -> start acquisition, then start init action or cycle. */
    emit sigChDschAcqControl(CHDSCH_ACQ_START, chdischRollCycleNo);

    if(chdischRollForInit)
    {
        chdischRollForInit = false;
        chdischSetCycleStatus("Init: running");
        chdischStartInitAction();
        return;
    }

    chdischSetCycleStatus(QString("Cycle %1: starting acquisition...").arg(chdischRollCycleNo));

    if(chdischUseCycleTable && chdischProgramRowIndex < chdischProgram.size())
    {
        chdischApplyCycleParams(chdischProgram[chdischProgramRowIndex]);
    }

    chdischSetCycleStatus(QString("Cycle %1: running").arg(chdischRollCycleNo));
    chdischStartCycleStepsNow();
}

QString EnergyControlWnd::chdischProgramInfoString()
{
    QString s;
    s += "-------\r\n";
    s += "Cycle program: enabled\r\n";
    s += QString("Init step: %1\r\n").arg(chdischInitEnabled ? "enabled" : "disabled");
    if(chdischInitEnabled)
        s += QString("Init direction: %1\r\n").arg(chdischInitState == ChDschCharge ? "Charge" : "Discharge");
    s += QString("Write each cycle separate: %1\r\n").arg(chdischWriteEachCycleSeparate ? 1 : 0);
    s += QString("Cycle program rows: %1\r\n").arg(chdischProgram.size());

    int globalNo = 0;
    for(int r = 0; r < chdischProgram.size(); r++)
    {
        const ChDschCycleDef& d = chdischProgram[r];
        for(int k = 0; k < d.repeat; k++)
        {
            globalNo++;
            s += QString("Cycle %1 dir: Cycles/Cycle%1\r\n").arg(globalNo);
            s += QString("Cycle %1 row: %2\r\n").arg(globalNo).arg(r + 1);
            s += QString("Cycle %1 charge current [mA]: %2\r\n").arg(globalNo).arg(d.chargeCurrent);
            s += QString("Cycle %1 term voltage [V]: %2\r\n").arg(globalNo).arg(d.termVoltage);
            s += QString("Cycle %1 term current [pct]: %2\r\n").arg(globalNo).arg(d.termCurrent);
            s += QString("Cycle %1 discharge profile: %2\r\n").arg(globalNo).arg(d.dischargeProfile);
            s += QString("Cycle %1 charge relax: %2\r\n").arg(globalNo).arg(d.chargeRelax);
            s += QString("Cycle %1 discharge relax: %2\r\n").arg(globalNo).arg(d.dischargeRelax);
        }
    }
    s += QString("Cycles total: %1\r\n").arg(globalNo);
    return s;
}

void EnergyControlWnd::chdischSaveProgramToSettings()
{
    QSettings settings;
    QJsonArray arr;
    if(chdischCycleTable)
    {
        for(int row = 0; row < chdischCycleTable->rowCount(); row++)
        {
            QJsonObject obj;
            obj["chargeCurrent"] = chdischCycleTable->item(row, 1) ? chdischCycleTable->item(row, 1)->text().toInt() : 0;
            obj["termVoltage"]   = chdischCycleTable->item(row, 2) ? chdischCycleTable->item(row, 2)->text().toDouble() : 0.0;
            QComboBox* termCombo = qobject_cast<QComboBox*>(chdischCycleTable->cellWidget(row, 3));
            obj["termCurrent"]   = termCombo ? termCombo->currentData().toInt() : 0;
            QTimeEdit* chargeRelaxEdit = qobject_cast<QTimeEdit*>(chdischCycleTable->cellWidget(row, 4));
            obj["chargeRelax"]   = chargeRelaxEdit ? chargeRelaxEdit->time().toString("hh:mm:ss") : QString("00:00:00");
            QComboBox* profileCombo = qobject_cast<QComboBox*>(chdischCycleTable->cellWidget(row, 5));
            obj["dischargeProfile"] = profileCombo ? profileCombo->currentText() : QString();
            QTimeEdit* dischargeRelaxEdit = qobject_cast<QTimeEdit*>(chdischCycleTable->cellWidget(row, 6));
            obj["dischargeRelax"] = dischargeRelaxEdit ? dischargeRelaxEdit->time().toString("hh:mm:ss") : QString("00:00:00");
            obj["repeat"]        = chdischCycleTable->item(row, 7) ? chdischCycleTable->item(row, 7)->text().toInt() : 1;
            arr.append(obj);
        }
    }
    settings.setValue("EnergyControl/CycleProgram", QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact)));
    settings.setValue("EnergyControl/UseCycleTable", chdischUseCycleTable);
    settings.setValue("EnergyControl/WriteEachCycleSeparate", chdischWriteEachCycleSeparate);
    settings.setValue("EnergyControl/CycleRollDelayMs", chdischCycleRollDelayMs);
}

void EnergyControlWnd::chdischLoadProgramFromSettings()
{
    QSettings settings;

    chdischUseCycleTable = settings.value("EnergyControl/UseCycleTable", false).toBool();
    chdischWriteEachCycleSeparate = settings.value("EnergyControl/WriteEachCycleSeparate", true).toBool();
    chdischCycleRollDelayMs = settings.value("EnergyControl/CycleRollDelayMs", 0).toInt();
    if(chdischRollDelaySpin)
    {
        chdischRollDelaySpin->blockSignals(true);
        chdischRollDelaySpin->setValue(chdischCycleRollDelayMs / 1000);
        chdischRollDelaySpin->blockSignals(false);
    }

    if(chdischCheckBox.contains("Use Cycle Table"))
    {
        chdischCheckBox["Use Cycle Table"]->blockSignals(true);
        chdischCheckBox["Use Cycle Table"]->setChecked(chdischUseCycleTable);
        chdischCheckBox["Use Cycle Table"]->blockSignals(false);
    }
    if(chdischCheckBox.contains("Write Each Cycle To Separate File"))
    {
        chdischCheckBox["Write Each Cycle To Separate File"]->blockSignals(true);
        chdischCheckBox["Write Each Cycle To Separate File"]->setChecked(chdischWriteEachCycleSeparate);
        chdischCheckBox["Write Each Cycle To Separate File"]->blockSignals(false);
    }

    if(chdischCycleTable)
    {
        chdischCycleTable->blockSignals(true);
        while(chdischCycleTable->rowCount() > 0) chdischCycleTable->removeRow(0);

        QJsonDocument doc = QJsonDocument::fromJson(settings.value("EnergyControl/CycleProgram").toString().toUtf8());
        if(doc.isArray())
        {
            QJsonArray arr = doc.array();
            for(const QJsonValue& v : arr)
            {
                QJsonObject obj = v.toObject();
                chdischAddCycleRow(obj["chargeCurrent"].toInt(),
                                   obj["termVoltage"].toDouble(),
                                   obj["termCurrent"].toInt(),
                                   obj["chargeRelax"].toString("00:00:00"),
                                   obj["dischargeProfile"].toString(),
                                   obj["dischargeRelax"].toString("00:00:00"),
                                   obj["repeat"].toInt(1));
            }
        }
        chdischCycleTable->blockSignals(false);
    }
}

void EnergyControlWnd::onChdischUseCycleTableToggled(bool enabled)
{
    chdischUseCycleTable = enabled;
    chdischSaveProgramToSettings();
}

void EnergyControlWnd::onChdischWriteEachCycleToggled(bool enabled)
{
    chdischWriteEachCycleSeparate = enabled;
    chdischSaveProgramToSettings();
}

void EnergyControlWnd::onChdischAddCycleRowClicked()
{
    chdischRefreshCycleTableProfiles();
    chdischAddCycleRow(100, 4.2, 0, "00:01:00", QString(), "00:01:00", 1);
    chdischSaveProgramToSettings();
}

void EnergyControlWnd::onChdischRemoveCycleRowClicked()
{
    if(chdischCycleTable == nullptr) return;
    int row = chdischCycleTable->currentRow();
    if(row < 0) row = chdischCycleTable->rowCount() - 1;
    if(row < 0) return;
    chdischCycleTable->removeRow(row);
    chdischRefreshCycleTableNumbers();
    chdischSaveProgramToSettings();
}

void EnergyControlWnd::onChdischCycleTableChanged()
{
    chdischSaveProgramToSettings();
}
