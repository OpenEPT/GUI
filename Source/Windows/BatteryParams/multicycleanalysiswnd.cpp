#include "multicycleanalysiswnd.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QSplitter>
#include <QScrollArea>
#include <QCheckBox>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QHeaderView>
#include <QComboBox>
#include <QSpinBox>
#include <QPushButton>
#include <QLabel>
#include <QFileDialog>
#include <QFile>
#include <QTextStream>
#include <algorithm>

#define MULTICYCLE_VIEW_OCV_CURVE      0
#define MULTICYCLE_VIEW_R_CURVE        1
#define MULTICYCLE_VIEW_C_CURVE        2
#define MULTICYCLE_VIEW_R_MEAN         3
#define MULTICYCLE_VIEW_C_MEAN         4
#define MULTICYCLE_VIEW_OCV_MEAN       5
#define MULTICYCLE_VIEW_CHARGE         6
#define MULTICYCLE_VIEW_DISCHARGE      7
#define MULTICYCLE_VIEW_DQDV           8

static const char *MULTICYCLE_VIEW_NAMES[] =
{
    "OCV vs SoC",
    "Resistance vs SoC",
    "Capacitance vs SoC",
    "Mean resistance (per cycle)",
    "Mean capacitance (per cycle)",
    "Mean OCV (per cycle)",
    "Charge capacity (per cycle)",
    "Discharge capacity (per cycle)",
    "Incremental capacity dQ/dV"
};

static void prvDqDv(const QVector<double> &soc, const QVector<double> &v, double capacity, double dVmin,
                    QVector<double> *outV, QVector<double> *outDqdv)
{
    outV->clear();
    outDqdv->clear();

    QVector<QPair<double, double>> pts;
    for(int i = 0; i < soc.size() && i < v.size(); i++)
        pts.append(qMakePair(v[i], soc[i]));
    if(pts.size() < 2) return;

    std::sort(pts.begin(), pts.end(), [](const QPair<double, double> &a, const QPair<double, double> &b){ return a.first < b.first; });

    if(dVmin < 1e-6) dVmin = 1e-6;
    double qScale = (capacity > 0) ? (capacity / 100.0) : 1.0;

    int n = pts.size();
    int i = 0;
    while(i < n - 1)
    {
        int j = i + 1;
        while(j < n && (pts[j].first - pts[i].first) < dVmin) j++;
        if(j >= n) break;
        double dV = pts[j].first - pts[i].first;
        double dQ = (pts[j].second - pts[i].second) * qScale;
        outV->append((pts[i].first + pts[j].first) / 2.0);
        outDqdv->append(dQ / dV);
        i = j;
    }
}

static bool prvPointResistance(const multicycle_point_t &p, int sub, double *value)
{
    switch(sub)
    {
    case 0: *value = p.r0; return p.r0Valid;
    case 1: *value = p.r1; return p.r1Valid;
    case 2: *value = p.r2; return p.r2Valid;
    case 3: *value = p.r0 + p.r1 + p.r2; return p.r0Valid && p.r1Valid && p.r2Valid;
    }
    return false;
}

static bool prvPointCapacitance(const multicycle_point_t &p, int sub, double *value)
{
    switch(sub)
    {
    case 0: *value = p.c1; return p.r1Valid;
    case 1: *value = p.c2; return p.r2Valid;
    }
    return false;
}

static bool prvMeanResistance(const multicycle_summary_t &s, int sub, double *value)
{
    switch(sub)
    {
    case 0: *value = s.meanR0;     return s.hasR0;
    case 1: *value = s.meanR1;     return s.hasR1;
    case 2: *value = s.meanR2;     return s.hasR2;
    case 3: *value = s.meanRtotal; return s.hasRtotal;
    }
    return false;
}

static bool prvMeanCapacitance(const multicycle_summary_t &s, int sub, double *value)
{
    switch(sub)
    {
    case 0: *value = s.meanC1; return s.hasC1;
    case 1: *value = s.meanC2; return s.hasC2;
    }
    return false;
}

MultiCycleAnalysisWnd::MultiCycleAnalysisWnd(QWidget *parent) :
    QWidget(parent)
{
    setWindowTitle("Multicycle analysis");
    setAttribute(Qt::WA_QuitOnClose, false);

    QVBoxLayout *mainLayout = new QVBoxLayout(this);

    QHBoxLayout *topLayout = new QHBoxLayout();
    topLayout->addWidget(new QLabel("View:", this));
    paramCombo = new QComboBox(this);
    for(unsigned int i = 0; i < sizeof(MULTICYCLE_VIEW_NAMES) / sizeof(MULTICYCLE_VIEW_NAMES[0]); i++)
        paramCombo->addItem(MULTICYCLE_VIEW_NAMES[i]);
    topLayout->addWidget(paramCombo);

    subLabel = new QLabel("Component:", this);
    topLayout->addWidget(subLabel);
    subCombo = new QComboBox(this);
    topLayout->addWidget(subCombo);

    dvLabel = new QLabel("ΔV [mV]:", this);
    topLayout->addWidget(dvLabel);
    dvSpin = new QSpinBox(this);
    dvSpin->setRange(1, 300);
    dvSpin->setSingleStep(5);
    dvSpin->setValue(20);
    topLayout->addWidget(dvSpin);

    topLayout->addStretch();
    QPushButton *exportButton = new QPushButton("Export CSV", this);
    topLayout->addWidget(exportButton);
    mainLayout->addLayout(topLayout);

    QScrollArea *cycleScroll = new QScrollArea(this);
    cycleScroll->setWidgetResizable(true);
    cycleScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    cycleScroll->setFixedHeight(44);
    cycleBar = new QWidget(cycleScroll);
    new QHBoxLayout(cycleBar);
    cycleScroll->setWidget(cycleBar);
    mainLayout->addWidget(cycleScroll);

    QSplitter *splitter = new QSplitter(Qt::Vertical, this);
    plot = new Plot(480, 280, false, splitter);
    table = new QTableWidget(splitter);
    splitter->addWidget(plot);
    splitter->addWidget(table);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 2);
    splitter->setChildrenCollapsible(false);
    mainLayout->addWidget(splitter, 1);

    connect(paramCombo, SIGNAL(currentIndexChanged(int)), this, SLOT(onParamChanged(int)));
    connect(subCombo, SIGNAL(currentIndexChanged(int)), this, SLOT(onSubParamChanged(int)));
    connect(dvSpin, SIGNAL(valueChanged(int)), this, SLOT(onSubParamChanged(int)));
    connect(exportButton, SIGNAL(clicked()), this, SLOT(onExport()));

    resize(880, 720);
}

QColor MultiCycleAnalysisWnd::cycleColor(int seriesIndex) const
{
    static const QColor palette[] =
    {
        QColor(40, 90, 200), QColor(220, 50, 50), QColor(30, 150, 60),
        QColor(200, 120, 20), QColor(150, 40, 200), QColor(20, 160, 170),
        QColor(180, 20, 110), QColor(110, 110, 40)
    };
    int n = sizeof(palette) / sizeof(palette[0]);
    return palette[seriesIndex % n];
}

void MultiCycleAnalysisWnd::setSummaries(const QVector<multicycle_summary_t> &aSummaries)
{
    summaries = aSummaries;
    hiddenCycles.clear();
    rebuildCycleBar();
    fillTable();
    updateSubCombo();
    updatePlot();
}

void MultiCycleAnalysisWnd::rebuildCycleBar()
{
    QHBoxLayout *layout = qobject_cast<QHBoxLayout*>(cycleBar->layout());
    QLayoutItem *item;
    while((item = layout->takeAt(0)) != nullptr)
    {
        if(item->widget()) item->widget()->deleteLater();
        delete item;
    }
    cycleChecks.clear();

    layout->addWidget(new QLabel("Show cycles:", cycleBar));
    for(int i = 0; i < summaries.size(); i++)
    {
        QCheckBox *cb = new QCheckBox(QString("Cycle %1").arg(summaries[i].index), cycleBar);
        cb->setChecked(true);
        QColor col = cycleColor(i);
        cb->setStyleSheet(QString("QCheckBox{color: rgb(%1,%2,%3);}").arg(col.red()).arg(col.green()).arg(col.blue()));
        connect(cb, SIGNAL(toggled(bool)), this, SLOT(onCycleVisibilityChanged()));
        layout->addWidget(cb);
        cycleChecks.append(cb);
    }
    layout->addStretch();
}

void MultiCycleAnalysisWnd::onCycleVisibilityChanged()
{
    hiddenCycles.clear();
    for(int i = 0; i < cycleChecks.size(); i++)
        if(!cycleChecks[i]->isChecked()) hiddenCycles.insert(i);

    for(int r = 0; r < summaries.size(); r++)
        table->setRowHidden(r, hiddenCycles.contains(r));

    updatePlot();
}

void MultiCycleAnalysisWnd::fillTable()
{
    QStringList headers;
    headers << "Cycle" << "OCV pulse [V]" << "OCV charge [V]" << "R0 [Ohm]" << "R1 [Ohm]" << "R2 [Ohm]" << "Rtotal [Ohm]"
            << "C1 [F]" << "C2 [F]" << "Charge [mAh]" << "Discharge [mAh]";

    table->clear();
    table->setColumnCount(headers.size());
    table->setHorizontalHeaderLabels(headers);
    table->setRowCount(summaries.size());

    for(int r = 0; r < summaries.size(); r++)
    {
        const multicycle_summary_t &s = summaries[r];

        QTableWidgetItem *cyc = new QTableWidgetItem(QString::number(s.index));
        cyc->setFlags(cyc->flags() & ~Qt::ItemIsEditable);
        table->setItem(r, 0, cyc);

        auto setCell = [&](int col, bool avail, double value, char fmt, int prec)
        {
            QString text = avail ? QString::number(value, fmt, prec) : QString("-");
            QTableWidgetItem *item = new QTableWidgetItem(text);
            item->setFlags(item->flags() & ~Qt::ItemIsEditable);
            table->setItem(r, col, item);
        };

        setCell(1, s.hasOcv, s.meanOcv, 'f', 4);
        setCell(2, s.hasChargeOcv, s.meanChargeOcv, 'f', 4);
        setCell(3, s.hasR0, s.meanR0, 'f', 4);
        setCell(4, s.hasR1, s.meanR1, 'f', 4);
        setCell(5, s.hasR2, s.meanR2, 'f', 4);
        setCell(6, s.hasRtotal, s.meanRtotal, 'f', 4);
        setCell(7, s.hasC1, s.meanC1, 'g', 4);
        setCell(8, s.hasC2, s.meanC2, 'g', 4);
        setCell(9, s.hasCharge, s.chargeCapacity, 'f', 2);
        setCell(10, s.hasDischarge, s.dischargeCapacity, 'f', 2);

        table->setRowHidden(r, hiddenCycles.contains(r));
    }

    table->resizeColumnsToContents();
}

void MultiCycleAnalysisWnd::updateSubCombo()
{
    int view = paramCombo->currentIndex();
    bool resistance = (view == MULTICYCLE_VIEW_R_CURVE || view == MULTICYCLE_VIEW_R_MEAN);
    bool capacitance = (view == MULTICYCLE_VIEW_C_CURVE || view == MULTICYCLE_VIEW_C_MEAN);
    bool ocvCurve = (view == MULTICYCLE_VIEW_OCV_CURVE);
    bool ocvMean = (view == MULTICYCLE_VIEW_OCV_MEAN);
    bool dqdv = (view == MULTICYCLE_VIEW_DQDV);

    subCombo->blockSignals(true);
    subCombo->clear();
    if(resistance)
        subCombo->addItems(QStringList() << "R0" << "R1" << "R2" << "Rtotal");
    else if(capacitance)
        subCombo->addItems(QStringList() << "C1" << "C2");
    else if(ocvCurve)
        subCombo->addItems(QStringList() << "Both" << "Pulse-based" << "Charge-based");
    else if(ocvMean || dqdv)
        subCombo->addItems(QStringList() << "Pulse-based" << "Charge-based");
    subCombo->blockSignals(false);

    bool show = resistance || capacitance || ocvCurve || ocvMean || dqdv;
    subLabel->setVisible(show);
    subCombo->setVisible(show);
    dvLabel->setVisible(dqdv);
    dvSpin->setVisible(dqdv);
}

void MultiCycleAnalysisWnd::updatePlot()
{
    int view = paramCombo->currentIndex();
    int sub = subCombo->currentIndex();
    if(sub < 0) sub = 0;

    plot->seriesClear();

    if(view == MULTICYCLE_VIEW_OCV_CURVE)
    {
        plot->setXLabel("SoC [%]");
        plot->setYLabel("OCV [V]");

        bool showPulse = (sub == 0 || sub == 1);
        bool showCharge = (sub == 0 || sub == 2);

        for(int ci = 0; ci < summaries.size(); ci++)
        {
            if(hiddenCycles.contains(ci)) continue;
            const multicycle_summary_t &s = summaries[ci];
            QColor col = cycleColor(ci);

            if(showPulse)
            {
                QVector<QPair<double, double>> pts;
                for(const multicycle_point_t &p : s.points)
                    if(p.ocvValid) pts.append(qMakePair(p.soc, p.ocv));
                if(!pts.isEmpty())
                {
                    std::sort(pts.begin(), pts.end(), [](const QPair<double, double> &a, const QPair<double, double> &b){ return a.first < b.first; });
                    QVector<double> x, y;
                    for(const QPair<double, double> &pr : pts) { x.append(pr.first); y.append(pr.second); }
                    plot->seriesAdd(QString("Cycle %1 (pulse)").arg(s.index), col, x, y);
                }
            }

            if(showCharge && s.hasChargeOcv && !s.chargeOcvSoc.isEmpty())
            {
                QCPGraph *g = plot->seriesAdd(QString("Cycle %1 (charge)").arg(s.index), col, s.chargeOcvSoc, s.chargeOcvVal);
                QPen pen(col, 2);
                pen.setStyle(Qt::DashLine);
                g->setPen(pen);
                g->setScatterStyle(QCPScatterStyle(QCPScatterStyle::ssNone));
            }
        }
        plot->legendSetVisible(true);
    }
    else if(view == MULTICYCLE_VIEW_DQDV)
    {
        plot->setXLabel("Voltage [V]");
        plot->setYLabel("dQ/dV [mAh/V]");
        bool useCharge = (sub == 1);
        double dVmin = dvSpin->value() / 1000.0;

        for(int ci = 0; ci < summaries.size(); ci++)
        {
            if(hiddenCycles.contains(ci)) continue;
            const multicycle_summary_t &s = summaries[ci];

            QVector<double> srcSoc, srcV;
            if(useCharge)
            {
                srcSoc = s.chargeOcvSoc;
                srcV = s.chargeOcvVal;
            }
            else
            {
                for(const multicycle_point_t &p : s.points)
                    if(p.ocvValid) { srcSoc.append(p.soc); srcV.append(p.ocv); }
            }

            QVector<double> x, y;
            prvDqDv(srcSoc, srcV, s.capacity, dVmin, &x, &y);
            if(x.isEmpty()) continue;
            plot->seriesAdd(QString("Cycle %1").arg(s.index), cycleColor(ci), x, y);
        }
        plot->legendSetVisible(true);
    }
    else if(view == MULTICYCLE_VIEW_R_CURVE || view == MULTICYCLE_VIEW_C_CURVE)
    {
        plot->setXLabel("SoC [%]");
        plot->setYLabel((view == MULTICYCLE_VIEW_R_CURVE)
            ? QString("Resistance %1 [Ohm]").arg(subCombo->currentText())
            : QString("Capacitance %1 [F]").arg(subCombo->currentText()));

        for(int ci = 0; ci < summaries.size(); ci++)
        {
            if(hiddenCycles.contains(ci)) continue;
            const multicycle_summary_t &s = summaries[ci];

            QVector<QPair<double, double>> pts;
            for(const multicycle_point_t &p : s.points)
            {
                double value;
                bool ok = (view == MULTICYCLE_VIEW_R_CURVE) ? prvPointResistance(p, sub, &value)
                                                            : prvPointCapacitance(p, sub, &value);
                if(ok) pts.append(qMakePair(p.soc, value));
            }
            if(pts.isEmpty()) continue;

            std::sort(pts.begin(), pts.end(), [](const QPair<double, double> &a, const QPair<double, double> &b){ return a.first < b.first; });
            QVector<double> x, y;
            for(const QPair<double, double> &pr : pts) { x.append(pr.first); y.append(pr.second); }
            plot->seriesAdd(QString("Cycle %1").arg(s.index), cycleColor(ci), x, y);
        }
        plot->legendSetVisible(true);
    }
    else
    {
        plot->setXLabel("Cycle");
        QString yLabel = paramCombo->currentText();
        if(view == MULTICYCLE_VIEW_R_MEAN) yLabel = QString("Mean resistance %1 [Ohm]").arg(subCombo->currentText());
        else if(view == MULTICYCLE_VIEW_C_MEAN) yLabel = QString("Mean capacitance %1 [F]").arg(subCombo->currentText());
        else if(view == MULTICYCLE_VIEW_OCV_MEAN) yLabel = QString("Mean OCV %1 [V]").arg(subCombo->currentText());
        else if(view == MULTICYCLE_VIEW_CHARGE) yLabel = "Charge capacity [mAh]";
        else if(view == MULTICYCLE_VIEW_DISCHARGE) yLabel = "Discharge capacity [mAh]";
        plot->setYLabel(yLabel);

        QVector<double> x, y;
        for(int ci = 0; ci < summaries.size(); ci++)
        {
            if(hiddenCycles.contains(ci)) continue;
            const multicycle_summary_t &s = summaries[ci];
            double value;
            bool ok = false;
            switch(view)
            {
            case MULTICYCLE_VIEW_R_MEAN:    ok = prvMeanResistance(s, sub, &value); break;
            case MULTICYCLE_VIEW_C_MEAN:    ok = prvMeanCapacitance(s, sub, &value); break;
            case MULTICYCLE_VIEW_OCV_MEAN:
                if(sub == 1) { value = s.meanChargeOcv; ok = s.hasChargeOcv; }
                else         { value = s.meanOcv;       ok = s.hasOcv; }
                break;
            case MULTICYCLE_VIEW_CHARGE:    value = s.chargeCapacity; ok = s.hasCharge; break;
            case MULTICYCLE_VIEW_DISCHARGE: value = s.dischargeCapacity; ok = s.hasDischarge; break;
            }
            if(ok) { x.append(s.index); y.append(value); }
        }

        plot->seriesAdd(yLabel, cycleColor(0), x, y);
        plot->legendSetVisible(false);
    }
}

void MultiCycleAnalysisWnd::onParamChanged(int index)
{
    Q_UNUSED(index);
    updateSubCombo();
    updatePlot();
}

void MultiCycleAnalysisWnd::onSubParamChanged(int index)
{
    Q_UNUSED(index);
    updatePlot();
}

void MultiCycleAnalysisWnd::onExport()
{
    QString path = QFileDialog::getSaveFileName(this, "Export multicycle analysis", "multicycle_analysis.csv",
                                                "CSV files (*.csv);;All files (*)");
    if(path.isEmpty()) return;

    QFile file(path);
    if(!file.open(QIODevice::WriteOnly | QIODevice::Text)) return;

    QTextStream out(&file);
    out << "Cycle,OCV pulse [V],OCV charge [V],R0 [Ohm],R1 [Ohm],R2 [Ohm],Rtotal [Ohm],C1 [F],C2 [F],Charge [mAh],Discharge [mAh]\n";
    for(const multicycle_summary_t &s : summaries)
    {
        out << s.index << ",";
        out << (s.hasOcv ? QString::number(s.meanOcv, 'f', 6) : QString()) << ",";
        out << (s.hasChargeOcv ? QString::number(s.meanChargeOcv, 'f', 6) : QString()) << ",";
        out << (s.hasR0 ? QString::number(s.meanR0, 'f', 6) : QString()) << ",";
        out << (s.hasR1 ? QString::number(s.meanR1, 'f', 6) : QString()) << ",";
        out << (s.hasR2 ? QString::number(s.meanR2, 'f', 6) : QString()) << ",";
        out << (s.hasRtotal ? QString::number(s.meanRtotal, 'f', 6) : QString()) << ",";
        out << (s.hasC1 ? QString::number(s.meanC1, 'g', 6) : QString()) << ",";
        out << (s.hasC2 ? QString::number(s.meanC2, 'g', 6) : QString()) << ",";
        out << (s.hasCharge ? QString::number(s.chargeCapacity, 'f', 3) : QString()) << ",";
        out << (s.hasDischarge ? QString::number(s.dischargeCapacity, 'f', 3) : QString()) << "\n";
    }

    out << "\n";
    out << "Cycle,SoC [%],OCV [V],R0 [Ohm],R1 [Ohm],R2 [Ohm],Rtotal [Ohm],C1 [F],C2 [F]\n";
    for(const multicycle_summary_t &s : summaries)
    {
        for(const multicycle_point_t &p : s.points)
        {
            out << s.index << ",";
            out << QString::number(p.soc, 'f', 3) << ",";
            out << (p.ocvValid ? QString::number(p.ocv, 'f', 6) : QString()) << ",";
            out << (p.r0Valid ? QString::number(p.r0, 'f', 6) : QString()) << ",";
            out << (p.r1Valid ? QString::number(p.r1, 'f', 6) : QString()) << ",";
            out << (p.r2Valid ? QString::number(p.r2, 'f', 6) : QString()) << ",";
            out << ((p.r0Valid && p.r1Valid && p.r2Valid) ? QString::number(p.r0 + p.r1 + p.r2, 'f', 6) : QString()) << ",";
            out << (p.r1Valid ? QString::number(p.c1, 'g', 6) : QString()) << ",";
            out << (p.r2Valid ? QString::number(p.c2, 'g', 6) : QString()) << "\n";
        }
    }

    out << "\n";
    out << "Cycle,SoC [%],OCV charge [V]\n";
    for(const multicycle_summary_t &s : summaries)
    {
        for(int i = 0; i < s.chargeOcvSoc.size() && i < s.chargeOcvVal.size(); i++)
        {
            out << s.index << ",";
            out << QString::number(s.chargeOcvSoc[i], 'f', 3) << ",";
            out << QString::number(s.chargeOcvVal[i], 'f', 6) << "\n";
        }
    }
    file.close();
}
