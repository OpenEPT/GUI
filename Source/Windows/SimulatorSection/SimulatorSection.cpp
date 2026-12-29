#include "SimulatorSection.h"

#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>

SimulatorSection::SimulatorSection(QMainWindow *mainWindow,
                                   std::function<SimulatorWnd::liveSourceList_t()> devices)
    : QObject(mainWindow)
    , deviceProvider(std::move(devices))
{
    // "Simulator" menu just before the last menu (About)
    QMenuBar *bar  = mainWindow->menuBar();
    QMenu    *menu = new QMenu("Simulator", bar);
    const QList<QAction *> menus = bar->actions();
    if (menus.isEmpty()) bar->addMenu(menu);
    else                 bar->insertMenu(menus.last(), menu);

    QAction *open = menu->addAction("Battery simulator...");
    open->setToolTip("SoC algorithms on simulated data, a measured file or a connected device (live)");
    connect(open, &QAction::triggered, this, &SimulatorSection::onOpenSimulator);
}

SimulatorSection::~SimulatorSection()
{
    delete simulatorWnd;   // top-level window (no parent)
}

void SimulatorSection::onOpenSimulator()
{
    if (!simulatorWnd) {
        simulatorWnd = new SimulatorWnd(nullptr);
        simulatorWnd->setLiveSourceProvider(deviceProvider);
    }
    simulatorWnd->show();
    simulatorWnd->raise();
    simulatorWnd->activateWindow();
}
