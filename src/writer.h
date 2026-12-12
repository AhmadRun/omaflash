#pragma once

#include <QObject>
#include <QThread>

#include <atomic>
#include <functional>
#include <memory>

// Writes an image to a drive on a worker thread, then reads the drive back
// and compares, so a stick that silently drops writes is caught. Images
// compressed with xz are decompressed on the way.
class Writer : public QObject {
    Q_OBJECT

public:
    enum Phase { Writing = 0, Checking = 1 };
    Q_ENUM(Phase)

    explicit Writer(QObject *parent = nullptr);
    ~Writer() override;

    // Takes ownership of fd and closes it when done.
    void start(const QString &source, int fd);
    void cancel();
    bool running() const { return m_thread != nullptr; }

    // The work itself, public so tests can run it on a plain file. done and
    // total count the source's bytes while writing and the written bytes
    // while checking. Returns an error, "cancelled", or an empty string.
    using Progress = std::function<void(int phase, qint64 done, qint64 total)>;
    static QString writeAndCheck(const QString &source, int fd, const std::atomic<bool> &cancelled,
                                 const Progress &progress);

signals:
    void progress(int phase, qint64 done, qint64 total);
    void finished(const QString &error, bool cancelled);

private:
    QThread *m_thread = nullptr;
    std::shared_ptr<std::atomic<bool>> m_cancelled;
};
