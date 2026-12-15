#ifndef MULTICYCLEANALYSISWND_H
#define MULTICYCLEANALYSISWND_H

#include <QWidget>
#include <QVector>
#include <QString>
#include <QSet>
#include <QColor>

#include "Windows/Plot/plot.h"

class QTableWidget;
class QComboBox;
class QLabel;
class QCheckBox;
class QSpinBox;

typedef struct
{
    double  soc;

    bool    ocvValid;
    double  ocv;

    bool    r0Valid;
    double  r0;

    bool    r1Valid;
    double  r1;
    double  c1;

    bool    r2Valid;
    double  r2;
    double  c2;
}multicycle_point_t;

typedef struct
{
    int     index;
    bool    hasParams;
    double  capacity;

    QVector<multicycle_point_t> points;

    bool    hasOcv;      double meanOcv;
    bool    hasChargeOcv; double meanChargeOcv;
    QVector<double> chargeOcvSoc;
    QVector<double> chargeOcvVal;

    bool    hasR0;       double meanR0;
    bool    hasR1;       double meanR1;
    bool    hasR2;       double meanR2;
    bool    hasRtotal;   double meanRtotal;
    bool    hasC1;       double meanC1;
    bool    hasC2;       double meanC2;

    bool    hasCharge;
    double  chargeCapacity;

    bool    hasDischarge;
    double  dischargeCapacity;
}multicycle_summary_t;

class MultiCycleAnalysisWnd : public QWidget
{
    Q_OBJECT

public:
    explicit            MultiCycleAnalysisWnd(QWidget *parent = nullptr);

    void                setSummaries(const QVector<multicycle_summary_t> &aSummaries);

private slots:
    void                onParamChanged(int index);
    void                onSubParamChanged(int index);
    void                onCycleVisibilityChanged();
    void                onExport();

private:
    QTableWidget       *table;
    Plot               *plot;
    QComboBox          *paramCombo;
    QComboBox          *subCombo;
    QLabel             *subLabel;
    QLabel             *dvLabel;
    QSpinBox           *dvSpin;
    QWidget            *cycleBar;
    QVector<QCheckBox*> cycleChecks;
    QSet<int>           hiddenCycles;

    QVector<multicycle_summary_t> summaries;

    void                fillTable();
    void                rebuildCycleBar();
    void                updateSubCombo();
    void                updatePlot();
    QColor              cycleColor(int seriesIndex) const;
};

#endif // MULTICYCLEANALYSISWND_H
