#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>

#include <QTcpServer>
#include <QTcpSocket>

#include <atomic>
#include <fcntl.h>
#include <lzma.h>
#include <unistd.h>

#include "appearance.h"
#include "backend.h"
#include "downloader.h"
#include "drives.h"
#include "filepicker.h"
#include "resolver.h"
#include "theme.h"
#include "translator.h"
#include "writer.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

// The window's item with this objectName. What a Repeater, ListView or Loader
// makes isn't a QObject child of the window, so findChild never finds it; walk
// the items instead. Popups aren't items: find those with findChild.
QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

// A hyprctl that answers with response.json beside it and counts its calls.
QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

// The placeholders in a text, sorted: %1 to %99, and the count (%n, %Ln).
QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

// Every text the sources hand to qsTr() or tr(), and whether a call passes it
// a count. It walks the code a token at a time, so a string never hides a
// comment or the other way round, C++'s adjacent literals join, and QML's
// single quotes count. A text that isn't a literal can't be in a catalog.
QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                // The arguments after the text, to the call's closing parenthesis.
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}


// Serves saved pages instead of the network; a missing page is an error.
class FakeFetcher : public Fetcher {
public:
    QHash<QString, QByteArray> pages;
    qint64 headLength = 123456789;
    QStringList asked;

    void get(const QUrl &url, Callback done) override {
        asked << url.toString();
        FetchResult result;
        result.finalUrl = url;
        if (pages.contains(url.toString()))
            result.body = pages.value(url.toString());
        else
            result.error = "404 " + url.toString();
        QTimer::singleShot(0, this, [result, done] { done(result); });
    }
    void head(const QUrl &url, Callback done) override {
        FetchResult result;
        result.finalUrl = url;
        result.length = headLength;
        QTimer::singleShot(0, this, [result, done] { done(result); });
    }
};

class FakePicker : public FilePicker {
public:
    int asked = 0;
    void openImage() override { ++asked; }
};

QByteArray sha256(const QByteArray &data) {
    return QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex();
}

QByteArray randomBytes(int size) {
    QByteArray data(size, Qt::Uninitialized);
    for (int i = 0; i < size; ++i)
        data[i] = char((i * 7919 + i / 13) & 0xff);
    return data;
}

QByteArray xzCompress(const QByteArray &data) {
    QByteArray out(data.size() + data.size() / 2 + 1024, Qt::Uninitialized);
    size_t position = 0;
    lzma_easy_buffer_encode(1, LZMA_CHECK_CRC64, nullptr, reinterpret_cast<const uint8_t *>(data.constData()),
                            data.size(), reinterpret_cast<uint8_t *>(out.data()), &position, out.size());
    out.resize(position);
    return out;
}

QByteArray readAll(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// A tiny HTTP server for one file that honours Range requests, so the
// downloader's resume can be checked without the network.
class FileServer : public QTcpServer {
public:
    QByteArray body;
    QStringList ranges;
    bool ignoreRanges = false;

    explicit FileServer(const QByteArray &content) : body(content) {
        listen(QHostAddress::LocalHost);
        connect(this, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket *socket = nextPendingConnection()) {
                connect(socket, &QTcpSocket::readyRead, socket, [this, socket] {
                    const QByteArray request = socket->peek(socket->bytesAvailable());
                    if (!request.contains("\r\n\r\n"))
                        return;
                    socket->readAll();
                    qint64 from = 0;
                    for (const QByteArray &line : request.split('\n'))
                        if (line.toLower().startsWith("range: bytes=")) {
                            from = line.mid(13).trimmed().split('-').value(0).toLongLong();
                            ranges << QString::fromLatin1(line.trimmed());
                        }
                    const bool partial = from > 0 && !ignoreRanges;
                    const QByteArray part = partial ? body.mid(from) : body;
                    QByteArray response = partial ? "HTTP/1.1 206 Partial Content\r\n" : "HTTP/1.1 200 OK\r\n";
                    if (partial)
                        response += "Content-Range: bytes " + QByteArray::number(from) + "-"
                                    + QByteArray::number(body.size() - 1) + "/" + QByteArray::number(body.size()) + "\r\n";
                    response += "Content-Length: " + QByteArray::number(part.size()) + "\r\nConnection: close\r\n\r\n" + part;
                    socket->write(response);
                    socket->disconnectFromHost();
                });
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });
    }
    QUrl url() const { return QUrl(QString("http://127.0.0.1:%1/image.iso").arg(serverPort())); }
};

// UDisks2 objects for a laptop: an encrypted internal disk holding /, a USB
// disk holding /home, a card reader with no card, and one plain USB stick.
UDisksObjects laptopObjects() {
    const QString block = "org.freedesktop.UDisks2.Block";
    UDisksObjects o;
    o["/d/ssd"]["org.freedesktop.UDisks2.Drive"] = {{"ConnectionBus", ""}, {"Removable", false}, {"Size", 256000000000LL}};
    o["/b/nvme0n1"][block] = {{"Drive", "/d/ssd"}, {"PreferredDevice", "/dev/nvme0n1"}};
    o["/b/nvme0n1p2"][block] = {{"Drive", "/d/ssd"}};
    o["/b/nvme0n1p2"]["org.freedesktop.UDisks2.Partition"] = {{"Table", "/b/nvme0n1"}};
    o["/b/nvme0n1p2"]["org.freedesktop.UDisks2.Encrypted"] = {{"CleartextDevice", "/b/dm_0"}};
    o["/b/dm_0"][block] = {{"Drive", "/"}, {"CryptoBackingDevice", "/b/nvme0n1p2"}};
    o["/b/dm_0"]["org.freedesktop.UDisks2.Filesystem"] = {{"MountPoints", QStringList{"/"}}};

    o["/d/usbhome"]["org.freedesktop.UDisks2.Drive"] = {{"ConnectionBus", "usb"}, {"Size", 1000000000000LL}};
    o["/b/sdc"][block] = {{"Drive", "/d/usbhome"}, {"PreferredDevice", "/dev/sdc"}};
    o["/b/sdc1"][block] = {{"Drive", "/d/usbhome"}};
    o["/b/sdc1"]["org.freedesktop.UDisks2.Partition"] = {{"Table", "/b/sdc"}};
    o["/b/sdc1"]["org.freedesktop.UDisks2.Filesystem"] = {{"MountPoints", QStringList{"/home"}}};

    o["/d/card"]["org.freedesktop.UDisks2.Drive"] = {{"Removable", true}, {"MediaRemovable", true}, {"Size", 0}};
    o["/b/mmc"][block] = {{"Drive", "/d/card"}, {"PreferredDevice", "/dev/mmcblk0"}};

    o["/d/stick"]["org.freedesktop.UDisks2.Drive"] = {
        {"ConnectionBus", "usb"}, {"Size", 32000000000LL}, {"Vendor", "SanDisk"}, {"Model", "Ultra "}};
    o["/b/sdb"][block] = {{"Drive", "/d/stick"}, {"PreferredDevice", "/dev/sdb"}};
    o["/b/sdb1"][block] = {{"Drive", "/d/stick"}};
    o["/b/sdb1"]["org.freedesktop.UDisks2.Partition"] = {{"Table", "/b/sdb"}};
    o["/b/sdb1"]["org.freedesktop.UDisks2.Filesystem"] = {{"MountPoints", QStringList{"/run/media/me/STICK"}}};
    return o;
}

} // namespace

class OmaflashTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    void versionsCompareAsNumbers() {
        QVERIFY(Resolver::compareVersions("22.10", "22.9") > 0);
        QVERIFY(Resolver::compareVersions("2026.12.01", "2026.08.15") > 0);
        QVERIFY(Resolver::compareVersions("26.04.1", "26.04") > 0);
        QCOMPARE(Resolver::compareVersions("45", "45"), 0);
        QCOMPARE(Resolver::versionsIn(R"("24.04/" "26.10/" "26.04/" "26.04/")", R"re("(\d\d\.\d\d)/")re"),
                 QStringList({"26.10", "26.04", "24.04"}));
    }

    void checksumListsInBothFormats() {
        const QString sha = QString(64, 'a');
        const auto entries = Resolver::parseChecksums(sha + "  one.iso\n" + sha.toUpper() + " *dir/two.iso\n"
                                                      + "SHA256 (three.iso) = " + QString(64, 'b') + "\n# comment\n");
        QCOMPARE(entries.size(), 3);
        QCOMPARE(entries[1].first, QString("two.iso"));
        QCOMPARE(entries[1].second, sha);
        QCOMPARE(entries[2].first, QString("three.iso"));
        QCOMPARE(Resolver::firstHash("x " + QString(128, 'c') + " y"), QString(128, 'c'));
    }

    void builtInCatalogIsWellFormed() {
        const QJsonArray distros = QJsonDocument::fromJson(Backend::builtinCatalog()).object().value("distros").toArray();
        QVERIFY(distros.size() >= 15);
        QSet<QString> ids;
        static const QStringList types = {"fedora", "arch", "json", "direct", "listing"};
        for (const QJsonValue &value : distros) {
            const QJsonObject distro = value.toObject();
            const QString id = distro.value("id").toString();
            QVERIFY2(!ids.contains(id), qPrintable("duplicate " + id));
            ids << id;
            QVERIFY(QColor(distro.value("color").toString()).isValid());
            QVERIFY(!distro.value("editions").toArray().isEmpty());
            for (const QJsonValue &edition : distro.value("editions").toArray()) {
                const QJsonObject resolver = edition.toObject().value("resolver").toObject();
                QVERIFY2(types.contains(resolver.value("type").toString()), qPrintable(id));
                for (const char *key : {"dir", "file", "version"})
                    if (resolver.contains(key))
                        QVERIFY2(QRegularExpression(resolver.value(key).toString()).isValid(), qPrintable(id + " " + key));
            }
        }
    }

    void listingFallsBackToTheNextDirectory() {
        // The newest directory exists before its images do.
        FakeFetcher fetcher;
        fetcher.pages["https://r/"] = R"(<a href="24.04/">x</a> <a href="26.04/">x</a> <a href="26.10/">x</a>)";
        fetcher.pages["https://r/26.04/SHA256SUMS"] = QString(QString(64, 'a') + " *ubuntu-26.04-desktop-amd64.iso\n"
                                                              + QString(64, 'b') + " ubuntu-26.04-live-server-amd64.iso\n").toUtf8();
        Resolver resolver(&fetcher);
        ResolvedImage image;
        QString error = "pending";
        resolver.resolve(QJsonObject{{"type", "listing"}, {"index", "https://r/"}, {"dir", R"re("(\d\d\.\d\d)/")re"},
                                     {"checksums", "SHA256SUMS"}, {"file", R"(ubuntu-([0-9.]+)-desktop-amd64\.iso)"}},
                         [&](const ResolvedImage &i, const QString &e) { image = i; error = e; });
        QTRY_COMPARE(error, QString());
        QCOMPARE(image.version, QString("26.04"));
        QCOMPARE(image.url, QString("https://r/26.04/ubuntu-26.04-desktop-amd64.iso"));
        QCOMPARE(image.checksum, QString(64, 'a'));
        QCOMPARE(image.size, fetcher.headLength);
        QVERIFY(fetcher.asked.contains("https://r/26.10/SHA256SUMS"));
    }

    void listingReadsPerFileChecksums() {
        FakeFetcher fetcher;
        fetcher.pages["https://c/"] = R"(<a href="cachyos-desktop-linux-260809.iso">a</a> <a href="cachyos-desktop-linux-261123.iso">b</a>)";
        fetcher.pages["https://c/cachyos-desktop-linux-261123.iso.sha256"] = QString(QString(64, 'f') + "  cachyos-desktop-linux-261123.iso\n").toUtf8();
        Resolver resolver(&fetcher);
        ResolvedImage image;
        QString error = "pending";
        resolver.resolve(QJsonObject{{"type", "listing"}, {"index", "https://c/"}, {"checksums", "{file}.sha256"},
                                     {"file", R"(cachyos-desktop-linux-([0-9]{6})\.iso)"}},
                         [&](const ResolvedImage &i, const QString &e) { image = i; error = e; });
        QTRY_COMPARE(error, QString());
        QCOMPARE(image.version, QString("261123"));
        QCOMPARE(image.checksum, QString(64, 'f'));
    }

    void fedoraTakesTheNewestStableRelease() {
        FakeFetcher fetcher;
        auto entry = [](const QString &version, const QString &link) {
            return QJsonObject{{"version", version}, {"arch", "x86_64"}, {"variant", "Workstation"}, {"subvariant", "Workstation"},
                               {"link", link}, {"sha256", QString(64, '1')}, {"size", "2000"}};
        };
        fetcher.pages["https://fedoraproject.org/releases.json"] = QJsonDocument(QJsonArray{
            entry("44", "https://f/44.iso"), entry("46 Beta", "https://f/46.iso"), entry("45", "https://f/45.iso"),
            entry("45", "https://f/45.raw.xz")}).toJson();
        Resolver resolver(&fetcher);
        ResolvedImage image;
        QString error = "pending";
        resolver.resolve(QJsonObject{{"type", "fedora"}, {"variant", "Workstation"}, {"subvariant", "Workstation"}},
                         [&](const ResolvedImage &i, const QString &e) { image = i; error = e; });
        QTRY_COMPARE(error, QString());
        QCOMPARE(image.url, QString("https://f/45.iso"));
        QCOMPARE(image.size, 2000);
    }

    void onlySafeUsbDrivesAreOffered() {
        const QList<UsbDrive> drives = DriveMonitor::usableDrives(laptopObjects());
        QCOMPARE(drives.size(), 1);
        QCOMPARE(drives[0].id, QString("/d/stick"));
        QCOMPARE(drives[0].device, QString("/dev/sdb"));
        QCOMPARE(drives[0].name, QString("SanDisk Ultra"));
        QCOMPARE(drives[0].mounted, QStringList{"/b/sdb1"});
    }

    void aSystemOnLvmHidesPooledDrives() {
        // UDisks2 can't trace a logical volume to its drive, so any drive in
        // a volume group might hold the system.
        UDisksObjects objects = laptopObjects();
        objects["/b/dm_1"]["org.freedesktop.UDisks2.Block"] = {{"Drive", "/"}};
        objects["/b/dm_1"]["org.freedesktop.UDisks2.Filesystem"] = {{"MountPoints", QStringList{"/var"}}};
        objects["/d/pv"]["org.freedesktop.UDisks2.Drive"] = {{"ConnectionBus", "usb"}, {"Size", 8000000000LL}};
        objects["/b/sdd"]["org.freedesktop.UDisks2.Block"] = {{"Drive", "/d/pv"}, {"IdType", "LVM2_member"}};
        QStringList ids;
        for (const UsbDrive &drive : DriveMonitor::usableDrives(objects))
            ids << drive.id;
        QCOMPARE(ids, QStringList{"/d/stick"});
    }

    void writerWritesAndChecks() {
        QTemporaryDir dir;
        const QByteArray image = randomBytes(9 * 1024 * 1024 + 17);
        QVERIFY(write(dir.path() + "/image.iso", image));
        const int fd = ::open(QFile::encodeName(dir.path() + "/drive"), O_RDWR | O_CREAT, 0600);
        QVERIFY(fd >= 0);
        std::atomic<bool> cancelled = false;
        QList<int> phases;
        const QString error = Writer::writeAndCheck(dir.path() + "/image.iso", fd, cancelled,
                                                    [&](int phase, qint64, qint64) { phases << phase; });
        ::close(fd);
        QCOMPARE(error, QString());
        QCOMPARE(readAll(dir.path() + "/drive"), image);
        QVERIFY(phases.contains(Writer::Writing) && phases.contains(Writer::Checking));
    }

    void writerDecompressesXz() {
        QTemporaryDir dir;
        const QByteArray image = randomBytes(6 * 1024 * 1024);
        const QByteArray packed = xzCompress(image);
        QVERIFY(write(dir.path() + "/image.raw.xz", packed));
        QVERIFY(write(dir.path() + "/cut.raw.xz", packed.left(packed.size() / 2)));
        std::atomic<bool> cancelled = false;

        int fd = ::open(QFile::encodeName(dir.path() + "/drive"), O_RDWR | O_CREAT, 0600);
        QCOMPARE(Writer::writeAndCheck(dir.path() + "/image.raw.xz", fd, cancelled, {}), QString());
        ::close(fd);
        QCOMPARE(readAll(dir.path() + "/drive"), image);

        fd = ::open(QFile::encodeName(dir.path() + "/drive2"), O_RDWR | O_CREAT, 0600);
        QVERIFY(!Writer::writeAndCheck(dir.path() + "/cut.raw.xz", fd, cancelled, {}).isEmpty());
        ::close(fd);
    }

    void writerStopsWhenCancelled() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/image.iso", randomBytes(1024)));
        const int fd = ::open(QFile::encodeName(dir.path() + "/drive"), O_RDWR | O_CREAT, 0600);
        std::atomic<bool> cancelled = true;
        QCOMPARE(Writer::writeAndCheck(dir.path() + "/image.iso", fd, cancelled, {}), QString("cancelled"));
        ::close(fd);
    }

    void downloaderKeepsOnlyAMatchingFile() {
        QTemporaryDir dir;
        const QByteArray body = randomBytes(3 * 1024 * 1024);
        FileServer server(body);
        Downloader downloader;
        QString path, error = "pending";
        connect(&downloader, &Downloader::finished, this, [&](const QString &p, const QString &e, bool) { path = p; error = e; });

        downloader.start(server.url(), dir.path() + "/a.iso", sha256(body), body.size());
        QTRY_COMPARE_WITH_TIMEOUT(error, QString(), 10000);
        QCOMPARE(readAll(path), body);

        error = "pending";
        downloader.start(server.url(), dir.path() + "/b.iso", QString(64, '0'), body.size());
        QTRY_VERIFY_WITH_TIMEOUT(error != "pending", 10000);
        QVERIFY(!error.isEmpty());
        QVERIFY(!QFile::exists(dir.path() + "/b.iso"));
        QVERIFY(!QFile::exists(dir.path() + "/b.iso.part"));
    }

    void downloaderResumes() {
        QTemporaryDir dir;
        const QByteArray body = randomBytes(2 * 1024 * 1024 + 3);
        QVERIFY(write(dir.path() + "/c.iso.part", body.left(1000000)));
        FileServer server(body);
        Downloader downloader;
        QString error = "pending";
        connect(&downloader, &Downloader::finished, this, [&](const QString &, const QString &e, bool) { error = e; });
        downloader.start(server.url(), dir.path() + "/c.iso", sha256(body), body.size());
        QTRY_COMPARE_WITH_TIMEOUT(error, QString(), 10000);
        QCOMPARE(server.ranges, QStringList{"Range: bytes=1000000-"});
        QCOMPARE(readAll(dir.path() + "/c.iso"), body);

        // A server that ignores the range sends it all again, and that works too.
        QVERIFY(write(dir.path() + "/d.iso.part", body.left(5000)));
        server.ignoreRanges = true;
        error = "pending";
        downloader.start(server.url(), dir.path() + "/d.iso", sha256(body), body.size());
        QTRY_COMPARE_WITH_TIMEOUT(error, QString(), 10000);
        QCOMPARE(readAll(dir.path() + "/d.iso"), body);
    }

    void appearanceCanForceAMode() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\naccent = \"#112233\"\nbackground = \"#fafafa\"\n"
                                                         "foreground = \"#202020\"\n"));
        Theme omarchy(dir.path());
        const QString settings = dir.path() + "/omaflash.conf";
        {
            Appearance appearance(&omarchy, settings);
            QCOMPARE(appearance.mode(), QString("auto"));
            QVERIFY(appearance.light());
            QCOMPARE(appearance.background(), QColor("#fafafa"));
            appearance.setMode("dark");
            QVERIFY(!appearance.light());
            QCOMPARE(appearance.background(), QColor("#0e0e10"));
            QCOMPARE(appearance.accent(), QColor("#112233")); // The accent stays the theme's.
            appearance.setMode("light"); // Matches the theme: its own colors.
            QCOMPARE(appearance.background(), QColor("#fafafa"));
            appearance.setMode("dark");
        }
        Appearance again(&omarchy, settings);
        QCOMPARE(again.mode(), QString("dark"));
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        // The fake Hyprland lives outside the theme directory, whose changes
        // the Theme also follows.
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        // Once on start, and once more when the event socket connects.
        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        // Events arrive in pieces; only a whole configreloaded line counts.
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void themeReachesHyprlandOnceItListens() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        Theme theme(dir.path(), nullptr, command, hypr.filePath("events.sock"));
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":8}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(theme.radius(), 8);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorSeesAFirstPick() {
        // Before the first pick there is no ~/.config/omarchy to watch.
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Gem"})"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(write(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"},
                                                   "%n files": {"one": "%n file", "other": "%n files"}})"));
        QVERIFY(write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
        // An untranslated counted string falls back to English, with English rules.
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        // en.json is what translators work from: every text the sources
        // translate is in it, as itself or, when counted, as its English
        // plural forms, and nothing else is.
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        // A catalog may lack a string (it shows in English meanwhile), but what
        // it has translates something in en.json, with the same placeholders,
        // and a counted string has every form its language uses.
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            // Some languages reach a form only at a million ("many" in French).
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    // A form other than "other" may say its number in words.
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void windowBrowsesAndAsksBeforeErasing() {
        // A temp language, theme and settings, a fake network and one USB
        // stick, so the test never depends on the desktop or touches a drive.
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme omarchy(dir.path());
        Appearance theme(&omarchy, dir.path() + "/omaflash.conf");
        FakeFetcher fetcher;
        fetcher.pages["https://omarchy.org"] = "<a href=\"https://iso.omarchy.org/omarchy-4.6.1-x86.iso\">ISO</a>";
        fetcher.pages["https://iso.omarchy.org/omarchy-4.6.1-x86.iso.sha256"] = QString(QString(64, 'e') + "  x.iso\n").toUtf8();
        DriveMonitor drives(false);
        drives.setObjects(laptopObjects());
        FakePicker picker;
        Backend backend(nullptr, {}, dir.path() + "/downloads", &fetcher, &drives, &picker);
        QCOMPARE(backend.selectedDrive(), QString("/d/stick")); // The only stick is chosen.

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        // Return opens the first featured distribution, Omarchy, and finds its release.
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(window->property("mode").toInt(), 1);
        QTRY_COMPARE(backend.image().value("version").toString(), QString("4.6.1"));
        QCOMPARE(backend.image().value("checksum").toString(), QString(64, 'e'));
        auto *start = item(window->contentItem(), "startButton");
        QVERIFY(start);
        QTRY_VERIFY(start->property("enabled").toBool());

        // Space asks before erasing; Escape answers no and nothing starts.
        auto *erase = window->findChild<QObject *>("eraseDialog");
        QVERIFY(erase);
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_VERIFY(erase->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!erase->property("visible").toBool());
        QCOMPARE(backend.state(), QString("idle"));

        // Escape goes back; searching and Return open the match.
        QTest::keyClick(window, Qt::Key_Escape);
        QCOMPARE(window->property("mode").toInt(), 0);
        QTest::keyClick(window, '/');
        for (const char c : QByteArray("debian"))
            QTest::keyClick(window, c);
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(window->property("mode").toInt(), 1);
        QCOMPARE(window->property("openDistro").toMap().value("id").toString(), QString("debian"));
        QTest::keyClick(window, Qt::Key_Escape);

        // A switches the appearance, and Ctrl+O asks the portal for a file.
        QTest::keyClick(window, 'A');
        QCOMPARE(theme.mode(), QString("dark"));
        QTest::keyClick(window, 'O', Qt::ControlModifier);
        QCOMPARE(picker.asked, 1);

        auto *help = window->findChild<QObject *>("help");
        QTest::keyClick(window, '?');
        QTRY_VERIFY(help->property("opened").toBool());
        // A Material popup animates out: `opened` drops at once, `visible` after.
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }

    void aLocalImageWritesWithoutDownloading() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/mine.iso", randomBytes(4096)));
        FakeFetcher fetcher;
        DriveMonitor drives(false);
        FakePicker picker;
        Backend backend(nullptr, {}, dir.path() + "/downloads", &fetcher, &drives, &picker);
        backend.useFile(dir.path() + "/mine.iso");
        QCOMPARE(backend.image().value("kind").toString(), QString("file"));
        QCOMPARE(backend.image().value("size").toLongLong(), 4096);
        // With no drive plugged in, it says so rather than doing anything.
        backend.start();
        QCOMPARE(backend.state(), QString("failed"));
        QVERIFY(!backend.message().isEmpty());
        QVERIFY(fetcher.asked.isEmpty());
    }
};

QTEST_MAIN(OmaflashTests)
#include "omaflash_tests.moc"
