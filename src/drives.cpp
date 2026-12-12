#include "drives.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusUnixFileDescriptor>
#include <QLocale>
#include <QSet>
#include <QStandardPaths>

#include <fcntl.h>
#include <unistd.h>

namespace {

const QString service = "org.freedesktop.UDisks2";
const QString root = "/org/freedesktop/UDisks2";
const QString blockInterface = "org.freedesktop.UDisks2.Block";
const QString driveInterface = "org.freedesktop.UDisks2.Drive";
const QString filesystemInterface = "org.freedesktop.UDisks2.Filesystem";
const QString partitionInterface = "org.freedesktop.UDisks2.Partition";
const QString encryptedInterface = "org.freedesktop.UDisks2.Encrypted";
const QString swapInterface = "org.freedesktop.UDisks2.Swapspace";

// Opening a drive waits for the user to answer polkit's password prompt.
constexpr int interactiveTimeout = 10 * 60 * 1000;

QString bytesToString(QByteArray bytes) {
    while (bytes.endsWith('\0'))
        bytes.chop(1);
    return QString::fromUtf8(bytes);
}

// D-Bus values as the plain types usableDrives() reads.
QVariant plain(const QVariant &value) {
    if (value.metaType() == QMetaType::fromType<QDBusObjectPath>())
        return value.value<QDBusObjectPath>().path();
    if (value.metaType() == QMetaType::fromType<QByteArray>())
        return bytesToString(value.toByteArray());
    if (value.metaType() == QMetaType::fromType<QDBusArgument>()) {
        const QDBusArgument argument = value.value<QDBusArgument>();
        if (argument.currentSignature() != "aay")
            return {};
        QStringList list;
        argument.beginArray();
        while (!argument.atEnd()) {
            QByteArray bytes;
            argument >> bytes;
            list << bytesToString(bytes);
        }
        argument.endArray();
        return list;
    }
    return value;
}

UDisksObjects readObjects(const QDBusMessage &reply) {
    UDisksObjects objects;
    if (reply.arguments().isEmpty())
        return objects;
    const QDBusArgument argument = reply.arguments().constFirst().value<QDBusArgument>();
    argument.beginMap();
    while (!argument.atEnd()) {
        QDBusObjectPath path;
        QMap<QString, QVariantMap> interfaces;
        argument.beginMapEntry();
        argument >> path >> interfaces;
        argument.endMapEntry();
        for (auto &properties : interfaces)
            for (auto it = properties.begin(); it != properties.end(); ++it)
                *it = plain(*it);
        objects.insert(path.path(), interfaces);
    }
    argument.endMap();
    return objects;
}

QDBusMessage call(const QString &path, const QString &interface, const QString &method, const QVariantList &args) {
    QDBusMessage message = QDBusMessage::createMethodCall(service, path, interface, method);
    message.setArguments(args);
    message.setInteractiveAuthorizationAllowed(true);
    return message;
}

// Runs a D-Bus call and hands back its reply, or the error UDisks2 gave.
void send(const QDBusMessage &message, QObject *context, std::function<void(const QDBusMessage &, const QString &)> done,
          int timeout = interactiveTimeout) {
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(message, timeout), context);
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, context, [watcher, done] {
        watcher->deleteLater();
        const QDBusMessage reply = watcher->reply();
        done(reply, reply.type() == QDBusMessage::ErrorMessage ? reply.errorMessage() : QString());
    });
}

} // namespace

DriveMonitor::DriveMonitor(bool connectToSystemBus, QObject *parent) : QObject(parent) {
    // Plugging in a stick sends a burst of signals; read the objects once
    // the burst is over.
    m_settle.setSingleShot(true);
    m_settle.setInterval(250);
    connect(&m_settle, &QTimer::timeout, this, &DriveMonitor::refresh);
    if (!connectToSystemBus)
        return;

    QDBusConnection bus = QDBusConnection::systemBus();
    const QString objectManager = "org.freedesktop.DBus.ObjectManager";
    bus.connect(service, root, objectManager, "InterfacesAdded", this, SLOT(somethingChanged(QDBusMessage)));
    bus.connect(service, root, objectManager, "InterfacesRemoved", this, SLOT(somethingChanged(QDBusMessage)));
    // Mounts and media changes arrive as property changes on any object.
    bus.connect(service, QString(), "org.freedesktop.DBus.Properties", "PropertiesChanged", this,
                SLOT(somethingChanged(QDBusMessage)));
    refresh();
}

void DriveMonitor::somethingChanged(const QDBusMessage &) {
    m_settle.start();
}

void DriveMonitor::refresh() {
    send(call(root, "org.freedesktop.DBus.ObjectManager", "GetManagedObjects", {}), this,
         [this](const QDBusMessage &reply, const QString &error) {
             if (!error.isEmpty()) {
                 m_error = tr("Can't see USB drives: UDisks2 isn't answering (%1).").arg(error);
                 m_drives.clear();
                 emit drivesChanged();
                 return;
             }
             m_error.clear();
             setObjects(readObjects(reply));
         },
         10000);
}

void DriveMonitor::setObjects(const UDisksObjects &objects) {
    m_drives = usableDrives(objects);
    emit drivesChanged();
}

QList<UsbDrive> DriveMonitor::usableDrives(const UDisksObjects &objects) {
    // The drive a block lives on, following an open encrypted volume back to
    // the partition it decrypts.
    auto driveOf = [&objects](QString block) -> QString {
        for (int hop = 0; hop < 4 && !block.isEmpty() && block != "/"; ++hop) {
            const QVariantMap properties = objects.value(block).value(blockInterface);
            const QString drive = properties.value("Drive").toString();
            if (!drive.isEmpty() && drive != "/")
                return drive;
            block = properties.value("CryptoBackingDevice").toString();
        }
        return {};
    };

    static const QStringList systemMounts = {"/", "/boot", "/boot/efi", "/efi", "/home", "/usr", "/var", "/nix", "/gnu"};
    QSet<QString> systemDrives;
    bool untraced = false;
    for (auto it = objects.cbegin(); it != objects.cend(); ++it) {
        const bool swap = it->value(swapInterface).value("Active").toBool();
        bool system = swap;
        for (const QString &mount : it->value(filesystemInterface).value("MountPoints").toStringList())
            system = system || systemMounts.contains(mount);
        if (!system)
            continue;
        if (const QString drive = driveOf(it.key()); !drive.isEmpty())
            systemDrives.insert(drive);
        else
            untraced = true; // On LVM, RAID or similar, which UDisks2 doesn't link to a drive.
    }
    if (untraced) {
        // Then any drive carrying such a volume might be the system's.
        static const QStringList pooled = {"LVM2_member", "linux_raid_member", "zfs_member"};
        for (auto it = objects.cbegin(); it != objects.cend(); ++it)
            if (pooled.contains(it->value(blockInterface).value("IdType").toString()))
                systemDrives.insert(driveOf(it.key()));
    }

    QList<UsbDrive> drives;
    for (auto it = objects.cbegin(); it != objects.cend(); ++it) {
        if (!it->contains(driveInterface))
            continue;
        const QVariantMap drive = it->value(driveInterface);
        const bool usb = drive.value("ConnectionBus").toString() == "usb";
        const bool removable = drive.value("Removable").toBool() || drive.value("MediaRemovable").toBool();
        const qint64 size = drive.value("Size").toLongLong();
        if ((!usb && !removable) || size <= 0 || drive.value("Optical").toBool() || systemDrives.contains(it.key()))
            continue;

        UsbDrive usable;
        usable.id = it.key();
        usable.size = size;
        usable.name = (drive.value("Vendor").toString().trimmed() + " " + drive.value("Model").toString().trimmed()).trimmed();
        for (auto b = objects.cbegin(); b != objects.cend(); ++b) {
            if (!b->contains(blockInterface) || driveOf(b.key()) != usable.id)
                continue;
            const QVariantMap block = b->value(blockInterface);
            if (block.value("Drive").toString() == usable.id && !b->contains(partitionInterface)) {
                usable.block = b.key();
                usable.device = block.value("PreferredDevice").toString();
                if (usable.device.isEmpty())
                    usable.device = block.value("Device").toString();
            }
            if (!b->value(filesystemInterface).value("MountPoints").toStringList().isEmpty())
                usable.mounted << b.key();
            const QString cleartext = b->value(encryptedInterface).value("CleartextDevice").toString();
            if (!cleartext.isEmpty() && cleartext != "/")
                usable.unlocked << b.key();
        }
        if (usable.block.isEmpty())
            continue;
        if (usable.name.isEmpty())
            usable.name = usable.device;
        drives << usable;
    }
    std::sort(drives.begin(), drives.end(), [](const UsbDrive &a, const UsbDrive &b) { return a.device < b.device; });
    return drives;
}

QVariantList DriveMonitor::drives() const {
    QVariantList list;
    for (const UsbDrive &drive : m_drives)
        list << QVariantMap{{"id", drive.id},
                            {"name", drive.name},
                            {"device", drive.device},
                            {"size", drive.size},
                            {"sizeText", QLocale().formattedDataSize(drive.size, 1, QLocale::DataSizeSIFormat)}};
    return list;
}

const UsbDrive *DriveMonitor::find(const QString &id) const {
    for (const UsbDrive &drive : m_drives)
        if (drive.id == id)
            return &drive;
    return nullptr;
}

void DriveMonitor::unmountAll(const QString &id, Done done) {
    // Read the objects fresh: what is mounted may have changed a moment ago.
    send(call(root, "org.freedesktop.DBus.ObjectManager", "GetManagedObjects", {}), this,
         [this, id, done](const QDBusMessage &reply, const QString &error) {
             if (!error.isEmpty())
                 return done(error);
             setObjects(readObjects(reply));
             const UsbDrive *drive = find(id);
             if (!drive)
                 return done(tr("The drive was unplugged."));
             unmountNext(drive->mounted, drive->unlocked, done);
         },
         10000);
}

void DriveMonitor::unmountNext(QStringList blocks, QStringList locks, Done done) {
    if (!blocks.isEmpty()) {
        const QString block = blocks.takeFirst();
        return send(call(block, filesystemInterface, "Unmount", {QVariantMap()}), this,
                    [this, blocks, locks, done](const QDBusMessage &, const QString &error) {
                        if (!error.isEmpty())
                            return done(tr("Couldn't unmount the drive: %1").arg(error));
                        unmountNext(blocks, locks, done);
                    });
    }
    if (!locks.isEmpty()) {
        const QString block = locks.takeFirst();
        return send(call(block, encryptedInterface, "Lock", {QVariantMap()}), this,
                    [this, locks, done](const QDBusMessage &, const QString &error) {
                        if (!error.isEmpty())
                            return done(tr("Couldn't close the encrypted volume: %1").arg(error));
                        unmountNext({}, locks, done);
                    });
    }
    done({});
}

void DriveMonitor::openForWriting(const QString &id, Opened done) {
    const UsbDrive *drive = find(id);
    if (!drive)
        return done(-1, tr("The drive was unplugged."));
    send(call(drive->block, blockInterface, "OpenDevice", {QString("rw"), QVariantMap()}), this,
         [done](const QDBusMessage &reply, const QString &error) {
             if (!error.isEmpty())
                 return done(-1, tr("Couldn't open the drive: %1").arg(error));
             const auto descriptor = reply.arguments().value(0).value<QDBusUnixFileDescriptor>();
             // The descriptor object closes its copy, so keep one of our own.
             const int fd = descriptor.isValid() ? fcntl(descriptor.fileDescriptor(), F_DUPFD_CLOEXEC, 0) : -1;
             if (fd < 0)
                 return done(-1, tr("Couldn't open the drive: UDisks2 gave no file to write to."));
             done(fd, {});
         });
}

void DriveMonitor::restore(const QString &id, Done done) {
    unmountAll(id, [this, id, done](const QString &error) {
        if (!error.isEmpty())
            return done(error);
        const UsbDrive *drive = find(id);
        if (!drive)
            return done(tr("The drive was unplugged."));
        const QString block = drive->block;
        // One partition across the whole stick, readable everywhere: exFAT
        // when its tools are installed, FAT32 otherwise.
        const bool exfat = !QStandardPaths::findExecutable("mkfs.exfat").isEmpty();
        send(call(block, blockInterface, "Format", {QString("dos"), QVariantMap()}), this,
             [this, block, exfat, done](const QDBusMessage &, const QString &error) {
                 if (!error.isEmpty())
                     return done(tr("Couldn't erase the drive: %1").arg(error));
                 send(call(block, "org.freedesktop.UDisks2.PartitionTable", "CreatePartitionAndFormat",
                           {QVariant::fromValue<qulonglong>(0), QVariant::fromValue<qulonglong>(0),
                            QString(exfat ? "0x07" : "0x0c"), QString(), QVariantMap(),
                            QString(exfat ? "exfat" : "vfat"), QVariantMap{{"label", QString("USB")}}}),
                      this, [done](const QDBusMessage &, const QString &error) {
                          done(error.isEmpty() ? QString() : tr("Couldn't format the drive: %1").arg(error));
                      });
             });
    });
}

void DriveMonitor::powerOff(const QString &id, Done done) {
    send(call(id, driveInterface, "PowerOff", {QVariantMap()}), this,
         [done](const QDBusMessage &, const QString &error) {
             done(error.isEmpty() ? QString() : tr("Couldn't eject the drive: %1").arg(error));
         });
}
