#include "publishdatasetwnd.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QScrollArea>
#include <QTabWidget>
#include <QComboBox>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QDateTimeEdit>
#include <QPushButton>
#include <QCheckBox>
#include <QLabel>
#include <QProgressBar>
#include <QPlainTextEdit>
#include <QListWidget>
#include <QFileDialog>
#include <QTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QFileInfoList>
#include <QTextStream>
#include <QCryptographicHash>
#include <QProcess>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QProgressDialog>
#include <QStandardPaths>
#include <QRegularExpression>
#include <QSettings>
#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QUrl>
#include <QUrlQuery>
#include <QDateTime>
#include <QMessageBox>
#include <QInputDialog>
#include <QApplication>
#include <qmath.h>

#define PUBLISH_SCHEMA_VERSION   "1.2.0"
#define PUBLISH_METADATA_FILE    "metadata.json"
#define PUBLISH_BASE_URL         "https://openept.net"

static void prvSetWidgetText(QWidget *w, const QString &value)
{
    if(QListWidget *lw = qobject_cast<QListWidget*>(w))
    {
        lw->clear();
        for(const QString &s : value.split(","))
            if(!s.trimmed().isEmpty()) lw->addItem(s.trimmed());
        return;
    }
    if(QDateTimeEdit *de = qobject_cast<QDateTimeEdit*>(w))
    {
        QDateTime dt = QDateTime::fromString(value, Qt::ISODate);
        if(!dt.isValid()) dt = QDateTime::currentDateTime();
        de->setDateTime(dt);
        return;
    }
    if(QComboBox *cb = qobject_cast<QComboBox*>(w))
    {
        int idx = cb->findText(value);
        if(idx < 0 && !value.isEmpty()) { cb->addItem(value); idx = cb->findText(value); }
        if(idx >= 0) cb->setCurrentIndex(idx);
        return;
    }
    if(QLineEdit *le = qobject_cast<QLineEdit*>(w)) { le->setText(value); return; }
    if(QPlainTextEdit *pe = qobject_cast<QPlainTextEdit*>(w)) { pe->setPlainText(value); return; }
}

static QString prvWidgetText(QWidget *w)
{
    if(QListWidget *lw = qobject_cast<QListWidget*>(w))
    {
        QStringList items;
        for(int i = 0; i < lw->count(); i++) items << lw->item(i)->text();
        return items.join(", ");
    }
    if(QDateTimeEdit *de = qobject_cast<QDateTimeEdit*>(w)) return de->dateTime().toString(Qt::ISODate);
    if(QComboBox *cb = qobject_cast<QComboBox*>(w)) return cb->currentText().trimmed();
    if(QLineEdit *le = qobject_cast<QLineEdit*>(w)) return le->text().trimmed();
    if(QPlainTextEdit *pe = qobject_cast<QPlainTextEdit*>(w)) return pe->toPlainText().trimmed();
    return QString();
}

PublishDatasetWnd::PublishDatasetWnd(const QString &aMeasurementDir, QWidget *parent) :
    QDialog(parent)
{
    measurementDir = aMeasurementDir;
    cancelRequested = false;
    dirty = false;
    netMgr = nullptr;
    currentReply = nullptr;
    upFile = nullptr;
    upBuffered = false;
    upPublished = false;
    upSize = 0;
    setWindowTitle("Publish / Zip dataset");
    setAttribute(Qt::WA_DeleteOnClose, false);
    resize(720, 760);

    QFile file(measurementDir + "/OpenEPT.txt");
    if(file.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        QTextStream in(&file);
        while(!in.atEnd())
        {
            QString line = in.readLine();
            int sep = line.indexOf(":");
            if(sep <= 0) continue;
            QString key = line.left(sep).trimmed();
            QString value = line.mid(sep + 1).trimmed();
            if(!summary.contains(key)) summary.insert(key, value);
        }
        file.close();
    }

    QString analysis = summaryValue(summary, "Analysis Type");
    if(analysis.contains("Batt", Qt::CaseInsensitive)) acquisitionType = "battery";
    else if(!analysis.isEmpty()) acquisitionType = "consumption";
    else acquisitionType = QDir(measurementDir + "/Cycles").exists() ? "battery" : "consumption";

    buildFields();
    buildUi();
    autofill();
    bool jsonLoaded = loadExistingJson();
    updateGroupVisibility();

    if(fieldText("measurement", "number_of_samples").isEmpty())
    {
        long long n = countSamples();
        if(n >= 0)
        {
            setFieldValue("measurement", "number_of_samples", QString::number(n));
            recomputeDuration();
        }
    }
    Q_UNUSED(jsonLoaded);

    QString folder = QFileInfo(measurementDir).fileName();
    QString candidate = measurementDir + "/" + folder + ".zip";
    if(!QFile::exists(candidate))
    {
        QStringList zips = QDir(measurementDir).entryList(QStringList() << "*.zip", QDir::Files, QDir::Time);
        if(!zips.isEmpty()) candidate = measurementDir + "/" + zips.first();
        else candidate.clear();
    }
    if(!candidate.isEmpty())
    {
        lastZipPath = candidate;
        uploadButton->setEnabled(true);
        setStatus("Existing archive found: " + QFileInfo(candidate).fileName(), 0);
    }

    loadPresetList();
    connectDirtyTracking();
}

bool PublishDatasetWnd::loadExistingJson()
{
    QFile f(measurementDir + "/" + PUBLISH_METADATA_FILE);
    if(!f.open(QIODevice::ReadOnly)) return false;
    QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    f.close();
    if(root.isEmpty()) return false;

    for(publish_field_t &fld : fields)
    {
        if(fld.widget == nullptr) continue;
        if(!root.contains(fld.group)) continue;
        QJsonObject g = root.value(fld.group).toObject();
        if(!g.contains(fld.key)) continue;
        QJsonValue v = g.value(fld.key);

        QString text;
        if(v.isBool()) text = v.toBool() ? "true" : "false";
        else if(v.isDouble())
            text = (fld.type == "int") ? QString::number((long long)v.toDouble())
                                       : QString::number(v.toDouble(), 'g', 10);
        else if(v.isArray())
        {
            QStringList parts;
            for(const QJsonValue &e : v.toArray()) parts << e.toString();
            text = parts.join(", ");
        }
        else text = v.toString();

        prvSetWidgetText(fld.widget, text);
    }
    return true;
}

void PublishDatasetWnd::connectDirtyTracking()
{
    for(const publish_field_t &fld : fields)
    {
        if(fld.widget == nullptr) continue;
        if(QComboBox *cb = qobject_cast<QComboBox*>(fld.widget))
            connect(cb, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int){ markDirty(); });
        else if(QLineEdit *le = qobject_cast<QLineEdit*>(fld.widget))
            connect(le, &QLineEdit::textEdited, this, [this](const QString&){ markDirty(); });
        else if(QPlainTextEdit *pe = qobject_cast<QPlainTextEdit*>(fld.widget))
            connect(pe, &QPlainTextEdit::textChanged, this, [this](){ markDirty(); });
        else if(QDateTimeEdit *de = qobject_cast<QDateTimeEdit*>(fld.widget))
            connect(de, &QDateTimeEdit::dateTimeChanged, this, [this](const QDateTime&){ markDirty(); });
    }
}

void PublishDatasetWnd::markDirty()
{
    if(dirty) return;
    dirty = true;

    if(!lastZipPath.isEmpty())
    {
        QFile::remove(lastZipPath);
        lastZipPath.clear();
        uploadButton->setEnabled(false);
        setStatus("Data changed — old archive removed. Regenerate the zip before upload.", 0);
    }
}

QString PublishDatasetWnd::summaryValue(const QMap<QString, QString> &map, const QString &key)
{
    if(map.contains(key)) return map.value(key);
    for(auto it = map.constBegin(); it != map.constEnd(); ++it)
        if(QString::compare(it.key(), key, Qt::CaseInsensitive) == 0) return it.value();
    return QString();
}

void PublishDatasetWnd::buildFields()
{
    fields.clear();

    auto add = [&](QString group, QString key, QString label, QString type, QString source,
                   bool required, QStringList allowed = QStringList(), QString unit = QString())
    {
        publish_field_t f;
        f.group = group; f.key = key; f.label = label; f.type = type; f.source = source;
        f.required = required; f.allowed = allowed; f.unit = unit; f.widget = nullptr;
        fields.append(f);
    };

    add("general", "title", "Title", "string", "user", true);
    add("general", "description", "Description", "text", "user", true);
    add("general", "author", "Author", "string", "user", true);
    add("general", "organization", "Organization", "string", "user", false);
    add("general", "acquisition_type", "Acquisition type", "enum", "automatic_or_user", true, QStringList() << "battery" << "consumption");
    add("general", "data_type", "Data type", "enum", "automatic", true, QStringList() << "raw_measurement" << "model");
    add("general", "license", "License", "enum", "user", true,
        QStringList() << "CC-BY-4.0" << "CC-BY-SA-4.0" << "CC-BY-NC-4.0" << "CC0-1.0"
                      << "ODbL-1.0" << "MIT" << "Apache-2.0" << "GPL-3.0-or-later" << "proprietary" << "other");
    add("general", "tags", "Tags (comma separated)", "array", "user", false);
    add("general", "related_publications", "Related publications", "array", "user", false);
    add("general", "external_links", "External links", "array", "user", false);
    add("general", "schema_version", "Schema version", "string", "automatic", true);
    add("general", "directory_structure_version", "Directory structure version", "string", "automatic", true);

    add("measurement", "measurement_date", "Measurement date", "date", "automatic_or_user", true);
    add("measurement", "acquisition_platform", "Acquisition platform", "enum", "automatic_or_user", true, QStringList() << "EPP" << "CLP" << "CHP" << "other");
    add("measurement", "hardware_version", "Hardware version", "string", "automatic_or_user", false);
    add("measurement", "firmware_version", "Firmware version", "string", "automatic", false);
    add("measurement", "software_version", "Software version", "string", "automatic", true);
    add("measurement", "sampling_rate", "Sampling rate", "number", "automatic_or_user", false, QStringList(), "Hz");
    add("measurement", "sampling_mode", "Sampling mode", "enum", "automatic", true, QStringList() << "fixed" << "variable");
    add("measurement", "duration", "Duration", "number", "automatic", true, QStringList(), "s");
    add("measurement", "number_of_samples", "Number of samples", "int", "automatic", true);
    add("measurement", "available_channels", "Available channels", "array", "automatic", true);
    add("measurement", "current_range", "Current range", "number", "automatic_or_user", false, QStringList(), "A");
    add("measurement", "voltage_range", "Voltage range", "number", "automatic_or_user", false, QStringList(), "V");
    add("measurement", "energy_points_available", "Energy points available", "bool", "automatic", true);
    add("measurement", "energy_points_enabled", "Energy points enabled", "bool", "automatic", false);
    add("measurement", "energy_points_count", "Energy points count", "int", "automatic", false);
    add("measurement", "ambient_temperature", "Ambient temperature", "number", "automatic_or_user", false, QStringList(), "degC");
    add("measurement", "calibration_information", "Calibration information", "string", "automatic_or_user", false);
    add("measurement", "setup_pictures", "Setup pictures", "images", "user", false);
    add("measurement", "setup_description", "Setup description", "text", "user", false);

    add("measurement_summary", "average_current", "Average current", "number", "automatic", false, QStringList(), "A");
    add("measurement_summary", "minimum_current", "Minimum current", "number", "automatic", false, QStringList(), "A");
    add("measurement_summary", "maximum_current", "Maximum current", "number", "automatic", false, QStringList(), "A");
    add("measurement_summary", "rms_current", "RMS current", "number", "automatic", false, QStringList(), "A");
    add("measurement_summary", "current_std", "Current std", "number", "automatic", false, QStringList(), "A");
    add("measurement_summary", "average_voltage", "Average voltage", "number", "automatic", false, QStringList(), "V");
    add("measurement_summary", "minimum_voltage", "Minimum voltage", "number", "automatic", false, QStringList(), "V");
    add("measurement_summary", "maximum_voltage", "Maximum voltage", "number", "automatic", false, QStringList(), "V");
    add("measurement_summary", "average_power", "Average power", "number", "automatic", false, QStringList(), "W");
    add("measurement_summary", "peak_power", "Peak power", "number", "automatic", false, QStringList(), "W");
    add("measurement_summary", "total_energy", "Total energy", "number", "automatic", false, QStringList(), "J");
    add("measurement_summary", "total_charge", "Total charge", "number", "automatic", false, QStringList(), "Ah");
    add("measurement_summary", "current_sign_convention", "Current sign convention", "enum", "automatic", true,
        QStringList() << "discharge_positive" << "charge_positive" << "load_positive");

    {
        add("battery", "manufacturer", "Manufacturer", "string", "user", false);
        add("battery", "battery_model", "Battery model", "string", "user", true);
        add("battery", "cell_id", "Cell id", "string", "user", false);
        add("battery", "chemistry", "Chemistry", "enum", "user", true,
            QStringList() << "Li-ion" << "Li-Po" << "LiFePO4" << "NiMH" << "lead-acid" << "other" << "unknown");
        add("battery", "form_factor", "Form factor", "string", "user", false);
        add("battery", "nominal_capacity", "Nominal capacity", "number", "user", false, QStringList(), "Ah");
        add("battery", "measured_capacity", "Measured capacity", "number", "automatic_or_user", false, QStringList(), "Ah");
        add("battery", "nominal_voltage", "Nominal voltage", "number", "user", false, QStringList(), "V");
        add("battery", "maximum_voltage", "Maximum voltage", "number", "user", false, QStringList(), "V");
        add("battery", "cutoff_voltage", "Cutoff voltage", "number", "user", false, QStringList(), "V");
        add("battery", "maximum_charge_current", "Maximum charge current", "number", "user", false, QStringList(), "A");
        add("battery", "maximum_discharge_current", "Maximum discharge current", "number", "user", false, QStringList(), "A");
        add("battery", "cell_configuration", "Cell configuration", "string", "user", false);
        add("battery", "cycle_count", "Cycle count (history)", "int", "automatic_or_user", false);
        add("battery", "state_of_health", "State of health", "number", "automatic_or_user", false, QStringList(), "%");
        add("battery", "battery_picture", "Battery picture", "image", "user", false);
        add("battery", "datasheet", "Datasheet (path/URL)", "string", "user", false);

        add("battery_measurement", "measurement_type", "Measurement type", "enum", "automatic_or_user", true,
            QStringList() << "charging" << "discharging" << "cycling" << "characterization" << "other");
        add("battery_measurement", "test_protocol", "Test protocol", "enum", "automatic_or_user", false,
            QStringList() << "CC" << "CC-CV" << "HPPC" << "pulse_train" << "GITT" << "custom");
        add("battery_measurement", "initial_soc", "Initial SoC", "number", "automatic_or_user", false, QStringList(), "%");
        add("battery_measurement", "final_soc", "Final SoC", "number", "automatic_or_user", false, QStringList(), "%");
        add("battery_measurement", "charge_current", "Charge current", "number", "automatic_or_user", false, QStringList(), "A");
        add("battery_measurement", "discharge_current", "Discharge current", "number", "automatic_or_user", false, QStringList(), "A");
        add("battery_measurement", "c_rate", "C-rate", "number", "automatic_or_user", false, QStringList(), "C");
        add("battery_measurement", "pulse_duration", "Pulse duration", "number", "automatic_or_user", false, QStringList(), "s");
        add("battery_measurement", "rest_duration", "Rest duration", "number", "automatic_or_user", false, QStringList(), "s");
        add("battery_measurement", "number_of_cycles", "Number of cycles", "int", "automatic", false);
        add("battery_measurement", "number_of_completed_cycles", "Completed cycles", "int", "automatic", false);
        add("battery_measurement", "battery_temperature", "Battery temperature", "number", "automatic_or_user", false, QStringList(), "degC");
        add("battery_measurement", "load_profile", "Load profile", "string", "automatic_or_user", false);
        add("battery_measurement", "termination_condition", "Termination condition", "string", "automatic_or_user", false);
    }
    {
        add("consumption", "dut_name", "DUT name", "string", "user", true);
        add("consumption", "dut_manufacturer", "DUT manufacturer", "string", "user", false);
        add("consumption", "dut_category", "DUT category", "string", "user", false);
        add("consumption", "processor", "Processor", "string", "user", false);
        add("consumption", "processor_frequency", "Processor frequency", "number", "user", false, QStringList(), "Hz");
        add("consumption", "operating_system", "Operating system", "string", "user", false);
        add("consumption", "supply_voltage", "Supply voltage", "number", "automatic_or_user", false, QStringList(), "V");
        add("consumption", "power_source", "Power source", "enum", "user", false, QStringList() << "battery" << "power_supply" << "other");
        add("consumption", "firmware_repository", "Firmware repository", "string", "user", false);
        add("consumption", "firmware_commit", "Firmware commit", "string", "user", false);
        add("consumption", "communication_interfaces", "Communication interfaces", "array", "user", false);
        add("consumption", "workload", "Workload", "string", "user", false);
        add("consumption", "operating_mode", "Operating mode", "string", "user", false);
        add("consumption", "dut_picture", "DUT picture", "image", "user", false);
        add("consumption", "dut_datasheet", "DUT datasheet (path/URL)", "string", "user", false);

        add("consumption_measurement", "measurement_type", "Measurement type", "enum", "user", true,
            QStringList() << "energy_profiling" << "benchmark" << "sleep_current" << "transient_analysis" << "other");
        add("consumption_measurement", "workload_type", "Workload type", "enum", "user", false,
            QStringList() << "periodic" << "continuous" << "event_driven");
        add("consumption_measurement", "operating_period", "Operating period", "number", "automatic_or_user", false, QStringList(), "s");
        add("consumption_measurement", "duty_cycle", "Duty cycle", "number", "automatic_or_user", false, QStringList(), "%");
        add("consumption_measurement", "number_of_operating_cycles", "Operating cycles", "int", "automatic_or_user", false);
        add("consumption_measurement", "payload_size", "Payload size", "int", "user", false, QStringList(), "bytes");
    }
}

void PublishDatasetWnd::buildUi()
{
    QVBoxLayout *mainLayout = new QVBoxLayout(this);

    QHBoxLayout *presetLayout = new QHBoxLayout();
    presetLayout->addWidget(new QLabel("Preset:", this));
    presetCombo = new QComboBox(this);
    presetLayout->addWidget(presetCombo, 1);
    QPushButton *presetSave = new QPushButton("Save as preset", this);
    QPushButton *presetDelete = new QPushButton("Delete preset", this);
    presetLayout->addWidget(presetSave);
    presetLayout->addWidget(presetDelete);
    mainLayout->addLayout(presetLayout);

    tabs = new QTabWidget(this);
    mainLayout->addWidget(tabs, 1);

    QStringList groupOrder;
    for(const publish_field_t &f : fields)
        if(!groupOrder.contains(f.group)) groupOrder.append(f.group);

    for(const QString &group : groupOrder)
    {
        QWidget *page = new QWidget();
        QFormLayout *form = new QFormLayout(page);

        for(int i = 0; i < fields.size(); i++)
        {
            if(fields[i].group != group) continue;
            publish_field_t &f = fields[i];

            QWidget *w = nullptr;
            QWidget *rowWidget = nullptr;
            if(f.type == "enum" || f.type == "bool")
            {
                QComboBox *cb = new QComboBox(page);
                if(!f.required || f.type == "bool") cb->addItem("");
                if(f.type == "bool") cb->addItems(QStringList() << "true" << "false");
                else cb->addItems(f.allowed);
                w = cb;
            }
            else if(f.type == "text")
            {
                QPlainTextEdit *pe = new QPlainTextEdit(page);
                pe->setMaximumHeight(60);
                w = pe;
            }
            else if(f.type == "date")
            {
                QDateTimeEdit *de = new QDateTimeEdit(page);
                de->setDisplayFormat("yyyy-MM-dd HH:mm:ss");
                de->setCalendarPopup(true);
                de->setDateTime(QDateTime::currentDateTime());
                w = de;
            }
            else if(f.type == "images")
            {
                QWidget *cont = new QWidget(page);
                QHBoxLayout *h = new QHBoxLayout(cont);
                h->setContentsMargins(0, 0, 0, 0);
                QListWidget *list = new QListWidget(cont);
                list->setMaximumHeight(90);
                list->setSelectionMode(QAbstractItemView::ExtendedSelection);
                QVBoxLayout *btns = new QVBoxLayout();
                QPushButton *addBtn = new QPushButton("Add images...", cont);
                QPushButton *remBtn = new QPushButton("Remove", cont);
                btns->addWidget(addBtn);
                btns->addWidget(remBtn);
                btns->addStretch();
                h->addWidget(list, 1);
                h->addLayout(btns);

                connect(addBtn, &QPushButton::clicked, this, [this, list](){
                    QStringList files = QFileDialog::getOpenFileNames(this, "Select images", QString(),
                        "Images (*.png *.jpg *.jpeg *.bmp *.gif);;All files (*)");
                    files.removeAll("");
                    if(files.isEmpty()) return;
                    list->addItems(files);
                    markDirty();
                });
                connect(remBtn, &QPushButton::clicked, this, [this, list](){
                    qDeleteAll(list->selectedItems());
                    markDirty();
                });
                w = list;
                rowWidget = cont;
            }
            else if(f.type == "image")
            {
                QWidget *cont = new QWidget(page);
                QHBoxLayout *h = new QHBoxLayout(cont);
                h->setContentsMargins(0, 0, 0, 0);
                QLineEdit *le = new QLineEdit(cont);
                le->setPlaceholderText("image copied to figures/ on Generate JSON");
                QPushButton *browse = new QPushButton("Browse...", cont);
                h->addWidget(le, 1);
                h->addWidget(browse);
                connect(browse, &QPushButton::clicked, this, [this, le](){
                    QString file = QFileDialog::getOpenFileName(this, "Select image", QString(),
                        "Images (*.png *.jpg *.jpeg *.bmp *.gif);;All files (*)");
                    if(file.isEmpty()) return;
                    le->setText(file);
                    markDirty();
                });
                w = le;
                rowWidget = cont;
            }
            else
            {
                w = new QLineEdit(page);
            }

            if(f.source == "automatic")
            {
                if(QLineEdit *le = qobject_cast<QLineEdit*>(w)) le->setReadOnly(true);
                else if(QPlainTextEdit *pe = qobject_cast<QPlainTextEdit*>(w)) pe->setReadOnly(true);
                else w->setEnabled(false);
            }

            QString label = f.label;
            if(!f.unit.isEmpty()) label += " [" + f.unit + "]";
            if(f.required) label = "* " + label;

            f.widget = w;
            form->addRow(label, rowWidget ? rowWidget : w);
        }

        QScrollArea *scroll = new QScrollArea(this);
        scroll->setWidgetResizable(true);
        scroll->setWidget(page);
        QString tabTitle = group;
        tabTitle.replace("_", " ");
        groupTabIndex[group] = tabs->addTab(scroll, tabTitle);
    }

    QWidget *filesPage = new QWidget();
    QVBoxLayout *filesLayout = new QVBoxLayout(filesPage);
    filesLayout->addWidget(new QLabel("The file manifest (paths, sizes, SHA-256) is generated automatically\n"
                                      "when you create the JSON or zip the measurement.", filesPage));
    filesLayout->addStretch();
    tabs->addTab(filesPage, "Files");

    QHBoxLayout *buttonLayout = new QHBoxLayout();
    QPushButton *statsButton = new QPushButton("Compute measurement statistics", this);
    QPushButton *jsonButton = new QPushButton("Generate JSON", this);
    compressCombo = new QComboBox(this);
    compressCombo->addItem("Fast (zip -1)", 1);
    compressCombo->addItem("Normal (smaller)", 6);
    compressCombo->addItem("Store (no compression)", 0);
    compressCombo->setToolTip("Compression level for the measurement zip. Fast is ~3x quicker; install 7z for multi-core speedup.");
    QPushButton *zipButton = new QPushButton("Zip measurement", this);
    uploadButton = new QPushButton("Upload to server", this);
    uploadButton->setEnabled(false);
    publishCheck = new QCheckBox("Publish publicly", this);
    QPushButton *closeButton = new QPushButton("Close", this);
    buttonLayout->addWidget(statsButton);
    buttonLayout->addStretch();
    buttonLayout->addWidget(jsonButton);
    buttonLayout->addWidget(compressCombo);
    buttonLayout->addWidget(zipButton);
    buttonLayout->addWidget(publishCheck);
    buttonLayout->addWidget(uploadButton);
    buttonLayout->addWidget(closeButton);
    mainLayout->addLayout(buttonLayout);

    QHBoxLayout *statusLayout = new QHBoxLayout();
    statusLabel = new QLabel("Idle", this);
    statusProgress = new QProgressBar(this);
    statusProgress->setFixedWidth(220);
    statusProgress->setRange(0, 100);
    statusProgress->setValue(0);
    cancelButton = new QPushButton("Cancel", this);
    cancelButton->setEnabled(false);
    statusLayout->addWidget(statusLabel, 1);
    statusLayout->addWidget(statusProgress);
    statusLayout->addWidget(cancelButton);
    mainLayout->addLayout(statusLayout);

    logEdit = new QPlainTextEdit(this);
    logEdit->setReadOnly(true);
    logEdit->setMaximumHeight(130);
    logEdit->setPlaceholderText("Action log...");
    mainLayout->addWidget(logEdit);

    connect(cancelButton, &QPushButton::clicked, this, [this](){ cancelRequested = true; });
    connect(cancelButton, &QPushButton::clicked, this, &PublishDatasetWnd::onUploadCancel);

    connect(presetCombo, SIGNAL(currentIndexChanged(int)), this, SLOT(onPresetSelected(int)));
    connect(presetSave, SIGNAL(clicked()), this, SLOT(onPresetSave()));
    connect(presetDelete, SIGNAL(clicked()), this, SLOT(onPresetDelete()));
    connect(statsButton, SIGNAL(clicked()), this, SLOT(onComputeStatistics()));
    connect(jsonButton, SIGNAL(clicked()), this, SLOT(onGenerateJson()));
    connect(zipButton, SIGNAL(clicked()), this, SLOT(onZipMeasurement()));
    connect(uploadButton, SIGNAL(clicked()), this, SLOT(onUploadToServer()));
    connect(closeButton, SIGNAL(clicked()), this, SLOT(accept()));

    publish_field_t *acq = field("general", "acquisition_type");
    if(acq != nullptr && acq->widget != nullptr)
        connect(qobject_cast<QComboBox*>(acq->widget), SIGNAL(currentIndexChanged(int)), this, SLOT(onAcquisitionTypeChanged()));

    publish_field_t *rate = field("measurement", "sampling_rate");
    if(rate != nullptr && rate->widget != nullptr)
        connect(qobject_cast<QLineEdit*>(rate->widget), SIGNAL(textChanged(QString)), this, SLOT(recomputeDuration()));
}

void PublishDatasetWnd::setStatus(const QString &text, int percent)
{
    statusLabel->setText(text);
    if(percent == -1) statusProgress->setRange(0, 0);
    else if(percent >= 0) { statusProgress->setRange(0, 100); statusProgress->setValue(percent); }
    QApplication::processEvents();
}

bool PublishDatasetWnd::groupApplies(const QString &group) const
{
    QString type;
    for(const publish_field_t &f : fields)
        if(f.group == "general" && f.key == "acquisition_type" && f.widget != nullptr) type = prvWidgetText(f.widget);
    if(type.isEmpty()) type = acquisitionType;

    if(group == "battery" || group == "battery_measurement") return type == "battery";
    if(group == "consumption" || group == "consumption_measurement") return type == "consumption";
    return true;
}

void PublishDatasetWnd::updateGroupVisibility()
{
    for(auto it = groupTabIndex.constBegin(); it != groupTabIndex.constEnd(); ++it)
        tabs->setTabVisible(it.value(), groupApplies(it.key()));
}

void PublishDatasetWnd::onAcquisitionTypeChanged()
{
    updateGroupVisibility();
}

publish_field_t* PublishDatasetWnd::field(const QString &group, const QString &key)
{
    for(int i = 0; i < fields.size(); i++)
        if(fields[i].group == group && fields[i].key == key) return &fields[i];
    return nullptr;
}

void PublishDatasetWnd::setFieldValue(const QString &group, const QString &key, const QString &value)
{
    publish_field_t *f = field(group, key);
    if(f == nullptr || f->widget == nullptr) return;
    prvSetWidgetText(f->widget, value);
}

QString PublishDatasetWnd::fieldText(const QString &group, const QString &key) const
{
    for(const publish_field_t &f : fields)
        if(f.group == group && f.key == key && f.widget != nullptr) return prvWidgetText(f.widget);
    return QString();
}

void PublishDatasetWnd::autofill()
{
    setFieldValue("general", "acquisition_type", acquisitionType);
    setFieldValue("general", "data_type", "raw_measurement");
    setFieldValue("general", "schema_version", PUBLISH_SCHEMA_VERSION);

    QString dirVer = summaryValue(summary, "Directory structure version");
    setFieldValue("general", "directory_structure_version", dirVer.isEmpty() ? QString("1") : dirVer);

    QString iso = summaryValue(summary, "Acquisition start ISO");
    setFieldValue("measurement", "measurement_date", iso);
    setFieldValue("measurement", "acquisition_platform", summaryValue(summary, "Acquisition platform").isEmpty() ? QString("EPP") : summaryValue(summary, "Acquisition platform"));
    setFieldValue("measurement", "firmware_version", summaryValue(summary, "Firmware version"));
    QString sw = summaryValue(summary, "OpenEPT version");
    setFieldValue("measurement", "software_version", sw.isEmpty() ? QString(APP_VERSION) : sw);
    setFieldValue("measurement", "sampling_rate", summaryValue(summary, "Sampling rate [Hz]"));
    setFieldValue("measurement", "sampling_mode", "fixed");
    setFieldValue("measurement", "available_channels", "voltage, current");

    QString epEnabled = summaryValue(summary, "EP Enabled");
    if(!epEnabled.isEmpty()) setFieldValue("measurement", "energy_points_enabled", epEnabled == "1" ? "true" : "false");

    long epCount = 0;
    {
        QStringList epFiles;
        if(QFile::exists(measurementDir + "/ep.csv")) epFiles << measurementDir + "/ep.csv";
        QDir cyclesDir(measurementDir + "/Cycles");
        if(cyclesDir.exists())
            for(const QFileInfo &fi : cyclesDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot))
                if(QFile::exists(fi.absoluteFilePath() + "/ep.csv")) epFiles << fi.absoluteFilePath() + "/ep.csv";

        for(const QString &path : epFiles)
        {
            QFile f(path);
            if(!f.open(QIODevice::ReadOnly | QIODevice::Text)) continue;
            QTextStream in(&f);
            while(!in.atEnd())
            {
                QString line = in.readLine().trimmed();
                if(line.isEmpty()) continue;
                QStringList parts = line.split(",");
                if(parts.size() >= 2 && parts.last().trimmed().toLongLong() > 0 && !parts.first().isEmpty()
                   && parts.first().at(0).isLetter()) epCount++;
            }
            f.close();
        }
    }
    setFieldValue("measurement", "energy_points_count", QString::number(epCount));
    setFieldValue("measurement", "energy_points_available", epCount > 0 ? "true" : "false");

    setFieldValue("measurement_summary", "current_sign_convention", "discharge_positive");

    {
        QString capMah = summaryValue(summary, "Battery capacity [mAh]");
        if(!capMah.isEmpty())
            setFieldValue("battery", "nominal_capacity", QString::number(capMah.toDouble() / 1000.0, 'f', 6));

        QDir cyclesDir(measurementDir + "/Cycles");
        if(cyclesDir.exists())
        {
            int n = cyclesDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot).size();
            setFieldValue("battery_measurement", "number_of_cycles", QString::number(n));
            setFieldValue("battery_measurement", "measurement_type", "cycling");
        }
        else
        {
            setFieldValue("battery_measurement", "measurement_type", "characterization");
        }

        QString chg = summaryValue(summary, "Cycle 1 charge current [mA]");
        if(!chg.isEmpty())
            setFieldValue("battery_measurement", "charge_current", QString::number(chg.toDouble() / 1000.0, 'f', 6));
    }

    QString author = QString(qgetenv("USER"));
    if(!author.isEmpty()) setFieldValue("general", "author", author);
}

QStringList PublishDatasetWnd::sampleFiles() const
{
    QStringList vcFiles;
    QDir cyclesDir(measurementDir + "/Cycles");
    if(cyclesDir.exists())
    {
        QFileInfoList cycleDirs = cyclesDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        for(const QFileInfo &fi : cycleDirs)
            if(QFile::exists(fi.absoluteFilePath() + "/vc.csv")) vcFiles << fi.absoluteFilePath() + "/vc.csv";
    }
    if(vcFiles.isEmpty() && QFile::exists(measurementDir + "/vc.csv"))
        vcFiles << measurementDir + "/vc.csv";
    return vcFiles;
}

long long PublishDatasetWnd::countSamples()
{
    QStringList vcFiles = sampleFiles();
    if(vcFiles.isEmpty()) return -1;

    QProgressDialog progress("Counting samples...", "Cancel", 0, vcFiles.size(), this);
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(0);

    long long total = 0;
    for(int fi = 0; fi < vcFiles.size(); fi++)
    {
        progress.setValue(fi);
        QApplication::processEvents();
        if(progress.wasCanceled()) return -1;

        QFile f(vcFiles[fi]);
        if(!f.open(QIODevice::ReadOnly)) continue;
        long long lines = 0;
        while(!f.atEnd())
        {
            QByteArray block = f.read(1 << 20);
            lines += block.count('\n');
        }
        if(lines >= 2) lines -= 2;
        total += lines;
        f.close();
    }
    progress.setValue(vcFiles.size());
    return total;
}

void PublishDatasetWnd::recomputeDuration()
{
    double rate = fieldText("measurement", "sampling_rate").toDouble();
    long long n = fieldText("measurement", "number_of_samples").toLongLong();
    if(rate > 0 && n > 0)
        setFieldValue("measurement", "duration", QString::number((double)n / rate, 'f', 3));
}

void PublishDatasetWnd::onComputeStatistics()
{
    QStringList vcFiles = sampleFiles();
    if(vcFiles.isEmpty())
    {
        QMessageBox::warning(this, "Statistics", "No vc.csv sample files found.");
        return;
    }

    double samplingPeriodMs = summaryValue(summary, "Sampling period [ms]").toDouble();

    QProgressDialog progress("Computing statistics...", "Cancel", 0, vcFiles.size(), this);
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(0);

    long long count = 0;
    double sumI = 0, sumI2 = 0, minI = 1e18, maxI = -1e18;
    double sumV = 0, sumV2 = 0, minV = 1e18, maxV = -1e18;
    double sumP = 0, peakP = -1e18, sumPForEnergy = 0;

    for(int fi = 0; fi < vcFiles.size(); fi++)
    {
        progress.setValue(fi);
        progress.setLabelText(QString("Computing statistics (%1/%2)...").arg(fi + 1).arg(vcFiles.size()));
        QApplication::processEvents();
        if(progress.wasCanceled()) return;

        QFile f(vcFiles[fi]);
        if(!f.open(QIODevice::ReadOnly | QIODevice::Text)) continue;
        QTextStream in(&f);
        while(!in.atEnd())
        {
            QString line = in.readLine();
            QStringList parts = line.split(",");
            if(parts.size() < 4) continue;
            bool okV = false, okI = false;
            double v = parts[0].toDouble(&okV);
            double iMa = parts[2].toDouble(&okI);
            if(!okV || !okI) continue;
            double iA = iMa / 1000.0;
            double p = v * iA;

            count++;
            sumI += iA; sumI2 += iA * iA;
            if(iA < minI) minI = iA;
            if(iA > maxI) maxI = iA;
            sumV += v; sumV2 += v * v;
            if(v < minV) minV = v;
            if(v > maxV) maxV = v;
            sumP += p;
            sumPForEnergy += p;
            if(p > peakP) peakP = p;
        }
        f.close();
    }
    progress.setValue(vcFiles.size());

    if(count == 0)
    {
        QMessageBox::warning(this, "Statistics", "No valid samples parsed.");
        return;
    }

    double avgI = sumI / count;
    double avgV = sumV / count;
    double rmsI = qSqrt(sumI2 / count);
    double stdI = qSqrt(qMax(0.0, sumI2 / count - avgI * avgI));
    double avgP = sumP / count;

    setFieldValue("measurement", "number_of_samples", QString::number(count));
    setFieldValue("measurement_summary", "average_current", QString::number(avgI, 'g', 8));
    setFieldValue("measurement_summary", "minimum_current", QString::number(minI, 'g', 8));
    setFieldValue("measurement_summary", "maximum_current", QString::number(maxI, 'g', 8));
    setFieldValue("measurement_summary", "rms_current", QString::number(rmsI, 'g', 8));
    setFieldValue("measurement_summary", "current_std", QString::number(stdI, 'g', 8));
    setFieldValue("measurement_summary", "average_voltage", QString::number(avgV, 'g', 8));
    setFieldValue("measurement_summary", "minimum_voltage", QString::number(minV, 'g', 8));
    setFieldValue("measurement_summary", "maximum_voltage", QString::number(maxV, 'g', 8));
    setFieldValue("measurement_summary", "average_power", QString::number(avgP, 'g', 8));
    setFieldValue("measurement_summary", "peak_power", QString::number(peakP, 'g', 8));

    if(samplingPeriodMs > 0)
    {
        double dtS = samplingPeriodMs / 1000.0;
        double durationS = count * dtS;
        double chargeAh = sumI * dtS / 3600.0;
        double energyJ = sumPForEnergy * dtS;
        setFieldValue("measurement", "duration", QString::number(durationS, 'f', 3));
        setFieldValue("measurement_summary", "total_charge", QString::number(chargeAh, 'g', 8));
        setFieldValue("measurement_summary", "total_energy", QString::number(energyJ, 'g', 8));
    }
    else
    {
        recomputeDuration();
        QMessageBox::information(this, "Statistics",
                                "Samples and sample-based statistics computed.\n"
                                "Total charge and total energy need the sampling period\n"
                                "(absent in this legacy OpenEPT.txt); duration is derived from the\n"
                                "sampling rate if you enter it.");
    }
}

QString PublishDatasetWnd::fileRole(const QString &relPath) const
{
    QString name = QFileInfo(relPath).fileName().toLower();
    if(name == "vc.csv" || name == "cons.csv") return "raw_data";
    if(name == "ep.csv") return "energy_points";
    if(name.endsWith(".png") || name.endsWith(".jpg") || name.endsWith(".jpeg")) return "setup_picture";
    if(name == "openept.txt" || name.endsWith(".json") || name.endsWith(".md")) return "documentation";
    return "other";
}

QJsonObject PublishDatasetWnd::buildFilesManifest(qint64 *totalSize, bool computeHashes)
{
    QJsonObject filesObj;
    QJsonArray items;
    qint64 total = 0;

    QDir root(measurementDir);
    QDirIterator it(measurementDir, QDir::Files, QDirIterator::Subdirectories);
    QStringList paths;
    while(it.hasNext()) paths << it.next();
    paths.sort();

    cancelRequested = false;
    cancelButton->setEnabled(computeHashes);

    for(int i = 0; i < paths.size(); i++)
    {
        if(computeHashes && cancelRequested) break;

        QFileInfo fi(paths[i]);
        if(fi.fileName() == PUBLISH_METADATA_FILE) continue;
        if(fi.suffix().toLower() == "zip") continue;

        QString rel = root.relativeFilePath(paths[i]);
        QJsonObject item;
        item["path"] = rel;
        item["role"] = fileRole(rel);
        item["format"] = fi.suffix().toLower();
        item["size"] = (double)fi.size();
        total += fi.size();

        if(computeHashes)
        {
            setStatus(QString("Hashing (%1/%2): %3").arg(i + 1).arg(paths.size()).arg(fi.fileName()),
                      (int)((i + 1) * 100 / qMax(1, paths.size())));
            QFile f(paths[i]);
            if(f.open(QIODevice::ReadOnly))
            {
                QCryptographicHash hash(QCryptographicHash::Sha256);
                while(!f.atEnd())
                {
                    hash.addData(f.read(1 << 20));
                    if(cancelRequested) break;
                    QApplication::processEvents();
                }
                item["sha256"] = QString(hash.result().toHex());
                f.close();
            }
        }
        items.append(item);
    }
    cancelButton->setEnabled(false);

    filesObj["items"] = items;
    filesObj["total_size"] = (double)total;
    if(totalSize) *totalSize = total;
    return filesObj;
}

QString PublishDatasetWnd::copyImageToFigures(const QString &src)
{
    QString s = src.trimmed();
    if(s.isEmpty()) return QString();

    QFileInfo fi(s);
    if(fi.isRelative()) return s;
    if(!fi.exists()) return QString();

    QDir().mkpath(measurementDir + "/figures");
    QString dest = "figures/" + fi.fileName();
    QString destAbs = measurementDir + "/" + dest;

    if(QFileInfo(destAbs).absoluteFilePath() != fi.absoluteFilePath())
    {
        if(QFile::exists(destAbs)) QFile::remove(destAbs);
        QFile::copy(s, destAbs);
    }
    return dest;
}

QJsonObject PublishDatasetWnd::collectMetadata(bool *ok, QStringList *missingRequired)
{
    QJsonObject root;
    QMap<QString, QJsonObject> groups;

    for(const publish_field_t &f : fields)
    {
        if(f.widget == nullptr) continue;
        if(!groupApplies(f.group)) continue;
        QString text = prvWidgetText(f.widget);

        if(text.isEmpty())
        {
            if(f.required && missingRequired) missingRequired->append(f.group + "." + f.key);
            continue;
        }

        QJsonValue value;
        if(f.type == "bool") value = (text == "true");
        else if(f.type == "number") value = text.toDouble();
        else if(f.type == "int") value = (double)text.toLongLong();
        else if(f.type == "array")
        {
            QJsonArray arr;
            for(const QString &part : text.split(","))
                if(!part.trimmed().isEmpty()) arr.append(part.trimmed());
            value = arr;
        }
        else if(f.type == "image")
        {
            QString rel = copyImageToFigures(text);
            if(rel.isEmpty()) continue;
            value = rel;
        }
        else if(f.type == "images")
        {
            QJsonArray arr;
            for(const QString &part : text.split(","))
            {
                QString rel = copyImageToFigures(part);
                if(!rel.isEmpty()) arr.append(rel);
            }
            if(arr.isEmpty()) continue;
            value = arr;
        }
        else value = text;

        groups[f.group].insert(f.key, value);
    }

    if(groupApplies("battery_measurement"))
    {
        QDir cyclesDir(measurementDir + "/Cycles");
        if(cyclesDir.exists())
        {
            QJsonArray cycles;
            QFileInfoList cycleDirs = cyclesDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
            int index = 1;
            QDir root2(measurementDir);
            for(const QFileInfo &cd : cycleDirs)
            {
                QJsonObject cyc;
                cyc["cycle_index"] = index++;
                QJsonArray cfiles;
                for(const QFileInfo &cf : QDir(cd.absoluteFilePath()).entryInfoList(QDir::Files))
                    cfiles.append(root2.relativeFilePath(cf.absoluteFilePath()));
                cyc["files"] = cfiles;
                cyc["completed"] = true;
                cycles.append(cyc);
            }
            groups["battery_measurement"].insert("cycles", cycles);
        }
    }

    QStringList groupOrder;
    for(const publish_field_t &f : fields)
        if(!groupOrder.contains(f.group)) groupOrder.append(f.group);
    for(const QString &g : groupOrder)
        if(groups.contains(g) && groupApplies(g)) root.insert(g, groups[g]);

    if(ok) *ok = true;
    return root;
}

void PublishDatasetWnd::onGenerateJson()
{
    bool ok = false;
    QStringList missing;
    QJsonObject meta = collectMetadata(&ok, &missing);

    if(!missing.isEmpty())
    {
        QMessageBox::StandardButton r = QMessageBox::question(this, "Missing required fields",
            "The following required fields are empty:\n\n" + missing.join("\n") +
            "\n\nGenerate JSON anyway?", QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if(r != QMessageBox::Yes) return;
    }

    setStatus("Generating JSON: building file manifest (SHA-256)...", -1);
    qint64 total = 0;
    meta.insert("files", buildFilesManifest(&total, true));

    setStatus("Generating JSON: writing " + QString(PUBLISH_METADATA_FILE) + "...", 100);
    QJsonDocument doc(meta);
    QFile out(measurementDir + "/" + PUBLISH_METADATA_FILE);
    if(!out.open(QIODevice::WriteOnly | QIODevice::Text))
    {
        setStatus("Generate JSON failed.", 0);
        QMessageBox::critical(this, "Generate JSON", "Unable to write " + QString(PUBLISH_METADATA_FILE));
        return;
    }
    out.write(doc.toJson(QJsonDocument::Indented));
    out.close();

    setStatus(QString(PUBLISH_METADATA_FILE) + " written.", 100);
    QMessageBox::information(this, "Generate JSON",
                            QString(PUBLISH_METADATA_FILE) + " written to the measurement directory.");
}

void PublishDatasetWnd::onZipMeasurement()
{
    onGenerateJson();
    if(!QFile::exists(measurementDir + "/" + PUBLISH_METADATA_FILE)) return;

    QFileInfo dirInfo(measurementDir);
    QString parent = dirInfo.absolutePath();
    QString folder = dirInfo.fileName();
    QString zipName = folder + ".zip";
    QString zipPath = measurementDir + "/" + zipName;
    QString tmpZip = QDir::tempPath() + "/openept_" + folder + ".zip";

    if(QFile::exists(zipPath)) QFile::remove(zipPath);
    if(QFile::exists(tmpZip)) QFile::remove(tmpZip);

    int totalFiles = 0;
    {
        QDirIterator cit(measurementDir, QDir::Files, QDirIterator::Subdirectories);
        while(cit.hasNext()) { cit.next(); if(QFileInfo(cit.filePath()).suffix().toLower() != "zip") totalFiles++; }
    }
    if(totalFiles < 1) totalFiles = 1;

    {
        QStringList big;
        QDirIterator bit(measurementDir, QDir::Files, QDirIterator::Subdirectories);
        while(bit.hasNext())
        {
            bit.next();
            QFileInfo fi(bit.filePath());
            if(fi.suffix().toLower() == "zip") continue;
            if(fi.size() >= 4000000000LL)
                big << QString("%1  (%2 GB)").arg(fi.fileName()).arg(fi.size() / (1024.0 * 1024.0 * 1024.0), 0, 'f', 2);
        }
        if(!big.isEmpty())
        {
            QMessageBox::StandardButton r = QMessageBox::warning(this, "Large file (ZIP64)",
                "These files are 4 GB or larger:\n\n" + big.join("\n") +
                "\n\nA standard ZIP cannot store a 4 GB+ file without ZIP64, which the server "
                "rejects on upload. The archive will still be created for local use, but the upload "
                "will fail until the server supports ZIP64 (or the per-cycle files are kept under 4 GB).\n\n"
                "Create the zip anyway?",
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
            if(r != QMessageBox::Yes)
            {
                cancelButton->setEnabled(false);
                setStatus("Zip canceled (file 4 GB or larger).", 0);
                return;
            }
        }
    }

    int level = compressCombo->currentData().toInt();

    setStatus("Zipping measurement into " + zipName + "...", 0);
    cancelRequested = false;
    cancelButton->setEnabled(true);

    QProcess zip;
    zip.setWorkingDirectory(parent);
    bool usingSeven = false;
#ifdef Q_OS_WIN
    QString wlevel = (level == 0) ? "NoCompression" : (level <= 1 ? "Fastest" : "Optimal");
    zip.start("powershell", QStringList() << "-NoProfile" << "-Command"
              << QString("Compress-Archive -Path '%1' -DestinationPath '%2' -CompressionLevel %3 -Force").arg(folder, tmpZip, wlevel));
#else
    QString sevenZip = QStandardPaths::findExecutable("7z");
    if(sevenZip.isEmpty()) sevenZip = QStandardPaths::findExecutable("7za");
    if(sevenZip.isEmpty()) sevenZip = QStandardPaths::findExecutable("7zr");
    if(!sevenZip.isEmpty())
    {
        usingSeven = true;
        zip.start(sevenZip, QStringList() << "a" << "-tzip" << "-mmt=on"
                  << QString("-mx=%1").arg(level) << "-bsp1" << "-bd" << tmpZip << folder);
    }
    else
    {
        zip.start("zip", QStringList() << "-r" << QString("-%1").arg(level) << tmpZip << folder);
    }
#endif
    bool started = zip.waitForStarted(5000);
    if(!started)
    {
        cancelButton->setEnabled(false);
        setStatus("Zip failed to start.", 0);
        QMessageBox::critical(this, "Zip measurement",
                              "Unable to start the zip tool. Ensure 'zip' (Linux) or PowerShell (Windows) is available.");
        return;
    }

    int filesDone = 0;
    int sevenPct = 0;
    QString lastName;
    QByteArray outBuf;
    while(zip.state() != QProcess::NotRunning)
    {
        if(cancelRequested) { zip.kill(); break; }
        zip.waitForReadyRead(200);
        outBuf += zip.readAllStandardOutput();

        if(usingSeven)
        {
            QRegularExpression re("(\\d+)%");
            QRegularExpressionMatchIterator it = re.globalMatch(QString::fromUtf8(outBuf));
            while(it.hasNext()) sevenPct = it.next().captured(1).toInt();
            if(outBuf.size() > 256) outBuf = outBuf.right(256);
        }
        else
        {
            int nl;
            while((nl = outBuf.indexOf('\n')) >= 0)
            {
                QString line = QString::fromUtf8(outBuf.left(nl));
                outBuf.remove(0, nl + 1);
                int a = line.indexOf("adding:");
                if(a < 0) a = line.indexOf("updating:");
                if(a >= 0)
                {
                    filesDone++;
                    QString rest = line.mid(line.indexOf(':', a) + 1).trimmed();
                    int paren = rest.indexOf(" (");
                    lastName = (paren > 0) ? rest.left(paren) : rest;
                }
            }
        }

        qint64 tmpSize = QFileInfo(tmpZip).size();
        if(usingSeven)
            setStatus(QString("Zipping (7z multi-threaded): %1%% — %2 MB written")
                      .arg(sevenPct).arg(tmpSize / (1024 * 1024)), sevenPct);
        else
            setStatus(QString("Zipping (%1/%2): %3 — %4 MB written")
                      .arg(filesDone).arg(totalFiles).arg(lastName).arg(tmpSize / (1024 * 1024)),
                      qMin(100, filesDone * 100 / totalFiles));
        QApplication::processEvents();
    }
    cancelButton->setEnabled(false);

    if(cancelRequested)
    {
        zip.waitForFinished(2000);
        if(QFile::exists(tmpZip)) QFile::remove(tmpZip);
        setStatus("Zip canceled.", 0);
        return;
    }

    if(zip.exitStatus() != QProcess::NormalExit || zip.exitCode() != 0)
    {
        setStatus("Zip failed.", 0);
        QMessageBox::critical(this, "Zip measurement",
                              "Zip tool failed:\n" + QString(zip.readAllStandardError()));
        return;
    }

    setStatus("Moving archive into the measurement directory...", -1);
    if(!QFile::rename(tmpZip, zipPath))
    {
        if(!QFile::copy(tmpZip, zipPath))
        {
            setStatus("Zip move failed.", 0);
            QMessageBox::critical(this, "Zip measurement", "Unable to place the archive into the measurement directory.");
            return;
        }
        QFile::remove(tmpZip);
    }

    lastZipPath = zipPath;
    dirty = false;
    uploadButton->setEnabled(true);
    setStatus("Dataset packaged: " + zipName, 100);
    QMessageBox::information(this, "Zip measurement", "Dataset packaged:\n" + zipPath);
}

void PublishDatasetWnd::logLine(const QString &text)
{
    logEdit->appendPlainText("[" + QTime::currentTime().toString("HH:mm:ss") + "] " + text);
    statusLabel->setText(text);
    QApplication::processEvents();
}

QString PublishDatasetWnd::replyError(QNetworkReply *reply, int status, const QByteArray &raw)
{
    QString detail = QJsonDocument::fromJson(raw).object().value("detail").toString();
    if(!detail.isEmpty()) return detail;
    if(status > 0) return "HTTP " + QString::number(status);
    return reply->errorString();
}

void PublishDatasetWnd::uploadCleanup(bool success, const QString &message)
{
    cancelButton->setEnabled(false);
    if(upFile != nullptr) { upFile->close(); upFile->deleteLater(); upFile = nullptr; }
    upData.clear();
    currentReply = nullptr;
    if(netMgr != nullptr) { netMgr->deleteLater(); netMgr = nullptr; }
    uploadButton->setEnabled(!lastZipPath.isEmpty());

    logLine(message);
    setStatus(message, success ? 100 : 0);
    if(!success) QMessageBox::critical(this, "Upload failed", message);
}

void PublishDatasetWnd::onUploadToServer()
{
    if(lastZipPath.isEmpty() || !QFile::exists(lastZipPath))
    {
        QMessageBox::warning(this, "Upload", "Create the .zip first (Zip measurement).");
        return;
    }
    if(netMgr != nullptr) { QMessageBox::information(this, "Upload", "An upload is already in progress."); return; }

    QSettings settings;
    upToken = settings.value("publish/apiToken").toString();
    bool okToken = false;
    upToken = QInputDialog::getText(this, "API token", "Enter your OpenEPT API token (Bearer):",
                                    QLineEdit::Password, upToken, &okToken);
    if(!okToken || upToken.trimmed().isEmpty()) return;
    upToken = upToken.trimmed();
    upPublished = publishCheck->isChecked();
    upFileName = QFileInfo(lastZipPath).fileName();

    upFile = new QFile(lastZipPath);
    if(!upFile->open(QIODevice::ReadOnly))
    {
        upFile->deleteLater(); upFile = nullptr;
        QMessageBox::critical(this, "Upload", "Cannot open the .zip file.");
        return;
    }
    upSize = upFile->size();
    upBuffered = (upSize <= 1900000000LL);
    if(upBuffered)
    {
        logLine(QString("Reading %1 (%2 MB) into memory...").arg(upFileName).arg(upSize / (1024 * 1024)));
        upData = upFile->readAll();
        upFile->close(); upFile->deleteLater(); upFile = nullptr;
    }

    netMgr = new QNetworkAccessManager(this);
    uploadButton->setEnabled(false);

    logLine(QString("Step 1/3: reserving upload slot on %1 ...").arg(PUBLISH_BASE_URL));
    setStatus("Upload 1/3: reserving upload slot...", -1);

    QNetworkRequest initReq(QUrl(QString(PUBLISH_BASE_URL) + "/api/datasets/upload/init"));
    initReq.setRawHeader("Authorization", "Bearer " + upToken.toUtf8());
    initReq.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    initReq.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
    QJsonObject initBody; initBody["filename"] = upFileName; initBody["size"] = (double)upSize;

    currentReply = netMgr->post(initReq, QJsonDocument(initBody).toJson());
    connect(currentReply, &QNetworkReply::finished, this, &PublishDatasetWnd::onUploadInitFinished);
}

void PublishDatasetWnd::onUploadInitFinished()
{
    QNetworkReply *reply = currentReply;
    if(reply == nullptr) return;
    int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    QByteArray raw = reply->readAll();
    QString err = replyError(reply, status, raw);
    reply->deleteLater();
    currentReply = nullptr;

    if(status != 200) { uploadCleanup(false, "init: " + err); return; }

    upId = QJsonDocument::fromJson(raw).object().value("upload_id").toString();
    logLine("Upload slot reserved. Step 2/3: sending " + upFileName + " (" + QString::number(upSize / (1024 * 1024)) + " MB)...");

    QUrl relayUrl(QString(PUBLISH_BASE_URL) + "/api/datasets/upload/relay");
    QUrlQuery q; q.addQueryItem("upload_id", upId); relayUrl.setQuery(q);
    QNetworkRequest relayReq(relayUrl);
    relayReq.setRawHeader("Authorization", "Bearer " + upToken.toUtf8());
    relayReq.setHeader(QNetworkRequest::ContentTypeHeader, "application/zip");
    relayReq.setHeader(QNetworkRequest::ContentLengthHeader, upSize);
    relayReq.setRawHeader("Expect", "");
    relayReq.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);

    currentReply = upBuffered ? netMgr->post(relayReq, upData) : netMgr->post(relayReq, upFile);

    connect(currentReply, &QNetworkReply::uploadProgress, this, [this](qint64 sent, qint64 total){
        if(total <= 0) return;
        int pct = (int)(sent * 100 / total);
        statusProgress->setRange(0, 100);
        statusProgress->setValue(pct);
        if(sent >= total)
            statusLabel->setText(QString("Upload 2/3: %1 sent — server validating/relaying, please wait...").arg(upFileName));
        else
            statusLabel->setText(QString("Upload 2/3: %1 / %2 MB (%3%)")
                                 .arg(sent / (1024 * 1024)).arg(total / (1024 * 1024)).arg(pct));
    });
    connect(currentReply, &QNetworkReply::finished, this, &PublishDatasetWnd::onUploadRelayFinished);
    cancelRequested = false;
    cancelButton->setEnabled(true);
}

void PublishDatasetWnd::onUploadRelayFinished()
{
    QNetworkReply *reply = currentReply;
    if(reply == nullptr) return;
    cancelButton->setEnabled(false);
    int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    QByteArray raw = reply->readAll();
    bool aborted = (reply->error() == QNetworkReply::OperationCanceledError);
    QString err = replyError(reply, status, raw);
    reply->deleteLater();
    currentReply = nullptr;

    if(aborted) { uploadCleanup(false, "Upload canceled."); return; }
    if(status < 200 || status >= 300) { uploadCleanup(false, "upload: " + err); return; }

    upFileId = QJsonDocument::fromJson(raw).object().value("file_id").toString();
    logLine("Transfer done. Step 3/3: validating metadata on server...");
    setStatus("Upload 3/3: validating on server...", -1);

    QJsonObject finBody;
    finBody["upload_id"] = upId;
    finBody["file_id"] = upFileId;
    finBody["published"] = upPublished;

    QNetworkRequest finReq(QUrl(QString(PUBLISH_BASE_URL) + "/api/datasets/upload/finalize"));
    finReq.setRawHeader("Authorization", "Bearer " + upToken.toUtf8());
    finReq.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    finReq.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
    currentReply = netMgr->post(finReq, QJsonDocument(finBody).toJson());
    connect(currentReply, &QNetworkReply::finished, this, &PublishDatasetWnd::onUploadFinalizeFinished);
}

void PublishDatasetWnd::onUploadFinalizeFinished()
{
    QNetworkReply *reply = currentReply;
    if(reply == nullptr) return;
    int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    QByteArray raw = reply->readAll();
    QString err = replyError(reply, status, raw);
    reply->deleteLater();
    currentReply = nullptr;

    if(status != 200) { uploadCleanup(false, "validation: " + err); return; }

    QSettings settings;
    settings.setValue("publish/apiToken", upToken);

    QJsonObject obj = QJsonDocument::fromJson(raw).object();
    QJsonObject dataset = obj.value("dataset").toObject();
    QJsonObject report = obj.value("report").toObject();
    QString summary = QString("Dataset uploaded. Id %1, %2/%3, %4 files. %5")
        .arg(dataset.value("id").toInt())
        .arg(report.value("acquisition_type").toString())
        .arg(report.value("data_type").toString())
        .arg(report.value("file_count").toInt())
        .arg(upPublished ? "Published." : "Draft.");

    uploadCleanup(true, "Upload complete.");
    logLine(summary);
    QMessageBox::information(this, "Upload complete", summary);
}

void PublishDatasetWnd::onUploadCancel()
{
    if(currentReply != nullptr) currentReply->abort();
}

QString PublishDatasetWnd::presetsPath() const
{
    QString dir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    QDir().mkpath(dir);
    return dir + "/openept_publish_presets.json";
}

void PublishDatasetWnd::loadPresetList()
{
    presetCombo->blockSignals(true);
    presetCombo->clear();
    presetCombo->addItem("");

    QFile f(presetsPath());
    if(f.open(QIODevice::ReadOnly))
    {
        QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
        QJsonObject presets = root.value("presets").toObject();
        for(const QString &name : presets.keys()) presetCombo->addItem(name);
        f.close();
    }
    presetCombo->blockSignals(false);
}

void PublishDatasetWnd::applyPreset(const QString &name)
{
    QFile f(presetsPath());
    if(!f.open(QIODevice::ReadOnly)) return;
    QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    f.close();

    QJsonObject preset = root.value("presets").toObject().value(name).toObject();
    for(auto it = preset.constBegin(); it != preset.constEnd(); ++it)
    {
        QString full = it.key();
        int dot = full.indexOf(".");
        if(dot <= 0) continue;
        setFieldValue(full.left(dot), full.mid(dot + 1), it.value().toString());
    }
}

void PublishDatasetWnd::onPresetSelected(int index)
{
    Q_UNUSED(index);
    QString name = presetCombo->currentText();
    if(!name.isEmpty()) applyPreset(name);
}

void PublishDatasetWnd::onPresetSave()
{
    bool ok = false;
    QString name = QInputDialog::getText(this, "Save preset", "Preset name:", QLineEdit::Normal, QString(), &ok);
    if(!ok || name.trimmed().isEmpty()) return;
    name = name.trimmed();

    QFile f(presetsPath());
    QJsonObject root;
    if(f.open(QIODevice::ReadOnly)) { root = QJsonDocument::fromJson(f.readAll()).object(); f.close(); }
    QJsonObject presets = root.value("presets").toObject();

    QJsonObject preset;
    for(const publish_field_t &fld : fields)
    {
        if(fld.source != "user") continue;
        if(fld.widget == nullptr) continue;
        QString text = prvWidgetText(fld.widget);
        if(text.isEmpty()) continue;
        preset.insert(fld.group + "." + fld.key, text);
    }
    presets.insert(name, preset);
    root.insert("presets", presets);

    if(f.open(QIODevice::WriteOnly | QIODevice::Text))
    {
        f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
        f.close();
    }
    loadPresetList();
    int idx = presetCombo->findText(name);
    if(idx >= 0) presetCombo->setCurrentIndex(idx);
}

void PublishDatasetWnd::onPresetDelete()
{
    QString name = presetCombo->currentText();
    if(name.isEmpty()) return;

    QFile f(presetsPath());
    QJsonObject root;
    if(f.open(QIODevice::ReadOnly)) { root = QJsonDocument::fromJson(f.readAll()).object(); f.close(); }
    QJsonObject presets = root.value("presets").toObject();
    presets.remove(name);
    root.insert("presets", presets);
    if(f.open(QIODevice::WriteOnly | QIODevice::Text))
    {
        f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
        f.close();
    }
    loadPresetList();
}
