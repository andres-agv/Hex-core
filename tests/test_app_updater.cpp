#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "file_server.hpp"
#include "hexcore/app_updater.hpp"
#include "hexcore/engine_manager.hpp"

using hexcore::AppRelease;
using hexcore::AppUpdater;
using testing::FileServer;

namespace {

QByteArray sha(const QByteArray& data) {
    return QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex();
}

QByteArray body(int size, int seed) {
    QByteArray data(size, Qt::Uninitialized);
    for (int i = 0; i < size; ++i)
        data[i] = char((i * 13 + seed + i / 241) & 0xff);
    return data;
}

// El instalador de esta plataforma: un AppImage en Linux, un .exe en Windows.
const bool kLinux = hexcore::enginePlatform().startsWith(QLatin1String("linux"));
const QByteArray kSetup = kLinux ? "Hex-x86_64.AppImage" : "Hex-setup-x64.exe";
QString setupFile(const QString& version) {
    return kLinux ? QStringLiteral("Hex-x86_64-%1.AppImage").arg(version) : QStringLiteral("Hex-setup-x64-%1.exe").arg(version);
}

QByteArray manifest(const QByteArray& version, const QByteArray& platform, const QByteArray& installer,
                    const QByteArray& name = kSetup) {
    return "{\"format\": \"hex-app\", \"version\": 1, \"app\": {\"version\": \"" + version + "\", \"platform\": \"" +
           platform + "\", \"notes\": {\"en\": \"Faster.\", \"es\": \"Más rápido.\"}, \"installer\": {\"name\": \"" +
           name + "\", \"size\": " + QByteArray::number(installer.size()) + ", \"sha256\": \"" + sha(installer) +
           "\"}}}";
}

}

class AppUpdaterTest : public QObject {
    Q_OBJECT

    QTemporaryDir m_dir;
    FileServer m_server;
    QByteArray m_setup = body(300000, 3);
    QByteArray m_platform = hexcore::enginePlatform().toLatin1();

    // Un actualizador de la versión 0.2.0 sobre una carpeta vacía, con el
    // manifiesto ya leído. Lanzar el instalador solo se apunta.
    std::unique_ptr<AppUpdater> updater(const QString& sub, QStringList* launched = nullptr) {
        auto app = std::make_unique<AppUpdater>();
        app->setCurrentVersion(QStringLiteral("0.2.0"));
        app->setAppFolder(m_dir.filePath(sub + QStringLiteral("-programa")));
        app->setProgressInterval(0);
        app->setFolder(m_dir.filePath(sub));
        app->setLauncher([launched](const QString& program, const QStringList& arguments) {
            if (launched)
                *launched = QStringList{program} + arguments;
            return true;
        });
        app->setManifestUrl(QUrl(m_server.url(QStringLiteral("/releases/latest/download/hex.json"))));
        app->check();
        [&] { QTRY_COMPARE(app->manifestState(), QStringLiteral("ready")); }();
        return app;
    }

private slots:
    void init() {
        m_server.files.clear();
        m_server.requests.clear();
        m_server.cutAt = -1;
        m_server.files.insert("/releases/latest/download/hex.json", manifest("0.3.0", m_platform, m_setup));
        m_server.files.insert("/releases/latest/download/" + kSetup, m_setup);
    }

    void comparaVersiones() {
        QVERIFY(hexcore::newerVersion(QStringLiteral("0.10.0"), QStringLiteral("0.9.1")));
        QVERIFY(hexcore::newerVersion(QStringLiteral("0.3.0"), QStringLiteral("0.2.0")));
        QVERIFY(!hexcore::newerVersion(QStringLiteral("0.2.0"), QStringLiteral("0.2.0")));
        QVERIFY(!hexcore::newerVersion(QStringLiteral("0.1.9"), QStringLiteral("0.2.0")));
    }

    void leeElManifiesto() {
        const QUrl base(QStringLiteral("https://github.com/a/b/releases/download/v0.3.0/hex-windows-x64.json"));
        QString error;
        AppRelease release = hexcore::parseAppManifest(manifest("0.3.0", m_platform, m_setup), base, QString::fromLatin1(m_platform), &error);
        QCOMPARE(release.version, QStringLiteral("0.3.0"));
        QCOMPARE(release.size, qint64(m_setup.size()));
        QCOMPARE(release.notesEs, QStringLiteral("Más rápido."));
        // La dirección del instalador, junto al manifiesto.
        QCOMPARE(release.url.toString(), QStringLiteral("https://github.com/a/b/releases/download/v0.3.0/") + QString::fromLatin1(kSetup));
        QVERIFY(error.isEmpty());

        QVERIFY(hexcore::parseAppManifest("no", base, QString::fromLatin1(m_platform), &error).version.isEmpty());
        QVERIFY(!error.isEmpty());
        QVERIFY(hexcore::parseAppManifest(manifest("0.3.0", "otra", m_setup), base, QString::fromLatin1(m_platform), &error)
                    .version.isEmpty());
        QVERIFY(error.contains(QStringLiteral("otra")));
        // Ni versiones raras ni instaladores que no sean .exe o con carpetas.
        QVERIFY(hexcore::parseAppManifest(manifest("latest", m_platform, m_setup), base, QString::fromLatin1(m_platform), &error)
                    .version.isEmpty());
        QVERIFY(hexcore::parseAppManifest(manifest("0.3.0", m_platform, m_setup, "Hex.zip"), base, QString::fromLatin1(m_platform), &error)
                    .version.isEmpty());
        QVERIFY(hexcore::parseAppManifest(manifest("0.3.0", m_platform, m_setup, "../Hex.exe"), base, QString::fromLatin1(m_platform), &error)
                    .version.isEmpty());
    }

    // En Linux el instalador es un AppImage, y un .exe no vale (ni al revés).
    void enLinuxEsUnAppImage() {
        const QUrl base(QStringLiteral("https://github.com/a/b/releases/download/v0.3.0/hex-linux-x64.json"));
        const QString onLinux = QStringLiteral("linux-x64");
        QString error;
        const AppRelease release =
            hexcore::parseAppManifest(manifest("0.3.0", "linux-x64", m_setup, "Hex-x86_64.AppImage"), base, onLinux, &error);
        QCOMPARE(release.version, QStringLiteral("0.3.0"));
        QCOMPARE(release.url.toString(), QStringLiteral("https://github.com/a/b/releases/download/v0.3.0/Hex-x86_64.AppImage"));
        QVERIFY(hexcore::parseAppManifest(manifest("0.3.0", "linux-x64", m_setup, "Hex-setup-x64.exe"), base, onLinux, &error)
                    .version.isEmpty());
        QVERIFY(hexcore::parseAppManifest(manifest("0.3.0", "windows-x64", m_setup, "Hex-x86_64.AppImage"), base,
                                          QStringLiteral("windows-x64"), &error)
                    .version.isEmpty());
    }

    // Cambiar el AppImage: el nuevo queda en su sitio, ejecutable, sin restos.
    void cambiaElAppImage() {
        QTemporaryDir dir;
        const QString target = dir.filePath(QStringLiteral("Hex.AppImage"));
        const QString fresh = dir.filePath(QStringLiteral("bajado.AppImage"));
        for (const auto& [path, data] : {std::pair{target, QByteArray("viejo")}, std::pair{fresh, QByteArray("nuevo")}}) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(data);
        }
        QString error;
        QVERIFY2(hexcore::replaceAppImage(fresh, target, &error), qPrintable(error));
        QFile got(target);
        QVERIFY(got.open(QIODevice::ReadOnly));
        QCOMPARE(got.readAll(), QByteArray("nuevo"));
#if defined(Q_OS_UNIX)
        QVERIFY(QFileInfo(target).isExecutable());
#endif
        QCOMPARE(QDir(dir.path()).entryList(QDir::Files | QDir::Hidden).size(), 2);
        // Lo que no existe no se pone, y el que hay no se toca.
        QVERIFY(!hexcore::replaceAppImage(dir.filePath(QStringLiteral("no.AppImage")), target, &error));
        QVERIFY(!error.isEmpty());
        got.seek(0);
        QCOMPARE(got.readAll(), QByteArray("nuevo"));
    }

    // Un Hex que es un AppImage: se baja el nuevo, ocupa su sitio y se abre
    // cuando este se ha cerrado.
    void elAppImageSeActualizaSolo() {
        const QString platform = QStringLiteral("linux-x64");
        if (hexcore::enginePlatform() != platform)
            QSKIP("Solo en Linux: el manifiesto es de esta plataforma.");
        const QString running = m_dir.filePath(QStringLiteral("Hex-x86_64.AppImage"));
        {
            QFile file(running);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("viejo");
        }
        QStringList launched;
        auto app = updater(QStringLiteral("appimage"), &launched);
        app->setAppImage(running);
        QVERIFY(app->installed());
        app->download();
        QTRY_COMPARE(app->state(), QStringLiteral("ready"));
        QSignalSpy quit(app.get(), &AppUpdater::quitRequested);
        app->installNow();
        QCOMPARE(quit.count(), 1);
        QFile got(running);
        QVERIFY(got.open(QIODevice::ReadOnly));
        QCOMPARE(got.readAll(), m_setup);
        QVERIFY(QFileInfo(running).isExecutable());
        // Se abre con un sh que espera a que este Hex se cierre.
        QCOMPARE(launched.value(0), QStringLiteral("/bin/sh"));
        QCOMPARE(launched.last(), running);
        QVERIFY(launched.value(2).contains(QString::number(QCoreApplication::applicationPid())));
        // Lo bajado ya no hace falta.
        QVERIFY(!QFile::exists(QDir(app->folder()).filePath(QStringLiteral("Hex-x86_64-0.3.0.AppImage"))));
    }

    // La misma versión o una más vieja: no hay nada que hacer.
    void sinVersionNuevaNoHayNada() {
        m_server.files.insert("/releases/latest/download/hex.json", manifest("0.2.0", m_platform, m_setup));
        auto app = updater(QStringLiteral("igual"));
        QVERIFY(!app->updateAvailable());
        app->download();
        QCOMPARE(app->state(), QStringLiteral("idle"));
        m_server.files.insert("/releases/latest/download/hex.json", manifest("0.1.0", m_platform, m_setup));
        app->check();
        QTRY_COMPARE(app->manifestState(), QStringLiteral("ready"));
        QVERIFY(!app->updateAvailable());
    }

    // Una copia suelta (sin desinstalador): se baja, se comprueba y se abre el
    // instalador normal; luego Hex pide cerrarse.
    void bajaYAbreElInstalador() {
        QStringList launched;
        auto app = updater(QStringLiteral("suelta"), &launched);
        QVERIFY(app->updateAvailable());
        QVERIFY(!app->installed());
        QCOMPARE(app->available().value(QStringLiteral("version")).toString(), QStringLiteral("0.3.0"));
        // Un instalador de otra versión que quedó de antes se tira.
        QDir().mkpath(app->folder());
        QFile old(QDir(app->folder()).filePath(setupFile(QStringLiteral("0.2.5"))));
        QVERIFY(old.open(QIODevice::WriteOnly));
        old.write("viejo");
        old.close();
        app->download();
        QTRY_COMPARE(app->state(), QStringLiteral("ready"));
        QCOMPARE(app->received(), app->total());
        const QString path = QDir(app->folder()).filePath(setupFile(QStringLiteral("0.3.0")));
        QFile got(path);
        QVERIFY(got.open(QIODevice::ReadOnly));
        QCOMPARE(got.readAll(), m_setup);
        QVERIFY(!QFile::exists(old.fileName()));

        QSignalSpy quit(app.get(), &AppUpdater::quitRequested);
        app->installNow();
        QCOMPARE(quit.count(), 1);
        if (kLinux) {
            // Un AppImage suelto: se abre tal cual, ejecutable, cuando este Hex se cierre.
            QCOMPARE(launched.value(0), QStringLiteral("/bin/sh"));
            QCOMPARE(launched.last(), path);
            QVERIFY(QFileInfo(path).isExecutable());
        } else {
            QCOMPARE(launched, QStringList{QDir::toNativeSeparators(path)});
        }
    }

    // Instalado con el instalador: el nuevo va en silencio.
    void instaladoSeActualizaEnSilencio() {
        QDir().mkpath(m_dir.filePath(QStringLiteral("instalada-programa")));
        QFile uninstaller(m_dir.filePath(QStringLiteral("instalada-programa/unins000.exe")));
        QVERIFY(uninstaller.open(QIODevice::WriteOnly));
        uninstaller.close();
        QStringList launched;
        auto app = updater(QStringLiteral("instalada"), &launched);
#if defined(Q_OS_WIN)
        QVERIFY(app->installed());
#endif
        app->download();
        QTRY_COMPARE(app->state(), QStringLiteral("ready"));
        app->installNow();
        if (!kLinux) {
            QCOMPARE(launched.mid(1), app->installed() ? AppUpdater::silentArguments() : QStringList());
            QVERIFY(launched.contains(QStringLiteral("/SILENT")) || !app->installed());
        }
    }

    // Si la red se corta se sigue desde donde iba, también tras reabrir Hex.
    void sigueDondeSeQuedo() {
        m_server.cutAt = 100000;
        auto app = updater(QStringLiteral("cortada"));
        app->download();
        QTRY_COMPARE(app->state(), QStringLiteral("paused"));
        QVERIFY(app->received() > 0);
        m_server.cutAt = -1;
        // Otro Hex, la misma carpeta: lo bajado cuenta.
        auto again = updater(QStringLiteral("cortada"));
        QCOMPARE(again->state(), QStringLiteral("paused"));
        QVERIFY(again->received() > 0);
        m_server.requests.clear();
        again->download();
        QTRY_COMPARE(again->state(), QStringLiteral("ready"));
        QVERIFY(m_server.requests.last().toLower().contains("range: bytes="));
    }

    // Un instalador que no cuadra no se lanza nunca.
    void unInstaladorQueNoCuadraNoSeLanza() {
        m_server.files.insert("/releases/latest/download/" + kSetup, body(300000, 9));
        QStringList launched;
        auto app = updater(QStringLiteral("mala"), &launched);
        app->download();
        QTRY_COMPARE(app->state(), QStringLiteral("failed"));
        QVERIFY(!app->error().isEmpty());
        app->installNow();
        QVERIFY(launched.isEmpty());
    }

    void sinManifiestoSeDice() {
        m_server.files.remove("/releases/latest/download/hex.json");
        auto app = std::make_unique<AppUpdater>();
        app->setManifestUrl(QUrl(m_server.url(QStringLiteral("/releases/latest/download/hex.json"))));
        app->check();
        QTRY_COMPARE(app->manifestState(), QStringLiteral("error"));
        QVERIFY(!app->manifestError().isEmpty());
        QVERIFY(!app->updateAvailable());
    }

    // Si el fichero bajado cambia después de comprobarlo, no se lanza.
    void unInstaladorCambiadoNoSeLanza() {
        QStringList launched;
        auto app = updater(QStringLiteral("cambiado"), &launched);
        app->download();
        QTRY_COMPARE(app->state(), QStringLiteral("ready"));
        const QFileInfoList files = QDir(m_dir.filePath(QStringLiteral("cambiado"))).entryInfoList(QDir::Files);
        QCOMPARE(files.size(), 1);
        {
            // Del mismo tamaño, con otro contenido.
            QFile file(files.first().absoluteFilePath());
            QVERIFY(file.open(QIODevice::ReadWrite));
            QVERIFY(file.seek(1000));
            file.write("otro programa");
        }
        app->installNow();
        QCOMPARE(app->state(), QStringLiteral("failed"));
        QVERIFY(launched.isEmpty());
        QVERIFY(!QFileInfo::exists(files.first().absoluteFilePath()));
        QVERIFY(app->error().contains(QStringLiteral("Download it again")));
    }
};

QTEST_GUILESS_MAIN(AppUpdaterTest)
#include "test_app_updater.moc"
