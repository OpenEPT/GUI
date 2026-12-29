#ifndef SIMULATORSECTION_H
#define SIMULATORSECTION_H

#include <QObject>
#include <QPointer>
#include <functional>
#include "ui/SimulatorWindow.h"   // from the BSS submodule (Source/Simulator)

class QMainWindow;

/*******************************************************************************
 * SimulatorSection - the Simulator part of the OpenEPT GUI.
 *
 * The simulator (Battery Software Simulator, OpenEPT/BSS) is a separate
 * repository, included as the git submodule Source/Simulator. It is not part
 * of the device workflow, so it gets its own "Simulator" menu in the main
 * window. The GUI only adds what the standalone simulator cannot have: the
 * connected devices, used by its "Device (live)" data source.
 *
 * Built only when Simulator.pri is included (OPENEPT_SIMULATOR).
 ******************************************************************************/
class SimulatorSection : public QObject
{
    Q_OBJECT

public:
    SimulatorSection(QMainWindow *mainWindow, std::function<SimulatorWnd::liveSourceList_t()> devices);
    ~SimulatorSection() override;

private slots:
    void onOpenSimulator();

private:
    std::function<SimulatorWnd::liveSourceList_t()> deviceProvider;
    QPointer<SimulatorWnd>                          simulatorWnd;
};

#endif // SIMULATORSECTION_H
