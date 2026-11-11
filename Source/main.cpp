#include "openept.h"
#include "Processing/dataprocessing.h"
#include "Processing/charginganalysis.h"
#include "Windows/WSSelection/selectworkspace.h"

#include <QApplication>
#include <QCoreApplication>
#include <QScreen>
#include <QFont>

int main(int argc, char *argv[])
{
    QApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
    QApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);

    QApplication a(argc, argv);

    if(a.primaryScreen() != nullptr)
    {
        qreal fontScale = a.primaryScreen()->logicalDotsPerInch() / 96.0;
        if(fontScale < 1.0) fontScale = 1.0;
        if(fontScale > 1.5) fontScale = 1.5;

        QFont appFont = a.font();
        qreal basePointSize = appFont.pointSizeF() > 0.0 ? appFont.pointSizeF() : 9.0;
        appFont.setPointSizeF(basePointSize * fontScale);
        a.setFont(appFont);
    }

    a.setStyleSheet(R"(
    QToolTip {
        background-color: #ffffff;
        color: #000000;
        border: 1px solid #ccc;
    }
    )");

    QCoreApplication::setOrganizationName("OpenEPT");
    QCoreApplication::setOrganizationDomain("openept.net");
    QCoreApplication::setApplicationName("OpenEPT");

    SelectWorkspace wsSelection;

    if(wsSelection.exec() == QDialog::Accepted)
    {
        OpenEPT w(wsSelection.getWSPath());
        w.setWindowState(Qt::WindowMaximized);
        w.show();

        qRegisterMetaType<dataprocessing_consumption_mode_t>("dataprocessing_consumption_mode_t");
        qRegisterMetaType<dataprocessing_dev_info_t>("dataprocessing_dev_info_t");
        qRegisterMetaType<charginganalysis_status_t>("charginganalysis_status_t");

        return a.exec();
    }

    return -1;
}
