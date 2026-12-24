#include "publishdatasetwnd.h"

#include <QVBoxLayout>
#include <QIcon>
#include <QQuickWidget>
#include <QQmlContext>
#include <QQmlError>
#include <QDebug>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QFileInfoList>
#include <QTextStream>
#include <QCryptographicHash>
#include <QProcess>
#include <QThread>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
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
#include <QTime>
#include <QTimer>
#include <QVariantMap>
#include <QApplication>
#include <algorithm>
#include <qmath.h>

#define PUBLISH_SCHEMA_VERSION   "1.2.0"
#define PUBLISH_METADATA_FILE    "metadata.json"
#define PUBLISH_BASE_URL         "https://openept.net"

PublishDatasetWnd::PublishDatasetWnd(const QString &aMeasurementDir, QWidget *parent) :
    QDialog(parent)
{
    measurementDir = aMeasurementDir;
    compressionLevel = 9;
    m_progress = 0;
    dirty = false;
    cancelRequested = false;
    zipThread = nullptr;
    zipWorker = nullptr;
    zipRunning = false;
    m_pipeline = false;
    m_pipelineActive = false;
    m_stepZip = -1;
    m_stepInit = -1;
    m_stepSend = -1;
    m_stepFinal = -1;
    m_lastSendPct = -1;
    netMgr = nullptr;
    currentReply = nullptr;
    upWatchdog = nullptr;
    upLastSent = 0;
    upLastProgressMs = 0;
    upFile = nullptr;
    upBuffered = false;
    upPublished = false;
    upSize = 0;

    setWindowTitle("Publish / Zip dataset");
    setWindowIcon(QIcon(":/images/NewSet/datasets.png"));
    setWindowFlags(windowFlags() | Qt::WindowMinimizeButtonHint | Qt::WindowMaximizeButtonHint);
    setSizeGripEnabled(true);
    setAttribute(Qt::WA_DeleteOnClose, false);
    resize(900, 860);

    QFile file(measurementDir + "/OpenEPT.txt");
    if(file.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        QTextStream in(&file);
        while(!in.atEnd())
        {
            QString line = in.readLine();
            int sep = line.indexOf(":");
            if(sep <= 0) continue;
            QString k = line.left(sep).trimmed();
            QString v = line.mid(sep + 1).trimmed();
            if(!summary.contains(k)) summary.insert(k, v);
        }
        file.close();
    }

    QString analysis = summaryValue(summary, "Analysis Type");
    QString acqType;
    if(analysis.contains("Batt", Qt::CaseInsensitive)) acqType = "battery";
    else if(!analysis.isEmpty()) acqType = "consumption";
    else acqType = QDir(measurementDir + "/Cycles").exists() ? "battery" : "consumption";

    bool sevenAvailable = !QStandardPaths::findExecutable("7z").isEmpty()
                          || !QStandardPaths::findExecutable("7za").isEmpty()
                          || !QStandardPaths::findExecutable("7zr").isEmpty();
#ifdef Q_OS_WIN
    m_cycleSelectionAvailable = sevenAvailable;
#else
    m_cycleSelectionAvailable = true;
    Q_UNUSED(sevenAvailable);
#endif

    {
        QDir cyclesDir(measurementDir + "/Cycles");
        if(cyclesDir.exists())
        {
            QStringList names = cyclesDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
            std::sort(names.begin(), names.end(), [](const QString &a, const QString &b){
                QRegularExpression re("(\\d+)");
                return re.match(a).captured(1).toInt() < re.match(b).captured(1).toInt();
            });
            m_allCycles = names;
            if(!m_cycleSelectionAvailable)
                for(const QString &c : m_allCycles) m_selectedCycles.insert(c);
            else if(!m_allCycles.isEmpty())
                m_selectedCycles.insert(m_allCycles.first());
        }
    }

    buildFields();
    setValue("general", "acquisition_type", acqType);
    autofill();
    loadExistingJson();

    if(fieldValueConst("measurement", "number_of_samples").isEmpty())
    {
        long long n = countSamples();
        if(n >= 0)
        {
            setValue("measurement", "number_of_samples", QString::number(n));
            recomputeDuration();
        }
    }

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
        m_status = "Existing archive found: " + QFileInfo(candidate).fileName();
    }

    QVBoxLayout *lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    QQuickWidget *quick = new QQuickWidget(this);
    quick->rootContext()->setContextProperty("publish", this);
    quick->setResizeMode(QQuickWidget::SizeRootObjectToView);
    quick->setSource(QUrl("qrc:/publish/PublishForm.qml"));
    if(quick->status() == QQuickWidget::Error)
        for(const QQmlError &e : quick->errors())
            qWarning() << "PublishForm QML error:" << e.toString();
    lay->addWidget(quick);
}

QString PublishDatasetWnd::measurementName() const
{
    return QFileInfo(measurementDir).fileName();
}

QString PublishDatasetWnd::savedToken() const
{
    return QSettings().value("publish/apiToken").toString();
}

QString PublishDatasetWnd::imageUrl(const QString &path) const
{
    QString p = path.trimmed();
    if(p.isEmpty()) return QString();
    if(p.startsWith("file://")) return p;
    QString abs = QFileInfo(p).isAbsolute() ? p : (measurementDir + "/" + p);
    return QUrl::fromLocalFile(abs).toString();
}

void PublishDatasetWnd::saveToken(const QString &token)
{
    QSettings().setValue("publish/apiToken", token.trimmed());
}

void PublishDatasetWnd::clearToken()
{
    QSettings().remove("publish/apiToken");
}

void PublishDatasetWnd::setCycleSelected(const QString &name, bool on)
{
    if(!m_cycleSelectionAvailable) return;
    if(on) m_selectedCycles.insert(name);
    else m_selectedCycles.remove(name);
    markDirty();
}

bool PublishDatasetWnd::cycleFileExcluded(const QString &rel) const
{
    for(const QString &c : m_allCycles)
        if(!m_selectedCycles.contains(c) && rel.startsWith("Cycles/" + c + "/")) return true;
    return false;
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
        f.required = required; f.allowed = allowed; f.unit = unit;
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
    add("measurement", "setup_description", "Setup description", "text", "user", false);
    add("measurement", "setup_pictures", "Setup pictures", "images", "user", false);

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
    if(!m_allCycles.isEmpty())
        add("battery_measurement", "cycles_select", "Cycles to upload", "cycles", "automatic", false);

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

publish_field_t* PublishDatasetWnd::field(const QString &group, const QString &key)
{
    for(int i = 0; i < fields.size(); i++)
        if(fields[i].group == group && fields[i].key == key) return &fields[i];
    return nullptr;
}

QString PublishDatasetWnd::fieldValueConst(const QString &group, const QString &key) const
{
    for(const publish_field_t &f : fields)
        if(f.group == group && f.key == key) return f.value;
    return QString();
}

void PublishDatasetWnd::setValue(const QString &group, const QString &key, const QString &value)
{
    publish_field_t *f = field(group, key);
    if(f) f->value = value;
}

void PublishDatasetWnd::setFieldValue(const QString &group, const QString &key, const QString &value)
{
    publish_field_t *f = field(group, key);
    if(f == nullptr || f->value == value) return;
    f->value = value;
    markDirty();
    emit readinessChanged();
    if(key == "sampling_rate") { recomputeDuration(); emit fieldsChanged(); }
    if(key == "acquisition_type") emit fieldsChanged();
}

bool PublishDatasetWnd::jsonReady() const
{
    return !dirty && QFile::exists(measurementDir + "/" + PUBLISH_METADATA_FILE);
}

bool PublishDatasetWnd::requiredComplete() const
{
    for(const publish_field_t &f : fields)
    {
        if(!groupApplies(f.group)) continue;
        if(f.required && f.value.trimmed().isEmpty()) return false;
    }
    return true;
}

QVariantList PublishDatasetWnd::fieldList() const
{
    QVariantList list;
    for(const publish_field_t &f : fields)
    {
        QVariantMap m;
        m["group"] = f.group;
        m["key"] = f.key;
        m["label"] = f.label + (f.unit.isEmpty() ? QString() : (" [" + f.unit + "]"));
        m["type"] = f.type;
        m["source"] = f.source;
        m["required"] = f.required;
        m["allowed"] = QVariant(f.allowed);
        m["value"] = f.value;
        m["applies"] = groupApplies(f.group);
        list.append(m);
    }
    return list;
}

bool PublishDatasetWnd::groupApplies(const QString &group) const
{
    QString type = fieldValueConst("general", "acquisition_type");
    if(group == "battery" || group == "battery_measurement") return type == "battery";
    if(group == "consumption" || group == "consumption_measurement") return type == "consumption";
    return true;
}

void PublishDatasetWnd::recomputeDuration()
{
    double rate = fieldValueConst("measurement", "sampling_rate").toDouble();
    long long n = fieldValueConst("measurement", "number_of_samples").toLongLong();
    if(rate > 0 && n > 0)
        setValue("measurement", "duration", QString::number((double)n / rate, 'f', 3));
}

void PublishDatasetWnd::markDirty()
{
    dirty = true;
    if(!lastZipPath.isEmpty())
    {
        QFile::remove(lastZipPath);
        lastZipPath.clear();
        emit uploadEnabledChanged();
        setStatus("Data changed — old archive removed. Regenerate the zip before upload.", 0);
    }
    emit readinessChanged();
}

void PublishDatasetWnd::setStatus(const QString &text, int percent)
{
    m_status = text;
    if(percent != -2) m_progress = percent;
    emit statusChanged();
}

void PublishDatasetWnd::logLine(const QString &text)
{
    m_log += "[" + QTime::currentTime().toString("HH:mm:ss") + "] " + text + "\n";
    m_status = text;
    emit logChanged();
    emit statusChanged();
}

void PublishDatasetWnd::autofill()
{
    setValue("general", "data_type", "raw_measurement");
    setValue("general", "schema_version", PUBLISH_SCHEMA_VERSION);

    QString dirVer = summaryValue(summary, "Directory structure version");
    setValue("general", "directory_structure_version", dirVer.isEmpty() ? QString("1") : dirVer);

    setValue("measurement", "measurement_date", summaryValue(summary, "Acquisition start ISO"));
    QString plat = summaryValue(summary, "Acquisition platform");
    setValue("measurement", "acquisition_platform", plat.isEmpty() ? QString("EPP") : plat);
    setValue("measurement", "firmware_version", summaryValue(summary, "Firmware version"));
    QString sw = summaryValue(summary, "OpenEPT version");
    setValue("measurement", "software_version", sw.isEmpty() ? QString(APP_VERSION) : sw);
    setValue("measurement", "sampling_rate", summaryValue(summary, "Sampling rate [Hz]"));
    setValue("measurement", "sampling_mode", "fixed");
    setValue("measurement", "available_channels", "voltage, current");

    QString epEnabled = summaryValue(summary, "EP Enabled");
    if(!epEnabled.isEmpty()) setValue("measurement", "energy_points_enabled", epEnabled == "1" ? "true" : "false");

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
    setValue("measurement", "energy_points_count", QString::number(epCount));
    setValue("measurement", "energy_points_available", epCount > 0 ? "true" : "false");

    setValue("measurement_summary", "current_sign_convention", "discharge_positive");

    QString capMah = summaryValue(summary, "Battery capacity [mAh]");
    if(!capMah.isEmpty())
        setValue("battery", "nominal_capacity", QString::number(capMah.toDouble() / 1000.0, 'f', 6));

    QDir cyclesDir(measurementDir + "/Cycles");
    if(cyclesDir.exists())
    {
        int n = cyclesDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot).size();
        setValue("battery_measurement", "number_of_cycles", QString::number(n));
        setValue("battery_measurement", "measurement_type", "cycling");
    }
    else setValue("battery_measurement", "measurement_type", "characterization");

    QString chg = summaryValue(summary, "Cycle 1 charge current [mA]");
    if(!chg.isEmpty())
        setValue("battery_measurement", "charge_current", QString::number(chg.toDouble() / 1000.0, 'f', 6));

    QString author = QString(qgetenv("USER"));
    if(!author.isEmpty()) setValue("general", "author", author);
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
        fld.value = text;
    }
    return true;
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

    cancelRequested = false;
    long long total = 0;
    for(int fi = 0; fi < vcFiles.size(); fi++)
    {
        setStatus(QString("Counting samples (%1/%2)...").arg(fi + 1).arg(vcFiles.size()),
                  (int)(fi * 100 / qMax(1, vcFiles.size())));
        if(cancelRequested) return -1;
        QFile f(vcFiles[fi]);
        if(!f.open(QIODevice::ReadOnly)) continue;
        long long lines = 0;
        while(!f.atEnd()) lines += f.read(1 << 20).count('\n');
        if(lines >= 2) lines -= 2;
        total += lines;
        f.close();
    }
    setStatus("Idle", 0);
    return total;
}

void PublishDatasetWnd::computeStatistics()
{
    QStringList vcFiles = sampleFiles();
    if(vcFiles.isEmpty()) { logLine("Statistics: no vc.csv sample files found in the measurement."); emit message("Error", "No sample files found.", true); return; }

    double samplingPeriodMs = summaryValue(summary, "Sampling period [ms]").toDouble();
    cancelRequested = false;

    logLine(QString("Computing statistics over %1 sample file(s)...").arg(vcFiles.size()));

    long long count = 0;
    double sumI = 0, sumI2 = 0, minI = 1e18, maxI = -1e18;
    double sumV = 0, sumV2 = 0, minV = 1e18, maxV = -1e18;
    double sumP = 0, peakP = -1e18, sumPForEnergy = 0;

    for(int fi = 0; fi < vcFiles.size(); fi++)
    {
        setStatus(QString("Computing statistics (%1/%2)...").arg(fi + 1).arg(vcFiles.size()),
                  (int)(fi * 100 / qMax(1, vcFiles.size())));
        if(cancelRequested) { setStatus("Statistics canceled.", 0); return; }

        logLine(QString("  file %1/%2: %3").arg(fi + 1).arg(vcFiles.size()).arg(QFileInfo(vcFiles[fi]).absoluteDir().dirName() + "/vc.csv"));
        QFile f(vcFiles[fi]);
        if(!f.open(QIODevice::ReadOnly | QIODevice::Text)) continue;
        QTextStream in(&f);
        while(!in.atEnd())
        {
            QStringList parts = in.readLine().split(",");
            if(parts.size() < 4) continue;
            bool okV = false, okI = false;
            double v = parts[0].toDouble(&okV);
            double iMa = parts[2].toDouble(&okI);
            if(!okV || !okI) continue;
            double iA = iMa / 1000.0;
            double p = v * iA;
            count++;
            sumI += iA; sumI2 += iA * iA; if(iA < minI) minI = iA; if(iA > maxI) maxI = iA;
            sumV += v; sumV2 += v * v; if(v < minV) minV = v; if(v > maxV) maxV = v;
            sumP += p; sumPForEnergy += p; if(p > peakP) peakP = p;
        }
        f.close();
        QApplication::processEvents();
    }

    if(count == 0) { logLine("Statistics: parsed 0 valid samples from the vc.csv file(s)."); emit message("Error", "No valid samples parsed.", true); return; }

    double avgI = sumI / count, avgV = sumV / count;
    double rmsI = qSqrt(sumI2 / count);
    double stdI = qSqrt(qMax(0.0, sumI2 / count - avgI * avgI));
    double avgP = sumP / count;

    setValue("measurement", "number_of_samples", QString::number(count));
    setValue("measurement_summary", "average_current", QString::number(avgI, 'g', 8));
    setValue("measurement_summary", "minimum_current", QString::number(minI, 'g', 8));
    setValue("measurement_summary", "maximum_current", QString::number(maxI, 'g', 8));
    setValue("measurement_summary", "rms_current", QString::number(rmsI, 'g', 8));
    setValue("measurement_summary", "current_std", QString::number(stdI, 'g', 8));
    setValue("measurement_summary", "average_voltage", QString::number(avgV, 'g', 8));
    setValue("measurement_summary", "minimum_voltage", QString::number(minV, 'g', 8));
    setValue("measurement_summary", "maximum_voltage", QString::number(maxV, 'g', 8));
    setValue("measurement_summary", "average_power", QString::number(avgP, 'g', 8));
    setValue("measurement_summary", "peak_power", QString::number(peakP, 'g', 8));

    if(samplingPeriodMs > 0)
    {
        double dtS = samplingPeriodMs / 1000.0;
        setValue("measurement", "duration", QString::number(count * dtS, 'f', 3));
        setValue("measurement_summary", "total_charge", QString::number(sumI * dtS / 3600.0, 'g', 8));
        setValue("measurement_summary", "total_energy", QString::number(sumPForEnergy * dtS, 'g', 8));
    }
    else recomputeDuration();

    logLine(QString("Statistics done: %1 samples, avg I=%2 A, avg V=%3 V%4")
            .arg(count).arg(avgI, 0, 'g', 4).arg(avgV, 0, 'g', 4)
            .arg(samplingPeriodMs > 0 ? QString(", duration=%1 s").arg(count * samplingPeriodMs / 1000.0, 0, 'f', 1) : QString()));
    setStatus("Statistics computed.", 100);
    emit fieldsChanged();
    if(samplingPeriodMs <= 0)
    {
        logLine("Statistics note: this legacy OpenEPT.txt has no sampling period, so duration/charge/energy "
                "could not be computed directly. Enter the sampling rate and duration is derived from it.");
        emit message("Warning", "Statistics computed (sampling period missing — see the log).", false);
    }
    else
        emit message("Success", "Statistics computed.", false);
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

    if(computeHashes) logLine(QString("Building file manifest + SHA-256 for %1 files...").arg(paths.size()));

    for(int i = 0; i < paths.size(); i++)
    {
        if(computeHashes && cancelRequested) break;

        QFileInfo fi(paths[i]);
        if(fi.fileName() == PUBLISH_METADATA_FILE) continue;
        if(fi.suffix().toLower() == "zip") continue;

        QString rel = root.relativeFilePath(paths[i]);
        if(cycleFileExcluded(rel)) continue;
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
            logLine(QString("  %1  (%2 MB)").arg(rel).arg(fi.size() / (1024.0 * 1024.0), 0, 'f', 2));
        }
        items.append(item);
    }

    filesObj["items"] = items;
    filesObj["total_size"] = (double)total;
    if(totalSize) *totalSize = total;
    return filesObj;
}

QString PublishDatasetWnd::copyImageToFigures(const QString &src)
{
    QString s = src.trimmed();
    if(s.isEmpty()) return QString();
    if(s.startsWith("file://")) s = QUrl(s).toLocalFile();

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
        if(!groupApplies(f.group)) continue;
        QString text = f.value.trimmed();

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
            QDir root2(measurementDir);
            for(const QFileInfo &cd : cycleDirs)
            {
                if(!m_allCycles.isEmpty() && !m_selectedCycles.contains(cd.fileName())) continue;
                QJsonObject cyc;
                QRegularExpression re("(\\d+)");
                cyc["cycle_index"] = re.match(cd.fileName()).captured(1).toInt();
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

int PublishDatasetWnd::pipeAdd(const QString &title, int progress)
{
    QVariantMap m; m["title"] = title; m["progress"] = progress;
    m_pipelineList.append(m);
    emit pipelineChanged();
    return m_pipelineList.size() - 1;
}

void PublishDatasetWnd::pipeSet(int idx, int progress, const QString &title)
{
    if(idx < 0 || idx >= m_pipelineList.size()) return;
    QVariantMap m = m_pipelineList[idx].toMap();
    m["progress"] = progress;
    if(!title.isEmpty()) m["title"] = title;
    m_pipelineList[idx] = m;
    emit pipelineChanged();
}

void PublishDatasetWnd::pipelineAbort(const QString &shortMsg)
{
    m_pipeline = false;
    emit pipelineChanged();
    emit message("Error", shortMsg, true);
}

bool PublishDatasetWnd::doGenerate(bool pipeline)
{
    QStringList missing;
    for(const publish_field_t &f : fields)
    {
        if(!groupApplies(f.group)) continue;
        if(f.required && f.value.trimmed().isEmpty())
            missing.append(f.label + " (" + f.group + ")");
    }
    if(!missing.isEmpty())
    {
        setStatus("Fill the required fields before generating JSON.", 0);
        logLine(QString("JSON not generated — %1 required field(s) still empty:").arg(missing.size()));
        for(const QString &m : missing) logLine("    - " + m);
        emit message("Warning", QString("%1 required field(s) empty — see the log for the list.").arg(missing.size()), true);
        return false;
    }

    int s1 = pipeline ? pipeAdd("Prepare JSON: collecting fields & figures", -1) : -1;
    logLine("Generate JSON: collecting fields and copying figures into figures/ ...");
    bool ok = false;
    QJsonObject meta = collectMetadata(&ok, nullptr);
    if(pipeline) pipeSet(s1, 100);

    int s2 = pipeline ? pipeAdd("Prepare JSON: building file manifest (SHA-256)", -1) : -1;
    logLine("Generate JSON: fields collected. Building file manifest with SHA-256 checksums...");
    setStatus("Generating JSON: building file manifest (SHA-256)...", -1);
    cancelRequested = false;
    qint64 total = 0;
    meta.insert("files", buildFilesManifest(&total, true));
    if(pipeline) pipeSet(s2, 100);

    int s3 = pipeline ? pipeAdd("Prepare JSON: writing metadata.json", -1) : -1;
    setStatus("Generating JSON: writing metadata.json...", 100);
    QJsonDocument doc(meta);
    QFile out(measurementDir + "/" + PUBLISH_METADATA_FILE);
    if(!out.open(QIODevice::WriteOnly | QIODevice::Text))
    {
        setStatus("Generate JSON failed.", 0);
        logLine("Generate JSON failed: cannot open " + measurementDir + "/" + PUBLISH_METADATA_FILE + " for writing (permissions?).");
        if(pipeline) pipeSet(s3, -2);
        emit message("Error", "Unable to write metadata.json (see the log).", true);
        return false;
    }
    QByteArray json = doc.toJson(QJsonDocument::Indented);
    out.write(json);
    out.close();
    if(pipeline) pipeSet(s3, 100);

    dirty = false;
    logLine(QString("metadata.json written: %1 KB, manifest covers %2 MB of data.")
            .arg(json.size() / 1024.0, 0, 'f', 1).arg(total / (1024.0 * 1024.0), 0, 'f', 1));
    setStatus("metadata.json written.", 100);
    emit readinessChanged();
    emit fieldsChanged();
    return true;
}

void PublishDatasetWnd::generateJson()
{
    if(doGenerate(false))
        emit message("Success", "metadata.json written to the measurement directory.", false);
}

void PublishDatasetWnd::publishAll(const QString &token, bool published)
{
    if((m_pipelineActive && m_pipeline) || zipRunning || netMgr != nullptr)
    { emit message("Warning", "A publish is already in progress.", false); return; }
    if(token.trimmed().isEmpty())
    { logLine("Publish blocked: API token is empty."); emit message("Warning", "Enter your API token first.", true); return; }

    QStringList missing;
    for(const publish_field_t &f : fields)
    {
        if(!groupApplies(f.group)) continue;
        if(f.required && f.value.trimmed().isEmpty())
            missing.append(f.label + " (" + f.group + ")");
    }
    if(!missing.isEmpty())
    {
        logLine(QString("Publish blocked — %1 required field(s) still empty:").arg(missing.size()));
        for(const QString &m : missing) logLine("    - " + m);
        emit message("Warning", QString("%1 required field(s) empty — see the log for the list.").arg(missing.size()), true);
        return;
    }

    compressionLevel = 9;
    upToken = token.trimmed();
    upPublished = published;

    m_pipelineList.clear();
    m_pipelineActive = true;
    m_pipeline = true;
    m_stepZip = m_stepInit = m_stepSend = m_stepFinal = -1;
    emit pipelineChanged();
    logLine("=== Publish started: Generate JSON -> Zip (max compression) -> Upload ===");

    if(!doGenerate(true)) { m_pipeline = false; emit pipelineChanged(); return; }

    launchZip(true);
}

void PublishDatasetWnd::zipMeasurement()
{
    if(zipRunning) { emit message("Warning", "A zip is already in progress.", false); return; }
    if(!jsonReady())
    {
        logLine("Zip blocked: metadata.json is missing or stale. Click Generate JSON first (and after any field change).");
        emit message("Warning", "Generate metadata.json first (see the log).", true);
        return;
    }
    launchZip(false);
}

void PublishDatasetWnd::launchZip(bool pipeline)
{
    if(!QFile::exists(measurementDir + "/" + PUBLISH_METADATA_FILE)) return;

    QFileInfo dirInfo(measurementDir);
    QString parent = dirInfo.absolutePath();
    QString folder = dirInfo.fileName();
    QString zipName = folder + ".zip";
    QString zipPath = measurementDir + "/" + zipName;
    QString tmpZip = parent + "/" + folder + ".openept-part.zip";

    if(QFile::exists(zipPath)) QFile::remove(zipPath);
    if(QFile::exists(tmpZip)) QFile::remove(tmpZip);

    int totalFiles = 0;
    qint64 totalBytes = 0;
    {
        QDir root(measurementDir);
        QStringList big;
        QDirIterator cit(measurementDir, QDir::Files, QDirIterator::Subdirectories);
        while(cit.hasNext())
        {
            cit.next();
            QFileInfo fi(cit.fileInfo());
            if(fi.suffix().toLower() == "zip") continue;
            if(cycleFileExcluded(root.relativeFilePath(fi.absoluteFilePath()))) continue;
            totalFiles++;
            totalBytes += fi.size();
            if(fi.size() >= 4000000000LL)
                big << QString("%1 (%2 GB)").arg(fi.fileName()).arg(fi.size() / (1024.0 * 1024.0 * 1024.0), 0, 'f', 2);
        }
        if(!big.isEmpty())
        {
            logLine("Warning: these files are 4 GB or larger:");
            for(const QString &b : big) logLine("    - " + b);
            logLine("A standard ZIP needs ZIP64 for a 4 GB+ file, which the server rejects on upload. "
                    "The archive is still created locally, but upload will fail unless per-cycle files stay under 4 GB.");
            emit message("Warning", "A file is 4 GB or larger — upload may be rejected (see the log).", true);
        }
    }
    if(totalFiles < 1) totalFiles = 1;

    QStringList excludedCycles;
    for(const QString &c : m_allCycles)
        if(!m_selectedCycles.contains(c)) excludedCycles << c;

    QString sevenZip = QStandardPaths::findExecutable("7z");
    if(sevenZip.isEmpty()) sevenZip = QStandardPaths::findExecutable("7za");
    if(sevenZip.isEmpty()) sevenZip = QStandardPaths::findExecutable("7zr");

    QString winTool;
    if(sevenZip.isEmpty())
    {
#ifdef Q_OS_WIN
        if(!QStandardPaths::findExecutable("tar").isEmpty())
        {
            winTool = "tar";
            logLine("7-Zip not found — using Windows tar (bsdtar), which handles large archives.");
        }
        else if(!QStandardPaths::findExecutable("powershell").isEmpty()
                || !QStandardPaths::findExecutable("pwsh").isEmpty())
        {
            winTool = "powershell";
            if(!excludedCycles.isEmpty())
            {
                logLine("Note: PowerShell Compress-Archive cannot exclude cycles. Install 7-Zip (7z on PATH) "
                        "to leave out deselected cycles. Zipping all cycles for now.");
                emit message("Warning", "Cannot exclude cycles without 7-Zip (see the log).", false);
            }
            logLine("7-Zip and tar not found — using PowerShell Compress-Archive (limited to 2 GB archives).");
        }
        else
        {
            logLine("No archiver available: 7z, tar.exe and PowerShell were all absent from PATH.");
            if(pipeline) pipelineAbort("No archiver found — see the log.");
            else emit message("Error", "No archiver found — see the log.", true);
            return;
        }
#else
        if(QStandardPaths::findExecutable("zip").isEmpty())
        {
            logLine("No archiver available: neither 'zip' nor 7-Zip (7z) was found on PATH.");
            if(pipeline) pipelineAbort("No archiver found — see the log.");
            else emit message("Error", "No archiver found — see the log.", true);
            return;
        }
        logLine("7-Zip not found — using the system 'zip' tool.");
#endif
    }

    setStatus("Zipping measurement into " + zipName + "...", 0);
    cancelRequested = false;
    if(pipeline) m_stepZip = pipeAdd("Generate Zip: packaging (max compression)", 0);

    zipWorker = new ZipWorker;
    zipWorker->sevenZip = sevenZip;
    zipWorker->winTool = winTool;
    zipWorker->workingDir = parent;
    zipWorker->folder = folder;
    zipWorker->tmpZip = tmpZip;
    zipWorker->zipPath = zipPath;
    zipWorker->compressionLevel = compressionLevel;
    zipWorker->totalFiles = totalFiles;
    zipWorker->totalBytes = totalBytes;
    zipWorker->excludedCycles = excludedCycles;
    zipWorker->cancel.storeRelaxed(0);

    zipThread = new QThread(this);
    zipWorker->moveToThread(zipThread);
    connect(zipThread, &QThread::started, zipWorker, &ZipWorker::process);
    connect(zipWorker, &ZipWorker::progress, this, &PublishDatasetWnd::onZipProgress);
    connect(zipWorker, &ZipWorker::logLine, this, &PublishDatasetWnd::onZipLog);
    connect(zipWorker, &ZipWorker::finished, this, &PublishDatasetWnd::onZipFinished);
    connect(zipWorker, &ZipWorker::finished, zipThread, &QThread::quit);
    connect(zipThread, &QThread::finished, zipWorker, &QObject::deleteLater);
    connect(zipThread, &QThread::finished, zipThread, &QObject::deleteLater);

    zipRunning = true;
    emit readinessChanged();
    zipThread->start();
}

void PublishDatasetWnd::onZipProgress(int percent, const QString &text)
{
    setStatus(text, percent);
    if(m_pipeline) pipeSet(m_stepZip, percent, "Generate Zip: " + text);
}

void PublishDatasetWnd::onZipLog(const QString &text)
{
    logLine(text);
}

void PublishDatasetWnd::onZipFinished(bool ok, const QString &zipPath, const QString &err)
{
    zipRunning = false;
    zipWorker = nullptr;
    zipThread = nullptr;

    if(ok)
    {
        lastZipPath = zipPath;
        dirty = false;
        emit uploadEnabledChanged();
        emit readinessChanged();
        logLine(QString("Archive created: %1 (%2 MB).")
                .arg(QFileInfo(zipPath).fileName())
                .arg(QFileInfo(zipPath).size() / (1024.0 * 1024.0), 0, 'f', 1));
        logLine("Archive location: " + zipPath);
        setStatus("Dataset packaged: " + QFileInfo(zipPath).fileName(), 100);
        if(m_pipeline)
        {
            pipeSet(m_stepZip, 100, "Generate Zip: done");
            startUpload(true);
        }
        else
            emit message("Success", "Dataset packaged. You can upload it now.", false);
    }
    else if(err.isEmpty())
    {
        logLine("Zip canceled by the user.");
        setStatus("Zip canceled.", 0);
        emit readinessChanged();
        m_pipeline = false;
        emit pipelineChanged();
    }
    else
    {
        setStatus("Zip failed.", 0);
        emit readinessChanged();
        logLine("Zip failed:");
        for(const QString &ln : err.split('\n')) logLine("    " + ln);
        if(m_pipeline) { pipeSet(m_stepZip, -2); pipelineAbort("Zip failed — see the log for details."); }
        else emit message("Error", "Zip failed — see the log for details.", true);
    }
}

void ZipWorker::process()
{
    bool usingSeven = !sevenZip.isEmpty();
    QProcess zip;
    zip.setWorkingDirectory(workingDir);

    if(usingSeven)
    {
        QStringList args;
        args << "a" << "-tzip" << "-mmt=on" << QString("-mx=%1").arg(compressionLevel) << "-bsp1" << "-bd";
        for(const QString &c : excludedCycles) args << ("-xr!" + folder + "/Cycles/" + c);
        args << tmpZip << folder;
        zip.start(sevenZip, args);
    }
    else
    {
#ifdef Q_OS_WIN
        if(winTool == "tar")
        {
            QStringList args;
            args << "-c" << "--format=zip" << "-f" << tmpZip;
            for(const QString &c : excludedCycles)
            {
                args << ("--exclude=" + folder + "/Cycles/" + c + "/*");
                args << ("--exclude=" + folder + "/Cycles/" + c);
            }
            args << folder;
            zip.start("tar", args);
        }
        else
        {
            QString wlevel = (compressionLevel == 0) ? "NoCompression" : (compressionLevel <= 1 ? "Fastest" : "Optimal");
            QString ps = QString("Compress-Archive -Path '%1' -DestinationPath '%2' -CompressionLevel %3 -Force").arg(folder, tmpZip, wlevel);
            zip.start("powershell", QStringList() << "-NoProfile" << "-Command" << ps);
        }
#else
        QStringList args;
        args << "-r" << QString("-%1").arg(compressionLevel) << tmpZip << folder;
        if(!excludedCycles.isEmpty())
        {
            args << "-x";
            for(const QString &c : excludedCycles) args << (folder + "/Cycles/" + c + "/*");
        }
        zip.start("zip", args);
#endif
    }

    QString toolName = usingSeven ? "7z (multi-threaded)"
#ifdef Q_OS_WIN
                                  : (winTool == "tar" ? "Windows tar (bsdtar)" : "PowerShell Compress-Archive");
#else
                                  : "zip";
#endif
    emit logLine(QString("Zipping %1 (%2 files) with %3, level %4...")
                 .arg(folder).arg(totalFiles).arg(toolName).arg(compressionLevel));
    emit logLine("Archive target: " + tmpZip);

    if(!zip.waitForStarted(5000))
    {
        emit finished(false, QString(), "Unable to start the archiver.");
        return;
    }

    int filesDone = 0;
    int sevenPct = 0;
    QString lastName;
    QByteArray outBuf;
    while(zip.state() != QProcess::NotRunning)
    {
        if(cancel.loadRelaxed()) { zip.kill(); break; }
        zip.waitForReadyRead(200);
        outBuf += zip.readAllStandardOutput();

        if(usingSeven)
        {
            QRegularExpression re("(\\d+)%");
            QRegularExpressionMatchIterator mit = re.globalMatch(QString::fromUtf8(outBuf));
            while(mit.hasNext()) sevenPct = mit.next().captured(1).toInt();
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
            emit progress(sevenPct, QString("Zipping (7z multi-threaded): %1% — %2 MB written")
                          .arg(sevenPct).arg(tmpSize / (1024 * 1024)));
        else
        {
            int bytePct = (totalBytes > 0) ? (int)qMin((qint64)99, tmpSize * 100 / totalBytes) : 0;
            int pct = qMax(bytePct, (totalFiles > 0) ? qMin(99, filesDone * 100 / totalFiles) : 0);
            QString txt = (filesDone > 0)
                ? QString("Zipping (%1/%2): %3 — %4 / %5 MB").arg(filesDone).arg(totalFiles).arg(lastName)
                      .arg(tmpSize / (1024 * 1024)).arg(totalBytes / (1024 * 1024))
                : QString("Zipping: %1 / %2 MB written").arg(tmpSize / (1024 * 1024)).arg(totalBytes / (1024 * 1024));
            emit progress(pct, txt);
        }
    }

    if(cancel.loadRelaxed())
    {
        zip.waitForFinished(2000);
        if(QFile::exists(tmpZip)) QFile::remove(tmpZip);
        emit finished(false, QString(), QString());
        return;
    }
    if(zip.exitStatus() != QProcess::NormalExit || zip.exitCode() != 0)
    {
        QString e = QString::fromUtf8(zip.readAllStandardError());
        if(QFile::exists(tmpZip)) QFile::remove(tmpZip);
        QString hint;
        if(winTool == "powershell" && (e.contains("too long", Qt::CaseInsensitive) || e.contains("IOException")))
            hint = "\n\nPowerShell Compress-Archive cannot build archives larger than 2 GB. "
                   "Install 7-Zip (add 7z to PATH) to package this measurement.";
        emit finished(false, QString(),
                      "Archiver failed:\n" + (e.isEmpty() ? QString("exit code %1").arg(zip.exitCode()) : e) + hint);
        return;
    }
    if(!QFile::exists(tmpZip))
    {
        QString e = QString::fromUtf8(zip.readAllStandardError());
        QString tail = QString::fromUtf8(outBuf.right(300));
        emit finished(false, QString(),
                      "The archiver reported success but produced no file at:\n" + tmpZip
                      + (e.isEmpty() ? QString() : "\n\nstderr:\n" + e)
                      + (tail.isEmpty() ? QString() : "\n\nlast output:\n" + tail));
        return;
    }

    emit progress(100, "Moving archive into the measurement directory...");
    if(QFile::exists(zipPath)) QFile::remove(zipPath);
    if(!QFile::rename(tmpZip, zipPath))
    {
        if(!QFile::copy(tmpZip, zipPath))
        {
            emit finished(false, QString(), "Unable to place the archive into the measurement directory:\n" + zipPath);
            return;
        }
        QFile::remove(tmpZip);
    }

    emit finished(true, zipPath, QString());
}

QString PublishDatasetWnd::replyError(QNetworkReply *reply, int status, const QByteArray &raw)
{
    QString detail = QJsonDocument::fromJson(raw).object().value("detail").toString();
    if(!detail.isEmpty()) return detail;
    if(status > 0) return "HTTP " + QString::number(status);
    return reply->errorString();
}

void PublishDatasetWnd::uploadCleanup(bool success, const QString &msg)
{
    if(upWatchdog) upWatchdog->stop();
    if(upFile != nullptr) { upFile->close(); upFile->deleteLater(); upFile = nullptr; }
    upData.clear();
    currentReply = nullptr;
    if(netMgr != nullptr) { netMgr->deleteLater(); netMgr = nullptr; }
    emit uploadEnabledChanged();

    logLine(success ? msg : ("Upload failed: " + msg));
    setStatus(msg, success ? 100 : 0);
    if(!success) emit message("Error", "Upload failed — see the log for details.", true);
    if(!success && m_pipeline)
    {
        int idx = (m_stepFinal >= 0) ? m_stepFinal : (m_stepSend >= 0 ? m_stepSend : m_stepInit);
        pipeSet(idx, -2);
    }
    m_pipeline = false;
    emit pipelineChanged();
}

void PublishDatasetWnd::uploadToServer(const QString &token, bool published)
{
    if(lastZipPath.isEmpty() || !QFile::exists(lastZipPath))
    { logLine("Upload blocked: no .zip archive exists yet. Run Zip measurement first."); emit message("Warning", "Create the .zip first.", true); return; }
    if(netMgr != nullptr) { emit message("Warning", "An upload is already in progress.", false); return; }
    if(token.trimmed().isEmpty()) { logLine("Upload blocked: API token field is empty."); emit message("Warning", "Enter your API token first.", true); return; }

    upToken = token.trimmed();
    upPublished = published;
    m_pipeline = false;
    startUpload(false);
}

void PublishDatasetWnd::startUpload(bool pipeline)
{
    upFileName = QFileInfo(lastZipPath).fileName();

    upFile = new QFile(lastZipPath);
    if(!upFile->open(QIODevice::ReadOnly))
    {
        upFile->deleteLater(); upFile = nullptr;
        logLine("Upload failed: cannot open the archive for reading: " + lastZipPath);
        if(pipeline) pipelineAbort("Cannot open the .zip file (see the log).");
        else emit message("Error", "Cannot open the .zip file (see the log).", true);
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

    logLine(QString("Step 1/3: reserving upload slot on %1 ...").arg(PUBLISH_BASE_URL));
    setStatus("Upload 1/3: reserving upload slot...", -1);
    if(m_pipeline) m_stepInit = pipeAdd("Upload to server: reserving slot", -1);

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
    if(m_pipeline)
    {
        pipeSet(m_stepInit, 100);
        m_stepSend = pipeAdd(QString("Upload to server: sending %1 (%2 MB)").arg(upFileName).arg(upSize / (1024 * 1024)), 0);
    }

    QUrl relayUrl(QString(PUBLISH_BASE_URL) + "/api/datasets/upload/relay");
    QUrlQuery q; q.addQueryItem("upload_id", upId); relayUrl.setQuery(q);
    QNetworkRequest relayReq(relayUrl);
    relayReq.setRawHeader("Authorization", "Bearer " + upToken.toUtf8());
    relayReq.setHeader(QNetworkRequest::ContentTypeHeader, "application/zip");
    relayReq.setHeader(QNetworkRequest::ContentLengthHeader, upSize);
    relayReq.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);

    logLine(QString("Sending %1 (%2 mode, %3 MB)...").arg(upFileName).arg(upBuffered ? "buffered" : "streamed").arg(upSize / (1024 * 1024)));
    currentReply = upBuffered ? netMgr->post(relayReq, upData) : netMgr->post(relayReq, upFile);

    upLastSent = -1;
    upLastProgressMs = QDateTime::currentMSecsSinceEpoch();
    if(upWatchdog == nullptr)
    {
        upWatchdog = new QTimer(this);
        upWatchdog->setInterval(5000);
        connect(upWatchdog, &QTimer::timeout, this, [this](){
            if(currentReply == nullptr) { upWatchdog->stop(); return; }
            qint64 idle = QDateTime::currentMSecsSinceEpoch() - upLastProgressMs;
            bool neverStarted = (upLastSent <= 0);
            qint64 limit = neverStarted ? 45000 : 180000;
            if(idle > 20000 && !neverStarted)
                logLine(QString("Waiting on server to drain the upload... %1 MB sent, idle %2 s (server relaying to storage).")
                        .arg(upLastSent / (1024 * 1024)).arg(idle / 1000));
            if(idle > limit)
            {
                upWatchdog->stop();
                QString why = neverStarted
                    ? "the upload never started sending data — likely a proxy, firewall or antivirus blocking the HTTPS POST, or the network blocks large uploads"
                    : QString("the transfer stalled at %1 MB with no progress for %2 s — the server stopped accepting data (connection dropped, proxy/antivirus interrupted the TLS stream, or the server-side relay timed out)")
                        .arg(upLastSent / (1024 * 1024)).arg(idle / 1000);
                logLine("Upload stalled: " + why);
                if(currentReply) currentReply->abort();
            }
        });
    }
    upWatchdog->start();

    connect(currentReply, &QNetworkReply::uploadProgress, this, [this](qint64 sent, qint64 total){
        if(sent != upLastSent) { upLastSent = sent; upLastProgressMs = QDateTime::currentMSecsSinceEpoch(); }
        if(total <= 0) return;
        int pct = (int)(sent * 100 / total);
        if(sent >= total && upWatchdog) upWatchdog->stop();
        if(sent >= total) setStatus(QString("Upload 2/3: %1 sent — server validating/relaying...").arg(upFileName), -1);
        else setStatus(QString("Upload 2/3: %1 / %2 MB (%3%)").arg(sent / (1024 * 1024)).arg(total / (1024 * 1024)).arg(pct), pct);
        if(m_pipeline && pct != m_lastSendPct)
        {
            m_lastSendPct = pct;
            if(sent >= total) pipeSet(m_stepSend, 100, "Upload to server: sent — server relaying to storage");
            else pipeSet(m_stepSend, pct, QString("Upload to server: sending %1 / %2 MB").arg(sent / (1024 * 1024)).arg(total / (1024 * 1024)));
        }
    });
    connect(currentReply, &QNetworkReply::finished, this, &PublishDatasetWnd::onUploadRelayFinished);
}

void PublishDatasetWnd::onUploadRelayFinished()
{
    if(upWatchdog) upWatchdog->stop();
    QNetworkReply *reply = currentReply;
    if(reply == nullptr) return;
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
    if(m_pipeline)
    {
        pipeSet(m_stepSend, 100);
        m_stepFinal = pipeAdd("Upload to server: validating on server", -1);
    }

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

    QJsonObject obj = QJsonDocument::fromJson(raw).object();
    QJsonObject dataset = obj.value("dataset").toObject();
    QJsonObject report = obj.value("report").toObject();
    QString summaryMsg = QString("Dataset uploaded. Id %1, %2/%3, %4 files. %5")
        .arg(dataset.value("id").toInt())
        .arg(report.value("acquisition_type").toString())
        .arg(report.value("data_type").toString())
        .arg(report.value("file_count").toInt())
        .arg(upPublished ? "Published." : "Draft.");

    if(m_pipeline) pipeSet(m_stepFinal, 100, "Upload to server: done");
    uploadCleanup(true, "Upload complete.");
    logLine(summaryMsg);
    emit message("Success", summaryMsg, false);
}

void PublishDatasetWnd::cancelOp()
{
    cancelRequested = true;
    if(zipRunning && zipWorker != nullptr) zipWorker->cancel.storeRelaxed(1);
    if(currentReply != nullptr) currentReply->abort();
}

QString PublishDatasetWnd::presetsPath() const
{
    QString dir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    QDir().mkpath(dir);
    return dir + "/openept_publish_presets.json";
}

QStringList PublishDatasetWnd::presetList() const
{
    QStringList names;
    QFile f(presetsPath());
    if(f.open(QIODevice::ReadOnly))
    {
        names = QJsonDocument::fromJson(f.readAll()).object().value("presets").toObject().keys();
        f.close();
    }
    return names;
}

void PublishDatasetWnd::savePreset(const QString &name)
{
    if(name.trimmed().isEmpty()) return;
    QFile f(presetsPath());
    QJsonObject root;
    if(f.open(QIODevice::ReadOnly)) { root = QJsonDocument::fromJson(f.readAll()).object(); f.close(); }
    QJsonObject presets = root.value("presets").toObject();

    QJsonObject preset;
    for(const publish_field_t &fld : fields)
    {
        if(fld.source != "user" || fld.value.isEmpty()) continue;
        preset.insert(fld.group + "." + fld.key, fld.value);
    }
    presets.insert(name.trimmed(), preset);
    root.insert("presets", presets);
    if(f.open(QIODevice::WriteOnly | QIODevice::Text)) { f.write(QJsonDocument(root).toJson(QJsonDocument::Indented)); f.close(); }
}

void PublishDatasetWnd::deletePreset(const QString &name)
{
    QFile f(presetsPath());
    QJsonObject root;
    if(f.open(QIODevice::ReadOnly)) { root = QJsonDocument::fromJson(f.readAll()).object(); f.close(); }
    QJsonObject presets = root.value("presets").toObject();
    presets.remove(name);
    root.insert("presets", presets);
    if(f.open(QIODevice::WriteOnly | QIODevice::Text)) { f.write(QJsonDocument(root).toJson(QJsonDocument::Indented)); f.close(); }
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
        setValue(full.left(dot), full.mid(dot + 1), it.value().toString());
    }
    markDirty();
    emit fieldsChanged();
}
