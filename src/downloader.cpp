#include "downloader.h"

#include <QDir>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QNetworkReply>
#include <QStorageInfo>
#include <QtConcurrent>

namespace {

constexpr qint64 chunk = 4 * 1024 * 1024;

} // namespace

Downloader::Downloader(QObject *parent) : QObject(parent) {
    m_network.setRedirectPolicy(QNetworkRequest::NoLessSafeRedirectPolicy);
}

Downloader::~Downloader() {
    if (m_cancelled)
        *m_cancelled = true;
    if (m_reply)
        m_reply->abort();
}

QCryptographicHash::Algorithm Downloader::algorithmFor(const QString &checksum) {
    return checksum.size() == 128 ? QCryptographicHash::Sha512 : QCryptographicHash::Sha256;
}

QString Downloader::hashFile(const QString &path, QCryptographicHash::Algorithm algorithm,
                             const std::atomic<bool> &cancelled, const std::function<void(qint64)> &progress) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash hash(algorithm);
    QByteArray buffer(chunk, Qt::Uninitialized);
    qint64 done = 0;
    while (!cancelled) {
        const qint64 read = file.read(buffer.data(), buffer.size());
        if (read < 0)
            return {};
        if (read == 0)
            return QString::fromLatin1(hash.result().toHex());
        hash.addData(QByteArrayView(buffer.constData(), read));
        done += read;
        if (progress)
            progress(done);
    }
    return {};
}

void Downloader::start(const QUrl &url, const QString &target, const QString &checksum, qint64 expectedSize) {
    cancel();
    m_url = url;
    m_target = target;
    m_checksum = checksum.toLower();
    m_expected = expectedSize;
    m_running = true;
    m_restarted = false;
    m_cancelled = std::make_shared<std::atomic<bool>>(false);
    QDir().mkpath(QFileInfo(target).absolutePath());
    checkExisting();
}

void Downloader::cancel() {
    if (!m_running)
        return;
    if (m_cancelled)
        *m_cancelled = true;
    if (m_reply)
        m_reply->abort(); // requestFinished reports the cancel.
}

void Downloader::checkExisting() {
    const QString part = m_target + ".part";
    const bool complete = QFileInfo::exists(m_target);
    const QString path = complete ? m_target : part;
    const qint64 size = QFileInfo(path).size();
    if (!complete && size == 0)
        return resumeFrom(0, std::make_shared<QCryptographicHash>(algorithmFor(m_checksum)));

    // Hash what is already on disk, off the GUI thread: a finished image is
    // checked before it is used again, and a partial one primes the hash the
    // rest of the download adds to.
    auto cancelled = m_cancelled;
    const auto algorithm = algorithmFor(m_checksum);
    auto *watcher = new QFutureWatcher<std::shared_ptr<QCryptographicHash>>(this);
    connect(watcher, &QFutureWatcher<std::shared_ptr<QCryptographicHash>>::finished, this,
            [this, watcher, complete, path, size, cancelled] {
                watcher->deleteLater();
                if (*cancelled)
                    return finish({}, {}, true);
                const auto hash = watcher->result();
                if (!hash) {
                    QFile::remove(path);
                    return resumeFrom(0, std::make_shared<QCryptographicHash>(algorithmFor(m_checksum)));
                }
                if (complete) {
                    if (m_checksum.isEmpty() || QString::fromLatin1(hash->result().toHex()) == m_checksum)
                        return finish(m_target, {});
                    QFile::remove(m_target); // Damaged or replaced upstream: fetch it again.
                    return resumeFrom(0, std::make_shared<QCryptographicHash>(algorithmFor(m_checksum)));
                }
                resumeFrom(size, hash);
            });
    watcher->setFuture(QtConcurrent::run([this, path, algorithm, size, cancelled]() -> std::shared_ptr<QCryptographicHash> {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            return {};
        auto hash = std::make_shared<QCryptographicHash>(algorithm);
        QByteArray buffer(chunk, Qt::Uninitialized);
        qint64 done = 0;
        while (!*cancelled) {
            const qint64 read = file.read(buffer.data(), buffer.size());
            if (read <= 0)
                return read < 0 ? nullptr : hash;
            hash->addData(QByteArrayView(buffer.constData(), read));
            done += read;
            QMetaObject::invokeMethod(this, [this, done, size] { emit checking(done, size); }, Qt::QueuedConnection);
        }
        return {};
    }));
}

void Downloader::resumeFrom(qint64 offset, std::shared_ptr<QCryptographicHash> hash) {
    m_offset = offset;
    m_hash = std::move(hash);
    const QString dir = QFileInfo(m_target).absolutePath();
    const qint64 needed = m_expected - offset;
    if (m_expected > 0 && QStorageInfo(dir).bytesAvailable() < needed)
        return finish({}, tr("Not enough free space in %1: the download needs %2.")
                              .arg(dir, QLocale().formattedDataSize(needed, 1, QLocale::DataSizeSIFormat)));
    m_file.setFileName(m_target + ".part");
    if (!m_file.open(offset > 0 ? QIODevice::Append : QIODevice::WriteOnly | QIODevice::Truncate))
        return finish({}, tr("Couldn't save the download: %1").arg(m_file.errorString()));
    request();
}

void Downloader::request() {
    QNetworkRequest request(m_url);
    request.setHeader(QNetworkRequest::UserAgentHeader, "omaflash/0.1 (+https://omarchy.org)");
    // Give up when nothing arrives for a minute, not when a big file is slow.
    request.setTransferTimeout(60000);
    if (m_offset > 0)
        request.setRawHeader("Range", "bytes=" + QByteArray::number(m_offset) + "-");
    m_received = m_offset;
    m_total = m_expected;
    m_clock.start();
    m_windowStartBytes = m_received;
    m_windowStartMs = 0;
    m_speed = 0;
    m_reply = m_network.get(request);
    connect(m_reply, &QNetworkReply::metaDataChanged, this, [this] {
        const int status = m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const qint64 length = m_reply->header(QNetworkRequest::ContentLengthHeader).toLongLong();
        if (status == 200 && m_offset > 0) {
            // The server ignored the range and sends the whole file again.
            m_file.resize(0);
            m_file.seek(0);
            m_hash->reset();
            m_offset = m_received = 0;
        }
        if (status == 200 || status == 206)
            m_total = m_offset + length;
    });
    connect(m_reply, &QNetworkReply::readyRead, this, &Downloader::readAvailable);
    connect(m_reply, &QNetworkReply::finished, this, &Downloader::requestFinished);
}

void Downloader::readAvailable() {
    const int status = m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status != 200 && status != 206)
        return;
    const QByteArray data = m_reply->readAll();
    if (m_file.write(data) != data.size()) {
        m_reply->abort();
        return;
    }
    m_hash->addData(data);
    m_received += data.size();

    const qint64 now = m_clock.elapsed();
    if (now - m_windowStartMs >= 1000) {
        m_speed = (m_received - m_windowStartBytes) * 1000 / qMax<qint64>(1, now - m_windowStartMs);
        m_windowStartBytes = m_received;
        m_windowStartMs = now;
    }
    if (now - m_lastEmit >= 200) {
        m_lastEmit = now;
        emit progress(m_received, m_total, m_speed);
    }
}

void Downloader::requestFinished() {
    QNetworkReply *reply = m_reply;
    reply->deleteLater();
    if (reply->error() == QNetworkReply::NoError)
        readAvailable();
    const bool diskFull = m_file.error() != QFileDevice::NoError;
    m_file.close();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();

    if (*m_cancelled)
        return finish({}, {}, true); // The .part stays, so the next try resumes.
    if (diskFull)
        return finish({}, tr("Couldn't save the download: %1").arg(m_file.errorString()));
    if (status == 416 && m_offset > 0 && !m_restarted) {
        // The partial file is already whole (or the server's copy changed):
        // start over once.
        m_restarted = true;
        QFile::remove(m_target + ".part");
        return resumeFrom(0, std::make_shared<QCryptographicHash>(algorithmFor(m_checksum)));
    }
    if (reply->error() != QNetworkReply::NoError)
        return finish({}, tr("The download failed: %1").arg(reply->errorString()));
    if (status != 200 && status != 206)
        return finish({}, tr("The download failed: the server answered %1.").arg(status));

    emit progress(m_received, m_received, m_speed);
    const QString actual = QString::fromLatin1(m_hash->result().toHex());
    if (!m_checksum.isEmpty() && actual != m_checksum) {
        QFile::remove(m_target + ".part");
        return finish({}, tr("The downloaded image is damaged: its checksum doesn't match the one the "
                             "distribution published. It was deleted; try again."));
    }
    QFile::remove(m_target);
    if (!QFile::rename(m_target + ".part", m_target))
        return finish({}, tr("Couldn't save the download as %1.").arg(m_target));
    finish(m_target, {});
}

void Downloader::finish(const QString &path, const QString &error, bool cancelled) {
    m_running = false;
    emit finished(path, error, cancelled);
}
