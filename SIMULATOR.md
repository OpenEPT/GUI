# Simulator section

The Battery Software Simulator is its own repository, [OpenEPT/BSS](https://github.com/OpenEPT/BSS), included in the GUI as the git submodule `Source/Simulator`. In the GUI it opens from the **Simulator** menu of the main window (Simulator → Battery simulator...). It does not touch the device workflow.

```bash
git clone --recurse-submodules <GUI repo>
# or, in an existing clone
git submodule update --init Source/Simulator
```

## Data sources

In the simulator's Config dialog, **Data source**:

| Source | Current | Voltage | Runs |
|---|---|---|---|
| Simulated | current profile file + platform current | battery model + noise | online or offline |
| Measured file | from the file | from the file | offline |
| Device (live) | streamed by a connected device | streamed | live |

The measured sources feed the same algorithm block with the same input, the signature and units of `Device::sigVoltageCurrentSamplesReceived` (V, mA, ms), so replaying a recording offline gives the same result as the live run. Only battery voltage, battery current and SoC are plotted. See the BSS README, section "Data Source".

The live source exists only inside the GUI: `SimulatorSection` (`Source/Windows/SimulatorSection`) gives the simulator the list of connected devices with `SimulatorWnd::setLiveSourceProvider()`.

## Build

`OpenEPT.pro` includes `Simulator/simulator.pri` from the submodule: BSS keeps the list of its own files, so a new simulator file needs no change in the GUI. The GUI adds only `Windows/SimulatorSection`. The simulator draws with the GUI's display components: its plots are the GUI `Plot` (`Windows/Plot`, `SimPlot` in BSS derives from it and only adds simulator extras), with `Chart/qcustomplot` and the `images/NewSet` icons from `resource.qrc`. A change to the GUI plot shows up in the simulator too. Inside the submodule the simulator is `Source/Simulator/core` (backend), `ui` (windows) and `resources` (icons). `qmake CONFIG+=no_simulator` builds the GUI without it, and without the submodule.

## Updating the simulator

Develop in the BSS repository, then move the submodule:

```bash
cd Source/Simulator && git fetch && git checkout <commit or branch> && cd ../..
git add Source/Simulator && git commit -m "Simulator: update BSS"
```
