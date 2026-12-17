#ifndef DATASETBROWSERWND_H
#define DATASETBROWSERWND_H

#include <QDialog>
#include <QString>
#include <QVector>
#include <QByteArray>
#include <QJsonObject>

class QTableWidget;
class QTabWidget;
class QLineEdit;
class QCheckBox;
class QTextEdit;
class QProgressBar;
class QLabel;
class QPushButton;
class QNetworkAccessManager;
class QNetworkReply;
class QFile;
class QProcess;
class QElapsedTimer;

typedef struct
{
    bool        server;
    int         id;
    qint64      size;
    QString     title;
    QString     category;
    QString     status;
    QString     created;
    QString     localRel;
    QString     metaText;
}dataset_row_t;

class DatasetBrowserWnd : public QDialog
{
    Q_OBJECT

public:
    explicit            DatasetBrowserWnd(const QString &wsDirPath, QWidget *parent = nullptr);
    ~DatasetBrowserWnd();

signals:
    void                sigOpenProfile(QString relPath);
    void                sigProfilesChanged();

private slots:
    void                onRefresh();
    void                onSearch(const QString &text);
    void                onSelectionChanged();
    void                onOpen();
    void                onDeleteLocal();
    void                onCancel();

    void                onServerListFinished();
    void                onDownloadReadyRead();
    void                onDownloadProgress(qint64 received, qint64 total);
    void                onDownloadFinished();
    void                onUnzipFinished(int exitCode);

private:
    QString             wsDirPath;
    QString             token;

    QTabWidget         *tabs;
    QTableWidget       *localTable;
    QTableWidget       *serverTable;
    QLineEdit          *searchEdit;
    QLineEdit          *tokenEdit;
    QCheckBox          *serverCheck;
    QTextEdit          *details;
    QProgressBar       *progress;
    QLabel             *statusLabel;
    QPushButton        *openBtn;
    QPushButton        *deleteBtn;
    QPushButton        *cancelBtn;

    QVector<dataset_row_t> rows;

    QNetworkAccessManager *nam;
    QNetworkReply      *dlReply;
    QFile              *dlFile;
    QProcess           *unzipProc;
    QElapsedTimer      *dlClock;
    qint64              dlKnownTotal;
    qint64              dlLastMs;
    QString             dlZipPath;
    QString             dlTarget;
    int                 dlId;
    QString             dlTitle;

    void                addLocalRows();
    void                fetchServerRows();
    void                populateTable();
    void                applyFilter();
    void                setBusy(bool busy, const QString &text);
    int                 selectedRow() const;
    void                startDownload(const dataset_row_t &r);
    void                finishOpen(const QString &relPath);
    static QString      humanSize(qint64 bytes);
    static QString      analysisTypeOf(const QString &openEptPath);
    static QString      formatSummary(const QJsonObject &summary, const QJsonObject &metadata);
};

#endif // DATASETBROWSERWND_H
