#pragma once

#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QFile>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QUrl>

#include <atomic>
#include <functional>
#include <memory>

class QNetworkReply;

// Downloads one image to a file, resuming a partial download, hashing the
// bytes as they arrive, and only keeping the file once its checksum matches.
class Downloader : public QObject {
    Q_OBJECT

public:
    explicit Downloader(QObject *parent = nullptr);
    ~Downloader() override;

    // checksum is SHA-256 or SHA-512 in hex (told apart by length), or empty
    // when the distribution publishes none.
    void start(const QUrl &url, const QString &target, const QString &checksum, qint64 expectedSize);
    void cancel();
    bool running() const { return m_running; }

    static QCryptographicHash::Algorithm algorithmFor(const QString &checksum);
    // Hashes a whole file; returns an empty string when cancelled or unreadable.
    static QString hashFile(const QString &path, QCryptographicHash::Algorithm algorithm,
                            const std::atomic<bool> &cancelled, const std::function<void(qint64)> &progress = {});

signals:
    void progress(qint64 received, qint64 total, qint64 bytesPerSecond);
    void checking(qint64 done, qint64 total);
    // error is empty on success, and "cancelled" is reported as cancelled.
    void finished(const QString &path, const QString &error, bool cancelled);

private:
    void checkExisting();
    void resumeFrom(qint64 offset, std::shared_ptr<QCryptographicHash> hash);
    void request();
    void readAvailable();
    void requestFinished();
    void finish(const QString &path, const QString &error, bool cancelled = false);

    QNetworkAccessManager m_network;
    QPointer<QNetworkReply> m_reply;
    QFile m_file;
    std::shared_ptr<QCryptographicHash> m_hash;
    std::shared_ptr<std::atomic<bool>> m_cancelled;
    QUrl m_url;
    QString m_target;
    QString m_checksum;
    qint64 m_expected = 0;
    qint64 m_offset = 0;
    qint64 m_received = 0;
    qint64 m_total = 0;
    bool m_running = false;
    bool m_restarted = false;
    QElapsedTimer m_clock;
    qint64 m_windowStartBytes = 0;
    qint64 m_windowStartMs = 0;
    qint64 m_speed = 0;
    qint64 m_lastEmit = -1000;
};
