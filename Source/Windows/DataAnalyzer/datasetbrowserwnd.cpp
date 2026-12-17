#include "datasetbrowserwnd.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTabWidget>
#include <QHeaderView>
#include <QLineEdit>
#include <QCheckBox>
#include <QTextEdit>
#include <QProgressBar>
#include <QLabel>
#include <QPushButton>
#include <QSplitter>
#include <QMessageBox>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QTextStream>
#include <QProcess>
#include <QElapsedTimer>
#include <QSettings>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QSslSocket>
#include <QUrl>

#define DATASET_BASE_URL "https://openept.net"

DatasetBrowserWnd::DatasetBrowserWnd(const QString &aWsDirPath, QWidget *parent) :
    QDialog(parent)
{
    wsDirPath = aWsDirPath;
    nam = new QNetworkAccessManager(this);
    dlReply = nullptr;
    dlFile = nullptr;
    unzipProc = nullptr;
    dlClock = new QElapsedTimer();
    dlKnownTotal = 0;
    dlLastMs = 0;
    dlId = 0;

    setWindowTitle("Dataset browser");
    setAttribute(Qt::WA_DeleteOnClose, false);
    resize(900, 620);

    QVBoxLayout *main = new QVBoxLayout(this);

    QHBoxLayout *top = new QHBoxLayout();
    searchEdit = new QLineEdit(this);
    searchEdit->setPlaceholderText("Search title / type...");
    serverCheck = new QCheckBox("Include server datasets", this);
    serverCheck->setChecked(true);
    tokenEdit = new QLineEdit(this);
    tokenEdit->setPlaceholderText("API token (for private/draft)");
    tokenEdit->setEchoMode(QLineEdit::Password);
    tokenEdit->setText(QSettings().value("publish/apiToken").toString());
    QPushButton *refreshBtn = new QPushButton("Refresh", this);
    top->addWidget(searchEdit, 1);
    top->addWidget(serverCheck);
    top->addWidget(new QLabel("Token:", this));
    top->addWidget(tokenEdit);
    top->addWidget(refreshBtn);
    main->addLayout(top);

    auto makeTable = [this](const QStringList &headers) {
        QTableWidget *t = new QTableWidget(this);
        t->setColumnCount(headers.size());
        t->setHorizontalHeaderLabels(headers);
        t->setSelectionBehavior(QAbstractItemView::SelectRows);
        t->setSelectionMode(QAbstractItemView::SingleSelection);
        t->setEditTriggers(QAbstractItemView::NoEditTriggers);
        t->verticalHeader()->setVisible(false);
        t->horizontalHeader()->setStretchLastSection(false);
        t->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        return t;
    };

    QSplitter *split = new QSplitter(Qt::Vertical, this);
    tabs = new QTabWidget(split);
    localTable = makeTable(QStringList() << "Title" << "Type" << "Modified");
    serverTable = makeTable(QStringList() << "Title" << "Type" << "Status" << "Size" << "Local" << "Date");
    tabs->addTab(localTable, "Local");
    tabs->addTab(serverTable, "Server");

    details = new QTextEdit(split);
    details->setReadOnly(true);
    details->setPlaceholderText("Select a dataset to see its details...");
    split->addWidget(tabs);
    split->addWidget(details);
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 2);
    main->addWidget(split, 1);

    QHBoxLayout *statusRow = new QHBoxLayout();
    statusLabel = new QLabel("Idle", this);
    progress = new QProgressBar(this);
    progress->setFixedWidth(240);
    progress->setRange(0, 100);
    progress->setValue(0);
    cancelBtn = new QPushButton("Cancel", this);
    cancelBtn->setEnabled(false);
    statusRow->addWidget(statusLabel, 1);
    statusRow->addWidget(progress);
    statusRow->addWidget(cancelBtn);
    main->addLayout(statusRow);

    QHBoxLayout *btns = new QHBoxLayout();
    openBtn = new QPushButton("Open", this);
    deleteBtn = new QPushButton("Delete local", this);
    QPushButton *closeBtn = new QPushButton("Close", this);
    btns->addWidget(openBtn);
    btns->addWidget(deleteBtn);
    btns->addStretch();
    btns->addWidget(closeBtn);
    main->addLayout(btns);

    connect(refreshBtn, SIGNAL(clicked()), this, SLOT(onRefresh()));
    connect(searchEdit, SIGNAL(textChanged(QString)), this, SLOT(onSearch(QString)));
    connect(localTable, SIGNAL(itemSelectionChanged()), this, SLOT(onSelectionChanged()));
    connect(serverTable, SIGNAL(itemSelectionChanged()), this, SLOT(onSelectionChanged()));
    connect(localTable, SIGNAL(doubleClicked(QModelIndex)), this, SLOT(onOpen()));
    connect(serverTable, SIGNAL(doubleClicked(QModelIndex)), this, SLOT(onOpen()));
    connect(tabs, SIGNAL(currentChanged(int)), this, SLOT(onSelectionChanged()));
    connect(openBtn, SIGNAL(clicked()), this, SLOT(onOpen()));
    connect(deleteBtn, SIGNAL(clicked()), this, SLOT(onDeleteLocal()));
    connect(cancelBtn, SIGNAL(clicked()), this, SLOT(onCancel()));
    connect(closeBtn, SIGNAL(clicked()), this, SLOT(accept()));

    onRefresh();
}

DatasetBrowserWnd::~DatasetBrowserWnd()
{
    delete dlClock;
}

QString DatasetBrowserWnd::humanSize(qint64 bytes)
{
    if(bytes < 0) return "-";
    double b = bytes;
    if(b < 1024) return QString::number(bytes) + " B";
    if(b < 1024 * 1024) return QString::number(b / 1024.0, 'f', 1) + " KB";
    if(b < 1024.0 * 1024 * 1024) return QString::number(b / (1024.0 * 1024), 'f', 1) + " MB";
    return QString::number(b / (1024.0 * 1024 * 1024), 'f', 2) + " GB";
}

QString DatasetBrowserWnd::analysisTypeOf(const QString &openEptPath)
{
    QFile f(openEptPath);
    if(!f.open(QIODevice::ReadOnly | QIODevice::Text)) return QString();
    QTextStream in(&f);
    while(!in.atEnd())
    {
        QString line = in.readLine().trimmed();
        if(line.startsWith("Analysis Type:")) { f.close(); return line.section(':', 1).trimmed(); }
    }
    f.close();
    return QString();
}

void DatasetBrowserWnd::onRefresh()
{
    token = tokenEdit->text().trimmed();
    if(!token.isEmpty()) QSettings().setValue("publish/apiToken", token);

    rows.clear();
    addLocalRows();
    populateTable();

    if(serverCheck->isChecked())
    {
        setBusy(true, "Loading datasets from server...");
        fetchServerRows();
    }
}

void DatasetBrowserWnd::addLocalRows()
{
    QDir base(wsDirPath);
    if(!base.exists()) return;

    QDirIterator it(wsDirPath, QStringList() << "OpenEPT.txt", QDir::Files, QDirIterator::Subdirectories);
    while(it.hasNext())
    {
        QString openept = it.next();
        QString dir = QFileInfo(openept).absolutePath();
        QString rel = base.relativeFilePath(dir);
        if(rel.count('/') > 3) continue;

        dataset_row_t r;
        r.server = false;
        r.id = 0;
        r.size = -1;
        r.title = rel;
        r.category = analysisTypeOf(openept).toLower();
        r.status = "local";
        r.created = QFileInfo(dir).lastModified().toString("yyyy-MM-dd");
        r.localRel = rel;
        r.metaText = "<div style='font-size:15px;font-weight:bold;color:#1f2a37'>" + rel.section('/', -1).toHtmlEscaped() + "</div>"
                     "<div style='color:#5b6572;margin-top:2px'>Local profile</div>"
                     "<div style='margin-top:6px'><b>Type:</b> " + (r.category.isEmpty() ? QString("-") : r.category)
                     + "<br><b>Path:</b> " + rel.toHtmlEscaped()
                     + "<br><b>Modified:</b> " + r.created + "</div>";
        rows.append(r);
    }
}

void DatasetBrowserWnd::fetchServerRows()
{
    if(!QSslSocket::supportsSsl())
    {
        setBusy(false, "Idle");
        QMessageBox::warning(this, "Server datasets",
                             "Secure connections (TLS/OpenSSL) are not available in this build, so server "
                             "datasets cannot be loaded.\n\nOpenSSL build: " + QSslSocket::sslLibraryBuildVersionString() +
                             "\n\nThe installed package is missing the OpenSSL libraries. Reinstall OpenEPT or install "
                             "OpenSSL on this machine.");
        return;
    }

    QString path = token.isEmpty() ? "/api/datasets/public" : "/api/datasets";
    QNetworkRequest req(QUrl(QString(DATASET_BASE_URL) + path));
    if(!token.isEmpty()) req.setRawHeader("Authorization", "Bearer " + token.toUtf8());
    req.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
    QNetworkReply *reply = nam->get(req);
    connect(reply, &QNetworkReply::finished, this, &DatasetBrowserWnd::onServerListFinished);
}

void DatasetBrowserWnd::onServerListFinished()
{
    QNetworkReply *reply = qobject_cast<QNetworkReply*>(sender());
    if(reply == nullptr) return;
    int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    QByteArray raw = reply->readAll();
    QString err = reply->errorString();
    reply->deleteLater();

    setBusy(false, "Idle");

    if(status != 200)
    {
        QString detail = QJsonDocument::fromJson(raw).object().value("detail").toString();
        if(detail.isEmpty()) detail = status > 0 ? ("HTTP " + QString::number(status)) : err;
        QMessageBox::warning(this, "Server datasets", "Could not load server datasets:\n" + detail);
        return;
    }

    QJsonArray datasets = QJsonDocument::fromJson(raw).object().value("datasets").toArray();
    for(const QJsonValue &v : datasets)
    {
        QJsonObject d = v.toObject();
        dataset_row_t r;
        r.server = true;
        r.id = d.value("id").toInt();
        r.title = d.value("title").toString();
        if(r.title.isEmpty()) r.title = "dataset #" + QString::number(r.id);
        r.category = d.value("category").toString();
        bool published = d.value("published").toInt() != 0 || d.value("published").toBool();
        r.status = published ? "published" : "draft";
        r.created = d.value("created_at").toString().left(10);
        qint64 sz = (qint64)d.value("original_bytes").toDouble();
        if(sz <= 0) sz = (qint64)d.value("total_size").toDouble();
        r.size = sz;

        r.localRel.clear();
        QString localDir = wsDirPath + "/Server/server_" + QString::number(r.id);
        if(QDir(localDir).exists())
        {
            QDirIterator lit(localDir, QStringList() << "OpenEPT.txt", QDir::Files, QDirIterator::Subdirectories);
            if(lit.hasNext()) r.localRel = QDir(wsDirPath).relativeFilePath(QFileInfo(lit.next()).absolutePath());
        }

        QString body = formatSummary(d.value("summary").toObject(), d.value("metadata").toObject());
        body += "<p style='color:#5b6572;margin:6px 0 0 0'>Size: " + humanSize(r.size);
        if(!r.created.isEmpty()) body += " &middot; " + r.created;
        body += r.localRel.isEmpty() ? "" : " &middot; downloaded locally";
        body += "</p>";
        r.metaText = body;
        rows.append(r);
    }

    populateTable();
}

void DatasetBrowserWnd::populateTable()
{
    localTable->setRowCount(0);
    serverTable->setRowCount(0);

    for(int i = 0; i < rows.size(); i++)
    {
        const dataset_row_t &r = rows[i];
        if(r.server)
        {
            int row = serverTable->rowCount();
            serverTable->insertRow(row);
            QStringList cells; cells << r.title << (r.category.isEmpty() ? "-" : r.category)
                                     << r.status << humanSize(r.size)
                                     << (r.localRel.isEmpty() ? "" : "Yes") << r.created;
            for(int c = 0; c < cells.size(); c++)
            {
                QTableWidgetItem *it = new QTableWidgetItem(cells[c]);
                if(c == 0) it->setData(Qt::UserRole, i);
                serverTable->setItem(row, c, it);
            }
        }
        else
        {
            int row = localTable->rowCount();
            localTable->insertRow(row);
            QStringList cells; cells << r.title << (r.category.isEmpty() ? "-" : r.category) << r.created;
            for(int c = 0; c < cells.size(); c++)
            {
                QTableWidgetItem *it = new QTableWidgetItem(cells[c]);
                if(c == 0) it->setData(Qt::UserRole, i);
                localTable->setItem(row, c, it);
            }
        }
    }
    localTable->resizeColumnsToContents();
    serverTable->resizeColumnsToContents();
    localTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    serverTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    applyFilter();
}

void DatasetBrowserWnd::applyFilter()
{
    QString q = searchEdit->text().trimmed().toLower();
    QTableWidget *ts[2] = { localTable, serverTable };
    for(QTableWidget *t : ts)
        for(int row = 0; row < t->rowCount(); row++)
        {
            QTableWidgetItem *it = t->item(row, 0);
            int idx = it ? it->data(Qt::UserRole).toInt() : -1;
            bool match = (idx < 0) || q.isEmpty()
                         || rows[idx].title.toLower().contains(q)
                         || rows[idx].category.toLower().contains(q);
            t->setRowHidden(row, !match);
        }
}

void DatasetBrowserWnd::onSearch(const QString &)
{
    applyFilter();
}

int DatasetBrowserWnd::selectedRow() const
{
    QTableWidget *t = qobject_cast<QTableWidget*>(tabs->currentWidget());
    if(t == nullptr) return -1;
    QList<QTableWidgetItem*> sel = t->selectedItems();
    if(sel.isEmpty()) return -1;
    QTableWidgetItem *first = t->item(sel.first()->row(), 0);
    return first ? first->data(Qt::UserRole).toInt() : -1;
}

void DatasetBrowserWnd::onSelectionChanged()
{
    int row = selectedRow();
    if(row < 0 || row >= rows.size()) { details->clear(); deleteBtn->setEnabled(false); return; }
    const dataset_row_t &r = rows[row];
    details->setHtml(r.metaText);

    bool canDelete = !r.localRel.isEmpty() && r.localRel.startsWith("Server/");
    deleteBtn->setEnabled(canDelete);
    openBtn->setText((r.server && r.localRel.isEmpty()) ? "Download && open" : "Open");
}

QString DatasetBrowserWnd::formatSummary(const QJsonObject &summary, const QJsonObject &metadata)
{
    QJsonObject head = summary.value("headline").toObject();
    QJsonObject gen = metadata.value("general").toObject();

    auto pick = [&](const QString &key){
        QString v = head.value(key).toString();
        return v.isEmpty() ? gen.value(key).toString() : v;
    };

    QString title = pick("title");
    QString author = pick("author");
    QString org = pick("organization");
    QString desc = pick("description");
    QString type = pick("acquisition_type");
    QString dtype = pick("data_type");
    QString license = pick("license");

    QStringList tags;
    QJsonArray ta = head.contains("tags") ? head.value("tags").toArray() : gen.value("tags").toArray();
    for(const QJsonValue &t : ta) tags << t.toString();

    QString html;
    html += "<div style='font-size:15px;font-weight:bold;color:#1f2a37'>" + title.toHtmlEscaped() + "</div>";
    QStringList by;
    if(!author.isEmpty()) by << author;
    if(!org.isEmpty()) by << org;
    if(!by.isEmpty()) html += "<div style='color:#5b6572;margin-top:2px'>" + by.join(" &middot; ").toHtmlEscaped() + "</div>";
    if(!desc.isEmpty()) html += "<div style='margin-top:6px'>" + desc.toHtmlEscaped() + "</div>";

    QStringList facts;
    QString typeLine = type;
    if(!dtype.isEmpty()) typeLine += (type.isEmpty() ? "" : " / ") + dtype;
    if(!typeLine.isEmpty()) facts << ("<b>Type:</b> " + typeLine.toHtmlEscaped());
    if(!license.isEmpty()) facts << ("<b>License:</b> " + license.toHtmlEscaped());
    if(!tags.isEmpty()) facts << ("<b>Tags:</b> " + tags.join(", ").toHtmlEscaped());
    if(!facts.isEmpty()) html += "<div style='margin-top:6px;color:#1f2a37'>" + facts.join("<br>") + "</div>";

    return html;
}

void DatasetBrowserWnd::onOpen()
{
    int row = selectedRow();
    if(row < 0 || row >= rows.size()) return;
    if(nam == nullptr) return;
    if(dlReply != nullptr || unzipProc != nullptr) { QMessageBox::information(this, "Download", "A download is already running."); return; }

    const dataset_row_t &r = rows[row];
    if(!r.localRel.isEmpty()) { finishOpen(r.localRel); return; }
    if(!r.server) { finishOpen(r.title); return; }

    startDownload(r);
}

void DatasetBrowserWnd::startDownload(const dataset_row_t &r)
{
    dlId = r.id;
    dlTitle = r.title;
    dlKnownTotal = r.size;
    dlZipPath = QDir::tempPath() + QString("/openept_dataset_%1.zip").arg(r.id);
    if(QFile::exists(dlZipPath)) QFile::remove(dlZipPath);

    dlFile = new QFile(dlZipPath);
    if(!dlFile->open(QIODevice::WriteOnly))
    {
        delete dlFile; dlFile = nullptr;
        QMessageBox::critical(this, "Download", "Cannot create a temporary file.");
        return;
    }

    QNetworkRequest req(QUrl(QString(DATASET_BASE_URL) + QString("/api/datasets/%1/download").arg(r.id)));
    if(!token.isEmpty()) req.setRawHeader("Authorization", "Bearer " + token.toUtf8());
    req.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
    req.setAttribute(QNetworkRequest::FollowRedirectsAttribute, true);
    req.setRawHeader("Expect", "");

    dlClock->restart();
    dlLastMs = 0;
    setBusy(true, "Downloading " + dlTitle + "...");

    dlReply = nam->get(req);
    connect(dlReply, &QNetworkReply::readyRead, this, &DatasetBrowserWnd::onDownloadReadyRead);
    connect(dlReply, &QNetworkReply::downloadProgress, this, &DatasetBrowserWnd::onDownloadProgress);
    connect(dlReply, &QNetworkReply::finished, this, &DatasetBrowserWnd::onDownloadFinished);
}

void DatasetBrowserWnd::onDownloadReadyRead()
{
    if(dlReply && dlFile) dlFile->write(dlReply->readAll());
}

void DatasetBrowserWnd::onDownloadProgress(qint64 received, qint64 total)
{
    if(total <= 0) total = dlKnownTotal;
    qint64 now = dlClock->elapsed();
    if(now - dlLastMs < 150 && total > 0 && received < total) return;
    dlLastMs = now;
    double mb = received / (1024.0 * 1024.0);
    double speed = now > 0 ? mb / (now / 1000.0) : 0.0;
    if(total > 0)
    {
        progress->setRange(0, 100);
        progress->setValue((int)(received * 100 / total));
        statusLabel->setText(QString("Downloading %1: %2 / %3 MB (%4%) — %5 MB/s")
                             .arg(dlTitle).arg(mb, 0, 'f', 1).arg(total / (1024.0 * 1024.0), 0, 'f', 1)
                             .arg(received * 100 / total).arg(speed, 0, 'f', 1));
    }
    else
    {
        progress->setRange(0, 0);
        statusLabel->setText(QString("Downloading %1: %2 MB — %3 MB/s").arg(dlTitle).arg(mb, 0, 'f', 1).arg(speed, 0, 'f', 1));
    }
}

void DatasetBrowserWnd::onDownloadFinished()
{
    QNetworkReply *reply = dlReply;
    dlReply = nullptr;
    if(reply == nullptr) return;

    int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    bool aborted = (reply->error() == QNetworkReply::OperationCanceledError);
    QString err = reply->errorString();
    if(dlFile) { dlFile->write(reply->readAll()); dlFile->close(); delete dlFile; dlFile = nullptr; }
    reply->deleteLater();

    if(aborted) { QFile::remove(dlZipPath); setBusy(false, "Download canceled."); return; }
    if(status < 200 || status >= 300)
    {
        QFile::remove(dlZipPath);
        setBusy(false, "Download failed.");
        QMessageBox::critical(this, "Download failed", "HTTP " + QString::number(status) + ": " + err);
        return;
    }

    dlTarget = wsDirPath + "/Server/server_" + QString::number(dlId);
    QDir().mkpath(dlTarget);

    setBusy(true, "Extracting " + dlTitle + "...");
    progress->setRange(0, 0);

    unzipProc = new QProcess(this);
    connect(unzipProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this](int code, QProcess::ExitStatus){ onUnzipFinished(code); });
#ifdef Q_OS_WIN
    unzipProc->start("powershell", QStringList() << "-NoProfile" << "-Command"
                     << QString("Expand-Archive -Path '%1' -DestinationPath '%2' -Force").arg(dlZipPath, dlTarget));
#else
    unzipProc->start("unzip", QStringList() << "-o" << "-q" << dlZipPath << "-d" << dlTarget);
#endif
}

void DatasetBrowserWnd::onUnzipFinished(int exitCode)
{
    QProcess *proc = unzipProc;
    unzipProc = nullptr;
    QString procErr = proc ? QString(proc->readAllStandardError()) : QString();
    if(proc) proc->deleteLater();

    QFile::remove(dlZipPath);

    if(exitCode != 0)
    {
        setBusy(false, "Extract failed.");
        QMessageBox::critical(this, "Extract failed", "Unable to extract the archive.\n" + procErr);
        return;
    }

    QString found;
    QDirIterator it(dlTarget, QStringList() << "OpenEPT.txt", QDir::Files, QDirIterator::Subdirectories);
    if(it.hasNext()) found = QFileInfo(it.next()).absolutePath();
    if(found.isEmpty())
    {
        setBusy(false, "No profile in archive.");
        QMessageBox::critical(this, "Extract failed", "The archive has no OpenEPT.txt profile.");
        return;
    }

    setBusy(false, "Downloaded: " + dlTitle);
    QString rel = QDir(wsDirPath).relativeFilePath(found);
    emit sigProfilesChanged();
    onRefresh();
    finishOpen(rel);
}

void DatasetBrowserWnd::finishOpen(const QString &relPath)
{
    emit sigOpenProfile(relPath);
}

void DatasetBrowserWnd::onDeleteLocal()
{
    int row = selectedRow();
    if(row < 0 || row >= rows.size()) return;
    const dataset_row_t &r = rows[row];
    if(r.localRel.isEmpty() || !r.localRel.startsWith("Server/")) return;

    QString serverDir = wsDirPath + "/Server/server_" + QString::number(r.id);
    if(QMessageBox::question(this, "Delete local",
        "Delete the local copy of \"" + r.title + "\" from the workspace?\n\n" + serverDir,
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;

    QDir(serverDir).removeRecursively();
    emit sigProfilesChanged();
    onRefresh();
}

void DatasetBrowserWnd::onCancel()
{
    if(dlReply) dlReply->abort();
    if(unzipProc) unzipProc->kill();
}

void DatasetBrowserWnd::setBusy(bool busy, const QString &text)
{
    cancelBtn->setEnabled(busy);
    openBtn->setEnabled(!busy);
    statusLabel->setText(text);
    if(!busy) { progress->setRange(0, 100); progress->setValue(0); }
}
