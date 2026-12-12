#pragma once

#include <QFileSystemWatcher>
#include <QJsonArray>
#include <QObject>
#include <QVariantList>
#include <QVariantMap>

#include <memory>

#include "downloader.h"
#include "drives.h"
#include "resolver.h"
#include "writer.h"

class FilePicker;
class QEventLoopLocker;

// The app's state and actions: the distribution catalog, the image picked
// (from the catalog, a past download, or a local file), the USB drives, and
// the download → write → check pipeline.
class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList distros READ distros CONSTANT)
    Q_PROPERTY(QVariantList drives READ drives NOTIFY drivesChanged)
    Q_PROPERTY(QString driveError READ driveError NOTIFY drivesChanged)
    Q_PROPERTY(QString selectedDrive READ selectedDrive WRITE setSelectedDrive NOTIFY drivesChanged)
    Q_PROPERTY(QVariantMap image READ image NOTIFY imageChanged)
    Q_PROPERTY(bool resolving READ resolving NOTIFY imageChanged)
    Q_PROPERTY(QString resolveError READ resolveError NOTIFY imageChanged)
    Q_PROPERTY(QVariantList downloads READ downloads NOTIFY downloadsChanged)
    Q_PROPERTY(QString downloadFolder READ downloadFolder CONSTANT)
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QString progressText READ progressText NOTIFY progressChanged)
    Q_PROPERTY(QString message READ message NOTIFY stateChanged)

public:
    // Tests pass their own catalog, download folder, fetcher, drive monitor
    // and file picker; the app passes nothing and gets the real ones.
    explicit Backend(QObject *parent = nullptr, const QByteArray &catalog = {}, const QString &downloadFolder = {},
                     Fetcher *fetcher = nullptr, DriveMonitor *drives = nullptr, FilePicker *picker = nullptr);
    ~Backend() override;

    QVariantList distros() const { return m_distros; }
    QVariantList drives() const { return m_driveMonitor->drives(); }
    QString driveError() const { return m_driveMonitor->error(); }
    QString selectedDrive() const { return m_selectedDrive; }
    void setSelectedDrive(const QString &id);
    QVariantMap image() const { return m_image; }
    bool resolving() const { return m_resolving; }
    QString resolveError() const { return m_resolveError; }
    QVariantList downloads() const { return m_downloads; }
    QString downloadFolder() const { return m_downloadFolder; }
    QString state() const { return m_state; }
    bool busy() const;
    double progress() const { return m_progress; }
    QString progressText() const { return m_progressText; }
    QString message() const { return m_message; }

    // The catalog's resolver for one edition, for the command line.
    QJsonObject resolverFor(const QString &distroId, int edition) const;
    static QByteArray builtinCatalog();

    Q_INVOKABLE void selectEdition(const QString &distroId, int edition);
    Q_INVOKABLE void chooseLocalImage();
    Q_INVOKABLE void useFile(const QString &path);
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void start();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void restoreDrive();
    Q_INVOKABLE void ejectDrive();
    Q_INVOKABLE void deleteDownload(const QString &path);
    // Back to choosing, once a run has finished or failed.
    Q_INVOKABLE void dismiss();

signals:
    void drivesChanged();
    void imageChanged();
    void downloadsChanged();
    void stateChanged();
    void progressChanged();

private:
    void followDrives();
    void setState(const QString &state, const QString &message = {});
    void setProgress(double progress, const QString &text);
    void write(const QString &path);
    void fail(const QString &error);
    void scanDownloads();
    void resolveCurrent();
    QString targetPath() const;

    QJsonArray m_catalog;
    QVariantList m_distros;
    QString m_downloadFolder;
    Fetcher *m_fetcher;
    Resolver m_resolver;
    DriveMonitor *m_driveMonitor;
    FilePicker *m_picker;
    Downloader m_downloader;
    Writer m_writer;
    QFileSystemWatcher m_folderWatcher;

    QString m_selectedDrive;
    QString m_writingDrive;
    QString m_distroId;
    int m_edition = -1;
    int m_generation = 0;
    QVariantMap m_image;
    bool m_resolving = false;
    QString m_resolveError;
    QVariantList m_downloads;
    QString m_state = "idle";
    QString m_message;
    double m_progress = 0;
    QString m_progressText;
    std::unique_ptr<QEventLoopLocker> m_keepRunning;
};
