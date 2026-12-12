#include "resolver.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSet>

#include <memory>

namespace {

const char *userAgent = "omaflash/0.1 (+https://omarchy.org)";

QString fill(QString text, const QString &key, const QString &value) {
    return text.replace("{" + key + "}", value);
}

// Follows a dotted path ("a.b.0.c") into a JSON document.
QJsonValue pathIn(const QJsonValue &root, const QString &path) {
    QJsonValue value = root;
    for (const QString &part : path.split('.', Qt::SkipEmptyParts)) {
        bool isIndex = false;
        const int index = part.toInt(&isIndex);
        value = isIndex && value.isArray() ? value.toArray().at(index) : value.toObject().value(part);
    }
    return value;
}

qint64 toSize(const QJsonValue &value) {
    return value.isString() ? value.toString().toLongLong() : static_cast<qint64>(value.toDouble());
}

QString resolverError(const QString &detail) {
    return Resolver::tr("Couldn't find the latest release: %1").arg(detail);
}

} // namespace

NetworkFetcher::NetworkFetcher(QObject *parent) : Fetcher(parent) {
    // Mirrors bounce between hosts; follow them, but never from https down
    // to http.
    m_network.setRedirectPolicy(QNetworkRequest::NoLessSafeRedirectPolicy);
    m_network.setTransferTimeout(30000);
}

void NetworkFetcher::get(const QUrl &url, Callback done) {
    if (auto cached = m_cache.constFind(url); cached != m_cache.cend()) {
        FetchResult result;
        result.body = *cached;
        result.finalUrl = url;
        result.length = cached->size();
        done(result);
        return;
    }
    request(url, false, std::move(done));
}

void NetworkFetcher::head(const QUrl &url, Callback done) {
    request(url, true, std::move(done));
}

void NetworkFetcher::request(const QUrl &url, bool head, Callback done) {
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, userAgent);
    QNetworkReply *reply = head ? m_network.head(request) : m_network.get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, url, head, done = std::move(done)] {
        reply->deleteLater();
        FetchResult result;
        result.finalUrl = reply->url();
        result.length = reply->header(QNetworkRequest::ContentLengthHeader).toLongLong();
        if (reply->error() != QNetworkReply::NoError) {
            result.error = reply->errorString();
        } else if (!head) {
            result.body = reply->readAll();
            m_cache.insert(url, result.body);
        }
        done(result);
    });
}

Resolver::Resolver(Fetcher *fetcher, QObject *parent) : QObject(parent), m_fetcher(fetcher) {}

int Resolver::compareVersions(const QString &a, const QString &b) {
    // Digits compare as numbers, everything else as text, so 22.10 > 22.9
    // and 2026.12.01 > 2026.08.15.
    static const QRegularExpression chunk(R"(\d+|\D+)");
    auto ia = chunk.globalMatch(a);
    auto ib = chunk.globalMatch(b);
    while (ia.hasNext() && ib.hasNext()) {
        const QString x = ia.next().captured();
        const QString y = ib.next().captured();
        bool xn = false, yn = false;
        const qulonglong xv = x.toULongLong(&xn);
        const qulonglong yv = y.toULongLong(&yn);
        if (xn && yn) {
            if (xv != yv)
                return xv < yv ? -1 : 1;
        } else if (xn != yn) {
            return xn ? 1 : -1;
        } else if (const int c = QString::compare(x, y); c != 0) {
            return c < 0 ? -1 : 1;
        }
    }
    return ia.hasNext() ? 1 : ib.hasNext() ? -1 : 0;
}

QStringList Resolver::versionsIn(const QString &text, const QString &pattern) {
    QSet<QString> seen;
    QStringList versions;
    const QRegularExpression expression(pattern);
    for (auto it = expression.globalMatch(text); it.hasNext();) {
        const QString version = it.next().captured(1);
        if (!version.isEmpty() && !seen.contains(version)) {
            seen.insert(version);
            versions << version;
        }
    }
    std::sort(versions.begin(), versions.end(),
              [](const QString &a, const QString &b) { return compareVersions(a, b) > 0; });
    return versions;
}

QList<QPair<QString, QString>> Resolver::parseChecksums(const QString &text) {
    static const QRegularExpression gnu(R"(^([0-9a-fA-F]{128}|[0-9a-fA-F]{64})\s+\*?(\S+)\s*$)");
    static const QRegularExpression bsd(R"(^SHA(?:256|512)\s*\((.+)\)\s*=\s*([0-9a-fA-F]{64}|[0-9a-fA-F]{128})\s*$)");
    QList<QPair<QString, QString>> entries;
    for (const QString &raw : text.split('\n')) {
        const QString line = raw.trimmed();
        if (const auto m = gnu.match(line); m.hasMatch())
            entries.append({m.captured(2).section('/', -1), m.captured(1).toLower()});
        else if (const auto m = bsd.match(line); m.hasMatch())
            entries.append({m.captured(1).section('/', -1), m.captured(2).toLower()});
    }
    return entries;
}

QString Resolver::firstHash(const QString &text) {
    static const QRegularExpression hash(R"(\b([0-9a-fA-F]{128}|[0-9a-fA-F]{64})\b)");
    return hash.match(text).captured(1).toLower();
}

void Resolver::resolve(const QJsonObject &spec, Callback done) {
    if (!m_fetcher) {
        done({}, resolverError("no network"));
        return;
    }
    const QString type = spec.value("type").toString();
    if (type == "fedora")
        resolveFedora(spec, std::move(done));
    else if (type == "arch")
        resolveArch(std::move(done));
    else if (type == "json")
        resolveJson(spec, std::move(done));
    else if (type == "direct")
        resolveDirect(spec.value("url").toString(), spec.value("checksums").toString(),
                      spec.value("version").toString(), std::move(done));
    else if (type == "listing")
        resolveListing(spec, std::move(done));
    else
        done({}, resolverError(QString("unknown resolver \"%1\"").arg(type)));
}

void Resolver::resolveFedora(const QJsonObject &spec, Callback done) {
    m_fetcher->get(QUrl("https://fedoraproject.org/releases.json"), [spec, done](const FetchResult &r) {
        if (!r.error.isEmpty())
            return done({}, resolverError(r.error));
        static const QRegularExpression stable("^\\d+$");
        ResolvedImage best;
        int bestVersion = -1;
        for (const QJsonValue &value : QJsonDocument::fromJson(r.body).array()) {
            const QJsonObject o = value.toObject();
            const QString version = o.value("version").toString();
            if (o.value("variant").toString() != spec.value("variant").toString()
                || o.value("subvariant").toString() != spec.value("subvariant").toString()
                || o.value("arch").toString() != "x86_64" || !o.value("link").toString().endsWith(".iso")
                || !stable.match(version).hasMatch() || version.toInt() <= bestVersion)
                continue;
            bestVersion = version.toInt();
            best = {version, o.value("link").toString(), o.value("sha256").toString().toLower(), toSize(o.value("size"))};
        }
        if (bestVersion < 0)
            return done({}, resolverError("no matching Fedora image"));
        done(best, {});
    });
}

void Resolver::resolveArch(Callback done) {
    m_fetcher->get(QUrl("https://archlinux.org/releng/releases/json/"), [done](const FetchResult &r) {
        if (!r.error.isEmpty())
            return done({}, resolverError(r.error));
        for (const QJsonValue &value : QJsonDocument::fromJson(r.body).object().value("releases").toArray()) {
            const QJsonObject o = value.toObject();
            if (!o.value("available").toBool() || o.value("iso_url").toString().isEmpty())
                continue;
            return done({o.value("version").toString(), "https://geo.mirror.pkgbuild.com" + o.value("iso_url").toString(),
                         o.value("sha256_sum").toString().toLower(), toSize(pathIn(o, "torrent.file_length"))},
                        {});
        }
        done({}, resolverError("no available Arch release"));
    });
}

void Resolver::resolveJson(const QJsonObject &spec, Callback done) {
    m_fetcher->get(QUrl(spec.value("url").toString()), [this, spec, done](const FetchResult &r) {
        if (!r.error.isEmpty())
            return done({}, resolverError(r.error));
        const QJsonValue root = QJsonDocument::fromJson(r.body).object();
        const QJsonObject fields = spec.value("fields").toObject();
        ResolvedImage image{pathIn(root, fields.value("version").toString()).toString(),
                            pathIn(root, fields.value("url").toString()).toString(),
                            pathIn(root, fields.value("sha256").toString()).toString().toLower(),
                            toSize(pathIn(root, fields.value("size").toString()))};
        if (image.url.isEmpty())
            return done({}, resolverError("the release feed has no download link"));
        withSize(image, done);
    });
}

void Resolver::resolveDirect(const QString &url, const QString &checksums, const QString &versionPattern,
                             Callback done) {
    m_fetcher->head(QUrl(url), [this, checksums, versionPattern, done](const FetchResult &head) {
        if (!head.error.isEmpty())
            return done({}, resolverError(head.error));
        const QString finalUrl = head.finalUrl.toString();
        auto finish = [finalUrl, versionPattern, size = head.length, done](const QString &hash, const QString &text) {
            const QRegularExpression version(versionPattern);
            QString found = version.match(finalUrl).captured(1);
            if (found.isEmpty())
                found = version.match(text).captured(1);
            done({found, finalUrl, hash, qMax<qint64>(size, 0)}, {});
        };
        if (checksums.isEmpty())
            return finish({}, {});
        m_fetcher->get(QUrl(fill(checksums, "url", finalUrl)), [finish, done](const FetchResult &sums) {
            if (!sums.error.isEmpty())
                return done({}, resolverError(sums.error));
            const QString text = QString::fromUtf8(sums.body);
            finish(firstHash(text), text);
        });
    });
}

void Resolver::resolveListing(const QJsonObject &spec, Callback done) {
    const QString index = spec.value("index").toString();
    m_fetcher->get(QUrl(index), [this, spec, index, done](const FetchResult &r) {
        if (!r.error.isEmpty())
            return done({}, resolverError(r.error));
        const QString page = QString::fromUtf8(r.body);
        const QString subdir = spec.value("subdir").toString();
        if (!spec.contains("dir"))
            return resolveInBase(spec, index + subdir, page, done);

        // A release directory can exist before its images are uploaded, so
        // fall back to the next-newest ones.
        QStringList bases;
        for (const QString &version : versionsIn(page, spec.value("dir").toString()).mid(0, 3))
            bases << (spec.contains("base") ? fill(spec.value("base").toString(), "dir", version)
                                            : index + version + "/") + subdir;
        if (bases.isEmpty())
            return done({}, resolverError("no release directories"));

        auto tryNext = std::make_shared<std::function<void(int, QString)>>();
        *tryNext = [this, spec, bases, done, tryNext](int i, const QString &lastError) {
            if (i >= bases.size()) {
                *tryNext = nullptr; // Breaks the cycle through the capture.
                return done({}, lastError);
            }
            resolveInBase(spec, bases[i], {}, [i, done, tryNext](const ResolvedImage &image, const QString &error) {
                if (error.isEmpty()) {
                    *tryNext = nullptr;
                    return done(image, {});
                }
                (*tryNext)(i + 1, error);
            });
        };
        (*tryNext)(0, {});
    });
}

void Resolver::resolveInBase(const QJsonObject &spec, const QString &base, const QString &page, Callback done) {
    const QString checksums = spec.value("checksums").toString();
    if (spec.contains("direct"))
        return resolveDirect(base + spec.value("direct").toString(), checksums, spec.value("version").toString(), done);

    const QRegularExpression file("^(?:" + spec.value("file").toString() + ")$");
    if (!checksums.isEmpty() && !checksums.contains('{')) {
        // One checksum file lists every image in the directory.
        m_fetcher->get(QUrl(base + checksums), [this, base, file, done](const FetchResult &r) {
            if (!r.error.isEmpty())
                return done({}, resolverError(r.error));
            ResolvedImage best;
            for (const auto &[name, hash] : parseChecksums(QString::fromUtf8(r.body))) {
                const auto m = file.match(name);
                if (m.hasMatch() && (best.url.isEmpty() || compareVersions(m.captured(1), best.version) > 0))
                    best = {m.captured(1), base + name, hash, 0};
            }
            if (best.url.isEmpty())
                return done({}, resolverError("no matching image in the checksum list"));
            withSize(best, done);
        });
        return;
    }

    // The images are links on the page, each with its own checksum file.
    auto pick = [this, spec, base, checksums, done](const QString &text) {
        const QRegularExpression link(spec.value("file").toString());
        QString bestName, bestVersion;
        for (auto it = link.globalMatch(text); it.hasNext();) {
            const auto m = it.next();
            if (bestName.isEmpty() || compareVersions(m.captured(1), bestVersion) > 0) {
                bestName = m.captured(0);
                bestVersion = m.captured(1);
            }
        }
        if (bestName.isEmpty())
            return done({}, resolverError("no matching image on the download page"));
        const QString url = bestName.startsWith("http") ? bestName : base + bestName;
        if (checksums.isEmpty())
            return withSize({bestVersion, url, {}, 0}, done);
        m_fetcher->get(QUrl(fill(checksums, "file", url)), [this, bestVersion, url, done](const FetchResult &r) {
            if (!r.error.isEmpty())
                return done({}, resolverError(r.error));
            withSize({bestVersion, url, firstHash(QString::fromUtf8(r.body)), 0}, done);
        });
    };
    if (!page.isEmpty())
        return pick(page);
    m_fetcher->get(QUrl(base), [pick, done](const FetchResult &r) {
        if (!r.error.isEmpty())
            return done({}, resolverError(r.error));
        pick(QString::fromUtf8(r.body));
    });
}

void Resolver::withSize(ResolvedImage image, Callback done) {
    if (image.size > 0)
        return done(image, {});
    // The size is only for show; a server that won't say still resolves.
    m_fetcher->head(QUrl(image.url), [image, done](const FetchResult &r) mutable {
        image.size = qMax<qint64>(r.length, 0);
        done(image, {});
    });
}
