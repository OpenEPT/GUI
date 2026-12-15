#include "batteryfullcyclewnd.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QHeaderView>
#include <QPushButton>
#include <QCheckBox>
#include <QLabel>
#include <QMouseEvent>
#include <QMenu>
#include <QAction>
#include <QMessageBox>
#include <QtMath>
#include <algorithm>

#include "Processing/batteryparamsextraction.h"

#define BATTERYFULL_DECIMATION_TARGET   40000
#define BATTERYFULL_PICK_TOLERANCE_PX   7.0
#define BATTERYFULL_ZOOM_FRACTION       0.02
#define BATTERYFULL_NOISE_FRACTION      0.02
#define BATTERYFULL_PULSE_FRACTION      0.04

BatteryFullCycleWnd::BatteryFullCycleWnd(QWidget *parent) :
    QWidget(parent)
{
    keyMin = 0;
    keyMax = 0;
    vMin = 0;
    vMax = 1;
    draggingIndex = -1;
    selectedMarkerIndex = -1;
    tableUpdating = false;
    rangeDragWasOn = true;

    QVBoxLayout *mainLayout = new QVBoxLayout(this);

    hintLabel = new QLabel("Drag a marker line to move it, or edit its sample in the table. Select a row to highlight its line. Save writes the markers back to the cycle.", this);
    hintLabel->setWordWrap(true);
    mainLayout->addWidget(hintLabel);

    QHBoxLayout *contentLayout = new QHBoxLayout();

    plot = new QCustomPlot(this);
    plot->addGraph();
    plot->addGraph(plot->xAxis, plot->yAxis2);
    plot->graph(0)->setPen(QPen(QColor(40, 90, 200)));
    plot->graph(1)->setPen(QPen(QColor(120, 120, 120)));
    plot->yAxis->setLabel("Voltage [V]");
    plot->yAxis2->setLabel("Current [mA]");
    plot->yAxis2->setVisible(true);
    plot->xAxis->setLabel("Sample");
    plot->setInteraction(QCP::iRangeDrag, true);
    plot->setInteraction(QCP::iRangeZoom, true);
    plot->axisRect()->setRangeDrag(Qt::Horizontal);
    plot->axisRect()->setRangeZoom(Qt::Horizontal);
    plot->setMinimumWidth(600);
    contentLayout->addWidget(plot, 3);

    QVBoxLayout *rightLayout = new QVBoxLayout();

    QPushButton *arrangeButton = new QPushButton("Arrange cycle markers", this);
    arrangeButton->setToolTip("Rebuild Pulse/Pause markers inside the discharge region from the measured current");
    rightLayout->addWidget(arrangeButton);
    connect(arrangeButton, SIGNAL(clicked()), this, SLOT(onArrange()));

    zoomCheck = new QCheckBox("Zoom to marker on double-click", this);
    rightLayout->addWidget(zoomCheck);

    table = new QTableWidget(this);
    table->setColumnCount(2);
    QStringList headers;
    headers << "Marker" << "Sample";
    table->setHorizontalHeaderLabels(headers);
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setMinimumWidth(280);
    rightLayout->addWidget(table, 1);

    contentLayout->addLayout(rightLayout, 1);
    mainLayout->addLayout(contentLayout);

    QHBoxLayout *buttonLayout = new QHBoxLayout();
    QPushButton *resetButton = new QPushButton("Reset view", this);
    QPushButton *saveButton = new QPushButton("Save markers", this);
    buttonLayout->addStretch();
    buttonLayout->addWidget(resetButton);
    buttonLayout->addWidget(saveButton);
    mainLayout->addLayout(buttonLayout);

    connect(plot, SIGNAL(mousePress(QMouseEvent*)), this, SLOT(onPlotMousePress(QMouseEvent*)));
    connect(plot, SIGNAL(mouseMove(QMouseEvent*)), this, SLOT(onPlotMouseMove(QMouseEvent*)));
    connect(plot, SIGNAL(mouseRelease(QMouseEvent*)), this, SLOT(onPlotMouseRelease(QMouseEvent*)));
    connect(table, SIGNAL(itemChanged(QTableWidgetItem*)), this, SLOT(onTableItemChanged(QTableWidgetItem*)));
    connect(table, SIGNAL(itemSelectionChanged()), this, SLOT(onTableSelectionChanged()));
    connect(table, SIGNAL(cellDoubleClicked(int,int)), this, SLOT(onTableDoubleClicked(int,int)));
    connect(resetButton, SIGNAL(clicked()), this, SLOT(onResetView()));
    connect(saveButton, SIGNAL(clicked()), this, SLOT(onSave()));
}

QColor BatteryFullCycleWnd::markerColor(const QString &name)
{
    QString n = name.trimmed();
    if(n == BATTERYPARAMS_DEFAULT_PULSE_START_MARKER || n == BATTERYPARAMS_DEFAULT_PULSE_END_MARKER)
        return QColor(150, 40, 200);
    if(n == BATTERYPARAMS_DEFAULT_PAUSE_START_MARKER || n == BATTERYPARAMS_DEFAULT_PAUSE_END_MARKER)
        return QColor(30, 150, 60);
    if(n == "Charge Start" || n == "Charge End")
        return QColor(30, 150, 60);
    if(n == "Discharge Start" || n == "Discharge Stop" || n == "Discharge End")
        return QColor(255, 0, 0);
    return QColor(120, 120, 120);
}

Qt::PenStyle BatteryFullCycleWnd::markerPenStyle(const QString &name)
{
    QString n = name.trimmed();
    if(n.endsWith("End") || n.endsWith("Stop")) return Qt::DashLine;
    return Qt::SolidLine;
}

void BatteryFullCycleWnd::setData(const QVector<double> &voltage, const QVector<double> &voltageKeys,
                                  const QVector<double> &current, const QVector<double> &currentKeys,
                                  const QVector<QPair<QString, int>> &aMarkers)
{
    markers = aMarkers;
    selectedMarkerIndex = -1;

    int n = qMin(voltage.size(), voltageKeys.size());
    int step = qMax(1, n / BATTERYFULL_DECIMATION_TARGET);

    QVector<double> vk, vv;
    vMin = 0; vMax = 1;
    bool first = true;
    for(int i = 0; i < n; i += step)
    {
        vk.append(voltageKeys[i]);
        vv.append(voltage[i]);
        if(first) { vMin = vMax = voltage[i]; first = false; }
        else { if(voltage[i] < vMin) vMin = voltage[i]; if(voltage[i] > vMax) vMax = voltage[i]; }
    }

    int m = qMin(current.size(), currentKeys.size());
    int stepC = qMax(1, m / BATTERYFULL_DECIMATION_TARGET);
    QVector<double> ck, cv;
    for(int i = 0; i < m; i += stepC)
    {
        ck.append(currentKeys[i]);
        cv.append(current[i]);
    }

    plot->graph(0)->setData(vk, vv);
    plot->graph(1)->setData(ck, cv);

    curKeys = ck;
    curVals = cv;

    keyMin = vk.isEmpty() ? 0 : vk.first();
    keyMax = vk.isEmpty() ? 0 : vk.last();
    if(!ck.isEmpty())
    {
        if(ck.first() < keyMin) keyMin = ck.first();
        if(ck.last() > keyMax) keyMax = ck.last();
    }

    double margin = (vMax - vMin) * 0.1;
    if(margin <= 0) margin = 0.1;

    plot->xAxis->setRange(keyMin, keyMax);
    plot->yAxis->setRange(vMin - margin, vMax + margin);
    plot->yAxis2->rescale();

    rebuildMarkerItems();
    rebuildSortedTable();
    updateLineStyles();
    plot->replot();
}

void BatteryFullCycleWnd::rebuildMarkerItems()
{
    for(QCPItemStraightLine *line : markerLines) plot->removeItem(line);
    for(QCPItemText *label : markerLabels) plot->removeItem(label);
    markerLines.clear();
    markerLabels.clear();

    for(int i = 0; i < markers.size(); i++)
    {
        QColor color = markerColor(markers[i].first);

        QCPItemStraightLine *line = new QCPItemStraightLine(plot);
        line->point1->setType(QCPItemPosition::ptPlotCoords);
        line->point2->setType(QCPItemPosition::ptPlotCoords);
        line->point1->setAxes(plot->xAxis, plot->yAxis);
        line->point2->setAxes(plot->xAxis, plot->yAxis);
        line->point1->setCoords(markers[i].second, 0.0);
        line->point2->setCoords(markers[i].second, 1.0);
        markerLines.append(line);

        QCPItemText *label = new QCPItemText(plot);
        label->setPositionAlignment(Qt::AlignTop | Qt::AlignLeft);
        label->position->setType(QCPItemPosition::ptAxisRectRatio);
        double ratio = (keyMax > keyMin) ? (markers[i].second - keyMin) / (keyMax - keyMin) : 0.0;
        label->position->setCoords(ratio, 0.01 + 0.03 * (i % 6));
        label->setText(markers[i].first);
        label->setColor(color.darker(140));
        label->setClipToAxisRect(false);
        markerLabels.append(label);
    }
}

void BatteryFullCycleWnd::updateLineStyles()
{
    for(int i = 0; i < markerLines.size(); i++)
    {
        QPen pen;
        if(i == selectedMarkerIndex)
        {
            pen.setColor(QColor(0, 90, 255));
            pen.setWidth(3);
        }
        else
        {
            pen.setColor(markerColor(markers[i].first));
            pen.setWidth(1);
        }
        pen.setStyle(markerPenStyle(markers[i].first));
        markerLines[i]->setPen(pen);
    }
}

void BatteryFullCycleWnd::rebuildSortedTable()
{
    sortedOrder.clear();
    for(int i = 0; i < markers.size(); i++) sortedOrder.append(i);
    std::stable_sort(sortedOrder.begin(), sortedOrder.end(),
                     [this](int a, int b){ return markers[a].second < markers[b].second; });

    bool prev = table->blockSignals(true);
    tableUpdating = true;

    table->setRowCount(sortedOrder.size());
    for(int r = 0; r < sortedOrder.size(); r++)
    {
        int idx = sortedOrder[r];
        QColor bg = markerColor(markers[idx].first).lighter(175);

        QTableWidgetItem *name = new QTableWidgetItem(markers[idx].first);
        name->setFlags(name->flags() & ~Qt::ItemIsEditable);
        name->setBackground(bg);
        table->setItem(r, 0, name);

        QTableWidgetItem *key = new QTableWidgetItem(QString::number(markers[idx].second));
        key->setBackground(bg);
        table->setItem(r, 1, key);
    }

    tableUpdating = false;
    table->blockSignals(prev);
}

void BatteryFullCycleWnd::selectTableRowForMarker(int markerIndex)
{
    int row = sortedOrder.indexOf(markerIndex);
    if(row < 0) return;
    bool prev = table->blockSignals(true);
    table->selectRow(row);
    table->blockSignals(prev);
}

int BatteryFullCycleWnd::markerAtPixel(double px)
{
    int best = -1;
    double bestDist = BATTERYFULL_PICK_TOLERANCE_PX;
    for(int i = 0; i < markers.size(); i++)
    {
        double mpx = plot->xAxis->coordToPixel(markers[i].second);
        double dist = qAbs(px - mpx);
        if(dist < bestDist)
        {
            bestDist = dist;
            best = i;
        }
    }
    return best;
}

void BatteryFullCycleWnd::setMarkerKey(int index, int key)
{
    if(index < 0 || index >= markers.size()) return;
    if(key < (int)keyMin) key = (int)keyMin;
    if(key > (int)keyMax) key = (int)keyMax;

    markers[index].second = key;

    markerLines[index]->point1->setCoords(key, 0.0);
    markerLines[index]->point2->setCoords(key, 1.0);
    double ratio = (keyMax > keyMin) ? (key - keyMin) / (keyMax - keyMin) : 0.0;
    markerLabels[index]->position->setCoords(ratio, 0.01 + 0.03 * (index % 6));

    rebuildSortedTable();
    if(selectedMarkerIndex >= 0) selectTableRowForMarker(selectedMarkerIndex);
    plot->replot();
}

void BatteryFullCycleWnd::zoomToMarker(int index)
{
    if(index < 0 || index >= markers.size()) return;
    double key = markers[index].second;
    double window = (keyMax - keyMin) * BATTERYFULL_ZOOM_FRACTION;
    if(window <= 0) window = 1;
    plot->xAxis->setRange(key - window, key + window);
    plot->replot();
}

void BatteryFullCycleWnd::onPlotMousePress(QMouseEvent *event)
{
    if(event->button() == Qt::RightButton)
    {
        showPlotContextMenu(event->globalPos(), event->pos().x());
        return;
    }

    if(event->button() != Qt::LeftButton) return;

    int idx = markerAtPixel(event->pos().x());
    if(idx >= 0)
    {
        draggingIndex = idx;
        rangeDragWasOn = true;
        plot->setInteraction(QCP::iRangeDrag, false);

        selectedMarkerIndex = idx;
        selectTableRowForMarker(idx);
        updateLineStyles();
        plot->replot();
    }
}

void BatteryFullCycleWnd::onPlotMouseMove(QMouseEvent *event)
{
    if(draggingIndex < 0) return;
    int key = (int)qRound(plot->xAxis->pixelToCoord(event->pos().x()));
    setMarkerKey(draggingIndex, key);
}

void BatteryFullCycleWnd::onPlotMouseRelease(QMouseEvent *event)
{
    Q_UNUSED(event);
    if(draggingIndex < 0) return;
    draggingIndex = -1;
    if(rangeDragWasOn) plot->setInteraction(QCP::iRangeDrag, true);
}

void BatteryFullCycleWnd::onTableItemChanged(QTableWidgetItem *item)
{
    if(tableUpdating) return;
    if(item->column() != 1) return;
    int row = item->row();
    if(row < 0 || row >= sortedOrder.size()) return;
    bool ok;
    int key = item->text().toInt(&ok);
    if(!ok) return;
    setMarkerKey(sortedOrder[row], key);
}

void BatteryFullCycleWnd::onTableSelectionChanged()
{
    int row = table->currentRow();
    if(row < 0 || row >= sortedOrder.size())
    {
        selectedMarkerIndex = -1;
    }
    else
    {
        selectedMarkerIndex = sortedOrder[row];
    }
    updateLineStyles();
    plot->replot();
}

void BatteryFullCycleWnd::onTableDoubleClicked(int row, int column)
{
    Q_UNUSED(column);
    if(!zoomCheck->isChecked()) return;
    if(row < 0 || row >= sortedOrder.size()) return;
    zoomToMarker(sortedOrder[row]);
}

void BatteryFullCycleWnd::onResetView()
{
    double margin = (vMax - vMin) * 0.1;
    if(margin <= 0) margin = 0.1;
    plot->xAxis->setRange(keyMin, keyMax);
    plot->yAxis->setRange(vMin - margin, vMax + margin);
    plot->yAxis2->rescale();
    plot->replot();
}

void BatteryFullCycleWnd::showPlotContextMenu(const QPoint &globalPos, int pixelX)
{
    int idx = markerAtPixel(pixelX);
    int key = (int)qRound(plot->xAxis->pixelToCoord(pixelX));

    QMenu menu(this);
    if(idx >= 0)
    {
        QAction *del = menu.addAction("Delete this marker (" + markers[idx].first + ")");
        connect(del, &QAction::triggered, this, [this, idx](){ deleteMarkerAt(idx); });
    }
    else
    {
        QMenu *add = menu.addMenu("Add marker here");
        QStringList names;
        names << BATTERYPARAMS_DEFAULT_PULSE_START_MARKER << BATTERYPARAMS_DEFAULT_PULSE_END_MARKER
              << BATTERYPARAMS_DEFAULT_PAUSE_START_MARKER << BATTERYPARAMS_DEFAULT_PAUSE_END_MARKER
              << "Charge Start" << "Charge End" << "Discharge Start" << "Discharge Stop";
        for(const QString &n : names)
        {
            QAction *a = add->addAction(n);
            connect(a, &QAction::triggered, this, [this, n, key](){ addMarkerAt(n, key); });
        }
    }
    menu.exec(globalPos);
}

void BatteryFullCycleWnd::deleteMarkerAt(int index)
{
    if(index < 0 || index >= markers.size()) return;
    markers.removeAt(index);
    selectedMarkerIndex = -1;
    rebuildMarkerItems();
    rebuildSortedTable();
    updateLineStyles();
    plot->replot();
}

void BatteryFullCycleWnd::addMarkerAt(const QString &name, int key)
{
    if(key < (int)keyMin) key = (int)keyMin;
    if(key > (int)keyMax) key = (int)keyMax;
    markers.append(qMakePair(name, key));
    selectedMarkerIndex = -1;
    rebuildMarkerItems();
    rebuildSortedTable();
    updateLineStyles();
    plot->replot();
}

QVector<QPair<int, int>> BatteryFullCycleWnd::detectPulses(int lo, int hi)
{
    QVector<QPair<int, int>> pulses;

    double maxAbs = 0;
    for(int i = 0; i < curKeys.size(); i++)
    {
        if(curKeys[i] < lo || curKeys[i] > hi) continue;
        double a = qAbs(curVals[i]);
        if(a > maxAbs) maxAbs = a;
    }
    if(maxAbs <= 0) return pulses;

    double thrHigh = maxAbs * BATTERYFULL_PULSE_FRACTION;
    double thrLow = maxAbs * BATTERYFULL_NOISE_FRACTION;

    bool above = false;
    int riseKey = -1;
    for(int i = 0; i < curKeys.size(); i++)
    {
        if(curKeys[i] < lo || curKeys[i] > hi) continue;
        double a = qAbs(curVals[i]);
        if(!above && a > thrHigh)
        {
            above = true;
            riseKey = (int)curKeys[i];
        }
        else if(above && a < thrLow)
        {
            above = false;
            if(riseKey >= 0) pulses.append(qMakePair(riseKey, (int)curKeys[i]));
            riseKey = -1;
        }
    }
    if(above && riseKey >= 0) pulses.append(qMakePair(riseKey, hi));

    return pulses;
}

void BatteryFullCycleWnd::onArrange()
{
    int ds = -1;
    int de = -1;
    for(const QPair<QString, int> &m : markers)
    {
        QString n = m.first.trimmed();
        if(n == "Discharge Start" && (ds < 0 || m.second < ds)) ds = m.second;
        if((n == "Discharge Stop" || n == "Discharge End") && m.second > de) de = m.second;
    }

    bool autoRegion = (ds < 0 || de < 0 || de <= ds);
    QVector<QPair<int, int>> pulses;

    if(autoRegion)
    {
        pulses = detectPulses((int)keyMin, (int)keyMax);
        if(pulses.isEmpty())
        {
            QMessageBox::warning(this, "Arrange cycle markers",
                                 "This cycle has no discharge markers and no current pulses were detected, so the discharge region cannot be determined.");
            return;
        }

        QVector<int> durations;
        for(const QPair<int, int> &p : pulses) durations.append(p.second - p.first);
        QVector<int> sorted = durations;
        std::sort(sorted.begin(), sorted.end());
        int median = sorted[sorted.size() / 2];

        QVector<QPair<int, int>> trimmed;
        for(const QPair<int, int> &p : pulses)
            if((p.second - p.first) <= median * 4) trimmed.append(p);
        if(!trimmed.isEmpty()) pulses = trimmed;

        ds = pulses.first().first;
        de = pulses.last().second;
    }
    else
    {
        pulses = detectPulses(ds, de);
        if(pulses.isEmpty())
        {
            QMessageBox::warning(this, "Arrange cycle markers", "No current pulses detected in the discharge region.");
            return;
        }
    }

    QVector<QPair<QString, int>> kept;
    for(const QPair<QString, int> &m : markers)
    {
        QString n = m.first.trimmed();
        bool pulsePause = (n == BATTERYPARAMS_DEFAULT_PULSE_START_MARKER || n == BATTERYPARAMS_DEFAULT_PULSE_END_MARKER ||
                           n == BATTERYPARAMS_DEFAULT_PAUSE_START_MARKER || n == BATTERYPARAMS_DEFAULT_PAUSE_END_MARKER);
        bool discharge = (n == "Discharge Start" || n == "Discharge Stop" || n == "Discharge End");
        if(pulsePause && m.second >= ds && m.second <= de) continue;
        if(autoRegion && discharge) continue;
        kept.append(m);
    }

    if(autoRegion)
    {
        kept.append(qMakePair(QString("Discharge Start"), ds));
        kept.append(qMakePair(QString("Discharge Stop"), de));
    }

    for(int k = 0; k < pulses.size(); k++)
    {
        int ps = pulses[k].first;
        int pe = pulses[k].second;
        int pauseStart = pe + 1;
        int pauseEnd = (k + 1 < pulses.size()) ? (pulses[k + 1].first - 1) : de;
        if(pauseEnd < pauseStart) pauseEnd = pauseStart;

        kept.append(qMakePair(QString(BATTERYPARAMS_DEFAULT_PULSE_START_MARKER), ps));
        kept.append(qMakePair(QString(BATTERYPARAMS_DEFAULT_PULSE_END_MARKER), pe));
        kept.append(qMakePair(QString(BATTERYPARAMS_DEFAULT_PAUSE_START_MARKER), pauseStart));
        kept.append(qMakePair(QString(BATTERYPARAMS_DEFAULT_PAUSE_END_MARKER), pauseEnd));
    }

    markers = kept;
    selectedMarkerIndex = -1;
    rebuildMarkerItems();
    rebuildSortedTable();
    updateLineStyles();
    plot->replot();

    QMessageBox::information(this, "Arrange cycle markers",
                             QString("%1 pulse(s) arranged%2.").arg(pulses.size())
                             .arg(autoRegion ? " (discharge region auto-detected and Discharge markers added)" : " in the discharge region"));
}

void BatteryFullCycleWnd::onSave()
{
    QVector<QPair<QString, int>> sorted = markers;
    std::stable_sort(sorted.begin(), sorted.end(),
                     [](const QPair<QString, int> &a, const QPair<QString, int> &b){ return a.second < b.second; });
    emit sigMarkersSaved(sorted);
}

QVector<QPair<QString, int>> BatteryFullCycleWnd::getMarkers() const
{
    return markers;
}
