// omaflash — download a Linux distribution and write it to a USB drive.

#include <QCoreApplication>
#include <QDir>
#include <QGuiApplication>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeySequence>
#include <QPixmap>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSaveFile>
#include <QTextStream>
#include <QTimer>
#include <QUrl>

#include <atomic>
#include <cstdio>

#include "appearance.h"

#include "backend.h"
#include "downloader.h"
#include "resolver.h"
#include "theme.h"
#include "translator.h"

namespace {

const char *usage =
    "Usage: omaflash [open] [image]          Open the window (optionally with an image file)\n"
    "       omaflash list [--json]           List the distributions in the catalog\n"
    "       omaflash resolve <id> [edition] [--json]\n"
    "                                        Find the latest image of an edition (number, from 0)\n"
    "       omaflash verify <file> <checksum>\n"
    "                                        Check a file against a SHA-256 or SHA-512 checksum\n"
    "Writing to a drive is only done from the window, which asks before erasing.\n";

void print(const QString &text, FILE *stream = stdout) {
    std::fputs(text.toUtf8().constData(), stream);
    std::fflush(stream);
}

// The commands that need no display. Returns -1 when the arguments ask for the window.
int runCommand(const QStringList &args) {
    const QString command = args.value(1);
    const bool json = args.contains("--json");
    QStringList positional;
    for (const QString &arg : args.mid(2))
        if (!arg.startsWith("--"))
            positional << arg;

    if (command == "--help" || command == "-h" || command == "help") {
        print(usage);
        return 0;
    }
    if (command == "--version") {
        print("omaflash 0.1.0\n");
        return 0;
    }
    const QJsonArray distros = QJsonDocument::fromJson(Backend::builtinCatalog()).object().value("distros").toArray();
    if (command == "list") {
        if (json) {
            print(QString::fromUtf8(QJsonDocument(distros).toJson()));
            return 0;
        }
        for (const QJsonValue &value : distros) {
            const QJsonObject distro = value.toObject();
            QStringList editions;
            int i = 0;
            for (const QJsonValue &edition : distro.value("editions").toArray())
                editions << QString("%1 %2").arg(i++).arg(edition.toObject().value("name").toString());
            print(QString("%1\t%2\t%3\n").arg(distro.value("id").toString(), -12).arg(distro.value("name").toString(), -20)
                      .arg(editions.join(", ")));
        }
        return 0;
    }
    if (command == "resolve") {
        if (positional.isEmpty()) {
            print(usage, stderr);
            return 1;
        }
        const int edition = positional.value(1, "0").toInt();
        QJsonObject spec;
        for (const QJsonValue &value : distros)
            if (value.toObject().value("id").toString() == positional[0])
                spec = value.toObject().value("editions").toArray().at(edition).toObject().value("resolver").toObject();
        if (spec.isEmpty()) {
            print(QString("No distribution \"%1\" with edition %2 in the catalog.\n").arg(positional[0]).arg(edition), stderr);
            return 1;
        }
        NetworkFetcher fetcher;
        Resolver resolver(&fetcher);
        int status = 1;
        resolver.resolve(spec, [&](const ResolvedImage &image, const QString &error) {
            if (!error.isEmpty()) {
                print(error + "\n", stderr);
            } else if (json) {
                print(QString::fromUtf8(QJsonDocument(QJsonObject{{"version", image.version},
                                                                 {"url", image.url},
                                                                 {"checksum", image.checksum},
                                                                 {"size", image.size}})
                                            .toJson()));
                status = 0;
            } else {
                print(QString("version  %1\nurl      %2\nchecksum %3\nsize     %4\n")
                          .arg(image.version, image.url, image.checksum)
                          .arg(image.size));
                status = 0;
            }
            QCoreApplication::exit(status);
        });
        return QCoreApplication::exec();
    }
    if (command == "verify") {
        if (positional.size() < 2) {
            print(usage, stderr);
            return 1;
        }
        const QString expected = positional[1].toLower();
        std::atomic<bool> cancelled = false;
        const QString actual = Downloader::hashFile(positional[0], Downloader::algorithmFor(expected), cancelled);
        const bool ok = !actual.isEmpty() && actual == expected;
        if (json)
            print(QString::fromUtf8(QJsonDocument(QJsonObject{{"ok", ok}, {"checksum", actual}}).toJson()));
        else
            print(actual.isEmpty() ? QString("Can't read %1\n").arg(positional[0])
                                   : ok ? QString("OK\n") : QString("MISMATCH: the file's checksum is %1\n").arg(actual),
                  ok ? stdout : stderr);
        return ok ? 0 : 1;
    }
    // Undocumented: the app icon in the current Omarchy colors, for previews.
    if (command == "icon") {
        Theme omarchyTheme(positional.value(0));
        Appearance appearance(&omarchyTheme);
        print(QString::fromUtf8(appearance.iconSvg()));
        return 0;
    }
    return -1;
}

} // namespace

int main(int argc, char *argv[]) {
    // QGuiApplication aborts without a display, so commands that need none
    // run before it exists, on the offscreen platform.
    static const QStringList commands = {"list", "resolve", "verify", "--help", "-h", "help", "--version", "icon"};
    if (argc > 1 && commands.contains(QString::fromLocal8Bit(argv[1]))) {
        qputenv("QT_QPA_PLATFORM", "offscreen");
        QCoreApplication app(argc, argv);
        app.setApplicationName("omaflash");
        app.setApplicationVersion("0.1.0");
        return runCommand(app.arguments());
    }

    QGuiApplication app(argc, argv);
    app.setApplicationName("omaflash");
    app.setOrganizationName("omaflash");
    app.setApplicationVersion("0.1.0");

    // Matches the window to omaflash.desktop, so the compositor (Wayland app_id)
    // and the launcher pick up the installed icon. The compiled-in copy covers
    // a run from build/, and needs qt6-svg's icon engine.
    app.setDesktopFileName("omaflash");
    app.setWindowIcon(QIcon::fromTheme("omaflash", QIcon(":/omaflash.svg")));

    QQuickStyle::setStyle("Material");

    // Installed before anything is translated, and every qsTr() binding is
    // re-evaluated when the Omarchy language changes.
    Translator translator;
    app.installTranslator(&translator);

    Theme omarchyTheme;
    Appearance theme(&omarchyTheme);

    // The icon follows the theme: the window's, and the launcher's when
    // Omaflash is installed in ~/.local (a copy the user owns).
    const auto updateIcon = [&theme] {
        const QByteArray svg = theme.iconSvg();
        QPixmap pixmap;
        if (pixmap.loadFromData(svg, "SVG"))
            QGuiApplication::setWindowIcon(QIcon(pixmap));
        const QString installed = QDir::homePath() + "/.local/share/icons/hicolor/scalable/apps/omaflash.svg";
        if (qEnvironmentVariableIsEmpty("OMARCHY_LOOK_SCREENSHOT") && QFile::exists(installed)) {
            QFile file(installed);
            if (file.open(QIODevice::ReadOnly) && file.readAll() != svg) {
                file.close();
                if (QSaveFile out(installed); out.open(QIODevice::WriteOnly)) {
                    out.write(svg);
                    out.commit();
                }
            }
        }
    };
    updateIcon();
    QObject::connect(&theme, &Appearance::changed, &app, updateIcon);
    Backend backend;

    // `omaflash image.iso` or `omaflash open image.iso` (the launcher's %f).
    QStringList args = app.arguments().mid(1);
    if (args.value(0) == "open")
        args.removeFirst();
    if (!args.isEmpty())
        backend.useFile(QUrl::fromUserInput(args.first(), QDir::currentPath()).toLocalFile());

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;

    // `omarchy agent look app` runs the app offscreen with these set, to see
    // the window without a display: size it to OMARCHY_LOOK_SIZE when given,
    // press the keys in OMARCHY_LOOK_KEYS through the window's Shortcuts,
    // save it once it has settled, and quit.
    if (const QString shot = qEnvironmentVariable("OMARCHY_LOOK_SCREENSHOT"); !shot.isEmpty()) {
        const QStringList size = qEnvironmentVariable("OMARCHY_LOOK_SIZE").split('x');
        if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()); window && size.size() == 2)
            window->resize(size[0].toInt(), size[1].toInt());
        const QStringList keys = qEnvironmentVariable("OMARCHY_LOOK_KEYS").split(' ', Qt::SkipEmptyParts);
        for (int i = 0; i < keys.size(); ++i) {
            QTimer::singleShot(800 + i * 300, &app, [&engine, key = QKeySequence(keys[i])] {
                for (QObject *shortcut : engine.rootObjects().constFirst()->findChildren<QObject *>()) {
                    if (qstrcmp(shortcut->metaObject()->className(), "QQuickShortcut") == 0
                        && shortcut->property("enabled").toBool()
                        && QKeySequence(shortcut->property("sequence").toString()) == key) {
                        QMetaObject::invokeMethod(shortcut, "activated");
                        break;
                    }
                }
            });
        }
        const int delay = qEnvironmentVariableIsSet("OMARCHY_LOOK_DELAY_MS") ? qEnvironmentVariableIntValue("OMARCHY_LOOK_DELAY_MS") : 1500;
        QTimer::singleShot(800 + keys.size() * 300 + delay, &app, [&engine, shot] {
            if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()))
                window->grabWindow().save(shot);
            QCoreApplication::quit();
        });
    }

    return app.exec();
}
