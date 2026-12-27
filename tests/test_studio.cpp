// El Estudio: tamaños, lo guardado, la cola con el motor de mentira y el reparto
// de la tarjeta con el chat.
#include <QElapsedTimer>
#include <QImage>
#include <QImageWriter>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "hexcore/chat_session.hpp"
#include "hexcore/hex_host.hpp"
#include "hexcore/settings.hpp"
#include "hexcore/studio/studio.hpp"

using namespace hexcore;
using namespace hexcore::studio;

namespace {

const QString kVideo = QStringLiteral("wan2.2-prueba.hnf");
// Como el Wan 2.2 T2V-A14B que hay publicado: solo desde texto.
const QString kTextVideo = QStringLiteral("wan2.2-t2v-prueba.hnf");
// Y como el I2V-A14B: siempre desde una foto.
const QString kPhotoVideo = QStringLiteral("wan2.2-i2v-prueba.hnf");
const QString kImage = QStringLiteral("flux2-prueba.hnf");

VideoInfo wan() {
    VideoInfo caps;
    caps.resolutions = {{QStringLiteral("480p"), 399360}, {QStringLiteral("720p"), 901120}};
    caps.defaultResolution = QStringLiteral("720p");
    return caps;
}

QVariantMap resultAt(const Studio& studio, int request, int result = 0) {
    return studio.requests().value(request).toMap().value("results").toList().value(result).toMap();
}

QString stateAt(const Studio& studio, int request, int result = 0) {
    return resultAt(studio, request, result).value("state").toString();
}

QString picture(const QTemporaryDir& dir, const QString& name, const QSize& size) {
    QImage image(size, QImage::Format_RGB888);
    image.fill(QColor(0x20, 0x20, 0x20));
    const QString path = dir.filePath(name);
    return image.save(path) ? path : QString();
}

}

class StudioTest : public QObject {
    Q_OBJECT
private slots:
    void losTamanosSalenDeLaFormaYLaCalidad() {
        Form form;
        QCOMPARE(videoSizeFor(form, wan(), {}), QSize(1280, 704));
        form.resolution = QStringLiteral("480p");
        QCOMPARE(videoSizeFor(form, wan(), {}), QSize(832, 480));
        form.aspect = QStringLiteral("9:16");
        QCOMPARE(videoSizeFor(form, wan(), {}), QSize(480, 832));
        form.aspect = QStringLiteral("1:1");
        const QSize square = videoSizeFor(form, wan(), {});
        QCOMPARE(square.width(), square.height());
        QVERIFY(qint64(square.width()) * square.height() <= 399360);
        // Sin forma, la de la imagen de partida.
        form.aspect.clear();
        const QSize tall = videoSizeFor(form, wan(), QSize(1000, 2000));
        QVERIFY(tall.height() > tall.width());

        ImageInfo caps;
        Form still;
        QCOMPARE(imageSizeFor(still, caps, {}), QSize(1024, 1024));
        still.resolution = QStringLiteral("max");
        // De una vez, no más de lo que el modelo pinta bien; con una imagen de partida, sí.
        QVERIFY(qint64(imageSizeFor(still, caps, {}).width()) * imageSizeFor(still, caps, {}).height() <= 2097152);
        still.references = {QStringLiteral("inputs/x.png")};
        QCOMPARE(imageSizeFor(still, caps, QSize(500, 500)), QSize(2048, 2048));
        for (const QString& bad : {QStringLiteral(""), QStringLiteral("0:1"), QStringLiteral("x"), QStringLiteral("100:1")})
            QCOMPARE(ratioOf(bad), 0.0);
    }

    void elFormularioVuelveIgual() {
        Form form;
        form.prompt = QStringLiteral("un faro");
        form.negativePrompt = QStringLiteral("borroso");
        form.aspect = QStringLiteral("16:9");
        form.seconds = 2.5;
        form.guidance = 0;
        form.seed = (qint64(1) << 62) + 1;   // no cabe en un número de JSON
        form.references = {QStringLiteral("inputs/a.png")};
        const Form back = Form::fromJson(form.toJson());
        QCOMPARE(back.toJson(), form.toJson());
        QCOMPARE(back.seed, form.seed);
        QCOMPARE(back.guidance, 0.0);
        QCOMPARE(Form::fromJson({}).seed, qint64(-1));
        QCOMPARE(Form::fromJson({}).guidance, -1.0);
    }

    void seGuardaYLoQueSeHaciaVuelveALaCola() {
        QTemporaryDir dir;
        const QString source = picture(dir, "origen.png", QSize(64, 32));
        qint64 id = 0;
        QString input;
        {
            StudioStore store;
            QVERIFY(store.open(dir.path()));
            input = store.importPicture(source);
            QVERIFY(QFile::exists(store.path(input)));
            Form form;
            form.prompt = QStringLiteral("un faro");
            form.firstFrame = input;
            form.seed = 7;
            id = store.add("video", kVideo, form, 2);
            QVERIFY(id > 0);
            QCOMPARE(store.pending(), 2);
            Result first = *store.next();
            QCOMPARE(first.seed, qint64(7));
            first.state = Result::State::Running;
            QVERIFY(store.update(first));
            QCOMPARE(store.pending(), 1);
            QCOMPARE(store.next()->seed, qint64(8));
            store.keepAnnouncement("C:/modelos/" + kVideo, {{"kind", "video"}});
        }
        StudioStore store;
        QVERIFY(store.open(dir.path()));
        QCOMPARE(store.pending(), 2);
        QCOMPARE(store.requests().first().form.firstFrame, input);
        QCOMPARE(store.announcement(kVideo).value("kind").toString(), QStringLiteral("video"));
        // La imagen de partida se va con la última petición que la usa.
        Form other;
        other.prompt = QStringLiteral("otro");
        other.firstFrame = input;
        const qint64 second = store.add("video", kVideo, other, 1);
        QVERIFY(store.removeRequest(id));
        QVERIFY(QFile::exists(store.path(input)));
        QVERIFY(store.removeResult(store.request(second)->results.first().id));
        QVERIFY(store.requests().isEmpty());
        QVERIFY(!QFile::exists(store.path(input)));
        // Ningún nombre sale de la carpeta.
        for (const QString& bad : {QStringLiteral("../x"), QStringLiteral(".."), QStringLiteral("inputs/../../x"),
                                   QStringLiteral("C:/x"), QString()})
            QVERIFY2(store.path(bad).isEmpty(), qPrintable(bad));
        QVERIFY(store.importPicture(dir.filePath("studio.db")).isEmpty());
    }

    void haceUnVideoYDejaLaTarjeta() {
        QTemporaryDir dir;
        Studio studio;
        QVERIFY(studio.open(dir.path()));
        studio.setRuntime(QStringLiteral(FAKE_RUNTIME));
        QSignalSpy released(&studio, &Studio::cardReleased);
        QVERIFY(!studio.capabilities("video", kVideo).value("known").toBool());
        const QString first = studio.importPicture(picture(dir, "origen.png", QSize(640, 320)));
        const qint64 id = studio.generate("video", kVideo, {{"prompt", "un faro"}, {"resolution", "480p"},
                                                             {"seconds", 2}, {"steps", 3}, {"firstFrame", first}}, 2);
        QVERIFY(id > 0);
        QTRY_COMPARE_WITH_TIMEOUT(released.count(), 1, 10000);
        QCOMPARE(stateAt(studio, 0, 0), QStringLiteral("done"));
        QCOMPARE(stateAt(studio, 0, 1), QStringLiteral("done"));
        QVERIFY(!studio.working() && !studio.runtime().running());
        QVERIFY(studio.current().isEmpty());
        const QVariantMap done = resultAt(studio, 0);
        QCOMPARE(done.value("frames").toInt(), 49);
        QVERIFY(done.value("width").toInt() > done.value("height").toInt());
        QVERIFY(done.value("seed").toString() != resultAt(studio, 0, 1).value("seed").toString());
        QFile file(done.value("path").toString());
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray bytes = file.readAll();
        QVERIFY(bytes.mid(4).startsWith("ftyp"));
        QVERIFY(bytes.contains("640x320 #202020"));
        // Lo que admite el modelo ya se sabe sin cargarlo.
        const QVariantMap caps = studio.capabilities("video", kVideo);
        QVERIFY(caps.value("known").toBool());
        QCOMPARE(caps.value("resolutions").toStringList(), (QStringList{"480p", "720p"}));
        QCOMPARE(studio.outcome("video", kVideo, {{"resolution", "480p"}, {"aspect", "16:9"}}).value("width").toInt(), 832);
        // Una copia donde diga la persona.
        const QString copy = dir.filePath("mio.mp4");
        QCOMPARE(studio.saveCopy(done.value("id").toLongLong(), QUrl::fromLocalFile(copy)), QString());
        QCOMPARE(QFileInfo(copy).size(), bytes.size());
    }

    // Lo que admite un modelo se sabe sin generar: se abre, lo dice y se cierra.
    void miraQueAdmiteElModeloAntesDeGenerar() {
        Studio studio;
        QVERIFY(studio.open({}));
        bool free = false;
        studio.setMayLook([&free] { return free; });
        studio.setRuntime(QStringLiteral(FAKE_RUNTIME));
        studio.learn("video", kTextVideo);
        QVERIFY(!studio.learning());   // otro tiene la tarjeta
        free = true;
        studio.learn("video", kTextVideo);
        QVERIFY(studio.learning() && !studio.working());
        QTRY_VERIFY_WITH_TIMEOUT(!studio.learning(), 5000);
        const QVariantMap caps = studio.capabilities("video", kTextVideo);
        QVERIFY(caps.value("known").toBool());
        QCOMPARE(caps.value("resolutions").toStringList(), (QStringList{"480p", "720p"}));
        QCOMPARE(caps.value("resolution").toString(), QStringLiteral("480p"));
        QCOMPARE(caps.value("loras").toInt(), 8);
        QVERIFY(caps.value("stepsFixed").toBool() && !caps.value("firstFrame").toBool());
        QCOMPARE(caps.value("references").toInt(), 0);
        for (const auto& [quality, aspect, size] : {std::tuple{"480p", "16:9", QSize(832, 480)}, {"720p", "16:9", QSize(1280, 720)},
                                                    {"720p", "9:16", QSize(720, 1280)}, {"720p", "1:1", QSize(960, 960)}}) {
            const QVariantMap out = studio.outcome("video", kTextVideo, {{"resolution", quality}, {"aspect", aspect}, {"seconds", 5}});
            QCOMPARE(QSize(out.value("width").toInt(), out.value("height").toInt()), size);
            QCOMPARE(out.value("frames").toInt(), 81);
        }
        // Un modelo que no se puede abrir dice por qué, y no se insiste.
        QSignalSpy learned(&studio, &Studio::learned);
        studio.setRuntime(QStringLiteral("no-existe.exe"));
        studio.learn("video", kVideo);
        QTRY_VERIFY_WITH_TIMEOUT(!studio.learning() && !studio.learnError().isEmpty(), 5000);
        const int before = learned.count();
        studio.learn("video", kVideo);
        QCOMPARE(learned.count(), before);
    }

    // El contrato de video del motor de verdad: tamaños, LoRA y progreso por fracción.
    void hablaElVideoDelMotor() {
        QTemporaryDir dir;
        const auto lora = [&dir](const char* name) {
            QFile file(dir.filePath(QLatin1String(name)));
            return file.open(QIODevice::WriteOnly) ? QUrl::fromLocalFile(file.fileName()).toString() : QString();
        };
        const QString high = lora("Estilo_HIGH_noise.safetensors"), low = lora("estilo_low_noise.safetensors");
        const QString lone = lora("flower_highway.safetensors"), half = lora("humo-low.safetensors");
        Studio studio;
        QVERIFY(studio.open({}));
        studio.setRuntime(QStringLiteral(FAKE_RUNTIME));
        // La otra mitad se busca al lado; «flower» y «highway» no son mitades.
        const QVariantList loras = studio.lorasOf({low, lone, half});
        QCOMPARE(loras.size(), 3);
        QVERIFY(loras[0].toMap().value("high").toString().endsWith("Estilo_HIGH_noise.safetensors"));
        QVERIFY(loras[0].toMap().value("low").toString().endsWith("estilo_low_noise.safetensors"));
        QVERIFY(!loras[1].toMap().contains("low"));
        QCOMPARE(loras[2].toMap().value("high").toString(), QStringLiteral("-"));
        QCOMPARE(studio.lorasOf({high, low}).size(), 1);

        QList<double> done;
        QStringList steps;
        connect(&studio, &Studio::currentChanged, &studio, [&] {
            const QVariantMap now = studio.current();
            if (now.isEmpty())
                return;
            done.append(now.value("done").toDouble());
            const QString step = now.value("step").toString();
            if (now.value("phase").toString() == QLatin1String("denoise") && !steps.contains(step))
                steps.append(step);
        });
        QSignalSpy released(&studio, &Studio::cardReleased);
        studio.generate("video", kTextVideo, {{"prompt", "un faro"}, {"resolution", "720p"}, {"aspect", "16:9"},
                                              {"seconds", 3}, {"loras", loras}, {"steps", 30}, {"guidance", 4}});
        QTRY_COMPARE_WITH_TIMEOUT(released.count(), 1, 10000);
        QCOMPARE(resultAt(studio, 0).value("error").toString(), QString());
        QCOMPARE(stateAt(studio, 0), QStringLiteral("done"));
        QCOMPARE(resultAt(studio, 0).value("fps").toInt(), 16);
        QCOMPARE(resultAt(studio, 0).value("frames").toInt(), 49);
        QVERIFY(std::is_sorted(done.begin(), done.end()));
        QCOMPARE(done.last(), 1.0);
        QCOMPARE(steps, (QStringList{"1", "2", "3", "4"}));
        QFile file(resultAt(studio, 0).value("path").toString());
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QJsonObject sent = QJsonDocument::fromJson(file.readAll().mid(12)).object();
        QCOMPARE(sent.value("width").toInt(), 1280);
        QCOMPARE(sent.value("height").toInt(), 720);
        QCOMPARE(sent.value("loras").toArray().size(), 3);
        QCOMPARE(sent.value("loras")[0]["strength"].toDouble(), 1.0);
        QVERIFY(!sent.contains("steps") && !sent.contains("guidance") && !sent.contains("first_frame"));

        // Con dos variantes, el avance de la segunda empieza de cero.
        done.clear();
        studio.generate("video", kTextVideo, {{"prompt", "un faro"}}, 2);
        QTRY_COMPARE_WITH_TIMEOUT(released.count(), 2, 10000);
        QCOMPARE(done.count(1.0), 2);
        QVERIFY(done.lastIndexOf(0.0) > done.indexOf(1.0));

        // Lo que falla, en palabras; y una LoRA que ya no está no entra.
        studio.generate("video", kTextVideo, {{"prompt", "un faro sin ram"}});
        QTRY_COMPARE_WITH_TIMEOUT(released.count(), 3, 10000);
        QVERIFY(resultAt(studio, 0).value("error").toString().contains("memory"));
        studio.generate("video", kTextVideo, {{"prompt", "un faro"}, {"loras", studio.lorasOf({lora("mala.safetensors")})}});
        QTRY_COMPARE_WITH_TIMEOUT(released.count(), 4, 10000);
        QVERIFY(resultAt(studio, 0).value("error").toString().contains("es de otro modelo"));
        studio.generate("video", kVideo, {{"prompt", "un faro"}, {"loras", loras}});
        QTRY_COMPARE_WITH_TIMEOUT(released.count(), 5, 10000);
        QVERIFY(resultAt(studio, 0).value("error").toString().contains("LoRA"));
        QFile::remove(dir.filePath("humo-low.safetensors"));
        QCOMPARE(studio.generate("video", kTextVideo, {{"prompt", "un faro"}, {"loras", loras}}), 0);
    }

    // Un modelo que siempre parte de una foto: va con el texto en la misma petición,
    // como único adjunto, y el video toma su forma.
    void deUnaFotoYUnTexto() {
        QTemporaryDir dir;
        Studio studio;
        QVERIFY(studio.open({}));
        studio.setRuntime(QStringLiteral(FAKE_RUNTIME));
        QSignalSpy refused(&studio, &Studio::refused);
        QSignalSpy released(&studio, &Studio::cardReleased);
        // Sin saber aún qué admite, lo dice al ir a hacerlo; ya sabido, no entra.
        QVERIFY(studio.generate("video", kPhotoVideo, {{"prompt", "el zorro corre"}}) > 0);
        QTRY_COMPARE_WITH_TIMEOUT(released.count(), 1, 10000);
        QVERIFY(resultAt(studio, 0).value("error").toString().contains("photo"));
        const QVariantMap caps = studio.capabilities("video", kPhotoVideo);
        QVERIFY(caps.value("firstFrame").toBool() && caps.value("photoRequired").toBool());
        QCOMPARE(caps.value("references").toInt(), 0);
        QCOMPARE(studio.generate("video", kPhotoVideo, {{"prompt", "el zorro corre"}}), 0);
        QCOMPARE(refused.count(), 1);

        // Una foto de móvil en vertical: guardada tumbada, con el giro apuntado.
        const QString lying = dir.filePath(QStringLiteral("movil.jpg"));
        QImageWriter writer(lying);
        writer.setTransformation(QImageIOHandler::TransformationRotate90);
        QImage image(640, 360, QImage::Format_RGB888);
        image.fill(Qt::gray);
        QVERIFY(writer.write(image));
        const QVariantMap form{{"prompt", "el zorro corre"}, {"resolution", "480p"}, {"seconds", 5},
                               {"firstFrame", studio.importPicture(lying)}};
        QCOMPARE(studio.outcome("video", kPhotoVideo, form).value("height").toInt(), 832);
        QStringList phases;
        connect(&studio, &Studio::currentChanged, &studio, [&] { phases.append(studio.current().value("phase").toString()); });
        QVERIFY(studio.generate("video", kPhotoVideo, form, 2) > 0);
        QTRY_COMPARE_WITH_TIMEOUT(released.count(), 2, 10000);
        QVERIFY(phases.contains("photo"));
        for (int i = 0; i < 2; ++i) {
            QCOMPARE(resultAt(studio, 0, i).value("error").toString(), QString());
            QFile file(resultAt(studio, 0, i).value("path").toString());
            QVERIFY(file.open(QIODevice::ReadOnly));
            const QJsonObject sent = QJsonDocument::fromJson(file.readAll().mid(12)).object();
            QCOMPARE(sent.value("prompt").toString(), QStringLiteral("el zorro corre"));
            QCOMPARE(QSize(sent.value("width").toInt(), sent.value("height").toInt()), QSize(480, 832));
            QCOMPARE(sent.value("attachment_ids").toArray().size(), 1);
            QVERIFY(!sent.contains("first_frame"));
            QVERIFY(sent.value("photo").toString().startsWith("360x640"));
        }
    }

    // Solo con HEXCORE_RUNTIME y HEXCORE_VIDEO_MODEL: un video corto con el motor de verdad.
    // Con un modelo que parte de una foto, la de HEXCORE_PHOTO. HEXCORE_PROMPT cambia el
    // texto y HEXCORE_DOCUMENTS lo deja para mirarlo.
    void videoConElMotorDeVerdad() {
        const QString runtime = qEnvironmentVariable("HEXCORE_RUNTIME"), model = qEnvironmentVariable("HEXCORE_VIDEO_MODEL");
        if (runtime.isEmpty() || model.isEmpty())
            QSKIP("HEXCORE_RUNTIME y HEXCORE_VIDEO_MODEL sin definir");
        QTemporaryDir data;
        Studio studio;
        studio.open(data.path());
        studio.setRuntime(runtime);
        QElapsedTimer clock;
        clock.start();
        studio.learn("video", model);
        QTRY_VERIFY_WITH_TIMEOUT(!studio.learning(), 40000);
        const QVariantMap caps = studio.capabilities("video", model);
        qInfo() << "qué admite, en" << clock.elapsed() << "ms:" << caps << studio.learnError();
        QVERIFY(caps.value("known").toBool());
        QStringList said;
        connect(&studio, &Studio::currentChanged, &studio, [&] {
            const QVariantMap now = studio.current();
            const QString line = QStringLiteral("%1 %2/%3").arg(now.value("phase").toString(), now.value("step").toString(),
                                                               now.value("steps").toString());
            if (said.isEmpty() || !said.last().startsWith(line))
                said.append(line + QStringLiteral(" (%1 %, faltan %2 s)").arg(int(100 * now.value("done").toDouble()))
                                       .arg(now.value("left").toInt()));
        });
        QVariantMap form{{"prompt", qEnvironmentVariable("HEXCORE_PROMPT", "a golden retriever runs along the beach at sunset")},
                         {"resolution", "480p"}, {"aspect", "16:9"}, {"seconds", 1}, {"seed", "7"}};
        if (caps.value("photoRequired").toBool()) {
            form.insert("firstFrame", studio.importPicture(qEnvironmentVariable("HEXCORE_PHOTO")));
            form.remove("aspect");
        }
        const qint64 id = studio.generate("video", model, form);
        QVERIFY(id > 0);
        QTRY_VERIFY_WITH_TIMEOUT(!studio.working(), 600000);
        const QVariantMap made = resultAt(studio, 0);
        qInfo().noquote() << said.join(QLatin1Char('\n')) << "\n" << made.value("state").toString() << made.value("width").toInt()
                          << "x" << made.value("height").toInt() << made.value("frames").toInt() << "fotogramas"
                          << made.value("ms").toLongLong() << "ms" << made.value("error").toString();
        QCOMPARE(made.value("state").toString(), QStringLiteral("done"));
        if (const QString folder = qEnvironmentVariable("HEXCORE_DOCUMENTS"); !folder.isEmpty())
            QFile::copy(made.value("path").toString(), QDir(folder).filePath(QStringLiteral("video.mp4")));
    }

    // Solo con HEXCORE_RUNTIME y HEXCORE_IMAGE_MODEL: una imagen y otra que parte
    // de ella, con el motor de verdad. HEXCORE_DOCUMENTS las deja para mirarlas.
    void imagenConElMotorDeVerdad() {
        const QString runtime = qEnvironmentVariable("HEXCORE_RUNTIME"), model = qEnvironmentVariable("HEXCORE_IMAGE_MODEL");
        if (runtime.isEmpty() || model.isEmpty())
            QSKIP("HEXCORE_RUNTIME y HEXCORE_IMAGE_MODEL sin definir");
        QTemporaryDir data;
        Studio studio;
        studio.open(data.path());
        studio.setRuntime(runtime);
        const auto result = [&studio](qint64 id) {
            for (const QVariant& one : studio.requests())
                if (one.toMap().value("id").toLongLong() == id)
                    return one.toMap().value("results").toList().first().toMap();
            return QVariantMap();
        };
        const auto finish = [&](qint64 id, const char* name) {
            const bool ended = QTest::qWaitFor([&] {
                const QString state = result(id).value("state").toString();
                return state == QLatin1String("done") || state == QLatin1String("failed");
            }, 180000);
            const QVariantMap made = result(id);
            qInfo().noquote() << name << made.value("state").toString() << made.value("width").toInt() << "x"
                              << made.value("height").toInt() << made.value("ms").toLongLong() << "ms"
                              << made.value("error").toString();
            if (const QString folder = qEnvironmentVariable("HEXCORE_DOCUMENTS"); !folder.isEmpty())
                QFile::copy(made.value("path").toString(), QDir(folder).filePath(QLatin1String(name) + ".png"));
            return ended && made.value("state").toString() == QLatin1String("done");
        };
        const qint64 first = studio.generate("image", model, {{"prompt", "a red fox in the snow, photo"},
                                                              {"aspect", "16:9"}, {"resolution", "low"}, {"seed", "7"}}, 1);
        QVERIFY(finish(first, "zorro"));
        const QVariantMap caps = studio.capabilities("image", model);
        QVERIFY(caps.value("known").toBool());
        if (caps.value("references").toInt() > 0) {
            const QString picture = studio.importPicture(result(first).value("path").toString());
            const qint64 second = studio.generate("image", model, {{"prompt", "the same fox at night, under the moon"},
                                                                   {"resolution", "low"}, {"references", QVariantList{picture}}}, 1);
            QVERIFY(finish(second, "zorro_noche"));
            QCOMPARE(result(second).value("width"), result(first).value("width"));
        }
        QTRY_VERIFY_WITH_TIMEOUT(!studio.working(), 20000);
    }

    // Lo que sale en una foto, llevado a otra escena: la imagen de la que partirá un video.
    void unaFotoAOtraEscena() {
        QTemporaryDir dir;
        Studio studio;
        QVERIFY(studio.open(dir.path()));
        studio.setRuntime(QStringLiteral(FAKE_RUNTIME));
        QSignalSpy refused(&studio, &Studio::refused);
        const QString words = QStringLiteral("caminando por un río");
        QVariantMap form{{"prompt", words}, {"scene", true}, {"aspect", "16:9"}, {"resolution", "720p"},
                         {"seconds", 3}, {"steps", 2}, {"seed", 5}};
        QCOMPARE(studio.generate("image", kImage, form), qint64(0));   // sin foto
        QCOMPARE(refused.count(), 1);
        const QString photo = studio.importPicture(picture(dir, "alta.png", QSize(300, 600)));
        form.insert("references", QVariantList{photo});
        QCOMPARE(studio.generate("video", kVideo, form), qint64(0));
        QCOMPARE(refused.count(), 2);

        // El motor recibe además que lo de la foto no cambie; lo guardado es lo que se escribió.
        const Form scene = Form::fromJson(QJsonObject::fromVariantMap(form));
        QVERIFY(scene.enginePrompt().endsWith(words) && scene.enginePrompt().size() > words.size());
        QCOMPARE(Form::fromJson(scene.toJson()).toJson(), scene.toJson());
        const qint64 id = studio.generate("image", kImage, form);
        QVERIFY(id > 0);
        form.insert("scene", false);
        QVERIFY(studio.generate("image", kImage, form) > 0);
        form.insert("prompt", scene.enginePrompt());
        QVERIFY(studio.generate("image", kImage, form) > 0);
        QTRY_VERIFY_WITH_TIMEOUT(!studio.working() && studio.pending() == 0, 15000);
        const auto colour = [&](int request) {
            return QImage(resultAt(studio, request).value("path").toString()).pixelColor(3, 3);
        };
        // El motor de mentira saca el color del texto que le llega: 2 es la escena.
        QCOMPARE(colour(2), colour(0));
        QVERIFY(colour(2) != colour(1));
        const QVariantMap kept = studio.requests().at(2).toMap().value("form").toMap();
        QCOMPARE(kept.value("prompt").toString(), words);
        QCOMPARE(kept.value("resolution").toString(), QStringLiteral("720p"));
        // Apaisada aunque la foto sea alta, y con los pasos del modelo de imagen.
        QVERIFY(resultAt(studio, 2).value("width").toInt() > resultAt(studio, 2).value("height").toInt());
        QVERIFY(resultAt(studio, 2).value("steps").toInt() != 2);
        QCOMPARE(resultAt(studio, 1).value("steps").toInt(), 2);

        const qint64 another = studio.addVariant(id);
        QVERIFY(another > 0);
        QTRY_COMPARE_WITH_TIMEOUT(resultAt(studio, 2, 1).value("state").toString(), QStringLiteral("done"), 10000);
        QCOMPARE(resultAt(studio, 2, 1).value("id").toLongLong(), another);
        QCOMPARE(studio.addVariant(999), qint64(0));
        QVERIFY(studio.capabilities("image", kImage).value("scenes").toBool());
        QVERIFY(!studio.capabilities("image", QStringLiteral("nunca-visto.hnf")).value("scenes").toBool());
    }

    // Una imagen y luego un video: se cambia de modelo sin soltar la tarjeta.
    void cambiaDeModeloSinSoltarLaTarjeta() {
        Studio studio;
        QVERIFY(studio.open({}));
        studio.setRuntime(QStringLiteral(FAKE_RUNTIME));
        QSignalSpy released(&studio, &Studio::cardReleased);
        QVERIFY(studio.generate("image", kImage, {{"prompt", "un zorro"}, {"seed", 5}}) > 0);
        QVERIFY(studio.generate("video", kVideo, {{"prompt", "un faro"}, {"steps", 2}}) > 0);
        QTRY_COMPARE_WITH_TIMEOUT(released.count(), 1, 10000);
        QCOMPARE(stateAt(studio, 1), QStringLiteral("done"));
        QCOMPARE(stateAt(studio, 0), QStringLiteral("done"));
        QCOMPARE(resultAt(studio, 1).value("seed").toString(), QStringLiteral("5"));
        QCOMPARE(QImage(resultAt(studio, 1).value("path").toString()).size(), QSize(1024, 1024));
    }

    void pararDejaLaColaEsperando() {
        Studio studio;
        QVERIFY(studio.open({}));
        studio.setRuntime(QStringLiteral(FAKE_RUNTIME));
        QSignalSpy released(&studio, &Studio::cardReleased);
        studio.generate("video", kVideo, {{"prompt", "un faro lento"}});
        studio.generate("video", kVideo, {{"prompt", "otro faro"}, {"steps", 2}});
        QTRY_COMPARE_WITH_TIMEOUT(studio.current().value("phase").toString(), QStringLiteral("denoise"), 5000);
        const qint64 running = studio.current().value("result").toLongLong();
        QVERIFY(!studio.removeResult(running));
        studio.stop();
        QTRY_COMPARE_WITH_TIMEOUT(released.count(), 1, 5000);
        QCOMPARE(stateAt(studio, 1), QStringLiteral("stopped"));
        QCOMPARE(stateAt(studio, 0), QStringLiteral("pending"));
        QVERIFY(studio.paused());
        studio.resume();
        QTRY_COMPARE_WITH_TIMEOUT(released.count(), 2, 5000);
        QCOMPARE(stateAt(studio, 0), QStringLiteral("done"));
        QVERIFY(!studio.paused());
    }

    void pararMientrasCargaTambienVale() {
        Studio studio;
        QVERIFY(studio.open({}));
        studio.setRuntime(QStringLiteral(FAKE_RUNTIME));
        QSignalSpy released(&studio, &Studio::cardReleased);
        studio.generate("image", kImage, {{"prompt", "un zorro"}});
        QCOMPARE(studio.current().value("phase").toString(), QStringLiteral("load"));
        studio.stop();
        QTRY_COMPARE_WITH_TIMEOUT(released.count(), 1, 5000);
        QCOMPARE(stateAt(studio, 0), QStringLiteral("stopped"));
        studio.retry(resultAt(studio, 0).value("id").toLongLong());
        QTRY_COMPARE_WITH_TIMEOUT(stateAt(studio, 0), QStringLiteral("done"), 5000);
    }

    // Lo que falla dice por qué y no se lleva por delante lo demás.
    void losFallosSeCuentan() {
        Studio studio;
        QVERIFY(studio.open({}));
        studio.setRuntime(QStringLiteral(FAKE_RUNTIME));
        QSignalSpy released(&studio, &Studio::cardReleased);
        studio.generate("video", kVideo, {{"prompt", "un faro sin vram"}});
        studio.generate("video", kImage, {{"prompt", "un zorro"}});   // no es de video
        studio.generate("video", kVideo, {{"prompt", "un faro"}, {"steps", 2}});
        QTRY_COMPARE_WITH_TIMEOUT(released.count(), 1, 10000);
        QVERIFY(resultAt(studio, 2).value("error").toString().contains("does not fit"));
        QVERIFY(resultAt(studio, 1).value("error").toString().contains("does not create videos"));
        QCOMPARE(stateAt(studio, 0), QStringLiteral("done"));

        // Si el motor se cae, la cola se queda parada.
        studio.generate("video", kVideo, {{"prompt", "el motor se muere"}});
        studio.generate("video", kVideo, {{"prompt", "un faro"}, {"steps", 2}});
        QTRY_COMPARE_WITH_TIMEOUT(released.count(), 2, 10000);
        QCOMPARE(stateAt(studio, 1), QStringLiteral("failed"));
        QCOMPARE(stateAt(studio, 0), QStringLiteral("pending"));
        QVERIFY(studio.paused());

        // Y un motor que no arranca también se cuenta.
        Studio broken;
        QVERIFY(broken.open({}));
        broken.setRuntime(QStringLiteral("no-existe.exe"));
        broken.generate("image", kImage, {{"prompt", "un zorro"}});
        QTRY_COMPARE_WITH_TIMEOUT(stateAt(broken, 0), QStringLiteral("failed"), 5000);
        QVERIFY(!resultAt(broken, 0).value("error").toString().isEmpty());
        QVERIFY(!broken.working());
    }

    void loQueNoValeNoEntra() {
        Studio studio;
        QVERIFY(studio.open({}));
        QSignalSpy refused(&studio, &Studio::refused);
        QCOMPARE(studio.generate("video", kVideo, {{"prompt", "  "}}), 0);
        QCOMPARE(studio.generate("video", {}, {{"prompt", "un faro"}}), 0);
        QCOMPARE(studio.generate("video", kVideo, {{"prompt", "un faro"}, {"firstFrame", "inputs/no.png"}}), 0);
        QCOMPARE(studio.importPicture("no-esta.png"), QString());
        QCOMPARE(refused.count(), 4);
        QCOMPARE(studio.pending(), 0);
    }

    // Al abrir Hex, lo que quedó en la cola no pone la tarjeta a trabajar.
    void alAbrirLaColaEsperaALaPersona() {
        QTemporaryDir dir;
        {
            StudioStore store;
            QVERIFY(store.open(dir.path()));
            Form form;
            form.prompt = QStringLiteral("un faro");
            QVERIFY(store.add("video", kVideo, form, 1) > 0);
        }
        Studio studio;
        QVERIFY(studio.open(dir.path()));
        studio.setRuntime(QStringLiteral(FAKE_RUNTIME));
        studio.tryAgain();
        QVERIFY(studio.paused() && !studio.working());
        QCOMPARE(studio.pending(), 1);
        studio.resume();
        QTRY_COMPARE_WITH_TIMEOUT(stateAt(studio, 0), QStringLiteral("done"), 5000);
    }

    // La tarjeta es de uno: mientras el chat responde, el Estudio espera; mientras
    // el Estudio genera, el chat no acepta mensajes; y al acabar, vuelve.
    void elChatYElEstudioSeTurnan() {
        ChatSession chat;
        Settings settings;
        settings.setEngine(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"), 4096);
        HexHost host(chat, settings);
        Studio& studio = *host.studio();
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"),
                   {"--bos", "<bos>", "--reply", "una respuesta larga", "--drip", "20"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);

        chat.send(QStringLiteral("hola"));
        studio.generate("video", kVideo, {{"prompt", "un faro lento"}});
        QVERIFY(studio.waitingForCard() && !studio.working());
        QCOMPARE(chat.state(), ChatSession::State::Generating);
        // En cuanto acaba la respuesta, entera, le toca.
        QTRY_VERIFY_WITH_TIMEOUT(studio.working(), 5000);
        QCOMPARE(chat.messages()->data(chat.messages()->index(1), MessageModel::TextRole).toString(),
                 QStringLiteral("una respuesta larga"));
        QVERIFY(chat.aside() && !studio.waitingForCard());
        QTRY_COMPARE_WITH_TIMEOUT(studio.current().value("phase").toString(), QStringLiteral("denoise"), 5000);
        QVERIFY(!chat.runtime().running());
        chat.send(QStringLiteral("¿sigues ahí?"));
        QCOMPARE(chat.messages()->rowCount(), 2);
        chat.setMode(QStringLiteral("agent"));
        chat.send(QStringLiteral("¿y tú?"));
        QCOMPARE(chat.messages()->rowCount(), 0);

        studio.stop();
        QTRY_VERIFY_WITH_TIMEOUT(!chat.aside(), 5000);
        QVERIFY(!studio.runtime().running());
        chat.send(QStringLiteral("ahora sí"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.messages()->rowCount(), 2, 5000);
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
    }
};

QTEST_MAIN(StudioTest)
#include "test_studio.moc"
