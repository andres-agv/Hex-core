#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "file_server.hpp"
#include "hexcore/engine_manager.hpp"
#include "hexcore/settings.hpp"

using hexcore::EngineManager;
using hexcore::EngineRelease;
using testing::FileServer;

namespace {

QByteArray sha(const QByteArray& data) {
    return QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex();
}

QByteArray body(int size, int seed) {
    QByteArray data(size, Qt::Uninitialized);
    for (int i = 0; i < size; ++i)
        data[i] = char((i * 7 + seed + i / 251) & 0xff);
    return data;
}

QByteArray fileEntry(const QByteArray& name, const QByteArray& data, const QByteArray& url = {}) {
    return "{\"name\": \"" + name + "\", \"size\": " + QByteArray::number(data.size()) + ", \"sha256\": \"" + sha(data) +
           "\"" + (url.isEmpty() ? QByteArray() : ", \"url\": \"" + url + "\"") + "}";
}

QByteArray manifest(const QByteArray& version, const QByteArray& platform, const QList<QByteArray>& files,
                    const QByteArray& runtime = "helios_runtime.exe") {
    QByteArray list;
    for (const QByteArray& file : files)
        list += (list.isEmpty() ? "" : ", ") + file;
    return "{\"format\": \"hex-engine\", \"version\": 1, \"engine\": {\"version\": \"" + version +
           "\", \"commit\": \"abc1234\", \"platform\": \"" + platform + "\", \"runtime\": \"" + runtime +
           "\", \"min_driver\": \"580\", \"notes\": {\"en\": \"Fast.\", \"es\": \"Rápido.\"}, \"files\": [" + list +
           "]}}";
}

}

class EngineManagerTest : public QObject {
    Q_OBJECT

    QTemporaryDir m_dir;
    FileServer m_server;
    QByteArray m_exe = body(200000, 1);
    QByteArray m_dll = body(350000, 2);
    QString m_platform = hexcore::enginePlatform();

    QByteArray release(const QByteArray& version) {
        return manifest(version, m_platform.toLatin1(),
                        {fileEntry("helios_runtime.exe", m_exe), fileEntry("cublas64_13.dll", m_dll)});
    }

    // Un gestor sobre una carpeta vacía y el manifiesto del servidor, ya leído.
    std::unique_ptr<EngineManager> manager(const QString& sub) {
        auto engines = std::make_unique<EngineManager>();
        engines->setProgressInterval(0);
        engines->setFolder(m_dir.filePath(sub));
        engines->setManifestUrl(QUrl(m_server.url(QStringLiteral("/releases/latest/download/engine.json"))));
        engines->check();
        [&] { QTRY_COMPARE(engines->manifestState(), QStringLiteral("ready")); }();
        return engines;
    }

private slots:
    void init() {
        m_server.files.clear();
        m_server.requests.clear();
        m_server.ignoreRange = false;
        m_server.cutAt = -1;
        m_server.files.insert("/releases/latest/download/engine.json", release("2026.12.05"));
        m_server.files.insert("/releases/latest/download/helios_runtime.exe", m_exe);
        m_server.files.insert("/releases/latest/download/cublas64_13.dll", m_dll);
    }

    void leeElManifiesto() {
        QString error;
        const QUrl base(QStringLiteral("https://example.org/releases/download/v1/engine.json"));
        EngineRelease r = hexcore::parseEngineManifest(release("2026.12.05"), base, m_platform, &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(r.version, QStringLiteral("2026.12.05"));
        QCOMPARE(r.files.size(), 2);
        QCOMPARE(r.totalSize(), qint64(m_exe.size() + m_dll.size()));
        // Sin «url», el fichero está junto al manifiesto.
        QCOMPARE(r.files.at(0).url, QUrl(QStringLiteral("https://example.org/releases/download/v1/helios_runtime.exe")));
        QCOMPARE(r.notesEs, QStringLiteral("Rápido."));

        // De otra plataforma: no vale aquí.
        r = hexcore::parseEngineManifest(manifest("1", "plan9-arm", {fileEntry("helios_runtime.exe", m_exe)}), base,
                                         m_platform, &error);
        QVERIFY(r.version.isEmpty());
        QVERIFY(error.contains(QStringLiteral("plan9-arm")));
        // Un nombre con carpetas, el ejecutable que no está, una versión que no es un nombre.
        r = hexcore::parseEngineManifest(manifest("1", m_platform.toLatin1(), {fileEntry("../x.dll", m_dll),
                                                                              fileEntry("helios_runtime.exe", m_exe)}),
                                         base, m_platform, &error);
        QVERIFY(r.version.isEmpty());
        r = hexcore::parseEngineManifest(manifest("1", m_platform.toLatin1(), {fileEntry("a.dll", m_dll)}), base,
                                         m_platform, &error);
        QVERIFY(r.version.isEmpty());
        r = hexcore::parseEngineManifest(manifest("../1", m_platform.toLatin1(), {fileEntry("helios_runtime.exe", m_exe)}),
                                         base, m_platform, &error);
        QVERIFY(r.version.isEmpty());
        r = hexcore::parseEngineManifest("{\"format\": \"hex-catalog\", \"version\": 1}", base, m_platform, &error);
        QVERIFY(r.version.isEmpty());
        QVERIFY(!error.isEmpty());
    }

    void instalaElMotor() {
        auto engines = manager(QStringLiteral("instala"));
        QCOMPARE(engines->installedVersion(), QString());
        QVERIFY(engines->updateAvailable());
        QCOMPARE(engines->available().value(QStringLiteral("version")).toString(), QStringLiteral("2026.12.05"));
        QSignalSpy installed(engines.get(), &EngineManager::installed);
        engines->install();
        QTRY_COMPARE(engines->state(), QStringLiteral("installed"));
        QCOMPARE(installed.size(), 1);
        const QString dir = QDir(engines->folder()).filePath(QStringLiteral("2026.12.05"));
        QCOMPARE(QDir::fromNativeSeparators(installed.at(0).at(1).toString()),
                 QDir(dir).filePath(QStringLiteral("helios_runtime.exe")));
        QFile exe(QDir(dir).filePath(QStringLiteral("helios_runtime.exe")));
        QVERIFY(exe.open(QIODevice::ReadOnly));
        QCOMPARE(exe.readAll(), m_exe);
        // En Linux, además, se puede ejecutar.
        QVERIFY(QFileInfo(exe.fileName()).isExecutable());
        QVERIFY(QFile::exists(QDir(dir).filePath(QStringLiteral("engine.json"))));
        QVERIFY(!QFile::exists(QDir(dir).filePath(QStringLiteral("cublas64_13.dll.part"))));
        QCOMPARE(engines->installedVersion(), QStringLiteral("2026.12.05"));
        QVERIFY(!engines->updateAvailable());
        QCOMPARE(engines->received(), engines->total());

        // Otro gestor sobre la misma carpeta lo ve instalado sin bajar nada.
        EngineManager again;
        again.setFolder(engines->folder());
        QCOMPARE(again.installedVersion(), QStringLiteral("2026.12.05"));
        QCOMPARE(QDir::fromNativeSeparators(again.installedRuntime()), QDir(dir).filePath(QStringLiteral("helios_runtime.exe")));

        // Sale una versión nueva: se ofrece como actualización y se instala al lado.
        m_server.files.insert("/releases/latest/download/engine.json", release("2026.12.20"));
        engines->check();
        QTRY_COMPARE(engines->available().value(QStringLiteral("version")).toString(), QStringLiteral("2026.12.20"));
        QVERIFY(engines->updateAvailable());
        engines->install();
        QTRY_COMPARE(engines->installedVersion(), QStringLiteral("2026.12.20"));
        QVERIFY(QFile::exists(QDir(dir).filePath(QStringLiteral("engine.json"))));

        // La vieja sobra, salvo que sea la que se está usando. Lo que no
        // instaló Hex (otra carpeta, una instalación a medias) no cuenta.
        const QString newDir = QDir(engines->folder()).filePath(QStringLiteral("2026.12.20"));
        QVERIFY(QDir(engines->folder()).mkpath(QStringLiteral("mis-cosas")));
        QVERIFY(QDir(engines->folder()).mkpath(QStringLiteral("2026.12.01")));
        for (const char* other : {"mis-cosas/nota.txt", "2026.12.01/cublas64_13.dll.part"}) {
            QFile file(QDir(engines->folder()).filePath(QString::fromLatin1(other)));
            QVERIFY(file.open(QIODevice::WriteOnly) && file.write("x") == 1);
        }
        QCOMPARE(engines->oldVersionFolders({}), QStringList{dir});
        const QString oldExe = QDir::toNativeSeparators(QDir(dir).filePath(QStringLiteral("helios_runtime.exe")));
        QVERIFY(engines->oldVersionFolders({oldExe}).isEmpty());
        engines->removeOldVersions({oldExe});
        engines->waitForRemovals();
        QVERIFY(QFile::exists(QDir(dir).filePath(QStringLiteral("engine.json"))));
        // (la prueba tenía abierto el ejecutable viejo: en Windows, como un
        // motor en marcha, no se deja borrar y la carpeta conserva su marca.)
        exe.close();
        engines->removeOldVersions({QDir(newDir).filePath(QStringLiteral("helios_runtime.exe"))});
        engines->waitForRemovals();
        QVERIFY(!QFileInfo::exists(dir));
        QVERIFY(QFile::exists(QDir(newDir).filePath(QStringLiteral("helios_runtime.exe"))));
        QVERIFY(QFile::exists(QDir(newDir).filePath(QStringLiteral("engine.json"))));
        QVERIFY(QFile::exists(QDir(engines->folder()).filePath(QStringLiteral("mis-cosas/nota.txt"))));
        QVERIFY(QFile::exists(QDir(engines->folder()).filePath(QStringLiteral("2026.12.01/cublas64_13.dll.part"))));
        QCOMPARE(engines->installedVersion(), QStringLiteral("2026.12.20"));
        QVERIFY(engines->oldVersionFolders({}).isEmpty());
    }

    void sigueDondeSeQuedo() {
        auto engines = manager(QStringLiteral("sigue"));
        // El segundo fichero se corta a medias: lo bajado se guarda.
        m_server.cutAt = 120000;
        engines->install();
        QTRY_COMPARE(engines->state(), QStringLiteral("paused"));
        QVERIFY(!engines->error().isEmpty());
        QCOMPARE(engines->installedVersion(), QString());
        m_server.cutAt = -1;
        m_server.requests.clear();
        engines->install();
        QTRY_COMPARE(engines->state(), QStringLiteral("installed"));
        // El primero ya estaba entero y el segundo siguió con Range.
        bool resumed = false;
        for (const QByteArray& request : std::as_const(m_server.requests))
            resumed = resumed || request.toLower().contains("range: bytes=");
        QVERIFY(resumed);
        const QString dll = QDir(engines->folder()).filePath(QStringLiteral("2026.12.05/cublas64_13.dll"));
        QFile file(dll);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), m_dll);

        // Un gestor nuevo con lo bajado a medias lo enseña en pausa.
        m_server.cutAt = 50000;
        auto other = manager(QStringLiteral("pausa"));
        other->install();
        QTRY_COMPARE(other->state(), QStringLiteral("paused"));
        m_server.cutAt = -1;
        auto reopened = manager(QStringLiteral("pausa"));
        QCOMPARE(reopened->state(), QStringLiteral("paused"));
        QVERIFY(reopened->received() > 0);
    }

    // Al seguir, el servidor no hace caso del trozo pedido y lo manda entero:
    // se empieza de cero, sin pegar lo nuevo detrás de lo que había.
    void elServidorNoHaceCasoDelTrozo() {
        auto engines = manager(QStringLiteral("entero"));
        m_server.cutAt = 120000;
        engines->install();
        QTRY_COMPARE(engines->state(), QStringLiteral("paused"));
        m_server.cutAt = -1;
        m_server.ignoreRange = true;
        m_server.requests.clear();
        engines->install();
        QTRY_COMPARE(engines->state(), QStringLiteral("installed"));
        bool asked = false;
        for (const QByteArray& request : std::as_const(m_server.requests))
            asked = asked || request.toLower().contains("range: bytes=");
        QVERIFY(asked);
        QFile file(QDir(engines->folder()).filePath(QStringLiteral("2026.12.05/cublas64_13.dll")));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), m_dll);
    }

    void tiraLoQueNoCuadra() {
        // El servidor da otro contenido que el del manifiesto.
        m_server.files.insert("/releases/latest/download/cublas64_13.dll", body(350000, 9));
        auto engines = manager(QStringLiteral("malo"));
        engines->install();
        QTRY_COMPARE(engines->state(), QStringLiteral("failed"));
        QVERIFY(engines->error().contains(QStringLiteral("cublas64_13.dll")));
        const QString dir = QDir(engines->folder()).filePath(QStringLiteral("2026.12.05"));
        QVERIFY(!QFile::exists(QDir(dir).filePath(QStringLiteral("cublas64_13.dll"))));
        QVERIFY(!QFile::exists(QDir(dir).filePath(QStringLiteral("cublas64_13.dll.part"))));
        QVERIFY(!QFile::exists(QDir(dir).filePath(QStringLiteral("engine.json"))));
        QCOMPARE(engines->installedVersion(), QString());
    }

    void sinManifiesto() {
        m_server.files.remove("/releases/latest/download/engine.json");
        EngineManager engines;
        engines.setFolder(m_dir.filePath(QStringLiteral("nada")));
        engines.setManifestUrl(QUrl(m_server.url(QStringLiteral("/releases/latest/download/engine.json"))));
        engines.check();
        QTRY_COMPARE(engines.manifestState(), QStringLiteral("error"));
        QVERIFY(!engines.manifestError().isEmpty());
        QVERIFY(!engines.updateAvailable());
    }

    // El motor publicado de verdad (GitHub, unos 560 MB). Solo con HEXCORE_ENGINE_REAL=1.
    void instalaElPublicado() {
        if (qEnvironmentVariable("HEXCORE_ENGINE_REAL") != QLatin1String("1"))
            QSKIP("HEXCORE_ENGINE_REAL=1 para bajar el motor publicado");
        QTemporaryDir dir;
        EngineManager engines;
        engines.setFolder(dir.filePath(QStringLiteral("engine")));
        engines.setManifestUrl(QUrl(hexcore::defaultEngineManifest()));
        engines.check();
        QTRY_COMPARE_WITH_TIMEOUT(engines.manifestState(), QStringLiteral("ready"), 30000);
        qInfo() << "publicado" << engines.available();
        engines.install();
        QTRY_VERIFY_WITH_TIMEOUT(engines.state() == QLatin1String("installed") || engines.state() == QLatin1String("failed")
                                     || engines.state() == QLatin1String("paused"),
                                 1800000);
        QVERIFY2(engines.state() == QLatin1String("installed"), qPrintable(engines.error()));
        QVERIFY(QFileInfo(engines.installedRuntime()).isFile());
        QVERIFY(QFileInfo(engines.installedRuntime()).isExecutable());
        qInfo() << "instalado en" << engines.installedRuntime();
        // Para mirarlo luego a mano (HEXCORE_ENGINE_KEEP=1).
        dir.setAutoRemove(qEnvironmentVariable("HEXCORE_ENGINE_KEEP") != QLatin1String("1"));
    }

    void losAjustesDicenDondeVa() {
        hexcore::Settings settings;
        QCOMPARE(settings.engineFolder(), QString());
        QCOMPARE(settings.engineManifest(), hexcore::defaultEngineManifest());
        settings.open(m_dir.filePath(QStringLiteral("ajustes/settings.ini")));
        QCOMPARE(QDir::fromNativeSeparators(settings.engineFolder()), m_dir.filePath(QStringLiteral("ajustes/engine")));
        QSignalSpy changed(&settings, &hexcore::Settings::engineSourceChanged);
        settings.setEngineManifest(QStringLiteral(" https://example.org/e.json "));
        QCOMPARE(settings.engineManifest(), QStringLiteral("https://example.org/e.json"));
        QCOMPARE(changed.size(), 1);
        hexcore::Settings reread;
        reread.open(m_dir.filePath(QStringLiteral("ajustes/settings.ini")));
        QCOMPARE(reread.engineManifest(), QStringLiteral("https://example.org/e.json"));
    }
};

QTEST_GUILESS_MAIN(EngineManagerTest)
#include "test_engine_manager.moc"
