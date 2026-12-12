#pragma once

#include <QDBusMessage>
#include <QMap>
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

// UDisks2's objects as plain data: object path → interface → properties,
// with object paths as strings and mount points as a string list.
using UDisksObjects = QMap<QString, QMap<QString, QVariantMap>>;

// A USB drive the app may write to.
struct UsbDrive {
    QString id;           // the UDisks2 drive object
    QString block;        // the whole-disk block device object
    QString device;       // /dev/sdX
    QString name;         // vendor and model, for people
    qint64 size = 0;
    QStringList mounted;  // block objects with a mounted filesystem
    QStringList unlocked; // encrypted block objects that are open
};

// Lists USB drives through UDisks2 and follows them being plugged in and out
// by its D-Bus signals. Also does the work on a drive: unmounting it, opening
// it for writing (UDisks2 asks polkit, so no root helper is needed),
// formatting it back to an empty stick, and powering it off.
class DriveMonitor : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList drives READ drives NOTIFY drivesChanged)
    Q_PROPERTY(QString error READ error NOTIFY drivesChanged)

public:
    explicit DriveMonitor(bool connectToSystemBus = true, QObject *parent = nullptr);

    QVariantList drives() const;
    QString error() const { return m_error; }
    const QList<UsbDrive> &list() const { return m_drives; }
    const UsbDrive *find(const QString &id) const;

    // Which drives are safe to offer: on USB or removable, with media, and
    // holding nothing the running system uses (/, /boot, /home, swap…),
    // directly, through a partition, or through an encrypted volume.
    static QList<UsbDrive> usableDrives(const UDisksObjects &objects);

    using Done = std::function<void(const QString &error)>;
    using Opened = std::function<void(int fd, const QString &error)>;
    void unmountAll(const QString &id, Done done);
    void openForWriting(const QString &id, Opened done);
    void restore(const QString &id, Done done);
    void powerOff(const QString &id, Done done);

    // Tests hand in objects directly.
    void setObjects(const UDisksObjects &objects);

signals:
    void drivesChanged();

private slots:
    void somethingChanged(const QDBusMessage &message);

private:
    void refresh();
    void unmountNext(QStringList blocks, QStringList locks, Done done);

    QList<UsbDrive> m_drives;
    QString m_error;
    QTimer m_settle;
};
