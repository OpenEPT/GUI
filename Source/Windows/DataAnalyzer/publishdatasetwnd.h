#ifndef PUBLISHDATASETWND_H
#define PUBLISHDATASETWND_H

#include <QDialog>
#include <QString>
#include <QStringList>
#include <QList>
#include <QMap>
#include <QByteArray>
#include <QJsonObject>

class QComboBox;
class QTabWidget;
class QWidget;
class QPushButton;
class QLabel;
class QProgressBar;
class QCheckBox;
class QPlainTextEdit;
class QFile;
class QNetworkAccessManager;
class QNetworkReply;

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
    QWidget    *widget;
}publish_field_t;

class PublishDatasetWnd : public QDialog
{
    Q_OBJECT

public:
    explicit            PublishDatasetWnd(const QString &measurementDir, QWidget *parent = nullptr);

private slots:
    void                onComputeStatistics();
    void                onGenerateJson();
    void                onZipMeasurement();
    void                onUploadToServer();
    void                onUploadInitFinished();
    void                onUploadRelayFinished();
    void                onUploadFinalizeFinished();
    void                onUploadCancel();
    void                onPresetSelected(int index);
    void                onPresetSave();
    void                onPresetDelete();
    void                onAcquisitionTypeChanged();
    void                recomputeDuration();

private:
    QString             measurementDir;
    QString             acquisitionType;
    QMap<QString, QString> summary;

    QTabWidget         *tabs;
    QComboBox          *presetCombo;
    QPushButton        *uploadButton;
    QCheckBox          *publishCheck;
    QComboBox          *compressCombo;
    QLabel             *statusLabel;
    QProgressBar       *statusProgress;
    QPushButton        *cancelButton;
    QPlainTextEdit     *logEdit;
    bool                cancelRequested;
    bool                dirty;
    QString             lastZipPath;

    QNetworkAccessManager *netMgr;
    QNetworkReply      *currentReply;
    QFile              *upFile;
    QByteArray          upData;
    bool                upBuffered;
    bool                upPublished;
    qint64              upSize;
    QString             upToken;
    QString             upId;
    QString             upFileId;
    QString             upFileName;

    void                setStatus(const QString &text, int percent = -2);
    void                logLine(const QString &text);
    void                uploadCleanup(bool success, const QString &message);
    QString             replyError(QNetworkReply *reply, int status, const QByteArray &raw);
    QList<publish_field_t> fields;
    QMap<QString, int>  groupTabIndex;

    void                buildFields();
    void                buildUi();
    void                autofill();
    bool                loadExistingJson();
    void                connectDirtyTracking();
    void                markDirty();
    void                updateGroupVisibility();
    bool                groupApplies(const QString &group) const;
    long long           countSamples();
    QStringList         sampleFiles() const;

    publish_field_t*    field(const QString &group, const QString &key);
    void                setFieldValue(const QString &group, const QString &key, const QString &value);
    QString             fieldText(const QString &group, const QString &key) const;

    QString             copyImageToFigures(const QString &src);
    QJsonObject         collectMetadata(bool *ok, QStringList *missingRequired);
    QJsonObject         buildFilesManifest(qint64 *totalSize, bool computeHashes);
    QString             fileRole(const QString &relPath) const;

    QString             presetsPath() const;
    void                loadPresetList();
    void                applyPreset(const QString &name);

    static QString      summaryValue(const QMap<QString, QString> &map, const QString &key);
};

#endif // PUBLISHDATASETWND_H
