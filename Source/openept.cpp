#include <QPushButton>
#include <QAction>
#include <QMenu>
#include "openept.h"
#include "Windows/About/aboutwnd.h"
#include "Windows/About/updatechecker.h"
#include "Windows/Device/devicewnd.h"
#include "Windows/Charger/chargerwnd.h"
#include "ui_openept.h"
#include "Links/controllink.h"
#include <QStandardPaths>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QDebug>
#include <QDockWidget>


#define BUTTON_WIDTH (25)


OpenEPT::OpenEPT(QString aWorkspacePath, QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::OpenEPT)
{
    ui->setupUi(this);

    QWidget *oldCentralWidget = takeCentralWidget();

    if(oldCentralWidget != nullptr)
    {
        oldCentralWidget->deleteLater();
    }

    setDockOptions(QMainWindow::AllowTabbedDocks |
                   QMainWindow::AllowNestedDocks |
                   QMainWindow::AnimatedDocks);

    dataAnalyzerWnd = new DataAnalyzer(nullptr,aWorkspacePath);

    addDeviceWnd = new AddDeviceWnd(this);
    addDeviceWnd->setWindowFlags(Qt::Dialog | Qt::MSWindowsFixedSizeDialogHint);
    addDeviceWnd->setWindowModality(Qt::WindowModal);
    connect(addDeviceWnd, SIGNAL(sigAddDevice(QString,QString,int)), this, SLOT(onAddDeviceWndAddDevice(QString,QString,int)), Qt::QueuedConnection);


    connectedDevicesMenu = new QMenu("Connected devices");
    connectedDevicesMenu->setStyleSheet("background-color: rgb(186, 59, 10);");
    ui->menuDevices->addMenu(connectedDevicesMenu);


    connect(ui->actionAddSingleDevice, &QAction::triggered, this,  &OpenEPT::onActionAddSingleDeviceTriggered);
    connect(ui->actionDataAnalyzer, &QAction::triggered, this,  &OpenEPT::onActionOpenAndProcessData);
    connect(ui->actionApplicationSettings, &QAction::triggered, this,  &OpenEPT::onActionAppSettings);
    connect(ui->actionAbout, &QAction::triggered, this,  &OpenEPT::onActionAbout);

#ifdef OPENEPT_SIMULATOR
    /* Simulator section: the connected devices as (name, Device*) for its live data source */
    simulatorSection = new SimulatorSection(this, [this]() {
        SimulatorWnd::liveSourceList_t devices;
        for (DeviceContainer *container : deviceList)
        {
            QString name;
            container->getDeviceName(&name);
            devices.append({name, container->getDevice()});
        }
        return devices;
    });
#endif

    workspacePath = aWorkspacePath;

    applicationConfigDirPath = createApplicationConfigDir();
    applicationConfigFilePath =
        applicationConfigDirPath + QDir::separator() + "application_config.json";

    m_AppParam = new ApplicationParameters();

    initializeApplicationParameters();

    appConfWnd = new ApplicationConfWnd(0, m_AppParam);

    connect(appConfWnd,
            &ApplicationConfWnd::sigApplicationConfigSet,
            this,
            &OpenEPT::onAppConfigUpdated);

    aboutWnd = new AboutWnd(this);
    aboutWnd->setWindowModality(Qt::WindowModal);

    updateChecker = new UpdateChecker(this);
    updateChecker->checkForUpdates(true);

    setWindowTitle(QString("Open EPT - MCU Energy profiler (v%1)").arg(APP_VERSION));

    connectedDeviceNumber = 0;

 }

void OpenEPT::closeEvent(QCloseEvent *event)
{
    appClosing = true;
    for(int i = 0; i < deviceList.size(); i++)
    {
        if(deviceList[i]->getDeviceWnd())
        {
            deviceList[i]->getDeviceWnd()->closeSubWindows();
        }
    }
    if(dataAnalyzerWnd) dataAnalyzerWnd->close();
    if(appConfWnd) appConfWnd->close();
    if(addDeviceWnd) addDeviceWnd->close();
    QMainWindow::closeEvent(event);
}

OpenEPT::~OpenEPT()
{
    onDeviceContainerAllDeviceWndClosed();
    delete ui;
}

void OpenEPT::onActionAddSingleDeviceTriggered()
{
    addDeviceWnd->show();
}

void OpenEPT::onAddDeviceWndAddDevice(QString aIpAddress, QString aPort, int aDeviceType)
{
    if(addNewDevice(aIpAddress, aPort, aDeviceType))
    {
        msgBox.setText("Device sucessfully added");
        msgBox.exec();
    }
    else
    {
        msgBox.setText("Unable to add device");
        msgBox.exec();
    }
}


bool OpenEPT::addNewDevice(QString aIpAddress, QString aPort, int aDeviceType)
{
    QString deviceName;

    /* Create control link and try to access device*/
    ControlLink* tmpControlLink = new ControlLink();

    /* CLP keep-alive (device ping) is OFF by default; the user turns it on in the
     * advance-options KeepAlive group. Disable it before the link is established
     * so no ping is sent until requested. */
    if(aDeviceType == ADD_DEVICE_TYPE_CLP)
        tmpControlLink->setHeartbeatEnabled(false);

    /* Try to establish connection with device. A Charger connects over a
     * serial port (its name arrives in aIpAddress); EPP connects over TCP/IP. */
    control_link_status_t linkStatus;
    if(aDeviceType == ADD_DEVICE_TYPE_CHARGER)
        linkStatus = tmpControlLink->establishSerialLink(aIpAddress);
    else
        linkStatus = tmpControlLink->establishLink(aIpAddress, aPort);

    if(linkStatus != CONTROL_LINK_STATUS_ESTABLISHED)
    {
        delete tmpControlLink;
        return false;
    }

    /* A CLP speaks the plain-text protocol over TCP (via the ESP bridge), not
     * the EPP binary 0xA5 framing. Select it before the first command. */
    if(aDeviceType == ADD_DEVICE_TYPE_CLP)
        tmpControlLink->setProtocol(CONTROL_LINK_PROTOCOL_CLP);

    if(!tmpControlLink->getDeviceName(&deviceName))
    {
        delete tmpControlLink;
        return false;
    }


    /* A CLP device uses its own, separate class set (CLPDevice/CLPWnd/
     * CLPContainer). It connects over TCP like an EPP and is identified the
     * same way (its name arrives from "device hello"), but it has far fewer
     * controls (no load control, battery params or sampling-period settings). */
    if(aDeviceType == ADD_DEVICE_TYPE_CLP)
    {
        CLPDevice *tmpCLPDevice = new CLPDevice(0, m_AppParam, connectedDeviceNumber++);
        tmpCLPDevice->controlLinkAssign(tmpControlLink);

        CLPWnd *tmpCLPWnd = new CLPWnd(0);
        tmpCLPWnd->setWindowTitle(deviceName);
        tmpCLPWnd->setDeviceNetworkState(DEVICE_STATE_CONNECTED);
        tmpCLPWnd->setDeviceInterfaceSelectionState(DEVICE_INTERFACE_SELECTION_STATE_UNDEFINED);
        tmpCLPWnd->setParameters(tmpCLPDevice->parameters());

        QDockWidget *dock = new QDockWidget(deviceName, this);

        CLPContainer *tmpCLPContainer = new CLPContainer(NULL, tmpCLPWnd, tmpCLPDevice, m_AppParam, dock);
        connect(tmpCLPContainer, SIGNAL(sigDeviceClosed(CLPContainer*)), this, SLOT(onCLPContainerDeviceWndClosed(CLPContainer*)));

        QAction* tmpDeviceAction = new QAction(deviceName);
        connectedDevicesMenu->addAction(tmpDeviceAction);

        dock->setObjectName("DeviceDock_" + QString::number(connectedDeviceNumber));
        dock->setWidget(tmpCLPWnd);
        dock->setAllowedAreas(Qt::AllDockWidgetAreas);
        dock->setFeatures(QDockWidget::DockWidgetMovable |
                          QDockWidget::DockWidgetFloatable |
                          QDockWidget::DockWidgetClosable);
        addDockWidget(Qt::TopDockWidgetArea, dock);
        dock->installEventFilter(this);

        QList<QDockWidget*> clpDocks = findChildren<QDockWidget*>();
        for(QDockWidget *existingDock : clpDocks)
        {
            if(existingDock != dock &&
               existingDock->objectName().startsWith("DeviceDock_"))
            {
                tabifyDockWidget(existingDock, dock);
                break;
            }
        }

        dock->show();
        dock->raise();

        clpList.append(tmpCLPContainer);

        setTheme();
        return true;
    }

    /* Create device */
    Device  *tmpDevice = new Device(0, m_AppParam, connectedDeviceNumber++);
    tmpDevice->setName(deviceName);
    tmpDevice->controlLinkAssign(tmpControlLink);

    /* A Charger device opens only the focused charger window, not the full
     * EPP device window (acquisition/plots/etc. do not apply to it). */
    if(aDeviceType == ADD_DEVICE_TYPE_CHARGER)
    {
        ChargerWnd *chargerWnd = new ChargerWnd(tmpDevice, 0);
        chargerWnd->setWindowTitle(deviceName);

        QDockWidget *dock = new QDockWidget(deviceName, this);
        dock->setObjectName("DeviceDock_" + QString::number(connectedDeviceNumber));
        dock->setWidget(chargerWnd);
        dock->setAllowedAreas(Qt::AllDockWidgetAreas);
        dock->setFeatures(QDockWidget::DockWidgetMovable |
                          QDockWidget::DockWidgetFloatable |
                          QDockWidget::DockWidgetClosable);
        addDockWidget(Qt::TopDockWidgetArea, dock);

        dock->installEventFilter(this);

        /* Same as other devices: opens as a tab, can be dragged out into a
           separate floating window and returned to a tab. */
        QList<QDockWidget*> existing = findChildren<QDockWidget*>();
        for(QDockWidget *existingDock : existing)
        {
            if(existingDock != dock &&
               existingDock->objectName().startsWith("DeviceDock_"))
            {
                tabifyDockWidget(existingDock, dock);
                break;
            }
        }

        QAction* tmpDeviceAction = new QAction(deviceName);
        connectedDevicesMenu->addAction(tmpDeviceAction);

        dock->show();
        dock->raise();
        setTheme();
        return true;
    }

    /* Create corresponding device window*/
    DeviceWnd *tmpdeviceWnd = new DeviceWnd(0);
    tmpdeviceWnd->setWindowTitle(deviceName);
    tmpdeviceWnd->setDeviceNetworkState(DEVICE_STATE_CONNECTED);
    tmpdeviceWnd->setDeviceInterfaceSelectionState(DEVICE_INTERFACE_SELECTION_STATE_UNDEFINED);
    tmpdeviceWnd->setParameters(tmpDevice->parameters());
    //tmpdeviceWnd->setWorkingSpaceDir(workspacePath);


    // Add the child window to the MDI area
    QDockWidget *dock = new QDockWidget(deviceName, this);

    /* Create device container */
    DeviceContainer *tmpDeviceContainer = new DeviceContainer(NULL,tmpdeviceWnd,tmpDevice, m_AppParam, dock);

    connect(tmpDeviceContainer, SIGNAL(sigDeviceClosed(DeviceContainer*)), this, SLOT(onDeviceContainerDeviceWndClosed(DeviceContainer*)));

    /* Add device to menu bar */
    QAction* tmpDeviceAction = new QAction(deviceName);
    connectedDevicesMenu->addAction(tmpDeviceAction);

    dock->setObjectName("DeviceDock_" + QString::number(connectedDeviceNumber));

    dock->setWidget(tmpdeviceWnd);

    dock->setAllowedAreas(Qt::AllDockWidgetAreas);
    dock->setFeatures(QDockWidget::DockWidgetMovable |
                      QDockWidget::DockWidgetFloatable |
                      QDockWidget::DockWidgetClosable);

    addDockWidget(Qt::TopDockWidgetArea, dock);

    dock->installEventFilter(this);

    /* By default a device opens as a tab alongside the others. It can be
       dragged out into a separate floating window, and returned to a tab by
       dragging it back (or by maximizing the floating window). */
    QList<QDockWidget*> docks = findChildren<QDockWidget*>();
    for(QDockWidget *existingDock : docks)
    {
        if(existingDock != dock &&
           existingDock->objectName().startsWith("DeviceDock_"))
        {
            tabifyDockWidget(existingDock, dock);
            break;
        }
    }

    dock->show();
    dock->raise();

    deviceList.append(tmpDeviceContainer);

    setTheme();

    return true;
}

void OpenEPT::setTheme()
{
    //setStyleSheet("color:white;background-color:#404241;border-color:#404241");
}

bool OpenEPT::eventFilter(QObject *watched, QEvent *event)
{
    if(event->type() == QEvent::Close && !appClosing)
    {
        for(int i = 0; i < deviceList.size(); i++)
        {
            if(deviceList[i]->getDock() == watched)
            {
                DeviceContainer* container = deviceList[i];
                QMetaObject::invokeMethod(this, [this, container]()
                {
                    onDeviceContainerDeviceWndClosed(container);
                }, Qt::QueuedConnection);
                break;
            }
        }
        for(int i = 0; i < clpList.size(); i++)
        {
            if(clpList[i]->getDock() == watched)
            {
                CLPContainer* clpContainer = clpList[i];
                QMetaObject::invokeMethod(this, [this, clpContainer]()
                {
                    onCLPContainerDeviceWndClosed(clpContainer);
                }, Qt::QueuedConnection);
                break;
            }
        }
    }
    else if(event->type() == QEvent::WindowStateChange)
    {
        QDockWidget* dock = qobject_cast<QDockWidget*>(watched);
        if(dock != nullptr && dock->isFloating() && (dock->windowState() & Qt::WindowMaximized))
        {
            /* Maximizing a floating device window re-docks it into the main
               window and tabs it with the other docked devices. Dragging a
               tab back out turns it into a floating classic window again. */
            QDockWidget* target = nullptr;
            QList<QDockWidget*> docks = findChildren<QDockWidget*>();
            for(QDockWidget* other : docks)
            {
                if(other != dock && !other->isFloating() &&
                   other->objectName().startsWith("DeviceDock_"))
                {
                    target = other;
                    break;
                }
            }
            QMetaObject::invokeMethod(this, [this, dock, target]()
            {
                dock->setWindowState(dock->windowState() & ~Qt::WindowMaximized);
                dock->setFloating(false);
                if(target != nullptr)
                {
                    tabifyDockWidget(target, dock);
                }
                dock->show();
                dock->raise();
            }, Qt::QueuedConnection);
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

void OpenEPT::onDeviceContainerDeviceWndClosed(DeviceContainer *container)
{
    Device* device = container->getDevice();

    QString name;
    device->getName(&name);

    QList<QAction*> actionList = connectedDevicesMenu->actions();

    for(int i = 0; i < actionList.size(); i++)
    {
        if(actionList[i]->text() == name)
        {
            connectedDevicesMenu->removeAction(actionList[i]);
            break;
        }
    }

    deviceList.removeOne(container);


    /* ===== CLOSE UI ===== */
//    if(container->getDeviceWnd())
//    {
//        container->getDeviceWnd()->close();
//    }

    /* ===== DELETE CONTAINER (cascade) ===== */
    delete container;
}

void OpenEPT::onCLPContainerDeviceWndClosed(CLPContainer *container)
{
    CLPDevice* device = container->getDevice();

    QString name;
    device->getName(&name);

    QList<QAction*> actionList = connectedDevicesMenu->actions();
    for(int i = 0; i < actionList.size(); i++)
    {
        if(actionList[i]->text() == name)
        {
            connectedDevicesMenu->removeAction(actionList[i]);
            break;
        }
    }

    clpList.removeOne(container);

    delete container;
}

void OpenEPT::onDeviceContainerAllDeviceWndClosed()
{
    DeviceContainer* tmpDeviceContainer;
    QList<QAction*> actionList = connectedDevicesMenu->actions();
    for(int i = 0; i < actionList.size(); i++)
    {
        connectedDevicesMenu->removeAction(actionList[i]);
        tmpDeviceContainer = deviceList.at(i);
        deviceList.removeAt(i);
        delete tmpDeviceContainer;
    }
}

void OpenEPT::onActionOpenAndProcessData()
{
    dataAnalyzerWnd->show();
}

void OpenEPT::onActionAppSettings()
{
    appConfWnd->show();
    appConfWnd->raise();
    appConfWnd->activateWindow();
}

void OpenEPT::onActionAbout()
{
    aboutWnd->exec();
}

void OpenEPT::onAppConfigUpdated(QMap<QString, QString> changedFields)
{
    bool updateOk = true;

    for(auto it = changedFields.constBegin(); it != changedFields.constEnd(); ++it)
    {
        if(m_AppParam->setParamValue(it.key(), it.value()) == false)
        {
            updateOk = false;
        }
    }

    const bool saved = updateOk && saveApplicationConfigJson(m_AppParam->toJson());

    if(appConfWnd != nullptr)
    {
        appConfWnd->setConfigurationAppliedStatus(saved);
    }
}
QString OpenEPT::createApplicationConfigDir()
{
    QString configDirPath =
        QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);

    if(configDirPath.isEmpty())
    {
        configDirPath =
            QDir::homePath() + QDir::separator() + ".config" + QDir::separator() + "OpenEPT";
    }

    QDir configDir(configDirPath);

    if(configDir.exists() == false)
    {
        configDir.mkpath(".");
    }

    return configDirPath;
}

bool OpenEPT::loadApplicationConfigJson(QJsonObject *jsonObject)
{
    if(jsonObject == nullptr)
    {
        return false;
    }

    QFile file(applicationConfigFilePath);

    if(file.exists() == false)
    {
        return false;
    }

    if(file.open(QIODevice::ReadOnly) == false)
    {
        return false;
    }

    QByteArray jsonData = file.readAll();
    file.close();

    QJsonParseError parseError;
    QJsonDocument jsonDocument = QJsonDocument::fromJson(jsonData, &parseError);

    if(parseError.error != QJsonParseError::NoError)
    {
        return false;
    }

    if(jsonDocument.isObject() == false)
    {
        return false;
    }

    *jsonObject = jsonDocument.object();

    return true;
}

bool OpenEPT::saveApplicationConfigJson(const QJsonObject &jsonObject)
{
    QDir configDir(applicationConfigDirPath);

    if(configDir.exists() == false)
    {
        if(configDir.mkpath(".") == false)
        {
            return false;
        }
    }

    QFile file(applicationConfigFilePath);

    if(file.open(QIODevice::WriteOnly | QIODevice::Truncate) == false)
    {
        return false;
    }

    QJsonDocument jsonDocument(jsonObject);

    file.write(jsonDocument.toJson(QJsonDocument::Indented));
    file.close();

    return true;
}

void OpenEPT::initializeApplicationParameters()
{
    applicationConfigDirPath = createApplicationConfigDir();

    applicationConfigFilePath =
        applicationConfigDirPath +
        QDir::separator() +
        "application_config.json";

    QJsonObject configJson;
    bool configValid = loadApplicationConfigJson(&configJson);

    if(configValid == true)
    {
        if(m_AppParam->fromJson(configJson) == false)
        {
            configValid = false;
        }
    }

    /*
     * workspacePath is selected before the main application window is created.
     * Therefore, it always overrides the value stored in application_config.json.
     */
    m_AppParam->setParamValue("workspacePath", workspacePath);

    if(configValid == false)
    {
        saveApplicationConfigJson(m_AppParam->toJson());
        return;
    }

    /*
     * Save again because workspacePath may have been changed by the startup
     * workspace selection dialog.
     */
    saveApplicationConfigJson(m_AppParam->toJson());
}


