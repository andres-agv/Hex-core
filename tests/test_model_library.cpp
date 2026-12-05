#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>

#include "hexcore/model_library.hpp"
#include "hexcore/settings.hpp"

using hexcore::CatalogModel;
using hexcore::ModelLibrary;

namespace {

// Un servidor de ficheros de mentira en este equipo, que entiende «Range» como
// Hugging Face. `ignoreRange`: contesta siempre entero. `cutAt`: corta la
// conexión tras mandar esos bytes del cuerpo.
class FileServer : public QTcpServer {
public:
    QHash<QByteArray, QByteArray> files;
    QList<QByteArray> requests;
    bool ignoreRange = false;
    qint64 cutAt = -1;

    FileServer() {
        listen(QHostAddress::LocalHost);
        connect(this, &QTcpServer::newConnection, this, [this] {
            QTcpSocket* socket = nextPendingConnection();
            connect(socket, &QTcpSocket::readyRead, socket, [this, socket] {
                QByteArray data = socket->property("data").toByteArray() + socket->readAll();
                socket->setProperty("data", data);
                if (!data.contains("\r\n\r\n"))
                    return;
                requests.append(data);
                const QByteArray path = data.split(' ').value(1);
                if (!files.contains(path)) {
                    socket->write("HTTP/1.1 404 X\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                    socket->disconnectFromHost();
                    return;
                }
                const QByteArray body = files.value(path);
                qint64 from = 0;
                const qsizetype at = data.toLower().indexOf("range: bytes=");
                if (at >= 0 && !ignoreRange)
                    from = data.mid(at + 13, data.indexOf('-', at + 13) - at - 13).toLongLong();
                QByteArray head;
                if (from >= body.size() && from > 0) {
                    socket->write("HTTP/1.1 416 X\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                    socket->disconnectFromHost();
                    return;
                }
                QByteArray part = body.mid(from);
                if (from > 0)
                    head = "HTTP/1.1 206 X\r\nContent-Range: bytes " + QByteArray::number(from) + '-' +
                           QByteArray::number(body.size() - 1) + '/' + QByteArray::number(body.size()) + "\r\n";
                else
                    head = "HTTP/1.1 200 X\r\n";
                head += "Content-Type: application/octet-stream\r\nContent-Length: " + QByteArray::number(part.size()) +
                        "\r\nConnection: close\r\n\r\n";
                if (cutAt >= 0)
                    part = part.left(cutAt);
                socket->write(head + part);
                socket->disconnectFromHost();
            });
            connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        });
    }
    QString url(const QString& path) const {
        return QStringLiteral("http://127.0.0.1:%1%2").arg(serverPort()).arg(path);
    }
};

QByteArray sha(const QByteArray& data) {
    return QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex();
}

QByteArray body(int size) {
    QByteArray data(size, Qt::Uninitialized);
    for (int i = 0; i < size; ++i)
        data[i] = char((i * 7 + i / 255) & 0xff);
    return data;
}

QByteArray catalog(const QByteArray& file, qint64 size, const QByteArray& sum) {
    return "{\"format\": \"hex-catalog\", \"version\": 1, \"models\": [\n"
        "        {\"id\": \"tiny\", \"name\": \"Tiny\", \"family\": \"test\", \"about\": {\"en\": \"A tiny one.\", \"es\": \"Uno pequeño.\"},\n"
        "         \"parameters\": \"1M\", \"quantization\": \"hq4\", \"vision\": true, \"tools\": true, \"memory_gb\": 1.5,\n"
        "         \"file\": \"" + file + "\", \"size\": " + QByteArray::number(size) + ", \"sha256\": \"" + sum + "\"}]}";
}

QVariantMap entry(const ModelLibrary& library, const QString& id) {
    for (const QVariant& value : library.catalog())
        if (value.toMap().value(QStringLiteral("id")).toString() == id)
            return value.toMap();
    return {};
}

}

class ModelLibraryTest : public QObject {
    Q_OBJECT

    QTemporaryDir m_dir;
    FileServer m_server;
    QByteArray m_model = body(300000);

    // Una biblioteca sobre una carpeta vacía y el catálogo del servidor, ya leído.
    std::unique_ptr<ModelLibrary> library(const QString& sub) {
        auto lib = std::make_unique<ModelLibrary>();
        lib->setProgressInterval(0);
        lib->setFolder(m_dir.filePath(sub));
        QDir().mkpath(lib->folder());
        lib->setCatalogUrl(QUrl(m_server.url(QStringLiteral("/repo/resolve/main/catalog.json"))));
        lib->refreshCatalog();
        [&] { QTRY_COMPARE(lib->catalogState(), QStringLiteral("ready")); }();
        return lib;
    }

private slots:
    void init() {
        m_server.files.clear();
        m_server.requests.clear();
        m_server.ignoreRange = false;
        m_server.cutAt = -1;
        m_server.files.insert("/repo/resolve/main/catalog.json", catalog("tiny.hnf", m_model.size(), sha(m_model)));
        m_server.files.insert("/repo/resolve/main/tiny.hnf", m_model);
    }

    void leeElCatalogo() {
        QString error;
        int skipped = -1;
        const QByteArray json = "{\"format\": \"hex-catalog\", \"version\": 1, \"models\": [\n"
        "            {\"id\": \"a\", \"name\": \"A\", \"file\": \"a.hnf\", \"size\": 10, \"sha256\": \"" + QByteArray(64, 'a') + "\"},\n"
        "            {\"id\": \"b\", \"name\": \"B\", \"file\": \"../b.hnf\", \"size\": 10, \"sha256\": \"" + QByteArray(64, 'a') + "\"},\n"
        "            {\"id\": \"c\", \"name\": \"C\", \"file\": \"c.hnf\", \"size\": 10, \"sha256\": \"corta\"},\n"
        "            {\"id\": \"a\", \"name\": \"Otra A\", \"file\": \"a2.hnf\", \"size\": 10, \"sha256\": \"" + QByteArray(64, 'a') + "\"},\n"
        "            {\"id\": \"d\", \"name\": \"D\", \"file\": \"d.hnf\", \"size\": 0, \"sha256\": \"" + QByteArray(64, 'a') + "\"},\n"
        "            {\"id\": \"e\", \"name\": \"E\", \"file\": \"e.hnf\", \"size\": 5, \"sha256\": \"" + QByteArray(64, 'b') + "\",\n"
        "             \"url\": \"https://cdn.example.org/e.hnf\", \"about\": \"Igual en los dos\"}]}";
        const QList<CatalogModel> models =
            hexcore::parseCatalog(json, QUrl("https://huggingface.co/x/y/resolve/main/catalog.json"), &error, &skipped);
        QVERIFY(error.isEmpty());
        QCOMPARE(skipped, 4);
        QCOMPARE(models.size(), 2);
        QCOMPARE(models[0].url, QUrl("https://huggingface.co/x/y/resolve/main/a.hnf"));
        QCOMPARE(models[1].url, QUrl("https://cdn.example.org/e.hnf"));
        QCOMPARE(models[1].aboutEs, QStringLiteral("Igual en los dos"));
    }

    void unCatalogoQueNoLoEs() {
        QString error;
        QVERIFY(hexcore::parseCatalog("{\"models\": []}", {}, &error).isEmpty());
        QVERIFY(!error.isEmpty());
        QVERIFY(hexcore::parseCatalog("no es json", {}, &error).isEmpty());
        QVERIFY(!error.isEmpty());
        QVERIFY(hexcore::parseCatalog("{\"format\": \"hex-catalog\", \"version\": 2, \"models\": []}", {}, &error).isEmpty());
        QVERIFY(error.contains(QStringLiteral("newer")));
    }

    void nombresDeFichero() {
        QVERIFY(hexcore::isModelFileName(QStringLiteral("gemma4_e4b-q4.hnf")));
        QVERIFY(!hexcore::isModelFileName(QStringLiteral("../x.hnf")));
        QVERIFY(!hexcore::isModelFileName(QStringLiteral("a/x.hnf")));
        QVERIFY(!hexcore::isModelFileName(QStringLiteral("x.exe")));
        QVERIFY(!hexcore::isModelFileName(QStringLiteral(".hnf")));
    }

    void bajaUnModelo() {
        auto lib = library(QStringLiteral("entero"));
        QCOMPARE(entry(*lib, "tiny").value("state").toString(), QStringLiteral("available"));
        QCOMPARE(entry(*lib, "tiny").value("vision").toBool(), true);
        QSignalSpy done(lib.get(), &ModelLibrary::downloaded);
        lib->download(QStringLiteral("tiny"));
        QTRY_COMPARE(done.size(), 1);
        const QString path = done.first().at(1).toString();
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), m_model);
        QVERIFY(!QFile::exists(path + ".part"));
        QCOMPARE(entry(*lib, "tiny").value("state").toString(), QStringLiteral("installed"));
        QCOMPARE(lib->installed().size(), 1);
        QCOMPARE(lib->installed().first().toMap().value("catalogName").toString(), QStringLiteral("Tiny"));
    }

    void sigueDondeSeQuedo() {
        auto lib = library(QStringLiteral("reanudar"));
        QFile part(QDir(lib->folder()).filePath("tiny.hnf.part"));
        QVERIFY(part.open(QIODevice::WriteOnly));
        part.write(m_model.left(120000));
        part.close();
        QCOMPARE(entry(*lib, "tiny").value("state").toString(), QStringLiteral("paused"));
        QCOMPARE(entry(*lib, "tiny").value("received").toLongLong(), 120000);
        QSignalSpy done(lib.get(), &ModelLibrary::downloaded);
        lib->download(QStringLiteral("tiny"));
        QTRY_COMPARE(done.size(), 1);
        QVERIFY(m_server.requests.last().contains("Range: bytes=120000-"));
        QFile file(done.first().at(1).toString());
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), m_model);
    }

    void unServidorSinTrozosEmpiezaDeCero() {
        m_server.ignoreRange = true;
        auto lib = library(QStringLiteral("sin-trozos"));
        QFile part(QDir(lib->folder()).filePath("tiny.hnf.part"));
        QVERIFY(part.open(QIODevice::WriteOnly));
        part.write(m_model.left(5000));
        part.close();
        QSignalSpy done(lib.get(), &ModelLibrary::downloaded);
        lib->download(QStringLiteral("tiny"));
        QTRY_COMPARE(done.size(), 1);
        QFile file(done.first().at(1).toString());
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), m_model);
    }

    void unaHuellaQueNoCoincideSeTira() {
        QByteArray other = m_model;
        other[10] = char(other[10] + 1);
        m_server.files.insert("/repo/resolve/main/tiny.hnf", other);
        auto lib = library(QStringLiteral("huella"));
        lib->download(QStringLiteral("tiny"));
        QTRY_COMPARE(entry(*lib, "tiny").value("state").toString(), QStringLiteral("failed"));
        QVERIFY(!entry(*lib, "tiny").value("error").toString().isEmpty());
        QVERIFY(!QFile::exists(QDir(lib->folder()).filePath("tiny.hnf")));
        QVERIFY(!QFile::exists(QDir(lib->folder()).filePath("tiny.hnf.part")));
    }

    void unCorteGuardaLoBajado() {
        m_server.cutAt = 100000;
        auto lib = library(QStringLiteral("corte"));
        lib->download(QStringLiteral("tiny"));
        QTRY_COMPARE(entry(*lib, "tiny").value("state").toString(), QStringLiteral("paused"));
        QCOMPARE(entry(*lib, "tiny").value("received").toLongLong(), 100000);
        QVERIFY(!entry(*lib, "tiny").value("error").toString().isEmpty());
        // Con la red de vuelta, termina.
        m_server.cutAt = -1;
        QSignalSpy done(lib.get(), &ModelLibrary::downloaded);
        lib->download(QStringLiteral("tiny"));
        QTRY_COMPARE(done.size(), 1);
        QFile file(done.first().at(1).toString());
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), m_model);
    }

    void tirarLoBajado() {
        auto lib = library(QStringLiteral("tirar"));
        QFile part(QDir(lib->folder()).filePath("tiny.hnf.part"));
        QVERIFY(part.open(QIODevice::WriteOnly));
        part.write("abc");
        part.close();
        lib->discard(QStringLiteral("tiny"));
        QVERIFY(!part.exists());
        QCOMPARE(entry(*lib, "tiny").value("state").toString(), QStringLiteral("available"));
    }

    void sinCatalogoOConUnoQueNoEsta() {
        ModelLibrary lib;
        lib.refreshCatalog();
        QCOMPARE(lib.catalogState(), QStringLiteral("error"));
        lib.setCatalogUrl(QUrl(m_server.url(QStringLiteral("/no-hay.json"))));
        lib.refreshCatalog();
        QTRY_COMPARE(lib.catalogState(), QStringLiteral("error"));
        QVERIFY(lib.catalog().isEmpty());
    }

    void borrarUnModelo() {
        auto lib = library(QStringLiteral("borrar"));
        QFile model(QDir(lib->folder()).filePath("viejo.hnf"));
        QVERIFY(QDir().mkpath(lib->folder()));
        QVERIFY(model.open(QIODevice::WriteOnly));
        model.write("x");
        model.close();
        lib->refreshInstalled();
        QCOMPARE(lib->installed().size(), 1);
        QVERIFY(!lib->remove(QStringLiteral("../viejo.hnf")).isEmpty());
        QVERIFY(lib->remove(QStringLiteral("viejo.hnf")).isEmpty());
        QVERIFY(!model.exists());
        QCOMPARE(lib->installed().size(), 0);
        QVERIFY(!lib->remove(QStringLiteral("viejo.hnf")).isEmpty());
    }

    void losAjustesGuardanCarpetaYCatalogo() {
        QTemporaryDir dir;
        {
            hexcore::Settings settings;
            settings.open(dir.filePath("settings.ini"));
            QCOMPARE(settings.modelsFolder(), QDir::toNativeSeparators(QDir(dir.path()).filePath("models")));
            QCOMPARE(settings.catalogUrl(), QString::fromLatin1(hexcore::Settings::kDefaultCatalog));
            settings.setModelsFolder(dir.filePath("otros"));
            settings.setCatalogUrl(QStringLiteral(" https://example.org/catalog.json "));
        }
        hexcore::Settings settings;
        settings.open(dir.filePath("settings.ini"));
        QCOMPARE(settings.modelsFolder(), QDir::toNativeSeparators(dir.filePath("otros")));
        QCOMPARE(settings.catalogUrl(), QStringLiteral("https://example.org/catalog.json"));
        hexcore::Settings memory;
        QVERIFY(memory.modelsFolder().isEmpty());
    }
};

QTEST_GUILESS_MAIN(ModelLibraryTest)
#include "test_model_library.moc"
