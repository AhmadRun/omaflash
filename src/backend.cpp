#include "backend.h"

#include <QDir>
#include <QEventLoopLocker>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QStandardPaths>

#include <unistd.h>

#include "portalfilepicker.h"

namespace {

QString sizeText(qint64 bytes) {
    return bytes > 0 ? QLocale().formattedDataSize(bytes, 1, QLocale::DataSizeSIFormat) : QString();
}

QString fileNameOf(const QString &url) {
    return QUrl(url).fileName();
}

} // namespace

Backend::Backend(QObject *parent, const QByteArray &catalog, const QString &downloadFolder, Fetcher *fetcher,
                 DriveMonitor *drives, FilePicker *picker)
    : QObject(parent),
      m_downloadFolder(downloadFolder.isEmpty()
                           ? QStandardPaths::writableLocation(QStandardPaths::DownloadLocation) + "/omaflash"
                           : downloadFolder),
      m_fetcher(fetcher ? fetcher : new NetworkFetcher(this)),
      m_resolver(m_fetcher),
      m_driveMonitor(drives ? drives : new DriveMonitor(true, this)),
      m_picker(picker ? picker : new PortalFilePicker(this)) {
    m_catalog = QJsonDocument::fromJson(catalog.isEmpty() ? builtinCatalog() : catalog).object().value("distros").toArray();
    for (const QJsonValue &value : std::as_const(m_catalog)) {
        const QJsonObject distro = value.toObject();
        QStringList editions;
        for (const QJsonValue &edition : distro.value("editions").toArray())
            editions << edition.toObject().value("name").toString();
        m_distros << QVariantMap{{"id", distro.value("id").toString()},
                                 {"name", distro.value("name").toString()},
                                 {"description", distro.value("description").toString()},
                                 {"homepage", distro.value("homepage").toString()},
                                 {"color", distro.value("color").toString()},
                                 {"featured", distro.value("featured").toBool()},
                                 {"editions", editions}};
    }

    connect(m_driveMonitor, &DriveMonitor::drivesChanged, this, &Backend::followDrives);
    followDrives();
    connect(m_picker, &FilePicker::openSelected, this, [this](const QUrl &url) { useFile(url.toLocalFile()); });
    connect(m_picker, &FilePicker::failed, this, [this](const QString &error) { fail(error); });

    connect(&m_downloader, &Downloader::checking, this, [this](qint64 done, qint64 total) {
        setState("preparing");
        setProgress(total > 0 ? double(done) / total : -1, tr("Checking %1 of %2").arg(sizeText(done), sizeText(total)));
    });
    connect(&m_downloader, &Downloader::progress, this, [this](qint64 received, qint64 total, qint64 speed) {
        setState("downloading");
        const QString amount = total > 0 ? tr("%1 of %2").arg(sizeText(received), sizeText(total)) : sizeText(received);
        setProgress(total > 0 ? double(received) / total : -1,
                    speed > 0 ? tr("%1 · %2/s").arg(amount, sizeText(speed)) : amount);
    });
    connect(&m_downloader, &Downloader::finished, this, [this](const QString &path, const QString &error, bool cancelled) {
        scanDownloads();
        if (cancelled)
            return setState("cancelled", tr("Cancelled. The partial download is kept, so the next try picks up where it stopped."));
        if (!error.isEmpty())
            return fail(error);
        m_image.insert("path", path);
        m_image.insert("downloaded", true);
        emit imageChanged();
        write(path);
    });

    connect(&m_writer, &Writer::progress, this, [this](int phase, qint64 done, qint64 total) {
        setState(phase == Writer::Checking ? "checking" : "writing");
        setProgress(total > 0 ? double(done) / total : -1, tr("%1 of %2").arg(sizeText(done), sizeText(total)));
    });
    connect(&m_writer, &Writer::finished, this, [this](const QString &error, bool cancelled) {
        if (cancelled)
            return setState("cancelled", tr("Cancelled. The drive is only partly written; write it again or restore it before use."));
        if (!error.isEmpty())
            return fail(error);
        setState("done", tr("The drive is ready. Eject it and boot from it."));
    });

    QDir().mkpath(m_downloadFolder);
    m_folderWatcher.addPath(m_downloadFolder);
    connect(&m_folderWatcher, &QFileSystemWatcher::directoryChanged, this, &Backend::scanDownloads);
    scanDownloads();
}

Backend::~Backend() {
    m_downloader.cancel();
    m_writer.cancel();
}

QByteArray Backend::builtinCatalog() {
    QFile file(":/catalog.json");
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QJsonObject Backend::resolverFor(const QString &distroId, int edition) const {
    for (const QJsonValue &value : m_catalog) {
        const QJsonObject distro = value.toObject();
        if (distro.value("id").toString() == distroId)
            return distro.value("editions").toArray().at(edition).toObject().value("resolver").toObject();
    }
    return {};
}

bool Backend::busy() const {
    static const QStringList working = {"downloading", "preparing", "unmounting", "authorizing",
                                        "writing",     "checking",  "restoring"};
    return working.contains(m_state);
}

void Backend::followDrives() {
    // Keep the chosen drive while it is plugged in; with one drive and no
    // choice yet, that one is the obvious target.
    const QList<UsbDrive> &list = m_driveMonitor->list();
    if (!m_driveMonitor->find(m_selectedDrive))
        m_selectedDrive = list.size() == 1 ? list.first().id : QString();
    emit drivesChanged();
}

void Backend::setSelectedDrive(const QString &id) {
    if (id == m_selectedDrive || busy())
        return;
    m_selectedDrive = id;
    emit drivesChanged();
}

void Backend::setState(const QString &state, const QString &message) {
    if (state == m_state && message == m_message)
        return;
    const bool wasBusy = busy();
    m_state = state;
    m_message = message;
    if (busy() && !wasBusy)
        m_keepRunning = std::make_unique<QEventLoopLocker>();
    else if (!busy())
        m_keepRunning.reset();
    emit stateChanged();
}

void Backend::setProgress(double progress, const QString &text) {
    m_progress = progress;
    m_progressText = text;
    emit progressChanged();
}

void Backend::fail(const QString &error) {
    setState("failed", error);
}

void Backend::selectEdition(const QString &distroId, int edition) {
    if (busy())
        return;
    m_distroId = distroId;
    m_edition = edition;
    resolveCurrent();
}

void Backend::resolveCurrent() {
    QVariantMap distro;
    for (const QVariant &value : std::as_const(m_distros))
        if (value.toMap().value("id").toString() == m_distroId)
            distro = value.toMap();
    const QStringList editions = distro.value("editions").toStringList();
    if (distro.isEmpty() || m_edition < 0 || m_edition >= editions.size())
        return;

    m_image = {{"kind", "catalog"},
               {"distro", m_distroId},
               {"distroName", distro.value("name")},
               {"edition", editions.at(m_edition)},
               {"color", distro.value("color")}};
    m_resolving = true;
    m_resolveError.clear();
    emit imageChanged();

    const int generation = ++m_generation;
    m_resolver.resolve(resolverFor(m_distroId, m_edition), [this, generation](const ResolvedImage &image, const QString &error) {
        if (generation != m_generation)
            return; // The user has picked something else since.
        m_resolving = false;
        if (!error.isEmpty()) {
            m_resolveError = error;
            emit imageChanged();
            return;
        }
        const QString name = fileNameOf(image.url);
        const QString path = m_downloadFolder + "/" + name;
        m_image.insert("version", image.version);
        m_image.insert("url", image.url);
        m_image.insert("checksum", image.checksum);
        m_image.insert("size", image.size);
        m_image.insert("sizeText", sizeText(image.size));
        m_image.insert("fileName", name);
        m_image.insert("path", path);
        m_image.insert("downloaded", QFileInfo::exists(path));
        emit imageChanged();
    });
}

void Backend::refresh() {
    if (auto *network = qobject_cast<NetworkFetcher *>(m_fetcher))
        network->clearCache();
    if (m_image.value("kind").toString() == "catalog")
        resolveCurrent();
}

void Backend::chooseLocalImage() {
    if (!busy())
        m_picker->openImage();
}

void Backend::useFile(const QString &path) {
    if (busy() || path.isEmpty())
        return;
    const QFileInfo info(path);
    if (!info.isFile())
        return fail(tr("%1 isn't a file.").arg(path));
    ++m_generation; // Ignore a catalog lookup still on its way.
    m_resolving = false;
    m_resolveError.clear();
    m_image = {{"kind", "file"},
               {"distroName", info.fileName()},
               {"edition", tr("Local image")},
               {"fileName", info.fileName()},
               {"path", info.absoluteFilePath()},
               {"size", info.size()},
               {"sizeText", sizeText(info.size())},
               {"downloaded", true}};
    emit imageChanged();
    if (m_state == "failed")
        setState("idle");
}

void Backend::scanDownloads() {
    QVariantList list;
    const QDir folder(m_downloadFolder);
    for (const QFileInfo &info : folder.entryInfoList({"*.iso", "*.img", "*.raw", "*.xz"}, QDir::Files, QDir::Time))
        list << QVariantMap{{"name", info.fileName()},
                            {"path", info.absoluteFilePath()},
                            {"sizeText", sizeText(info.size())}};
    if (list != m_downloads) {
        m_downloads = list;
        emit downloadsChanged();
    }
    if (m_image.value("kind").toString() == "catalog" && m_image.contains("path")) {
        const bool downloaded = QFileInfo::exists(m_image.value("path").toString());
        if (downloaded != m_image.value("downloaded").toBool()) {
            m_image.insert("downloaded", downloaded);
            emit imageChanged();
        }
    }
}

void Backend::deleteDownload(const QString &path) {
    if (busy() || QFileInfo(path).absolutePath() != QFileInfo(m_downloadFolder).absoluteFilePath())
        return;
    QFile::remove(path);
    scanDownloads();
}

void Backend::start() {
    if (busy() || m_resolving || m_image.isEmpty())
        return;
    if (!m_driveMonitor->find(m_selectedDrive))
        return fail(tr("Plug in a USB drive and choose it first."));
    m_writingDrive = m_selectedDrive;
    setProgress(-1, {});
    if (m_image.value("kind").toString() == "file")
        return write(m_image.value("path").toString());
    if (m_image.value("url").toString().isEmpty())
        return fail(tr("This edition has no download yet. Try refreshing."));
    setState("preparing");
    m_downloader.start(QUrl(m_image.value("url").toString()), m_image.value("path").toString(),
                       m_image.value("checksum").toString(), m_image.value("size").toLongLong());
}

void Backend::write(const QString &path) {
    setState("unmounting");
    setProgress(-1, {});
    m_driveMonitor->unmountAll(m_writingDrive, [this, path](const QString &error) {
        if (m_state != "unmounting")
            return; // Cancelled meanwhile.
        if (!error.isEmpty())
            return fail(error);
        setState("authorizing");
        m_driveMonitor->openForWriting(m_writingDrive, [this, path](int fd, const QString &error) {
            if (m_state != "authorizing") {
                if (fd >= 0)
                    ::close(fd);
                return;
            }
            if (!error.isEmpty())
                return fail(error);
            setState("writing");
            m_writer.start(path, fd);
        });
    });
}

void Backend::cancel() {
    if (m_state == "downloading" || m_state == "preparing")
        m_downloader.cancel();
    else if (m_state == "writing" || m_state == "checking")
        m_writer.cancel();
    else if (m_state == "unmounting" || m_state == "authorizing")
        setState("cancelled", tr("Cancelled before anything was written."));
}

void Backend::restoreDrive() {
    if (busy())
        return;
    if (!m_driveMonitor->find(m_selectedDrive))
        return fail(tr("Plug in a USB drive and choose it first."));
    m_writingDrive = m_selectedDrive;
    setState("restoring");
    setProgress(-1, {});
    m_driveMonitor->restore(m_writingDrive, [this](const QString &error) {
        if (!error.isEmpty())
            return fail(error);
        setState("restored", tr("The drive is empty again, with one partition for files."));
    });
}

void Backend::ejectDrive() {
    if (busy() || m_writingDrive.isEmpty())
        return;
    m_driveMonitor->powerOff(m_writingDrive, [this](const QString &error) {
        if (!error.isEmpty())
            return fail(error);
        setState("ejected", tr("You can unplug the drive now."));
    });
}

void Backend::dismiss() {
    if (!busy())
        setState("idle");
}
