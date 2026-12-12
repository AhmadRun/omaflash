#include "writer.h"

#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QEventLoopLocker>
#include <QFile>
#include <QLocale>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <linux/fs.h>
#include <lzma.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {

constexpr qint64 chunk = 4 * 1024 * 1024;
const QString cancelledError = "cancelled";

QString systemError() {
    return QString::fromLocal8Bit(std::strerror(errno));
}

bool writeAll(int fd, const char *data, qint64 size) {
    while (size > 0) {
        const ssize_t written = ::write(fd, data, size);
        if (written < 0) {
            if (errno == EINTR)
                continue;
            return false;
        }
        data += written;
        size -= written;
    }
    return true;
}

// How much the target holds: a block device's size, or no limit for a file.
qint64 capacity(int fd) {
    struct stat info {};
    if (fstat(fd, &info) == 0 && S_ISBLK(info.st_mode)) {
        quint64 bytes = 0;
        if (ioctl(fd, BLKGETSIZE64, &bytes) == 0)
            return static_cast<qint64>(bytes);
    }
    return -1;
}

} // namespace

Writer::Writer(QObject *parent) : QObject(parent) {}

Writer::~Writer() {
    cancel();
    if (m_thread)
        m_thread->wait();
}

QString Writer::writeAndCheck(const QString &source, int fd, const std::atomic<bool> &cancelled, const Progress &progress) {
    QFile file(source);
    if (!file.open(QIODevice::ReadOnly))
        return tr("Couldn't read the image: %1").arg(file.errorString());
    const qint64 sourceSize = file.size();
    const bool compressed = source.endsWith(".xz", Qt::CaseInsensitive);
    const qint64 room = capacity(fd);
    if (!compressed && room >= 0 && sourceSize > room)
        return tr("The image (%1) is bigger than the drive (%2).")
            .arg(QLocale().formattedDataSize(sourceSize, 1, QLocale::DataSizeSIFormat),
                 QLocale().formattedDataSize(room, 1, QLocale::DataSizeSIFormat));

    lzma_stream stream = LZMA_STREAM_INIT;
    if (compressed && lzma_stream_decoder(&stream, UINT64_MAX, LZMA_CONCATENATED) != LZMA_OK)
        return tr("Couldn't start decompressing the image.");
    struct LzmaEnd {
        lzma_stream *stream;
        bool active;
        ~LzmaEnd() { if (active) lzma_end(stream); }
    } lzmaEnd{&stream, compressed};

    QCryptographicHash written(QCryptographicHash::Sha256);
    QByteArray input(chunk, Qt::Uninitialized);
    QByteArray output(chunk, Qt::Uninitialized);
    qint64 consumed = 0;
    qint64 total = 0;
    QElapsedTimer clock;
    clock.start();
    qint64 lastReport = -1000;

    auto emitData = [&](const char *data, qint64 size) -> QString {
        if (room >= 0 && total + size > room)
            return tr("The image is bigger than the drive.");
        if (!writeAll(fd, data, size))
            return tr("Writing to the drive failed: %1").arg(systemError());
        written.addData(QByteArrayView(data, size));
        total += size;
        return {};
    };

    bool done = false;
    while (!done) {
        if (cancelled)
            return cancelledError;
        const qint64 read = file.read(input.data(), input.size());
        if (read < 0)
            return tr("Couldn't read the image: %1").arg(file.errorString());
        consumed += read;
        if (!compressed) {
            done = read == 0;
            if (const QString error = emitData(input.constData(), read); !error.isEmpty())
                return error;
        } else {
            stream.next_in = reinterpret_cast<const uint8_t *>(input.constData());
            stream.avail_in = static_cast<size_t>(read);
            const lzma_action action = read == 0 ? LZMA_FINISH : LZMA_RUN;
            for (;;) {
                stream.next_out = reinterpret_cast<uint8_t *>(output.data());
                stream.avail_out = static_cast<size_t>(output.size());
                const lzma_ret result = lzma_code(&stream, action);
                const qint64 produced = output.size() - static_cast<qint64>(stream.avail_out);
                if (produced > 0)
                    if (const QString error = emitData(output.constData(), produced); !error.isEmpty())
                        return error;
                if (result == LZMA_STREAM_END) {
                    done = true;
                    break;
                }
                if (result == LZMA_BUF_ERROR && read == 0)
                    return tr("The compressed image ends too early.");
                if (result != LZMA_OK)
                    return tr("The compressed image is damaged.");
                if (stream.avail_in == 0 && stream.avail_out != 0)
                    break;
            }
        }
        if (progress && clock.elapsed() - lastReport >= 200) {
            lastReport = clock.elapsed();
            progress(Writing, consumed, sourceSize);
        }
    }
    if (progress)
        progress(Writing, sourceSize, sourceSize);

    // Nothing counts as written until the drive says so.
    if (fdatasync(fd) != 0 && errno != EINVAL)
        return tr("Writing to the drive failed: %1").arg(systemError());

    // Read it back past the page cache, which would otherwise answer with
    // what was just written instead of what the drive holds.
    posix_fadvise(fd, 0, 0, POSIX_FADV_DONTNEED);
    QCryptographicHash readBack(QCryptographicHash::Sha256);
    qint64 checked = 0;
    while (checked < total) {
        if (cancelled)
            return cancelledError;
        const qint64 want = qMin(chunk, total - checked);
        const ssize_t got = pread(fd, input.data(), want, checked);
        if (got < 0 && errno == EINTR)
            continue;
        if (got <= 0)
            return tr("Couldn't read the drive back: %1").arg(got < 0 ? systemError() : tr("it ended early"));
        readBack.addData(QByteArrayView(input.constData(), got));
        checked += got;
        if (progress && clock.elapsed() - lastReport >= 200) {
            lastReport = clock.elapsed();
            progress(Checking, checked, total);
        }
    }
    if (progress)
        progress(Checking, total, total);
    if (readBack.result() != written.result())
        return tr("The drive doesn't hold what was written to it. It may be failing; try another one.");
    return {};
}

void Writer::start(const QString &source, int fd) {
    if (m_thread) {
        ::close(fd);
        return;
    }
    m_cancelled = std::make_shared<std::atomic<bool>>(false);
    auto cancelled = m_cancelled;
    // The app keeps running, windowless if need be, until the drive is
    // finished: a half-written stick is worse than none.
    auto locker = std::make_shared<QEventLoopLocker>();
    m_thread = QThread::create([this, source, fd, cancelled, locker] {
        const QString error = writeAndCheck(source, fd, *cancelled, [this](int phase, qint64 done, qint64 total) {
            QMetaObject::invokeMethod(this, [this, phase, done, total] { emit progress(phase, done, total); },
                                      Qt::QueuedConnection);
        });
        ::close(fd);
        QMetaObject::invokeMethod(this, [this, error] {
            m_thread->wait();
            m_thread->deleteLater();
            m_thread = nullptr;
            const bool wasCancelled = error == cancelledError;
            emit finished(wasCancelled ? QString() : error, wasCancelled);
        }, Qt::QueuedConnection);
    });
    m_thread->start();
}

void Writer::cancel() {
    if (m_cancelled)
        *m_cancelled = true;
}
