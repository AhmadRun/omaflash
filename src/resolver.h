#pragma once

#include <QHash>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QUrl>

#include <functional>

// What one request brought back. A HEAD request has no body, only the final
// address after redirects and the length the server announced.
struct FetchResult {
    QByteArray body;
    QUrl finalUrl;
    qint64 length = -1;
    QString error;
};

// Fetches pages and checksum files. Tests replace it with a fake that serves
// saved pages, so they never touch the network.
class Fetcher : public QObject {
    Q_OBJECT

public:
    using Callback = std::function<void(const FetchResult &)>;
    explicit Fetcher(QObject *parent = nullptr) : QObject(parent) {}
    virtual void get(const QUrl &url, Callback done) = 0;
    virtual void head(const QUrl &url, Callback done) = 0;
};

class NetworkFetcher : public Fetcher {
    Q_OBJECT

public:
    explicit NetworkFetcher(QObject *parent = nullptr);
    void get(const QUrl &url, Callback done) override;
    void head(const QUrl &url, Callback done) override;
    // Forgets every page seen so far, so a refresh asks the servers again.
    void clearCache() { m_cache.clear(); }

private:
    void request(const QUrl &url, bool head, Callback done);

    QNetworkAccessManager m_network;
    QHash<QUrl, QByteArray> m_cache;
};

// The latest release of one catalog edition: where to download it, what its
// checksum is (SHA-256 or SHA-512, told apart by length), and how big it is.
struct ResolvedImage {
    QString version;
    QString url;
    QString checksum;
    qint64 size = 0;
};

// Turns a catalog edition's resolver into a downloadable image, by reading
// the distribution's own release feed or mirror listing (see catalog.json).
class Resolver : public QObject {
    Q_OBJECT

public:
    using Callback = std::function<void(const ResolvedImage &, const QString &error)>;
    explicit Resolver(Fetcher *fetcher, QObject *parent = nullptr);

    void resolve(const QJsonObject &spec, Callback done);

    // The pieces, public so tests can check them on their own.
    static int compareVersions(const QString &a, const QString &b);
    // Every distinct first capture of pattern in text, newest version first.
    static QStringList versionsIn(const QString &text, const QString &pattern);
    // "hash  name", "hash *name" and BSD "SHA256 (name) = hash" lines, as
    // (file name, lower-case hash) pairs.
    static QList<QPair<QString, QString>> parseChecksums(const QString &text);
    static QString firstHash(const QString &text);

private:
    void resolveFedora(const QJsonObject &spec, Callback done);
    void resolveArch(Callback done);
    void resolveJson(const QJsonObject &spec, Callback done);
    void resolveDirect(const QString &url, const QString &checksums, const QString &versionPattern, Callback done);
    void resolveListing(const QJsonObject &spec, Callback done);
    void resolveInBase(const QJsonObject &spec, const QString &base, const QString &page, Callback done);
    // Fills in the size with a HEAD request when the feed didn't give one.
    void withSize(ResolvedImage image, Callback done);

    QPointer<Fetcher> m_fetcher;
};
