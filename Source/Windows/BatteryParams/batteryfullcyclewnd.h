#ifndef BATTERYFULLCYCLEWND_H
#define BATTERYFULLCYCLEWND_H

#include <QWidget>
#include <QVector>
#include <QPair>
#include <QString>
#include <QColor>

#include "Chart/qcustomplot.h"

class QTableWidget;
class QTableWidgetItem;
class QLabel;
class QCheckBox;

class BatteryFullCycleWnd : public QWidget
{
    Q_OBJECT

public:
    explicit                        BatteryFullCycleWnd(QWidget *parent = nullptr);

    void                            setData(const QVector<double> &voltage, const QVector<double> &voltageKeys,
                                            const QVector<double> &current, const QVector<double> &currentKeys,
                                            const QVector<QPair<QString, int>> &aMarkers);
    QVector<QPair<QString, int>>    getMarkers() const;

signals:
    void                            sigMarkersSaved(QVector<QPair<QString, int>> markers);

private slots:
    void                            onPlotMousePress(QMouseEvent *event);
    void                            onPlotMouseMove(QMouseEvent *event);
    void                            onPlotMouseRelease(QMouseEvent *event);
    void                            onTableItemChanged(QTableWidgetItem *item);
    void                            onTableSelectionChanged();
    void                            onTableDoubleClicked(int row, int column);
    void                            onResetView();
    void                            onSave();
    void                            onArrange();

private:
    QCustomPlot                    *plot;
    QTableWidget                   *table;
    QLabel                         *hintLabel;
    QCheckBox                      *zoomCheck;

    QVector<QPair<QString, int>>    markers;
    QVector<QCPItemStraightLine*>   markerLines;
    QVector<QCPItemText*>           markerLabels;
    QVector<int>                    sortedOrder;
    int                             selectedMarkerIndex;

    QVector<double>                 curKeys;
    QVector<double>                 curVals;

    double                          keyMin;
    double                          keyMax;
    double                          vMin;
    double                          vMax;

    int                             draggingIndex;
    bool                            tableUpdating;
    bool                            rangeDragWasOn;

    void                            rebuildMarkerItems();
    void                            rebuildSortedTable();
    void                            updateLineStyles();
    void                            showPlotContextMenu(const QPoint &globalPos, int pixelX);
    void                            deleteMarkerAt(int index);
    void                            addMarkerAt(const QString &name, int key);
    QVector<QPair<int, int>>        detectPulses(int lo, int hi);
    void                            selectTableRowForMarker(int markerIndex);
    int                             markerAtPixel(double px);
    void                            setMarkerKey(int index, int key);
    void                            zoomToMarker(int index);
    static QColor                   markerColor(const QString &name);
    static Qt::PenStyle             markerPenStyle(const QString &name);
};

#endif // BATTERYFULLCYCLEWND_H
