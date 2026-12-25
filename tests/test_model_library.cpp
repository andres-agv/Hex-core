#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>

#include "file_server.hpp"
#include "hexcore/gpu_info.hpp"
#include "hexcore/model_library.hpp"
#include "hexcore/settings.hpp"

using hexcore::CatalogModel;
using hexcore::ModelLibrary;
using testing::FileServer;

namespace {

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

// Una variante (por su clave) con los datos de su modelo encima.
QVariantMap entry(const ModelLibrary& library, const QString& key) {
    for (const QVariant& value : library.catalog()) {
        const QVariantMap model = value.toMap();
        for (const QVariant& item : model.value(QStringLiteral("variants")).toList()) {
            QVariantMap variant = item.toMap();
            if (variant.value(QStringLiteral("key")).toString() != key)
                continue;
            QVariantMap merged = model;
            for (auto it = variant.cbegin(); it != variant.cend(); ++it)
                merged.insert(it.key(), it.value());
            return merged;
        }
    }
    return {};
}

QVariantMap modelEntry(const ModelLibrary& library, const QString& id) {
    for (const QVariant& value : library.catalog())
        if (value.toMap().value(QStringLiteral("id")).toString() == id)
            return value.toMap();
    return {};
}

QByteArray fileFields(const QByteArray& file, qint64 size, const QByteArray& sum) {
    return "\"file\": \"" + file + "\", \"size\": " + QByteArray::number(size) + ", \"sha256\": \"" + sum + "\"";
}

const qint64 GB = 1024LL * 1024 * 1024;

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
        m_server.holdAt = -1;
        m_server.release();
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
        QCOMPARE(models[0].variants.size(), 1);
        QVERIFY(models[0].variants.first().id.isEmpty());
        QCOMPARE(models[0].variants.first().url, QUrl("https://huggingface.co/x/y/resolve/main/a.hnf"));
        QCOMPARE(models[1].variants.first().url, QUrl("https://cdn.example.org/e.hnf"));
        QCOMPARE(models[1].aboutEs, QStringLiteral("Igual en los dos"));
    }

    // Un modelo con variantes: cada una con su fichero; lo común se hereda y
    // una variante mal hecha se salta sola.
    void leeLasVariantes() {
        const QByteArray a = QByteArray(64, 'a');
        const QByteArray json = "{\"format\": \"hex-catalog\", \"version\": 1, \"models\": [\n"
            "  {\"id\": \"q9\", \"name\": \"Qwen 3.5 9B\", \"quantization\": \"HQ44\", \"memory_gb\": 9,\n"
            "   " + fileFields("viejo.hnf", 7, a) + ",\n"
            "   \"variants\": [\n"
            "    {\"id\": \"8gb\", \"name\": {\"en\": \"For 8 GB\", \"es\": \"Para 8 GB\"}, \"vram_gb\": 8,\n"
            "     \"recipe\": \"todo=hq44,head=hq44\", " + fileFields("q9-hq4.hnf", 10, a) + "},\n"
            "    {\"id\": \"12gb\", \"name\": \"12 GB\", \"vram_gb\": 12, \"quantization\": \"HQ8K + HQ54\",\n"
            "     \"recipe\": \"todo=hq8k,experts=hq54\", \"url\": \"https://cdn.example.org/q9.hnf\", " + fileFields("q9-hq8.hnf", 20, a) + "},\n"
            "    {\"id\": \"8gb\", \"name\": \"Repetida\", " + fileFields("q9-otra.hnf", 10, a) + "},\n"
            "    {\"id\": \"mismo\", \"name\": \"Mismo fichero\", " + fileFields("q9-hq4.hnf", 10, a) + "},\n"
            "    {\"id\": \"a/b\", \"name\": \"Con barra\", " + fileFields("q9-barra.hnf", 10, a) + "},\n"
            "    {\"id\": \"sin\", \"name\": \"Sin huella\", \"file\": \"q9-sin.hnf\", \"size\": 10}]},\n"
            "  {\"id\": \"vacio\", \"name\": \"Sin variantes buenas\", \"variants\": [{\"id\": \"x\"}]},\n"
            "  {\"id\": \"otro\", \"name\": \"Otro con el mismo fichero\", " + fileFields("q9-hq8.hnf", 20, a) + "},\n"
            "  {\"id\": \"viejo\", \"name\": \"Como antes\", \"quantization\": \"hq8k\", \"vram_gb\": 6, " + fileFields("viejo.hnf", 7, a) + "}]}";
        QString error;
        int skipped = -1;
        const QList<CatalogModel> models =
            hexcore::parseCatalog(json, QUrl("https://huggingface.co/x/y/resolve/main/catalog.json"), &error, &skipped);
        QVERIFY(error.isEmpty());
        QCOMPARE(skipped, 7);
        QCOMPARE(models.size(), 2);
        const CatalogModel& q9 = models[0];
        QCOMPARE(q9.variants.size(), 2);
        QCOMPARE(hexcore::variantKey(q9, q9.variants[0]), QStringLiteral("q9/8gb"));
        QCOMPARE(q9.variants[0].nameEs, QStringLiteral("Para 8 GB"));
        QCOMPARE(q9.variants[0].quantization, QStringLiteral("hq4"));   // heredada y abreviada
        QCOMPARE(q9.variants[0].recipe, QStringLiteral("todo=hq4,head=hq4"));
        QCOMPARE(q9.variants[0].memoryGb, 9.0);
        QCOMPARE(q9.variants[0].url, QUrl("https://huggingface.co/x/y/resolve/main/q9-hq4.hnf"));
        QCOMPARE(q9.variants[1].nameEs, QStringLiteral("12 GB"));
        QCOMPARE(q9.variants[1].quantization, QStringLiteral("hq8 + hq5"));
        QCOMPARE(q9.variants[1].recipe, QStringLiteral("todo=hq8,experts=hq5"));
        QCOMPARE(q9.variants[1].url, QUrl("https://cdn.example.org/q9.hnf"));
        // El de antes, sin variantes, sigue valiendo con el fichero de arriba.
        QCOMPARE(models[1].id, QStringLiteral("viejo"));
        QCOMPARE(models[1].variants.size(), 1);
        QCOMPARE(hexcore::variantKey(models[1], models[1].variants[0]), QStringLiteral("viejo"));
        QCOMPARE(models[1].variants[0].quantization, QStringLiteral("hq8"));
        QCOMPARE(models[1].variants[0].vramGb, 6.0);
    }

    void abreviaLosEscalones() {
        QCOMPARE(hexcore::shortQuantization(QStringLiteral("HQ44 + HQ8K")), QStringLiteral("hq4 + hq8"));
        QCOMPARE(hexcore::shortQuantization(QStringLiteral("hq54")), QStringLiteral("hq5"));
        QCOMPARE(hexcore::shortQuantization(QStringLiteral("hq52")), QStringLiteral("hq5"));
        QCOMPARE(hexcore::shortQuantization(QStringLiteral("hq8 GPTQ")), QStringLiteral("hq8 GPTQ"));
        QCOMPARE(hexcore::shortQuantization(QStringLiteral("todo=hq8k,head=hq44,experts=hq44,ple=iq4nl")),
                 QStringLiteral("todo=hq8,head=hq4,experts=hq4,ple=iq4nl"));
        QCOMPARE(hexcore::shortQuantization(QStringLiteral("compacto")), QStringLiteral("compacto"));
    }

    void recomiendaSegunLaVram() {
        CatalogModel model;
        model.id = QStringLiteral("m");
        for (double gb : {12.0, 8.0, 24.0}) {
            hexcore::CatalogVariant v;
            v.vramGb = gb;
            model.variants.append(v);
        }
        bool fits = true;
        QCOMPARE(hexcore::recommendedVariant(model, 0, &fits), -1);
        QVERIFY(!fits);
        // Una tarjeta de 8 GB anuncia algo menos: cuenta como de 8.
        QCOMPARE(hexcore::recommendedVariant(model, 8188LL * 1024 * 1024, &fits), 1);
        QVERIFY(fits);
        QCOMPARE(hexcore::recommendedVariant(model, 12 * GB, &fits), 0);
        QCOMPARE(hexcore::recommendedVariant(model, 16 * GB, &fits), 0);
        QCOMPARE(hexcore::recommendedVariant(model, 32 * GB, &fits), 2);
        // Ninguna cabe: la más pequeña, avisando.
        QCOMPARE(hexcore::recommendedVariant(model, 6 * GB, &fits), 1);
        QVERIFY(!fits);
        // Sin VRAM en las variantes no se recomienda nada.
        for (auto& v : model.variants)
            v.vramGb = 0;
        QCOMPARE(hexcore::recommendedVariant(model, 8 * GB, &fits), -1);
    }

    // Con variantes se baja la elegida, a su fichero; la recomendada sale marcada.
    void bajaUnaVariante() {
        const QByteArray small = body(1000);
        const QByteArray big = body(2000);
        m_server.files.insert("/repo/resolve/main/catalog.json",
            "{\"format\": \"hex-catalog\", \"version\": 1, \"models\": [{\"id\": \"q9\", \"name\": \"Q9\", \"variants\": [\n"
            "  {\"id\": \"8gb\", \"name\": {\"en\": \"For 8 GB\", \"es\": \"Para 8 GB\"}, \"vram_gb\": 8, " + fileFields("q9-8.hnf", small.size(), sha(small)) + "},\n"
            "  {\"id\": \"12gb\", \"name\": {\"en\": \"For 12 GB\", \"es\": \"Para 12 GB\"}, \"vram_gb\": 12, " + fileFields("q9-12.hnf", big.size(), sha(big)) + "}]}]}");
        m_server.files.insert("/repo/resolve/main/q9-8.hnf", small);
        m_server.files.insert("/repo/resolve/main/q9-12.hnf", big);
        auto lib = library(QStringLiteral("variantes"));
        QCOMPARE(modelEntry(*lib, "q9").value("preferred").toString(), QStringLiteral("q9/8gb"));
        QVERIFY(!entry(*lib, "q9/12gb").value("recommended").toBool());
        QSignalSpy gpu(lib.get(), &ModelLibrary::gpuChanged);
        lib->setGpu(QStringLiteral("Tarjeta"), 12 * GB);
        QCOMPARE(gpu.size(), 1);
        QCOMPARE(lib->vramGb(), 12.0);
        QVERIFY(entry(*lib, "q9/12gb").value("recommended").toBool());
        QVERIFY(modelEntry(*lib, "q9").value("fits").toBool());
        QCOMPARE(modelEntry(*lib, "q9").value("preferred").toString(), QStringLiteral("q9/12gb"));
        // Se baja la otra: pasa a ser la que se enseña, y solo ella está bajada.
        QSignalSpy done(lib.get(), &ModelLibrary::downloaded);
        lib->download(QStringLiteral("q9/8gb"));
        QTRY_COMPARE(done.size(), 1);
        QCOMPARE(done.first().at(0).toString(), QStringLiteral("q9/8gb"));
        QVERIFY(done.first().at(1).toString().endsWith(QStringLiteral("q9-8.hnf")));
        QCOMPARE(entry(*lib, "q9/8gb").value("state").toString(), QStringLiteral("installed"));
        QCOMPARE(entry(*lib, "q9/12gb").value("state").toString(), QStringLiteral("available"));
        QCOMPARE(modelEntry(*lib, "q9").value("preferred").toString(), QStringLiteral("q9/8gb"));
        QCOMPARE(lib->installed().size(), 1);
        const QVariantMap installed = lib->installed().first().toMap();
        QCOMPARE(installed.value("catalogName").toString(), QStringLiteral("Q9"));
        QCOMPARE(installed.value("variantEs").toString(), QStringLiteral("Para 8 GB"));
        // Una clave que no es del catálogo no hace nada.
        lib->download(QStringLiteral("q9"));
        lib->download(QStringLiteral("q9/16gb"));
        QCOMPARE(entry(*lib, "q9/12gb").value("state").toString(), QStringLiteral("available"));
    }

    // Mientras baja, lo que avanza se avisa aparte: el catálogo solo cambia
    // cuando cambia un estado, por grande que sea el fichero.
    void elProgresoNoEsUnCambioDeCatalogo() {
        const QByteArray big = body(6 * 1024 * 1024);
        m_server.files.insert("/repo/resolve/main/catalog.json",
            "{\"format\": \"hex-catalog\", \"version\": 1, \"models\": [{\"id\": \"gordo\", \"name\": \"Gordo\", "
            + fileFields("gordo.hnf", big.size(), sha(big)) + "}]}");
        m_server.files.insert("/repo/resolve/main/gordo.hnf", big);
        auto lib = library(QStringLiteral("progreso"));
        lib->setProgressInterval(0);
        QSignalSpy catalog(lib.get(), &ModelLibrary::catalogChanged);
        QSignalSpy progress(lib.get(), &ModelLibrary::progressChanged);
        qint64 seen = 0;
        connect(lib.get(), &ModelLibrary::progressChanged, this, [&] {
            seen = qMax(seen, lib->progress().value(QStringLiteral("gordo")).toLongLong());
        });
        QSignalSpy done(lib.get(), &ModelLibrary::downloaded);
        lib->download(QStringLiteral("gordo"));
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 20000);
        QVERIFY2(catalog.size() <= 6, qPrintable(QString::number(catalog.size())));
        QVERIFY2(progress.size() > catalog.size(), qPrintable(QStringLiteral("%1 / %2").arg(progress.size()).arg(catalog.size())));
        QVERIFY(seen > 0);
        // Al acabar ya no hay nada bajando, y el catálogo dice que está.
        QVERIFY(lib->progress().isEmpty());
        QCOMPARE(entry(*lib, "gordo").value("state").toString(), QStringLiteral("installed"));
    }

    // El catálogo cambia a media descarga y ya no trae esa variante: la
    // descarga acaba igual, con la variante con la que empezó (antes se
    // quedaba «descargando» para siempre).
    // Lo que contesta nvidia-smi: gana la de más memoria; lo que no es una
    // tarjeta no cuenta.
    void laTarjetaDeMasMemoria() {
        const hexcore::GpuInfo best = hexcore::bestOfNvidiaSmi(QStringLiteral(
            "NVIDIA GeForce GTX 1050, 2048\r\nNVIDIA RTX A4000, Ada, 16376\nsin coma\nRara, muchos\n\n"));
        QCOMPARE(best.name, QStringLiteral("NVIDIA RTX A4000, Ada"));
        QCOMPARE(best.vramBytes, qint64(16376) * 1024 * 1024);
        QCOMPARE(hexcore::bestOfNvidiaSmi(QStringLiteral("No devices were found\n")).vramBytes, qint64(0));
        // La de este equipo: sin tarjeta no hay nombre, y al revés.
        const hexcore::GpuInfo mine = hexcore::detectGpu();
        QCOMPARE(mine.name.isEmpty(), mine.vramBytes == 0);
    }

    void elCatalogoCambiaAMediaDescarga() {
        const QByteArray big = body(400000);
        const QByteArray withIt = "{\"format\": \"hex-catalog\", \"version\": 1, \"models\": [{\"id\": \"gordo\", "
                                  "\"name\": \"Gordo\", " + fileFields("gordo.hnf", big.size(), sha(big)) + "}]}";
        m_server.files.insert("/repo/resolve/main/catalog.json", withIt);
        m_server.files.insert("/repo/resolve/main/gordo.hnf", big);
        auto lib = library(QStringLiteral("cambia"));
        QSignalSpy done(lib.get(), &ModelLibrary::downloaded);
        // El servidor manda una parte y se queda con el resto.
        m_server.holdAt = 100000;
        lib->download(QStringLiteral("gordo"));
        QTRY_COMPARE(m_server.held(), 1);
        QCOMPARE(entry(*lib, "gordo").value("state").toString(), QStringLiteral("downloading"));
        // Otro catálogo, sin él.
        m_server.files.insert("/repo/resolve/main/catalog.json",
            "{\"format\": \"hex-catalog\", \"version\": 1, \"models\": [{\"id\": \"otro\", \"name\": \"Otro\", "
            + fileFields("otro.hnf", m_model.size(), sha(m_model)) + "}]}");
        lib->refreshCatalog();
        QTRY_VERIFY(!entry(*lib, "otro").isEmpty());
        QVERIFY(entry(*lib, "gordo").isEmpty());
        m_server.release();
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 20000);
        QVERIFY(lib->progress().isEmpty());
        QFile file(done.first().at(1).toString());
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.size(), qint64(big.size()));
        QVERIFY(!QFile::exists(file.fileName() + ".part"));
        QCOMPARE(lib->installed().size(), 1);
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

    // Los modelos de imagen van en `image_models`, una lista hermana: se leen
    // detrás de los de texto, con su tipo, y nunca como modelos de chat.
    void leeLosModelosDeImagen() {
        const QByteArray a = QByteArray(64, 'a');
        const QByteArray json = "{\"format\": \"hex-catalog\", \"version\": 1,\n"
            "  \"image_models\": [\n"
            "    {\"id\": \"flux2-klein-4b\", \"name\": \"FLUX.2 [klein] 4B\", \"parameters\": \"4B\", \"vision\": true, \"tools\": true,\n"
            "     \"variants\": [{\"id\": \"hq8\", \"name\": \"HQ8\", \"quantization\": \"HQ8K\", \"vram_gb\": 12, " + fileFields("flux-hq8.hnf", 20, a) + "},\n"
            "                  {\"id\": \"8gb\", \"name\": {\"en\": \"For 8 GB\", \"es\": \"Para 8 GB\"}, \"vram_gb\": 8, " + fileFields("flux-8.hnf", 10, a) + "}]},\n"
            "    {\"id\": \"mini\", \"name\": \"Repite id de texto\", " + fileFields("otra.hnf", 10, a) + "},\n"
            "    {\"id\": \"dup\", \"name\": \"Repite fichero de texto\", " + fileFields("mini.hnf", 10, a) + "}],\n"
            "  \"models\": [{\"id\": \"mini\", \"name\": \"Mini\", \"vision\": true, \"image_chat\": false, " + fileFields("mini.hnf", 10, a) + "}]}";
        QString error;
        int skipped = -1;
        const QList<CatalogModel> models =
            hexcore::parseCatalog(json, QUrl("https://huggingface.co/x/y/resolve/main/catalog.json"), &error, &skipped);
        QVERIFY(error.isEmpty());
        QCOMPARE(skipped, 2);
        QCOMPARE(models.size(), 2);
        QCOMPARE(models[0].id, QStringLiteral("mini"));
        QCOMPARE(models[0].kind, QStringLiteral("text"));
        QVERIFY(models[0].vision);
        // Este no conviene para pedirle imágenes; si el catálogo no dice nada, sí.
        QVERIFY(!models[0].imageChat);
        QVERIFY(models[1].imageChat);
        const CatalogModel& flux = models[1];
        QCOMPARE(flux.kind, QStringLiteral("image"));
        QCOMPARE(flux.name, QStringLiteral("FLUX.2 [klein] 4B"));
        QVERIFY(!flux.vision && !flux.tools && !flux.thinking);
        QCOMPARE(flux.variants.size(), 2);
        QCOMPARE(flux.variants[0].quantization, QStringLiteral("hq8"));
        QCOMPARE(flux.variants[1].nameEs, QStringLiteral("Para 8 GB"));
        QCOMPARE(flux.variants[1].url, QUrl("https://huggingface.co/x/y/resolve/main/flux-8.hnf"));
        // Con 8 GB se recomienda su variante pequeña, como en los de texto.
        QCOMPARE(hexcore::recommendedVariant(flux, 8 * GB), 1);
    }

    // Los de video, igual en `video_models`: ni ven ni piensan, y no conversan.
    void leeLosModelosDeVideo() {
        const QByteArray a = QByteArray(64, 'a');
        const QByteArray json = "{\"format\": \"hex-catalog\", \"version\": 1,\n"
            "  \"video_models\": [{\"id\": \"wan22-5b\", \"name\": \"Wan 2.2 5B\", \"tools\": true, " + fileFields("wan22.hnf", 10, a) + "},\n"
            "    {\"id\": \"mini\", \"name\": \"Repite id\", " + fileFields("otra.hnf", 10, a) + "}],\n"
            "  \"models\": [{\"id\": \"mini\", \"name\": \"Mini\", " + fileFields("mini.hnf", 10, a) + "}]}";
        QString error;
        int skipped = -1;
        const QList<CatalogModel> models = hexcore::parseCatalog(json, QUrl("https://x.org/catalog.json"), &error, &skipped);
        QVERIFY(error.isEmpty());
        QCOMPARE(skipped, 1);
        QCOMPARE(models.size(), 2);
        QCOMPARE(models[1].kind, QStringLiteral("video"));
        QVERIFY(!models[1].tools);
    }

    // Un catálogo sin `image_models` (todos los de antes) se lee como siempre.
    void sinModelosDeImagenSigueIgual() {
        QString error;
        const QUrl base("https://huggingface.co/x/y/resolve/main/catalog.json");
        const QList<CatalogModel> models = hexcore::parseCatalog(catalog("tiny.hnf", 10, QByteArray(64, 'a')), base, &error);
        QVERIFY(error.isEmpty());
        QCOMPARE(models.size(), 1);
        QCOMPARE(models[0].kind, QStringLiteral("text"));
        // Una lista de imagen que no es lista no estropea nada.
        const QList<CatalogModel> odd = hexcore::parseCatalog(
            "{\"format\": \"hex-catalog\", \"version\": 1, \"image_models\": \"nada\", \"models\": [{\"id\": \"a\", \"name\": \"A\", "
            + fileFields("a.hnf", 10, QByteArray(64, 'a')) + "}]}", base, &error);
        QVERIFY(error.isEmpty());
        QCOMPARE(odd.size(), 1);
    }

    // La biblioteca dice de qué tipo es cada modelo, en el catálogo, en la
    // carpeta y por su ruta.
    void laBibliotecaDiceElTipo() {
        m_server.files.insert("/repo/resolve/main/catalog.json",
            "{\"format\": \"hex-catalog\", \"version\": 1, \"models\": [{\"id\": \"tiny\", \"name\": \"Tiny\", "
            + fileFields("tiny.hnf", m_model.size(), sha(m_model)) + "}], \"image_models\": [{\"id\": \"flux\", "
            "\"name\": \"FLUX\", " + fileFields("flux.hnf", m_model.size(), sha(m_model)) + "}]}");
        m_server.files.insert("/repo/resolve/main/flux.hnf", m_model);
        auto lib = library(QStringLiteral("tipos"));
        QCOMPARE(lib->catalog().size(), 2);
        QCOMPARE(modelEntry(*lib, "tiny").value("kind").toString(), QStringLiteral("text"));
        QCOMPARE(modelEntry(*lib, "flux").value("kind").toString(), QStringLiteral("image"));
        // Uno de imagen se baja igual que los de texto.
        lib->download(QStringLiteral("flux"));
        QTRY_COMPARE(entry(*lib, "flux").value("state").toString(), QStringLiteral("installed"));
        QFile other(QDir(lib->folder()).filePath("suelto.hnf"));
        QVERIFY(other.open(QIODevice::WriteOnly));
        other.write("x");
        other.close();
        lib->refreshInstalled();
        QHash<QString, QString> kinds;
        for (const QVariant& item : lib->installed())
            kinds.insert(item.toMap().value("file").toString(), item.toMap().value("kind").toString());
        QCOMPARE(kinds.value("flux.hnf"), QStringLiteral("image"));
        QCOMPARE(kinds.value("suelto.hnf"), QString());
        QCOMPARE(lib->kindOf(QDir::toNativeSeparators(QDir(lib->folder()).filePath("flux.hnf"))), QStringLiteral("image"));
        QCOMPARE(lib->kindOf(QStringLiteral("C:/otra/carpeta/FLUX.hnf")), QStringLiteral("image"));
        QCOMPARE(lib->kindOf(QStringLiteral("tiny.hnf")), QStringLiteral("text"));
        QCOMPARE(lib->kindOf(QStringLiteral("suelto.hnf")), QString());
        QCOMPARE(lib->kindOf(QString()), QString());
    }

    // El último catálogo bueno se guarda en la carpeta: al abrir otra vez, los
    // modelos tienen su tipo y su nombre antes de que llegue, y si no llega
    // (sin Internet) se quedan con ellos.
    void sinInternetSeQuedaElUltimoCatalogo() {
        m_server.files.insert("/repo/resolve/main/catalog.json",
            "{\"format\": \"hex-catalog\", \"version\": 1, \"models\": [], \"image_models\": [{\"id\": \"flux\", "
            "\"name\": \"FLUX\", " + fileFields("flux.hnf", m_model.size(), sha(m_model)) + "}]}");
        const QString folder = library(QStringLiteral("cache"))->folder();
        ModelLibrary again;
        again.setFolder(folder);
        again.setCatalogUrl(QUrl(m_server.url(QStringLiteral("/repo/resolve/main/catalog.json"))));
        QCOMPARE(again.kindOf(QStringLiteral("flux.hnf")), QStringLiteral("image"));
        m_server.files.remove("/repo/resolve/main/catalog.json");
        again.refreshCatalog();
        QTRY_COMPARE(again.catalogState(), QStringLiteral("error"));
        QCOMPARE(again.kindOf(QStringLiteral("flux.hnf")), QStringLiteral("image"));
        // Otro catálogo no se sirve del guardado.
        ModelLibrary other;
        other.setFolder(folder);
        other.setCatalogUrl(QUrl(m_server.url(QStringLiteral("/otro/catalog.json"))));
        QCOMPARE(other.kindOf(QStringLiteral("flux.hnf")), QString());
    }

    void elModeloDeImagenSeGuarda() {
        QTemporaryDir dir;
        {
            hexcore::Settings settings;
            settings.open(dir.filePath("settings.ini"));
            QVERIFY(settings.imageModelPath().isEmpty());
            QSignalSpy engine(&settings, &hexcore::Settings::engineChanged);
            QSignalSpy image(&settings, &hexcore::Settings::imageModelChanged);
#if defined(Q_OS_WIN)
            settings.setImageModelPath(QStringLiteral(" C:\\modelos\\flux.hnf "));
#else
            // En Linux «\» es parte del nombre, no un separador.
            settings.setImageModelPath(QStringLiteral(" /modelos/flux.hnf "));
#endif
            QCOMPARE(image.count(), 1);
            // Cambiarlo no recarga el modelo de chat.
            QCOMPARE(engine.count(), 0);
        }
        hexcore::Settings settings;
        settings.open(dir.filePath("settings.ini"));
#if defined(Q_OS_WIN)
        QCOMPARE(settings.imageModelPath(), QStringLiteral("C:/modelos/flux.hnf"));
#else
        QCOMPARE(settings.imageModelPath(), QStringLiteral("/modelos/flux.hnf"));
#endif
        settings.setImageModelPath(QString());
        QVERIFY(settings.imageModelPath().isEmpty());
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
