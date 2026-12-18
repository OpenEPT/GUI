#ifndef MULTICYCLEPROFILE_H
#define MULTICYCLEPROFILE_H

#include <QString>
#include <QStringList>
#include <QVector>
#include <QPair>
#include <QMap>

typedef struct
{
    int         index;
    QString     relDir;
    bool        hasProgram;
    int         programRow;
    int         chargeCurrent;
    double      termVoltage;
    int         termCurrent;
    QString     dischargeProfile;
    QString     chargeRelax;
    QString     dischargeRelax;
}multicycle_cycle_t;

typedef struct
{
    bool        hasPulsePause;
    bool        hasCharge;
    bool        hasDischarge;
}multicycle_marker_summary_t;

class MultiCycleProfile
{
public:
    explicit                            MultiCycleProfile();

    static bool                         isMultiCycle(const QString &profilePath);

    bool                                load(const QString &profilePath);

    QVector<multicycle_cycle_t>         cycles() const;
    QStringList                         warnings() const;
    QString                             basePath() const;
    QString                             cycleDirPath(int index) const;

    static QVector<QPair<QString, int>> loadCycleMarkers(const QString &cycleDirPath, long maxKey, QStringList *warnings);
    static long                         cycleMaxKey(const QString &cycleDirPath);
    static multicycle_marker_summary_t  markerSummary(const QVector<QPair<QString, int>> &markers);

private:
    void                                parseProgram(const QString &openEptPath);
    void                                enumerateCycles();
    static void                         normalizeCycleMarkers(QVector<QPair<QString, int>> &markers, const QString &cycleName, QStringList *warnings);

    QString                             prvBasePath;
    QVector<multicycle_cycle_t>         prvCycles;
    QStringList                         prvWarnings;
    QMap<int, multicycle_cycle_t>       prvProgram;
};

#endif // MULTICYCLEPROFILE_H
