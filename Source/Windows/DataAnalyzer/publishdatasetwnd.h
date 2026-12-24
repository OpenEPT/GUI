#ifndef PUBLISHDATASETWND_H
#define PUBLISHDATASETWND_H

#include <QDialog>
#include <QString>
#include <QStringList>
#include <QList>
#include <QMap>
#include <QSet>
#include <QVariantList>
#include <QByteArray>
#include <QJsonObject>
#include <QAtomicInt>

class QNetworkAccessManager;
class QNetworkReply;
class QFile;
class QTimer;
class QThread;

class ZipWorker : public QObject
{
    Q_OBJECT
public:
    QString     sevenZip;
    QString     winTool;
    QString     workingDir;
    QString     folder;
    QString     tmpZip;
    QString     zipPath;
    int         compressionLevel;
    int         totalFiles;
    qint64      totalBytes;
    QStringList excludedCycles;
    QAtomicInt  cancel;

public slots:
    void        process();

signals:
    void        progress(int percent, const QString &text);
    void        logLine(const QString &text);
    void        finished(bool ok, const QString &zipPath, const QString &err);
};

typedef struct
{
    QString     group;
    QString     key;
    QString     label;
    QString     type;
    QString     source;
    bool        required;
    QStringList allowed;
    QString     unit;
    QString     value;
}publish_field_t;

class PublishDatasetWnd : public QDialog
{
    Q_OBJECT
    Q_PROPERTY(QString datasetTitle READ measurementName CONSTANT)
    Q_PROPERTY(QString statusText   READ statusText    NOTIFY statusChanged)
    Q_PROPERTY(int     progressValue READ progressValue NOTIFY statusChanged)
    Q_PROPERTY(QString logText      READ logText       NOTIFY logChanged)
    Q_PROPERTY(bool    uploadEnabled READ uploadEnabled NOTIFY uploadEnabledChanged)
    Q_PROPERTY(bool    jsonReady    READ jsonReady       NOTIFY readinessChanged)
    Q_PROPERTY(bool    requiredComplete READ requiredComplete NOTIFY readinessChanged)
    Q_PROPERTY(QVariantList pipeline READ pipeline        NOTIFY pipelineChanged)
    Q_PROPERTY(bool    pipelineActive READ pipelineActive NOTIFY pipelineChanged)
    Q_PROPERTY(bool    publishBusy  READ publishBusy      NOTIFY pipelineChanged)
    Q_PROPERTY(QString acquisitionType READ acquisitionTypeNow NOTIFY fieldsChanged)

public:
    explicit            PublishDatasetWnd(const QString &measurementDir, QWidget *parent = nullptr);

    QString             measurementName() const;
    QString             statusText() const    { return m_status; }
    int                 progressValue() const { return m_progress; }
    QString             logText() const       { return m_log; }
    bool                uploadEnabled() const { return !lastZipPath.isEmpty(); }
    bool                jsonReady() const;
    bool                requiredComplete() const;
    QVariantList        pipeline() const       { return m_pipelineList; }
    bool                pipelineActive() const { return m_pipelineActive; }
    bool                publishBusy() const    { return m_pipeline; }
    QString             acquisitionTypeNow() const { return fieldValueConst("general", "acquisition_type"); }

    Q_INVOKABLE QVariantList fieldList() const;
    Q_INVOKABLE void    setFieldValue(const QString &group, const QString &key, const QString &value);
    Q_INVOKABLE QString fieldValue(const QString &group, const QString &key) const { return fieldValueConst(group, key); }
    Q_INVOKABLE void    computeStatistics();
    Q_INVOKABLE void    generateJson();
    Q_INVOKABLE void    zipMeasurement();
    Q_INVOKABLE void    uploadToServer(const QString &token, bool published);
    Q_INVOKABLE void    publishAll(const QString &token, bool published);
    Q_INVOKABLE void    cancelOp();
    Q_INVOKABLE void    setCompression(int level) { compressionLevel = level; }
    Q_INVOKABLE QString savedToken() const;
    Q_INVOKABLE QString imageUrl(const QString &path) const;
    Q_INVOKABLE void    saveToken(const QString &token);
    Q_INVOKABLE void    clearToken();
    Q_INVOKABLE QStringList cycleList() const { return m_allCycles; }
    Q_INVOKABLE bool    cycleSelected(const QString &name) const { return m_selectedCycles.contains(name); }
    Q_INVOKABLE void    setCycleSelected(const QString &name, bool on);
    Q_INVOKABLE bool    cycleSelectionAvailable() const { return m_cycleSelectionAvailable; }
    Q_INVOKABLE QStringList presetList() const;
    Q_INVOKABLE void    savePreset(const QString &name);
    Q_INVOKABLE void    deletePreset(const QString &name);
    Q_INVOKABLE void    applyPreset(const QString &name);

signals:
    void                statusChanged();
    void                logChanged();
    void                uploadEnabledChanged();
    void                readinessChanged();
    void                pipelineChanged();
    void                fieldsChanged();
    void                message(QString title, QString text, bool error);

private slots:
    void                onUploadInitFinished();
    void                onUploadRelayFinished();
    void                onUploadFinalizeFinished();
    void                onZipProgress(int percent, const QString &text);
    void                onZipLog(const QString &text);
    void                onZipFinished(bool ok, const QString &zipPath, const QString &err);

private:
    QString             measurementDir;
    QMap<QString, QString> summary;

    QList<publish_field_t> fields;
    QStringList         m_allCycles;
    QSet<QString>       m_selectedCycles;
    bool                m_cycleSelectionAvailable;
    int                 compressionLevel;

    bool                cycleFileExcluded(const QString &rel) const;

    QString             m_status;
    int                 m_progress;
    QString             m_log;
    bool                dirty;
    bool                cancelRequested;
    QString             lastZipPath;

    QThread            *zipThread;
    ZipWorker          *zipWorker;
    bool                zipRunning;

    bool                m_pipeline;
    bool                m_pipelineActive;
    QVariantList        m_pipelineList;
    int                 m_stepZip;
    int                 m_stepInit;
    int                 m_stepSend;
    int                 m_stepFinal;
    int                 m_lastSendPct;

    int                 pipeAdd(const QString &title, int progress);
    void                pipeSet(int idx, int progress, const QString &title = QString());
    void                pipelineAbort(const QString &shortMsg);
    bool                doGenerate(bool pipeline);
    void                launchZip(bool pipeline);
    void                startUpload(bool pipeline);

    QNetworkAccessManager *netMgr;
    QNetworkReply      *currentReply;
    QTimer             *upWatchdog;
    qint64              upLastSent;
    qint64              upLastProgressMs;
    QFile              *upFile;
    QByteArray          upData;
    bool                upBuffered;
    bool                upPublished;
    qint64              upSize;
    QString             upToken;
    QString             upId;
    QString             upFileId;
    QString             upFileName;

    void                buildFields();
    void                autofill();
    bool                loadExistingJson();
    void                markDirty();

    void                setValue(const QString &group, const QString &key, const QString &value);
    QString             fieldValueConst(const QString &group, const QString &key) const;
    publish_field_t*    field(const QString &group, const QString &key);
    bool                groupApplies(const QString &group) const;
    void                recomputeDuration();

    QStringList         sampleFiles() const;
    long long           countSamples();

    QString             copyImageToFigures(const QString &src);
    QJsonObject         collectMetadata(bool *ok, QStringList *missingRequired);
    QJsonObject         buildFilesManifest(qint64 *totalSize, bool computeHashes);
    QString             fileRole(const QString &relPath) const;

    void                setStatus(const QString &text, int percent = -2);
    void                logLine(const QString &text);
    void                uploadCleanup(bool success, const QString &message);
    QString             replyError(QNetworkReply *reply, int status, const QByteArray &raw);

    QString             presetsPath() const;

    static QString      summaryValue(const QMap<QString, QString> &map, const QString &key);
};

#endif // PUBLISHDATASETWND_H
