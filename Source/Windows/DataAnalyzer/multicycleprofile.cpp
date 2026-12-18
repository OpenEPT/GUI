#include "multicycleprofile.h"
#include "Processing/batteryparamsextraction.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QTextStream>
#include <algorithm>

#define MULTICYCLE_CHARGE_START         "Charge Start"
#define MULTICYCLE_CHARGE_END           "Charge End"
#define MULTICYCLE_DISCHARGE_START      "Discharge Start"
#define MULTICYCLE_DISCHARGE_STOP       "Discharge Stop"
#define MULTICYCLE_DISCHARGE_END        "Discharge End"
#define MULTICYCLE_DEDUP_WINDOW         2000
#define MULTICYCLE_MAXKEY_TOLERANCE     2000
#define MULTICYCLE_TAIL_READBACK        8192

MultiCycleProfile::MultiCycleProfile()
{
}

bool MultiCycleProfile::isMultiCycle(const QString &profilePath)
{
    QDir cyclesDir(profilePath + "/Cycles");
    if(!cyclesDir.exists()) return false;

    QRegularExpression re("^Cycle(\\d+)$");
    const QStringList entries = cyclesDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for(const QString &e : entries)
        if(re.match(e).hasMatch()) return true;
    return false;
}

bool MultiCycleProfile::load(const QString &profilePath)
{
    prvBasePath = profilePath;
    prvCycles.clear();
    prvWarnings.clear();
    prvProgram.clear();

    parseProgram(profilePath + "/OpenEPT.txt");
    enumerateCycles();

    return !prvCycles.isEmpty();
}

void MultiCycleProfile::parseProgram(const QString &openEptPath)
{
    QFile f(openEptPath);
    if(!f.open(QIODevice::ReadOnly | QIODevice::Text)) return;

    QRegularExpression re("^Cycle\\s+(\\d+)\\s+(.+?):\\s*(.*)$");
    QTextStream in(&f);
    while(!in.atEnd())
    {
        QRegularExpressionMatch m = re.match(in.readLine().trimmed());
        if(!m.hasMatch()) continue;

        int idx = m.captured(1).toInt();
        QString field = m.captured(2).trimmed().toLower();
        QString value = m.captured(3).trimmed();

        multicycle_cycle_t c = prvProgram.value(idx);
        c.index = idx;
        c.hasProgram = true;
        if(field == "dir")                      c.relDir = value;
        else if(field == "row")                 c.programRow = value.toInt();
        else if(field == "charge current [ma]") c.chargeCurrent = value.toInt();
        else if(field == "term voltage [v]")    c.termVoltage = value.toDouble();
        else if(field == "term current [pct]")  c.termCurrent = value.toInt();
        else if(field == "discharge profile")   c.dischargeProfile = value;
        else if(field == "charge relax")        c.chargeRelax = value;
        else if(field == "discharge relax")     c.dischargeRelax = value;
        prvProgram.insert(idx, c);
    }
    f.close();
}

void MultiCycleProfile::enumerateCycles()
{
    QDir cyclesDir(prvBasePath + "/Cycles");
    if(!cyclesDir.exists())
    {
        prvWarnings.append("No 'Cycles' directory found in the selected profile.");
        return;
    }

    QRegularExpression re("^Cycle(\\d+)$");
    QVector<int> indices;
    const QStringList entries = cyclesDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for(const QString &e : entries)
    {
        QRegularExpressionMatch m = re.match(e);
        if(m.hasMatch()) indices.append(m.captured(1).toInt());
    }
    std::sort(indices.begin(), indices.end());

    for(int idx : indices)
    {
        multicycle_cycle_t c;
        if(prvProgram.contains(idx))
        {
            c = prvProgram.value(idx);
        }
        else
        {
            c.index = idx;
            c.hasProgram = false;
            c.programRow = 0;
            c.chargeCurrent = 0;
            c.termVoltage = 0.0;
            c.termCurrent = 0;
            prvWarnings.append(QString("Cycle %1 has no program entry in OpenEPT.txt.").arg(idx));
        }
        c.relDir = QString("Cycles/Cycle%1").arg(idx);
        prvCycles.append(c);
    }
}

long MultiCycleProfile::cycleMaxKey(const QString &cycleDirPath)
{
    QFile f(cycleDirPath + "/vc.csv");
    if(!f.open(QIODevice::ReadOnly | QIODevice::Text)) return -1;

    long size = (long)f.size();
    long readback = qMin((long)MULTICYCLE_TAIL_READBACK, size);
    f.seek(size - readback);
    QByteArray tail = f.read(readback);
    f.close();

    const QList<QByteArray> lines = tail.split('\n');
    for(int i = lines.size() - 1; i >= 0; i--)
    {
        QByteArray ln = lines[i].trimmed();
        if(ln.isEmpty()) continue;
        const QList<QByteArray> cols = ln.split(',');
        if(cols.size() >= 2)
        {
            bool ok;
            double key = cols[1].trimmed().toDouble(&ok);
            if(ok) return (long)key;
        }
    }
    return -1;
}

QVector<QPair<QString, int>> MultiCycleProfile::loadCycleMarkers(const QString &cycleDirPath, long maxKey, QStringList *warnings)
{
    QVector<QPair<QString, int>> raw;

    QFile f(cycleDirPath + "/ep.csv");
    if(!f.open(QIODevice::ReadOnly | QIODevice::Text)) return raw;

    QTextStream in(&f);
    while(!in.atEnd())
    {
        QString t = in.readLine().trimmed();
        if(t.isEmpty()) continue;
        int comma = t.lastIndexOf(',');
        if(comma <= 0) continue;
        bool ok;
        int key = t.mid(comma + 1).trimmed().toInt(&ok);
        if(!ok) continue;
        raw.append(qMakePair(t.left(comma).trimmed(), key));
    }
    f.close();

    int outOfRange = 0;
    QVector<QPair<QString, int>> inRange;
    for(const QPair<QString, int> &m : raw)
    {
        if(m.second < 0 || (maxKey >= 0 && m.second > maxKey + MULTICYCLE_MAXKEY_TOLERANCE))
        {
            outOfRange++;
            continue;
        }
        inRange.append(m);
    }

    std::stable_sort(inRange.begin(), inRange.end(),
                     [](const QPair<QString, int> &a, const QPair<QString, int> &b){ return a.second < b.second; });

    int duplicates = 0;
    QVector<QPair<QString, int>> cleaned;
    for(const QPair<QString, int> &m : inRange)
    {
        bool dup = false;
        for(int j = cleaned.size() - 1; j >= 0; j--)
        {
            if(cleaned[j].second < m.second - MULTICYCLE_DEDUP_WINDOW) break;
            if(cleaned[j].first == m.first) { dup = true; break; }
        }
        if(dup) { duplicates++; continue; }
        cleaned.append(m);
    }

    if(warnings)
    {
        QString name = QFileInfo(cycleDirPath).fileName();
        if(outOfRange > 0)
            warnings->append(QString("%1: %2 out-of-range marker(s) dropped (key beyond the recorded samples).").arg(name).arg(outOfRange));
        if(duplicates > 0)
            warnings->append(QString("%1: %2 duplicate marker(s) dropped.").arg(name).arg(duplicates));
    }

    normalizeCycleMarkers(cleaned, QFileInfo(cycleDirPath).fileName(), warnings);

    return cleaned;
}

void MultiCycleProfile::normalizeCycleMarkers(QVector<QPair<QString, int>> &markers, const QString &cycleName, QStringList *warnings)
{
    int dischargeStartIndex = -1;
    int dischargeStartKey = -1;
    int firstPulseStartKey = -1;
    int dischargeStopKey = -1;

    for(int i = 0; i < markers.size(); i++)
    {
        const QString &n = markers[i].first;
        if(n == MULTICYCLE_DISCHARGE_START && (dischargeStartKey < 0 || markers[i].second < dischargeStartKey))
        {
            dischargeStartKey = markers[i].second;
            dischargeStartIndex = i;
        }
        if(n == BATTERYPARAMS_DEFAULT_PULSE_START_MARKER && (firstPulseStartKey < 0 || markers[i].second < firstPulseStartKey))
            firstPulseStartKey = markers[i].second;
        if((n == MULTICYCLE_DISCHARGE_STOP || n == MULTICYCLE_DISCHARGE_END) && markers[i].second > dischargeStopKey)
            dischargeStopKey = markers[i].second;
    }

    if(dischargeStartIndex >= 0 && firstPulseStartKey >= 0 && firstPulseStartKey < dischargeStartKey)
    {
        markers[dischargeStartIndex].second = firstPulseStartKey;
        if(warnings)
            warnings->append(QString("%1: Discharge Start moved from %2 to %3 (a Pulse Start preceded it).")
                             .arg(cycleName).arg(dischargeStartKey).arg(firstPulseStartKey));
        std::stable_sort(markers.begin(), markers.end(),
                         [](const QPair<QString, int> &a, const QPair<QString, int> &b){ return a.second < b.second; });
    }

    if(dischargeStopKey >= 0)
    {
        int dropped = 0;
        QVector<QPair<QString, int>> kept;
        for(const QPair<QString, int> &m : markers)
        {
            bool pulsePause = (m.first == BATTERYPARAMS_DEFAULT_PULSE_START_MARKER ||
                               m.first == BATTERYPARAMS_DEFAULT_PULSE_END_MARKER ||
                               m.first == BATTERYPARAMS_DEFAULT_PAUSE_START_MARKER ||
                               m.first == BATTERYPARAMS_DEFAULT_PAUSE_END_MARKER);
            if(pulsePause && m.second > dischargeStopKey)
            {
                dropped++;
                continue;
            }
            kept.append(m);
        }
        if(dropped > 0)
        {
            markers = kept;
            if(warnings)
                warnings->append(QString("%1: %2 pulse/pause marker(s) after Discharge Stop dropped.").arg(cycleName).arg(dropped));
        }
    }
}

multicycle_marker_summary_t MultiCycleProfile::markerSummary(const QVector<QPair<QString, int>> &markers)
{
    multicycle_marker_summary_t s;
    s.hasPulsePause = false;
    s.hasCharge = false;
    s.hasDischarge = false;

    bool pulse = false, pause = false, chargeStart = false, chargeEnd = false, dischargeStart = false, dischargeEnd = false;
    for(const QPair<QString, int> &m : markers)
    {
        const QString n = m.first.trimmed();
        if(n == BATTERYPARAMS_DEFAULT_PULSE_START_MARKER) pulse = true;
        else if(n == BATTERYPARAMS_DEFAULT_PAUSE_START_MARKER) pause = true;
        else if(n == MULTICYCLE_CHARGE_START) chargeStart = true;
        else if(n == MULTICYCLE_CHARGE_END) chargeEnd = true;
        else if(n == MULTICYCLE_DISCHARGE_START) dischargeStart = true;
        else if(n == MULTICYCLE_DISCHARGE_STOP || n == MULTICYCLE_DISCHARGE_END) dischargeEnd = true;
    }

    s.hasPulsePause = pulse && pause;
    s.hasCharge = chargeStart && chargeEnd;
    s.hasDischarge = dischargeStart && dischargeEnd;
    return s;
}

QVector<multicycle_cycle_t> MultiCycleProfile::cycles() const
{
    return prvCycles;
}

QStringList MultiCycleProfile::warnings() const
{
    return prvWarnings;
}

QString MultiCycleProfile::basePath() const
{
    return prvBasePath;
}

QString MultiCycleProfile::cycleDirPath(int index) const
{
    return prvBasePath + QString("/Cycles/Cycle%1").arg(index);
}
