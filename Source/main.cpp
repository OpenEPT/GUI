#include "openept.h"
#include "Processing/dataprocessing.h"
#include "Processing/charginganalysis.h"
#include "Windows/WSSelection/selectworkspace.h"

#include <QApplication>
#include <QCoreApplication>
#include <QScreen>
#include <QFont>
#include <QStyleFactory>
#include <QPalette>
#include <QColor>
#include <QIcon>
#include <QGuiApplication>

int main(int argc, char *argv[])
{
    qputenv("QT_QUICK_CONTROLS_STYLE", "Material");

    QApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
    QApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);

    QApplication a(argc, argv);
    QGuiApplication::setDesktopFileName("openept");
    a.setWindowIcon(QIcon(":/images/openept.png"));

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

    a.setStyle(QStyleFactory::create("Fusion"));

    QPalette pal;
    pal.setColor(QPalette::Window,          QColor("#f3f4f6"));
    pal.setColor(QPalette::WindowText,      QColor("#1f2a37"));
    pal.setColor(QPalette::Base,            QColor("#ffffff"));
    pal.setColor(QPalette::AlternateBase,   QColor("#f7f8fa"));
    pal.setColor(QPalette::Text,            QColor("#1f2a37"));
    pal.setColor(QPalette::Button,          QColor("#ffffff"));
    pal.setColor(QPalette::ButtonText,      QColor("#1f2a37"));
    pal.setColor(QPalette::Highlight,       QColor("#e07b39"));
    pal.setColor(QPalette::HighlightedText, QColor("#ffffff"));
    pal.setColor(QPalette::ToolTipBase,     QColor("#ffffff"));
    pal.setColor(QPalette::ToolTipText,     QColor("#1f2a37"));
    pal.setColor(QPalette::PlaceholderText, QColor("#9aa4b0"));
    pal.setColor(QPalette::Link,            QColor("#e07b39"));
    pal.setColor(QPalette::Disabled, QPalette::Text,       QColor("#9aa4b0"));
    pal.setColor(QPalette::Disabled, QPalette::ButtonText, QColor("#9aa4b0"));
    pal.setColor(QPalette::Disabled, QPalette::WindowText, QColor("#9aa4b0"));
    a.setPalette(pal);

    a.setStyleSheet(R"(
    QToolTip { background:#ffffff; color:#1f2a37; border:1px solid #d8dde3; padding:4px 6px; border-radius:4px; }

    QPushButton { background:#ffffff; color:#1f2a37; border:1px solid #d5dbe2; border-radius:6px; padding:5px 12px; }
    QPushButton:hover { border-color:#e07b39; background:#fdf0e4; }
    QPushButton:pressed { background:#f6dfc6; }
    QPushButton:disabled { color:#9aa4b0; background:#f2f4f6; border-color:#e5e7eb; }
    QPushButton:default { border-color:#e07b39; }

    QToolBar { background:transparent; border:none; spacing:4px; padding:3px; }
    QToolButton { background:transparent; border:1px solid transparent; border-radius:6px; padding:3px; }
    QToolButton:hover { background:#fdf0e4; border-color:#f0c9a8; }
    QToolButton:checked { background:#fdf0e4; border-color:#e07b39; }

    QLineEdit, QPlainTextEdit, QTextEdit, QSpinBox, QDoubleSpinBox, QComboBox, QDateTimeEdit, QDateEdit {
        background:#ffffff; color:#1f2a37; border:1px solid #d8dde3; border-radius:6px; padding:4px 8px;
        selection-background-color:#e07b39; selection-color:#ffffff; }
    QLineEdit:focus, QPlainTextEdit:focus, QTextEdit:focus, QSpinBox:focus, QDoubleSpinBox:focus,
    QComboBox:focus, QDateTimeEdit:focus, QDateEdit:focus { border:1px solid #e07b39; }
    QLineEdit:disabled, QComboBox:disabled { background:#f2f4f6; color:#9aa4b0; }
    QComboBox::drop-down { border:none; width:20px; }
    QComboBox QAbstractItemView { background:#ffffff; border:1px solid #d8dde3; outline:0;
        selection-background-color:#fdf0e4; selection-color:#1f2a37; }

    QTabWidget::pane { border:1px solid #d8dde3; border-radius:6px; top:-1px; }
    QTabBar::tab { background:#eceef1; color:#5b6572; padding:6px 14px; border:1px solid #d8dde3;
        border-bottom:none; border-top-left-radius:6px; border-top-right-radius:6px; margin-right:2px; }
    QTabBar::tab:selected { background:#ffffff; color:#1f2a37; border-bottom:2px solid #e07b39; }
    QTabBar::tab:hover:!selected { background:#f3f4f6; }

    QHeaderView::section { background:#f3f4f6; color:#5b6572; padding:6px 8px; border:none;
        border-right:1px solid #e5e7eb; border-bottom:1px solid #d8dde3; }
    QTableView, QTableWidget, QTreeView, QTreeWidget, QListView, QListWidget {
        background:#ffffff; border:1px solid #d8dde3; border-radius:6px; gridline-color:#eceef1;
        selection-background-color:#fdf0e4; selection-color:#1f2a37; alternate-background-color:#f7f8fa; }
    QTableView::item:selected, QTableWidget::item:selected, QListView::item:selected,
    QListWidget::item:selected, QTreeView::item:selected { background:#fdf0e4; color:#1f2a37; }

    QGroupBox { border:1px solid #d8dde3; border-radius:8px; margin-top:12px; background:#ffffff; }
    QGroupBox::title { subcontrol-origin:margin; left:10px; padding:0 4px; color:#5b6572; }

    QProgressBar { border:1px solid #d8dde3; border-radius:6px; background:#eceef1; text-align:center; color:#1f2a37; }
    QProgressBar::chunk { background:#e07b39; border-radius:6px; }

    QMenuBar { background:#ffffff; }
    QMenuBar::item { padding:6px 10px; background:transparent; }
    QMenuBar::item:selected { background:#fdf0e4; }
    QMenu { background:#ffffff; border:1px solid #d8dde3; border-radius:6px; padding:4px; }
    QMenu::item { padding:6px 24px 6px 12px; border-radius:4px; }
    QMenu::item:selected { background:#fdf0e4; color:#1f2a37; }

    QScrollBar:vertical { background:transparent; width:10px; margin:0; }
    QScrollBar::handle:vertical { background:#c2c8d0; border-radius:5px; min-height:24px; }
    QScrollBar::handle:vertical:hover { background:#a9b1bb; }
    QScrollBar:horizontal { background:transparent; height:10px; margin:0; }
    QScrollBar::handle:horizontal { background:#c2c8d0; border-radius:5px; min-width:24px; }
    QScrollBar::handle:horizontal:hover { background:#a9b1bb; }
    QScrollBar::add-line, QScrollBar::sub-line { width:0; height:0; }
    QScrollBar::add-page, QScrollBar::sub-page { background:transparent; }

    QSlider::groove:horizontal { height:4px; background:#d8dde3; border-radius:2px; }
    QSlider::sub-page:horizontal { background:#e07b39; border-radius:2px; }
    QSlider::handle:horizontal { background:#e07b39; width:14px; margin:-6px 0; border-radius:7px; }

    QCheckBox, QRadioButton { spacing:6px; }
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
