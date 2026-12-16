#include "dataanalyzer.h"
#include "ui_dataanalyzer.h"
#include <QFileDialog>
#include <math.h>
#include <QMessageBox>
#include <QDateTime>
#include <QFileInfo>
#include <QDir>
#include <algorithm>
#include <QPushButton>
#include <QThread>
#include <QFile>
#include <QTextStream>
#include <QDebug>
#include <QApplication>
#include <QDialog>
#include <QVBoxLayout>
#include <QCheckBox>
#include <QLineEdit>
#include <QLabel>
#include <QDialogButtonBox>
#include <QProcess>
#include <QProgressDialog>
#include <QSettings>
#include <QEventLoop>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QUrl>
#include <QtConcurrent/QtConcurrent>
#include <QFuture>
#include <QIcon>
#include <QTabBar>

DataAnalyzer::DataAnalyzer(QWidget *parent, QString aWsDirPath) :
    QWidget(parent),
    ui(new Ui::DataAnalyzer)
{
    ui->setupUi(this);

    wsDirPath = aWsDirPath;

    QFont defaultFont("Arial", 10);
    setFont(defaultFont);

    QVBoxLayout *mainLayout = new QVBoxLayout(this);
    QHBoxLayout *topLayout = new QHBoxLayout;
    QPushButton *reloadProfileNamesPushb = new QPushButton();
    QPushButton *processFilePushb = new QPushButton();
    QPushButton *deleteProfilePushb = new QPushButton();

    detectedProfilesLabe    = new QLabel("Detect consumption profiles", this);
    detectedProfilesLabe->setFixedSize(260, 30);
    detectedProfilesLabe->setFont(defaultFont);

    consumptionProfilesCB = new QComboBox();
    consumptionProfilesCB->setFont(defaultFont);
    consumptionProfilesCB->setFixedSize(150, 30);

    connect(consumptionProfilesCB, SIGNAL(currentIndexChanged(int)), this, SLOT(onConsumptionProfileChanged(int)));
    realoadConsumptionProfiles();

    reloadProfileNamesPushb->setIcon(QIcon(QPixmap(":/images/NewSet/reload.png")));
    reloadProfileNamesPushb->setIconSize(QSize(30,30));
    reloadProfileNamesPushb->setToolTip("Reload consumption profiles");
    reloadProfileNamesPushb->setFixedSize(30, 30);
    connect(reloadProfileNamesPushb, SIGNAL(clicked(bool)), this, SLOT(onRealoadConsumptionProfiles()));

    processFilePushb->setIcon(QIcon(QPixmap(":/images/NewSet/load.png")));
    processFilePushb->setIconSize(QSize(30,30));
    processFilePushb->setToolTip("Load selected consumption profile in a new tab");
    processFilePushb->setFixedSize(30, 30);
    connect(processFilePushb, SIGNAL(clicked(bool)), this, SLOT(onLoadConsumptionProfileData()));

    deleteProfilePushb->setIcon(QIcon(QPixmap(":/images/NewSet/delete.png")));
    deleteProfilePushb->setIconSize(QSize(30,30));
    deleteProfilePushb->setToolTip("Delete selected consumption profile from disk");
    deleteProfilePushb->setFixedSize(30, 30);
    connect(deleteProfilePushb, SIGNAL(clicked(bool)), this, SLOT(onDeleteConsumptionProfile()));

    topLayout->addWidget(detectedProfilesLabe);
    topLayout->addWidget(reloadProfileNamesPushb);
    topLayout->addWidget(consumptionProfilesCB);
    topLayout->addWidget(processFilePushb);
    topLayout->addWidget(deleteProfilePushb);
    topLayout->addStretch();

    mainLayout->addLayout(topLayout);

    qRegisterMetaType<QVector<dataanalyzer_segment_stat_t>>("QVector<dataanalyzer_segment_stat_t>");
    qRegisterMetaType<QVector<QPair<QString, int>>>("QVector<QPair<QString, int>>");
    qRegisterMetaType<dataanalyzer_segment_stat_t>("dataanalyzer_segment_stat_t");
    qRegisterMetaType<QVector<dataanalyzer_point_marker_t>>("QVector<dataanalyzer_point_marker_t>");
    qRegisterMetaType<QVector<int> >("QVector<QVector<double>>");
    qRegisterMetaType<QVector<int> >("QVector<QPair<QString, int>>");

    mdiArea = new QMdiArea(this);
    mdiArea->setViewMode(QMdiArea::TabbedView);
    mdiArea->setTabsClosable(true);
    mdiArea->setTabsMovable(true);
    mdiArea->setDocumentMode(true);
    mdiArea->setTabPosition(QTabWidget::North);
    mainLayout->addWidget(mdiArea);

    maximizeProfilePushb = new QToolButton(mdiArea);
    maximizeProfilePushb->setIcon(QIcon(QPixmap(":/images/NewSet/expand.png")));
    maximizeProfilePushb->setIconSize(QSize(20,20));
    maximizeProfilePushb->setToolTip("Maximize selected profile in a separate window");
    maximizeProfilePushb->setAutoRaise(true);
    maximizeProfilePushb->setFixedSize(24, 24);
    maximizeProfilePushb->hide();
    connect(maximizeProfilePushb, SIGNAL(clicked(bool)), this, SLOT(onMaximizeProfile()));

    mdiArea->installEventFilter(this);
}

DataAnalyzer::~DataAnalyzer()
{
    for(int i = profiles.size() - 1; i >= 0; i--)
    {
        if(subWindowFor(profiles[i]) != NULL) continue;
        delete profiles[i];
    }

    delete ui;
}

void DataAnalyzer::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    realoadConsumptionProfiles();
}

void DataAnalyzer::setWorkspacePath(QString aWsDirPath)
{
    wsDirPath = aWsDirPath;
    realoadConsumptionProfiles();
}

QStringList DataAnalyzer::listConsumptionProfiles()
{
    QStringList profileList;
    QDir dir(wsDirPath);

    if(!dir.exists()) return profileList;

    listConsumptionProfilesInDir(dir, "", profileList, 0);

    std::sort(profileList.begin(), profileList.end(), [this](const QString &a, const QString &b){
        QDateTime ta = QFileInfo(QDir(wsDirPath).filePath(a)).lastModified();
        QDateTime tb = QFileInfo(QDir(wsDirPath).filePath(b)).lastModified();
        return ta > tb;
    });

    return profileList;
}

void DataAnalyzer::listConsumptionProfilesInDir(QDir dir, QString relativePath, QStringList& profileList, int depth)
{
    if(depth > 3) return;

    dir.setFilter(QDir::Dirs | QDir::NoDotAndDotDot);

    foreach(const QFileInfo &entry, dir.entryInfoList())
    {
        QDir subDir(entry.filePath());
        QString subPath = relativePath.isEmpty() ? entry.fileName() : relativePath + "/" + entry.fileName();
        if(subDir.exists("OpenEPT.txt"))
        {
            profileList << subPath;
        }
        else
        {
            listConsumptionProfilesInDir(subDir, subPath, profileList, depth + 1);
        }
    }
}

int DataAnalyzer::appendLocalProfiles()
{
    consumptionProfilesName = listConsumptionProfiles();

    /*Each profile is tagged by its analysis type: a battery icon for a battery
      profile, the OpenEPT logo for a consumption profile, and no icon for other*/
    for(int i = 0; i < consumptionProfilesName.size(); i++)
    {
        QString type = profileAnalysisType(consumptionProfilesName[i]);

        if(type == "Battery")
            consumptionProfilesCB->addItem(QIcon(":/images/NewSet/battery.png"), consumptionProfilesName[i]);
        else if(type == "Consumption")
            consumptionProfilesCB->addItem(QIcon(":/images/main.png"), consumptionProfilesName[i]);
        else
            consumptionProfilesCB->addItem(consumptionProfilesName[i]);
    }
    return consumptionProfilesName.size();
}

void DataAnalyzer::realoadConsumptionProfiles()
{
    serverDatasetIds.clear();
    serverDatasetSizes.clear();
    consumptionProfilesCB->clear();
    consumptionProfilesCB->setEnabled(false);
    int localCount = appendLocalProfiles();
    if(localCount == 0)
    {
        detectedProfilesLabe->setText("No detected consumption profile");
    }
    else
    {
        detectedProfilesLabe->setText("Select one consumption profile");
        consumptionProfilesCB->setEnabled(true);
    }
}

QString DataAnalyzer::profileAnalysisType(const QString &profilePath)
{
    QFile file(wsDirPath + "/" + profilePath + "/OpenEPT.txt");
    QString type;

    if(!file.open(QIODevice::ReadOnly | QIODevice::Text)) return type;

    QTextStream in(&file);
    while(!in.atEnd())
    {
        QString line = in.readLine().trimmed();
        if(line.startsWith("Analysis Type:"))
        {
            type = line.section(':', 1).trimmed();
            break;
        }
    }

    file.close();
    return type;
}

void DataAnalyzer::onRealoadConsumptionProfiles()
{
    QDialog dialog(this);
    dialog.setWindowTitle("Reload profiles");
    QVBoxLayout *layout = new QVBoxLayout(&dialog);
    layout->addWidget(new QLabel("Reload local profiles from the workspace.", &dialog));

    QCheckBox *serverCheck = new QCheckBox("Also load datasets from the server", &dialog);
    layout->addWidget(serverCheck);

    layout->addWidget(new QLabel("API token (optional — needed for private/draft datasets):", &dialog));
    QLineEdit *tokenEdit = new QLineEdit(&dialog);
    tokenEdit->setEchoMode(QLineEdit::Password);
    tokenEdit->setText(QSettings().value("publish/apiToken").toString());
    tokenEdit->setEnabled(false);
    layout->addWidget(tokenEdit);

    connect(serverCheck, &QCheckBox::toggled, tokenEdit, &QLineEdit::setEnabled);

    QDialogButtonBox *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    layout->addWidget(box);
    connect(box, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    if(dialog.exec() != QDialog::Accepted) return;

    serverDatasetIds.clear();
    serverDatasetSizes.clear();
    serverToken.clear();
    consumptionProfilesCB->clear();
    consumptionProfilesCB->setEnabled(false);

    int serverCount = 0;
    if(serverCheck->isChecked())
    {
        serverToken = tokenEdit->text().trimmed();
        if(!serverToken.isEmpty()) QSettings().setValue("publish/apiToken", serverToken);
        serverCount = appendServerProfiles(serverToken);
        if(serverCount > 0) consumptionProfilesCB->insertSeparator(consumptionProfilesCB->count());
    }

    int localCount = appendLocalProfiles();

    if(serverCount + localCount > 0)
    {
        consumptionProfilesCB->setEnabled(true);
        detectedProfilesLabe->setText(serverCount > 0
            ? QString("%1 server + %2 local profile(s)").arg(serverCount).arg(localCount)
            : "Select one consumption profile");
    }
    else
    {
        detectedProfilesLabe->setText("No detected consumption profile");
    }
}

int DataAnalyzer::appendServerProfiles(const QString &token)
{
    const QString base = "https://openept.net";
    QString path = token.isEmpty() ? "/api/datasets/public" : "/api/datasets";

    QNetworkAccessManager nam;
    QNetworkRequest req(QUrl(base + path));
    if(!token.isEmpty()) req.setRawHeader("Authorization", "Bearer " + token.toUtf8());
    req.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);

    QProgressDialog progress("Loading datasets from server...", QString(), 0, 0, this);
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(0);
    progress.setValue(0);

    QNetworkReply *reply = nam.get(req);
    { QEventLoop loop; connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit); loop.exec(); }
    int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    QByteArray raw = reply->readAll();
    QString err = reply->errorString();
    reply->deleteLater();
    progress.close();

    if(status != 200)
    {
        QString detail = QJsonDocument::fromJson(raw).object().value("detail").toString();
        if(detail.isEmpty()) detail = status > 0 ? ("HTTP " + QString::number(status)) : err;
        QMessageBox::warning(this, "Server datasets", "Could not load server datasets:\n" + detail);
        return 0;
    }

    QJsonArray datasets = QJsonDocument::fromJson(raw).object().value("datasets").toArray();
    int added = 0;
    for(const QJsonValue &v : datasets)
    {
        QJsonObject d = v.toObject();
        int id = d.value("id").toInt();
        QString title = d.value("title").toString();
        QString category = d.value("category").toString();
        bool published = d.value("published").toInt() != 0 || d.value("published").toBool();

        QString label = QString("[server%1] %2 (#%3)")
            .arg(published ? "" : ", draft").arg(title.isEmpty() ? QString("dataset") : title).arg(id);

        QIcon icon = (category == "battery") ? QIcon(":/images/NewSet/battery.png")
                   : (category == "consumption") ? QIcon(":/images/main.png") : QIcon();
        qint64 zipBytes = (qint64)d.value("original_bytes").toDouble();
        if(zipBytes <= 0) zipBytes = (qint64)d.value("total_size").toDouble();

        consumptionProfilesCB->addItem(icon, label);
        serverDatasetIds.insert(label, id);
        serverDatasetSizes.insert(label, zipBytes);
        added++;
    }
    return added;
}

bool DataAnalyzer::downloadServerDataset(int id, const QString &token, qint64 knownTotal, QString *outRelPath)
{
    const QString base = "https://openept.net";
    QString zipPath = QDir::tempPath() + QString("/openept_dataset_%1.zip").arg(id);
    if(QFile::exists(zipPath)) QFile::remove(zipPath);

    QUrl url(base + QString("/api/datasets/%1/download").arg(id));
    QNetworkAccessManager nam;

    auto makeReq = [&](const QByteArray &range) {
        QNetworkRequest r(url);
        if(!token.isEmpty()) r.setRawHeader("Authorization", "Bearer " + token.toUtf8());
        r.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
        r.setAttribute(QNetworkRequest::FollowRedirectsAttribute, true);
        if(!range.isEmpty()) r.setRawHeader("Range", range);
        return r;
    };

    qint64 total = 0;
    bool rangeSupported = false;
    {
        QNetworkReply *probe = nam.get(makeReq("bytes=0-0"));
        QEventLoop ploop;
        connect(probe, &QNetworkReply::metaDataChanged, &ploop, &QEventLoop::quit);
        connect(probe, &QNetworkReply::finished, &ploop, &QEventLoop::quit);
        ploop.exec();
        int st = probe->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QByteArray cr = probe->rawHeader("Content-Range");
        if(st == 206 && cr.contains('/'))
        {
            total = cr.mid(cr.indexOf('/') + 1).trimmed().toLongLong();
            rangeSupported = (total > 0);
        }
        probe->abort();
        probe->deleteLater();
    }
    if(total <= 0) total = knownTotal;

    QFile zipFile(zipPath);
    if(!zipFile.open(QIODevice::WriteOnly))
    {
        QMessageBox::critical(this, "Download", "Cannot create a temporary file for the download.");
        return false;
    }

    QProgressDialog progress("Downloading dataset...", "Cancel", 0, 100, this);
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(0);
    progress.setValue(0);

    QElapsedTimer clock; clock.start();
    qint64 lastUpdateMs = 0;
    qint64 received = 0;

    auto showProgress = [&](const QString &mode){
        qint64 now = clock.elapsed();
        if(now - lastUpdateMs < 150 && total > 0 && received < total) return;
        lastUpdateMs = now;
        double mb = received / (1024.0 * 1024.0);
        double speed = now > 0 ? (mb / (now / 1000.0)) : 0.0;
        if(total > 0)
        {
            progress.setMaximum(100);
            progress.setValue((int)(received * 100 / total));
            progress.setLabelText(QString("Downloading%1: %2 / %3 MB (%4%)  —  %5 MB/s")
                                  .arg(mode).arg(mb, 0, 'f', 1).arg(total / (1024.0 * 1024.0), 0, 'f', 1)
                                  .arg(received * 100 / total).arg(speed, 0, 'f', 1));
        }
        else
        {
            progress.setMaximum(0);
            progress.setLabelText(QString("Downloading%1: %2 MB  —  %3 MB/s").arg(mode).arg(mb, 0, 'f', 1).arg(speed, 0, 'f', 1));
        }
    };

    bool aborted = false;
    bool failed = false;
    QString failMsg;

    if(rangeSupported && total > 1024 * 1024)
    {
        const int segCount = 6;
        zipFile.resize(total);
        qint64 segSize = (total + segCount - 1) / segCount;

        QVector<QNetworkReply*> replies;
        QVector<qint64> offset;
        int finishedCount = 0;
        QEventLoop loop;

        for(int i = 0; i < segCount; i++)
        {
            qint64 a = (qint64)i * segSize;
            if(a >= total) break;
            qint64 b = qMin(a + segSize, total) - 1;
            int idx = replies.size();
            offset.append(a);
            QNetworkReply *rep = nam.get(makeReq("bytes=" + QByteArray::number(a) + "-" + QByteArray::number(b)));
            replies.append(rep);
            connect(rep, &QNetworkReply::readyRead, this, [&, idx, rep](){
                QByteArray d = rep->readAll();
                zipFile.seek(offset[idx]);
                zipFile.write(d);
                offset[idx] += d.size();
                received += d.size();
                showProgress(" (parallel)");
            });
            connect(rep, &QNetworkReply::finished, this, [&, rep](){
                if(rep->error() != QNetworkReply::NoError && rep->error() != QNetworkReply::OperationCanceledError)
                { failed = true; failMsg = rep->errorString(); }
                finishedCount++;
                if(finishedCount >= replies.size()) loop.quit();
            });
        }
        QMetaObject::Connection cc = connect(&progress, &QProgressDialog::canceled, this, [&](){
            aborted = true;
            for(QNetworkReply *r : replies) r->abort();
        });
        loop.exec();
        disconnect(cc);
        for(QNetworkReply *r : replies) r->deleteLater();
    }
    else
    {
        QNetworkReply *reply = nam.get(makeReq(QByteArray()));
        connect(reply, &QNetworkReply::readyRead, this, [&](){
            QByteArray d = reply->readAll();
            zipFile.write(d);
            received += d.size();
            showProgress("");
        });
        QMetaObject::Connection cc = connect(&progress, &QProgressDialog::canceled, reply, &QNetworkReply::abort);
        { QEventLoop loop; connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit); loop.exec(); }
        disconnect(cc);
        int st = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        aborted = (reply->error() == QNetworkReply::OperationCanceledError);
        QByteArray tail = reply->readAll();
        zipFile.write(tail);
        received += tail.size();
        if(!aborted && (st < 200 || st >= 300)) { failed = true; failMsg = "HTTP " + QString::number(st) + ": " + reply->errorString(); }
        reply->deleteLater();
    }

    zipFile.close();
    progress.close();

    if(aborted) { QFile::remove(zipPath); return false; }
    if(failed)
    {
        QFile::remove(zipPath);
        QMessageBox::critical(this, "Download failed", failMsg);
        return false;
    }

    QString name = QString("Server/server_%1").arg(id);
    QString target = wsDirPath + "/" + name;
    QDir().mkpath(target);

    QProgressDialog unzipProgress("Extracting dataset...", QString(), 0, 0, this);
    unzipProgress.setWindowModality(Qt::WindowModal);
    unzipProgress.setMinimumDuration(0);
    unzipProgress.setValue(0);
    QApplication::processEvents();

    QProcess unzip;
#ifdef Q_OS_WIN
    unzip.start("powershell", QStringList() << "-NoProfile" << "-Command"
                << QString("Expand-Archive -Path '%1' -DestinationPath '%2' -Force").arg(zipPath, target));
#else
    unzip.start("unzip", QStringList() << "-o" << "-q" << zipPath << "-d" << target);
#endif
    bool started = unzip.waitForStarted(5000);
    if(started) unzip.waitForFinished(-1);
    unzipProgress.close();
    QFile::remove(zipPath);

    if(!started || unzip.exitStatus() != QProcess::NormalExit || unzip.exitCode() != 0)
    {
        QMessageBox::critical(this, "Extract failed",
                              "Unable to extract the dataset archive.\n" + QString(unzip.readAllStandardError()));
        return false;
    }

    QString found;
    QDirIterator it(target, QStringList() << "OpenEPT.txt", QDir::Files, QDirIterator::Subdirectories);
    if(it.hasNext()) found = QFileInfo(it.next()).absolutePath();
    if(found.isEmpty())
    {
        QMessageBox::critical(this, "Extract failed", "The downloaded archive has no OpenEPT.txt profile.");
        return false;
    }

    *outRelPath = QDir(wsDirPath).relativeFilePath(found);
    return true;
}

void DataAnalyzer::onConsumptionProfileChanged(int index)
{
    selectedConsumptionProfile = consumptionProfilesCB->itemText(index);
}

void DataAnalyzer::attachProfile(DataAnalyzerProfile *profile, QString title)
{
    QMdiSubWindow *subWindow = mdiArea->addSubWindow(profile);

    subWindow->setWindowTitle(title);
    if(!profile->windowIcon().isNull()) subWindow->setWindowIcon(profile->windowIcon());
    subWindow->setAttribute(Qt::WA_DeleteOnClose);
    subWindow->showMaximized();
    mdiArea->setActiveSubWindow(subWindow);
    profile->setDetached(false);
    profile->show();
    updateMaximizeButton();
}

void DataAnalyzer::onLoadConsumptionProfileData()
{
    DataAnalyzerProfile *profile;
    QString title;
    int counter;

    if(selectedConsumptionProfile.isEmpty() || !consumptionProfilesCB->isEnabled())
    {
        QMessageBox::warning(this, "Load profile", "No consumption profile selected");
        return;
    }

    QString profilePath = selectedConsumptionProfile;
    if(serverDatasetIds.contains(selectedConsumptionProfile))
    {
        QString localRel;
        qint64 knownTotal = serverDatasetSizes.value(selectedConsumptionProfile, 0);
        if(!downloadServerDataset(serverDatasetIds.value(selectedConsumptionProfile), serverToken, knownTotal, &localRel)) return;
        profilePath = localRel;
    }

    counter = profileCounters.value(profilePath, 0) + 1;
    profileCounters[profilePath] = counter;
    title = profilePath.section('/', -1);
    if(counter > 1) title += " (" + QString::number(counter) + ")";

    profile = new DataAnalyzerProfile(wsDirPath, profilePath);
    profiles.append(profile);

    /*The tab icon follows the profile type: battery, OpenEPT for consumption, and the
      default icon is kept for an other/untyped profile*/
    QString profileType = profileAnalysisType(profilePath);
    if(profileType == "Battery") profile->setWindowIcon(QIcon(":/images/NewSet/battery.png"));
    else if(profileType == "Consumption") profile->setWindowIcon(QIcon(":/images/main.png"));

    connect(profile, SIGNAL(sigDockStateToggleRequested()), this, SLOT(onProfileDockStateToggleRequested()));
    connect(profile, SIGNAL(destroyed(QObject*)), this, SLOT(onProfileDestroyed(QObject*)));

    attachProfile(profile, title);

    profile->startLoading();
}

QMdiSubWindow* DataAnalyzer::subWindowFor(DataAnalyzerProfile *profile)
{
    QList<QMdiSubWindow*> subWindows = mdiArea->subWindowList();

    for(int i = 0; i < subWindows.size(); i++)
    {
        if(subWindows[i]->widget() == profile) return subWindows[i];
    }

    return NULL;
}

bool DataAnalyzer::eventFilter(QObject *object, QEvent *event)
{
    if(object == mdiArea && (event->type() == QEvent::Resize ||
                             event->type() == QEvent::Show ||
                             event->type() == QEvent::LayoutRequest))
    {
        updateMaximizeButton();
    }

    return QWidget::eventFilter(object, event);
}

void DataAnalyzer::updateMaximizeButton()
{
    QTabBar *tabBar = mdiArea->findChild<QTabBar*>();

    if(tabBar == NULL || mdiArea->subWindowList().isEmpty())
    {
        maximizeProfilePushb->hide();
        return;
    }

    tabBar->setMaximumWidth(mdiArea->width() - maximizeProfilePushb->width() - 4);

    maximizeProfilePushb->move(mdiArea->width() - maximizeProfilePushb->width() - 2,
                               (tabBar->height() - maximizeProfilePushb->height()) / 2);
    maximizeProfilePushb->show();
    maximizeProfilePushb->raise();
}

void DataAnalyzer::onMaximizeProfile()
{
    QMdiSubWindow *activeSubWindow = mdiArea->activeSubWindow();

    if(activeSubWindow == NULL) return;

    toggleProfileDockState(qobject_cast<DataAnalyzerProfile*>(activeSubWindow->widget()));
}

void DataAnalyzer::onProfileDockStateToggleRequested()
{
    toggleProfileDockState(qobject_cast<DataAnalyzerProfile*>(sender()));
}

void DataAnalyzer::toggleProfileDockState(DataAnalyzerProfile *profile)
{
    QMdiSubWindow *subWindow;

    if(profile == NULL) return;

    subWindow = subWindowFor(profile);

    if(subWindow != NULL)
    {
        QString title = subWindow->windowTitle();

        subWindow->setWidget(NULL);
        profile->setParent(NULL);
        mdiArea->removeSubWindow(subWindow);
        subWindow->deleteLater();

        profile->setWindowTitle("Data Analyzer - " + title);
        profile->setWindowFlags(Qt::Window);
        profile->setAttribute(Qt::WA_DeleteOnClose);
        profile->setDetached(true);
        profile->resize(1000, 700);
        profile->show();
        profile->raise();
        profile->activateWindow();
        updateMaximizeButton();
        return;
    }

    profile->setAttribute(Qt::WA_DeleteOnClose, false);
    profile->setWindowFlags(Qt::Widget);
    attachProfile(profile, profile->windowTitle().section(" - ", -1));
    updateMaximizeButton();
}

void DataAnalyzer::onProfileDestroyed(QObject *object)
{
    for(int i = 0; i < profiles.size(); i++)
    {
        if(profiles[i] == object)
        {
            profiles.remove(i);
            return;
        }
    }
}

void DataAnalyzer::onDeleteConsumptionProfile()
{
    QString profile = consumptionProfilesCB->currentText();
    QString path;
    QDir dir;

    if(profile.isEmpty() || !consumptionProfilesCB->isEnabled())
    {
        QMessageBox::warning(this, "Delete profile", "No consumption profile selected");
        return;
    }

    path = QDir(wsDirPath).filePath(profile);
    dir = QDir(path);
    if(!dir.exists() || !dir.exists("OpenEPT.txt"))
    {
        QMessageBox::warning(this, "Delete profile", "Profile folder not found:\n" + path);
        return;
    }

    if(QMessageBox::question(this, "Delete profile",
                             "Delete consumption profile \"" + profile + "\"?\n\nFolder and all its files will be permanently removed:\n" + path,
                             QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
    {
        return;
    }

    for(int i = profiles.size() - 1; i >= 0; i--)
    {
        if(profiles[i]->getProfileName() != profile) continue;

        QMdiSubWindow *subWindow = subWindowFor(profiles[i]);
        if(subWindow != NULL) subWindow->close();
        else profiles[i]->close();
    }

    if(!dir.removeRecursively())
    {
        QMessageBox::warning(this, "Delete profile", "Unable to delete:\n" + path);
    }

    realoadConsumptionProfiles();
}

DataAnalyzerWorker::DataAnalyzerWorker(QObject *parent) : QObject(parent)
{
    vcDataProcessingStartPercentage = 0;
    consumptionDataProcessingStartPercentage = 0;
    epDataProcessingStartPercentage = 0;


}

bool DataAnalyzerWorker::setLimits(int limitsNumber)
{
    if(limitsNumber == 2 )
    {
        vcDataProcessingStartPercentage = 10;
        consumptionDataProcessingStartPercentage = 55;
        epDataProcessingStartPercentage = 0;
        range = 45;
        epEnabled = false;
        return true;
    }
    if(limitsNumber == 3 )
    {

        vcDataProcessingStartPercentage = 10;
        consumptionDataProcessingStartPercentage = 40;
        epDataProcessingStartPercentage = 70;
        range = 30;
        epEnabled = true;
        return true;
    }
    return false;
}

void DataAnalyzerWorker::reportProgress(int which, int localPercent)
{
    if(which == 0) vcProgress.storeRelease(localPercent);
    else if(which == 1) consProgress.storeRelease(localPercent);
    else epProgress.storeRelease(localPercent);

    int global;
    if(epEnabled)
        global = (vcProgress.loadAcquire() + consProgress.loadAcquire() + epProgress.loadAcquire()) / 3;
    else
        global = (vcProgress.loadAcquire() + consProgress.loadAcquire()) / 2;

    emit progressUpdated(global);
}

void DataAnalyzerWorker::processVoltCurConData(const QString &wsDirPath, const QString &selectedConsumptionProfile)
{
    QString voltageCurrentPath = wsDirPath + "/" + selectedConsumptionProfile + "/vc.csv";
    QString consPath = wsDirPath + "/" + selectedConsumptionProfile + "/cons.csv";
    QString epPath = wsDirPath + "/" + selectedConsumptionProfile + "/ep.csv";

    vcProgress.storeRelease(0);
    consProgress.storeRelease(0);
    epProgress.storeRelease(0);

    emit updateProgressText(epEnabled ? "Loading voltage, current, consumption and points"
                                      : "Loading voltage, current and consumption");
    emit progressUpdated(0);

    /*Voltage/current, consumption and the energy points are independent files, so they
      are parsed concurrently instead of one after another*/
    QFuture<QVector<QVector<double> > > vcFuture =
        QtConcurrent::run(this, &DataAnalyzerWorker::parseVCData, voltageCurrentPath);
    QFuture<QVector<QVector<double> > > consFuture =
        QtConcurrent::run(this, &DataAnalyzerWorker::parseConsumptionData, consPath);
    QFuture<QVector<QPair<QString, int> > > epFuture;

    if(epEnabled) epFuture = QtConcurrent::run(this, &DataAnalyzerWorker::parseEPFile, epPath);

    vcFuture.waitForFinished();
    consFuture.waitForFinished();

    emit processingVolCurConFinished(vcFuture.result(), consFuture.result());

    if(epEnabled)
    {
        epFuture.waitForFinished();
        emit processingEPFinished(epFuture.result());
    }

    emit progressUpdated(100);
}

void DataAnalyzerWorker::processEPData(const QString &wsDirPath, const QString &selectedConsumptionProfile)
{
    QString epPath = wsDirPath + "/" + selectedConsumptionProfile + "/ep.csv";
    emit progressUpdated(epDataProcessingStartPercentage);
    emit updateProgressText("Load Energy Points");
    QVector<QPair<QString, int>> epData = parseEPFile(epPath);
    emit processingEPFinished(epData);
}

#define DATAANALYZER_LINE_BUFFER    512

static const char* prvDATAANALYZER_ParseDouble(const char* p, double* value)
{
    double result = 0;
    double scale = 1;
    int sign = 1;
    int digits = 0;

    while(*p == ' ' || *p == '\t') p++;
    if(*p == '-') { sign = -1; p++; }
    else if(*p == '+') p++;
    while(*p >= '0' && *p <= '9')
    {
        result = result * 10.0 + (double)(*p - '0');
        p++;
        digits++;
    }
    if(*p == '.')
    {
        p++;
        while(*p >= '0' && *p <= '9')
        {
            result = result * 10.0 + (double)(*p - '0');
            scale *= 10.0;
            p++;
            digits++;
        }
    }
    if(digits == 0) return NULL;
    result = sign * result / scale;
    if(*p == 'e' || *p == 'E')
    {
        int expSign = 1;
        int exponent = 0;
        int expDigits = 0;
        p++;
        if(*p == '-') { expSign = -1; p++; }
        else if(*p == '+') p++;
        while(*p >= '0' && *p <= '9')
        {
            exponent = exponent * 10 + (*p - '0');
            p++;
            expDigits++;
        }
        if(expDigits == 0) return NULL;
        result *= pow(10.0, expSign * exponent);
    }
    while(*p == ' ' || *p == '\t') p++;
    *value = result;
    return p;
}

static bool prvDATAANALYZER_ParseLine(const char* line, int count, double* values)
{
    const char* p = line;

    for(int i = 0; i < count; i++)
    {
        p = prvDATAANALYZER_ParseDouble(p, &values[i]);
        if(p == NULL) return false;
        if(i < count - 1)
        {
            if(*p != ',') return false;
            p++;
        }
    }
    return (*p == 0 || *p == '\r' || *p == '\n');
}

static bool prvDATAANALYZER_LineComplete(const char* line, qint64 length)
{
    return (length > 0 && line[length - 1] == '\n');
}

QVector<QVector<double> > DataAnalyzerWorker::parseVCData(const QString &filePath)
{
    QVector<QVector<double>> data(4);
    char line[DATAANALYZER_LINE_BUFFER];
    double values[4];
    qint64 limit;
    qint64 length;
    int lastPercent = -1;
    int skipped = 0;

    QFile file(filePath);
    if(!file.open(QIODevice::ReadOnly))
    {
        qWarning() << "Failed to open file:" << filePath;
        return data;
    }

    limit = file.size();
    for(int i = 0; i < 4; i++) data[i].reserve((int)(limit / 32) + 16);

    file.readLine(line, sizeof(line));
    file.readLine(line, sizeof(line));

    while(file.pos() < limit)
    {
        length = file.readLine(line, sizeof(line));
        if(length <= 0) break;
        if(!prvDATAANALYZER_LineComplete(line, length)) break;
        if(prvDATAANALYZER_ParseLine(line, 4, values))
        {
            data[0].append(values[0]);
            data[1].append(values[1]);
            data[2].append(values[2]);
            data[3].append(values[3]);
        }
        else
        {
            skipped++;
        }
        int percent = (int)((file.pos() * (qint64)100) / limit);
        if(percent != lastPercent)
        {
            lastPercent = percent;
            reportProgress(0, percent);
        }
    }
    if(skipped > 0) qWarning() << "vc.csv: skipped" << skipped << "malformed lines";

    reportProgress(0, 100);
    file.close();
    return data;
}

 QVector<QVector<double>> DataAnalyzerWorker::parseConsumptionData(const QString &filePath)
{
    QVector<QVector<double>> data(2);
    char line[DATAANALYZER_LINE_BUFFER];
    double values[2];
    qint64 limit;
    qint64 length;
    int lastPercent = -1;
    int skipped = 0;

    QFile file(filePath);
    if(!file.open(QIODevice::ReadOnly))
    {
        qWarning() << "Failed to open file:" << filePath;
        return data;
    }

    limit = file.size();
    for(int i = 0; i < 2; i++) data[i].reserve((int)(limit / 16) + 16);

    file.readLine(line, sizeof(line));
    file.readLine(line, sizeof(line));

    while(file.pos() < limit)
    {
        length = file.readLine(line, sizeof(line));
        if(length <= 0) break;
        if(!prvDATAANALYZER_LineComplete(line, length)) break;
        if(prvDATAANALYZER_ParseLine(line, 2, values))
        {
            data[0].append(values[0]);
            data[1].append(values[1]);
        }
        else
        {
            skipped++;
        }
        int percent = (int)((file.pos() * (qint64)100) / limit);
        if(percent != lastPercent)
        {
            lastPercent = percent;
            reportProgress(1, percent);
        }
    }
    if(skipped > 0) qWarning() << "cons.csv: skipped" << skipped << "malformed lines";

    reportProgress(1, 100);
    file.close();
    return data;
}

QVector<QPair<QString, int> > DataAnalyzerWorker::parseEPFile(const QString &filePath)
{
    QVector<QPair<QString, int>> data;
    qint64 limit;
    int lastPercent = -1;
    int skipped = 0;

    QFile file(filePath);
    if(!file.open(QIODevice::ReadOnly))
    {
        qWarning() << "Failed to open file:" << filePath;
        return data;
    }

    limit = file.size();
    file.readLine();
    file.readLine();

    while(file.pos() < limit)
    {
        QByteArray line = file.readLine();
        if(line.isEmpty()) break;
        if(!line.endsWith('\n')) break;
        int comma = line.lastIndexOf(',');
        if(comma > 0)
        {
            bool ok;
            int key = line.mid(comma + 1).trimmed().toInt(&ok);
            if(ok)
            {
                data.append(qMakePair(QString::fromUtf8(line.left(comma)).trimmed(), key));
            }
            else
            {
                skipped++;
            }
        }
        else
        {
            skipped++;
        }
        int percent = (int)((file.pos() * (qint64)100) / limit);
        if(percent != lastPercent)
        {
            lastPercent = percent;
            reportProgress(2, percent);
        }
    }
    if(skipped > 0) qWarning() << "ep.csv: skipped" << skipped << "malformed lines";

    reportProgress(2, 100);
    file.close();
    return data;
}

