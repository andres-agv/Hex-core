// El Estudio en la ventana: el tercer modo, el formulario, lo que sale (con un
// video de verdad en el reproductor) y el chat apagado mientras tanto.
#include "window_test_support.hpp"

#include <QMediaCaptureSession>
#include <QMediaFormat>
#include <QMediaPlayer>
#include <QMediaRecorder>
#include <QPainter>
#include <QVideoFrame>
#include <QVideoFrameInput>

#include "hexcore/hex_host.hpp"

using hexcore::studio::Studio;

namespace {

// Un MP4 corto hecho aquí mismo: una bola que cruza la pantalla.
bool makeClip(const QString& path) {
    QVideoFrameInput input;
    QMediaCaptureSession session;
    QMediaRecorder recorder;
    session.setVideoFrameInput(&input);
    session.setRecorder(&recorder);
    QMediaFormat format(QMediaFormat::MPEG4);
    format.setVideoCodec(QMediaFormat::VideoCodec::H264);
    recorder.setMediaFormat(format);
    recorder.setVideoFrameRate(24);
    recorder.setOutputLocation(QUrl::fromLocalFile(path));
    int sent = 0;
    const auto feed = [&] {
        for (; sent <= 48; ++sent) {
            QImage image(640, 368, QImage::Format_RGB32);
            image.fill(QColor(0x2b, 0x3a, 0x55));
            QPainter painter(&image);
            painter.setBrush(QColor(0xf4, 0xc2, 0x7a));
            painter.drawEllipse(QPoint(40 + sent * 11, 180), 36, 36);
            painter.end();
            QVideoFrame frame(image);
            frame.setStartTime(sent * 1000000LL / 24);
            frame.setEndTime((sent + 1) * 1000000LL / 24);
            if (!input.sendVideoFrame(sent < 48 ? frame : QVideoFrame()))
                return;
        }
    };
    QObject::connect(&input, &QVideoFrameInput::readyToSendVideoFrame, &input, feed);
    recorder.setAutoStop(true);
    recorder.record();
    return QTest::qWaitFor([&] { return sent > 48 && recorder.recorderState() == QMediaRecorder::StoppedState; }, 15000) &&
           QFileInfo(path).size() > 0;
}

}

class MainWindowStudioTest : public WindowTestBase {
    Q_OBJECT
private:
    QTemporaryDir m_folder;
    bool m_clip = false;

    static void shoot(QQuickWindow* window, const QString& name) {
        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (folder.isEmpty())
            return;
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QTest::qWait(500);
        QVERIFY(window->grabWindow().save(QDir(folder).filePath(QStringLiteral("hex-core_estudio_%1.png").arg(name))));
    }
    static bool press(QQuickWindow* window, const char* name) {
        QQuickItem* item = shown(window->contentItem(), QLatin1String(name));
        return item && item->isEnabled() && QMetaObject::invokeMethod(item, "clicked");
    }

private slots:
    void initTestCase() {
        const QString clip = m_folder.filePath(QStringLiteral("bola.mp4"));
        m_clip = makeClip(clip);
        if (m_clip)
            qputenv("HEXCORE_FAKE_VIDEO", clip.toLocal8Bit());
        else
            qWarning("este equipo no sabe grabar H.264: el reproductor queda sin probar");
    }
    void init() { resetSettings(); }

    void generaYApagaElChat() {
        QVERIFY(hexui::installTranslation(QLocale(QLocale::Spanish)));
        ChatSession session;
        m_settings.setEngine(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"), 0);
        m_settings.setStudioVideoModel(absolute(QStringLiteral("m/wan2.2-ti2v-5b.hnf")));
        m_settings.setStudioImageModel(absolute(QStringLiteral("m/flux2-klein.hnf")));
        session.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"),
                      {"--bos", "<bos>", "--reply", "una respuesta algo larga", "--drip", "40"});
        QTRY_COMPARE_WITH_TIMEOUT(session.state(), ChatSession::State::Ready, 5000);
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, session, m_settings);
        QCOMPARE(engine.rootObjects().size(), 1);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        window->resize(1280, 800);
        Studio& studio = *engine.findChild<hexcore::HexHost*>()->studio();

        QVERIFY(press(window, "modeStudio"));
        QCOMPARE(textOf(window, "modeTitle"), QStringLiteral("HexStudio"));
        QVERIFY(!shown(window->contentItem(), QStringLiteral("composerBox")));
        QVERIFY(!shown(window->contentItem(), QStringLiteral("conversations")));
        QCOMPARE(textOf(window, "studioModelName"), QStringLiteral("wan2.2-ti2v-5b"));
        // Lo que admite el modelo sale solo, sin haber generado nada con él.
        QTRY_VERIFY_WITH_TIMEOUT(paintedWith(window->contentItem(), QStringLiteral("studioQualityChoice"), QStringLiteral("720p")), 5000);
        QVERIFY(!shown(window->contentItem(), QStringLiteral("studioUnknown")));
        QVERIFY(!shown(window->contentItem(), QStringLiteral("studioGenerate"))->isEnabled());
        shoot(window, QStringLiteral("vacio"));

        // Mientras el chat responde, aquí no se genera, y se dice.
        window->findChild<QObject*>("studioPrompt")->setProperty("text", QStringLiteral("Un faro al atardecer, lento"));
        QVERIFY(shown(window->contentItem(), QStringLiteral("studioGenerate"))->isEnabled());
        session.send(QStringLiteral("hola"));
        QTRY_VERIFY(!shown(window->contentItem(), QStringLiteral("studioGenerate"))->isEnabled());
        QVERIFY(textOf(window, "studioOutcome").contains(QStringLiteral("El chat")));
        QTRY_COMPARE_WITH_TIMEOUT(session.state(), ChatSession::State::Ready, 5000);

        QVERIFY(press(window, "studioGenerate"));
        QTRY_COMPARE_WITH_TIMEOUT(studio.current().value("phase").toString(), QStringLiteral("denoise"), 5000);
        QTRY_VERIFY(textOf(window, "studioStateText").contains(QStringLiteral("Paso")));
        QVERIFY(textOf(window, "engineModel").contains(QStringLiteral("wan2.2")));
        shoot(window, QStringLiteral("generando"));

        // El chat, apagado y diciendo por qué; «Verlo» trae aquí.
        QVERIFY(press(window, "modeChat"));
        QTRY_VERIFY(shown(window->contentItem(), QStringLiteral("asideNotice")));
        QVERIFY(!window->findChild<QQuickItem*>("input")->isEnabled());
        shoot(window, QStringLiteral("chat_apagado"));
        QVERIFY(press(window, "asideOpenStudio"));
        QCOMPARE(textOf(window, "modeTitle"), QStringLiteral("HexStudio"));

        QVERIFY(press(window, "studioStop"));
        QTRY_VERIFY_WITH_TIMEOUT(!session.aside(), 5000);
        QTRY_VERIFY(shown(window->contentItem(), QStringLiteral("studioRetry")));
        QVERIFY(window->findChild<QQuickItem*>("input")->isEnabled());

        window->findChild<QObject*>("studioPrompt")->setProperty("text", QStringLiteral("Una bola que cruza el cielo"));
        QVERIFY(QMetaObject::invokeMethod(
            paintedWith(window->contentItem(), QStringLiteral("studioCountChoice"), QStringLiteral("2")), "clicked"));
        QVERIFY(textOf(window, "studioOutcome").contains(QStringLiteral("1280 × 704")));
        QVERIFY(press(window, "studioGenerate"));
        QTRY_VERIFY_WITH_TIMEOUT(!session.aside() && studio.pending() == 0, 15000);
        QTRY_VERIFY(shown(window->contentItem(), QStringLiteral("studioSave")));
        const QString path = studio.requests().first().toMap().value("results").toList().first().toMap().value("path").toString();
        QVERIFY(QFileInfo::exists(path));
        if (m_clip) {
            auto* media = window->findChild<QMediaPlayer*>(QStringLiteral("studioMedia"));
            QVERIFY(media);
            QTRY_VERIFY_WITH_TIMEOUT(media->position() > 200, 10000);
            QCOMPARE(media->error(), QMediaPlayer::NoError);
            QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(path + QStringLiteral(".jpg")), 10000);
        }
        shoot(window, QStringLiteral("video"));

        // Borrar se pregunta, y el fichero se va aunque se estuviera viendo.
        QVERIFY(press(window, "studioDelete"));
        QObject* confirm = window->findChild<QObject*>("studioConfirmDelete");
        QTRY_VERIFY(confirm->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("studioConfirmDeleteButton"), "clicked"));
        QTRY_COMPARE(studio.requests().first().toMap().value("results").toList().size(), 1);
        QVERIFY(!QFileInfo::exists(path));

        // Una imagen, y con ella un video.
        QVERIFY(QMetaObject::invokeMethod(
            paintedWith(window->contentItem(), QStringLiteral("studioKindChoice"), QStringLiteral("Imagen")), "clicked"));
        QCOMPARE(textOf(window, "studioModelName"), QStringLiteral("flux2-klein"));
        window->findChild<QObject*>("studioPrompt")->setProperty("text", QStringLiteral("Un zorro"));
        QVERIFY(press(window, "studioGenerate"));
        QTRY_VERIFY_WITH_TIMEOUT(shown(window->contentItem(), QStringLiteral("studioAnimate")), 10000);
        QVERIFY(shown(window->contentItem(), QStringLiteral("studioPicture")));
        shoot(window, QStringLiteral("imagen"));
        QVERIFY(press(window, "studioAnimate"));
        QCOMPARE(textOf(window, "studioModelName"), QStringLiteral("wan2.2-ti2v-5b"));
        QVERIFY(shown(window->contentItem(), QStringLiteral("studioFirstFrame"))->property("full").toBool());
        QVERIFY(press(window, "studioAdvanced"));
        QTRY_VERIFY(shown(window->contentItem(), QStringLiteral("studioSteps")));
        QVERIFY(shown(window->contentItem(), QStringLiteral("studioGuidance")));
        shoot(window, QStringLiteral("animar"));
        m_settings.setTheme(QStringLiteral("light"));
        shoot(window, QStringLiteral("claro"));

        window->resize(window->minimumWidth(), window->minimumHeight());
        QTest::qWait(100);
        // No caben las dos mitades: el formulario y, al elegir algo, el resultado.
        QVERIFY(shown(window->contentItem(), QStringLiteral("studioPrompt")));
        QVERIFY(!shown(window->contentItem(), QStringLiteral("studioPicture")));
        shoot(window, QStringLiteral("estrecha"));
        QVERIFY(press(window, "studioRow"));
        QTRY_VERIFY(shown(window->contentItem(), QStringLiteral("studioPicture")));
        QVERIFY(!shown(window->contentItem(), QStringLiteral("studioPrompt")));
        for (const char* name : {"studioReuse", "studioDelete", "studioAddVariant"}) {
            QQuickItem* item = shown(window->contentItem(), QLatin1String(name));
            QVERIFY2(item, name);
            QTRY_VERIFY2(item->mapToScene(QPointF(item->width(), 0)).x() <= window->width(),
                         qPrintable(QStringLiteral("%1 llega a %2").arg(QLatin1String(name)).arg(
                             item->mapToScene(QPointF(item->width(), 0)).x())));
        }
        shoot(window, QStringLiteral("estrecha_resultado"));
        window->resize(1280, 800);

        // Los ajustes vuelven al Estudio, y el chat sigue donde estaba.
        window->setProperty("showSettings", true);
        QCOMPARE(textOf(window, "closeSettings"), QStringLiteral("Volver al Estudio"));
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("closeSettings"), "clicked"));
        QVERIFY(press(window, "modeChat"));
        QVERIFY(shown(window->contentItem(), QStringLiteral("composerBox")));
        QCOMPARE(session.messages()->rowCount(), 2);
    }

    // Con un modelo que siempre parte de una foto: texto y foto a la vez, y sin ella no se
    // genera.
    void textoYFotoALaVez() {
        QVERIFY(hexui::installTranslation(QLocale(QLocale::Spanish)));
        const QString photo = m_folder.filePath(QStringLiteral("zorro.png"));
        QImage image(360, 640, QImage::Format_RGB888);
        image.fill(QColor(0xc0, 0x60, 0x20));
        QVERIFY(image.save(photo));
        ChatSession session;
        m_settings.setEngine(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"), 0);
        m_settings.setStudioVideoModel(absolute(QStringLiteral("m/wan2.2-i2v-a14b-4steps.v10.hnf")));
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, session, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        window->resize(1280, 860);
        Studio& studio = *engine.findChild<hexcore::HexHost*>()->studio();
        QVERIFY(press(window, "modeStudio"));
        QTRY_VERIFY_WITH_TIMEOUT(shown(window->contentItem(), QStringLiteral("studioFirstFrame")), 5000);
        QCOMPARE(textOf(window, "studioPictureNeed"), QStringLiteral("Obligatoria"));
        window->findChild<QObject*>("studioPrompt")->setProperty("text", QStringLiteral("El zorro echa a correr"));
        QVERIFY(!shown(window->contentItem(), QStringLiteral("studioGenerate"))->isEnabled());
        QVERIFY(textOf(window, "studioOutcome").contains(QStringLiteral("foto")));
        shoot(window, QStringLiteral("falta_foto"));
        QVERIFY(QMetaObject::invokeMethod(shown(window->contentItem(), QStringLiteral("studioFirstFrame")), "picked",
                                          Q_ARG(QString, QUrl::fromLocalFile(photo).toString())));
        QTRY_VERIFY(shown(window->contentItem(), QStringLiteral("studioGenerate"))->isEnabled());
        QVERIFY(textOf(window, "studioOutcome").contains(QStringLiteral("81 fotogramas · 480 × 832")));
        shoot(window, QStringLiteral("texto_y_foto"));
        QVERIFY(press(window, "studioGenerate"));
        QTRY_VERIFY_WITH_TIMEOUT(!session.aside() && studio.pending() == 0 && !studio.working(), 15000);
        const QVariantMap request = studio.requests().first().toMap();
        QCOMPARE(request.value("results").toList().first().toMap().value("state").toString(), QStringLiteral("done"));
        QCOMPARE(request.value("form").toMap().value("prompt").toString(), QStringLiteral("El zorro echa a correr"));
        QVERIFY(!request.value("form").toMap().value("firstFrame").toString().isEmpty());

        // Uno que solo lee texto: la foto no se queda puesta haciendo creer que se usa.
        m_settings.setStudioVideoModel(absolute(QStringLiteral("m/wan2.2-t2v-a14b-4steps.v10.hnf")));
        QTRY_VERIFY_WITH_TIMEOUT(studio.capabilities("video", QStringLiteral("wan2.2-t2v-a14b-4steps.v10.hnf")).value("known").toBool(), 5000);
        QTRY_VERIFY(!shown(window->contentItem(), QStringLiteral("studioFirstFrame")));
    }

    // La foto, a otra escena: primero se ve la imagen y, si gusta, se anima con un botón.
    void unaFotoAOtraEscena() {
        QVERIFY(hexui::installTranslation(QLocale(QLocale::Spanish)));
        const QString photo = m_folder.filePath(QStringLiteral("botella.png"));
        QImage image(360, 640, QImage::Format_RGB888);
        image.fill(QColor(0x20, 0x80, 0x40));
        QVERIFY(image.save(photo));
        ChatSession session;
        m_settings.setEngine(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"), 0);
        m_settings.setStudioVideoModel(absolute(QStringLiteral("m/wan2.2-i2v-a14b-4steps.v10.hnf")));
        // Este no sabe partir de una foto.
        m_settings.setStudioImageModel(absolute(QStringLiteral("m/flux-qwen-image.hnf")));
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, session, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        window->resize(1280, 900);
        Studio& studio = *engine.findChild<hexcore::HexHost*>()->studio();
        const auto visible = [window](const char* name) { return shown(window->contentItem(), QLatin1String(name)); };
        QVERIFY(press(window, "modeStudio"));
        QTRY_VERIFY_WITH_TIMEOUT(visible("studioFirstFrame"), 5000);
        QVERIFY(!visible("studioStartScene"));
        QVERIFY(QMetaObject::invokeMethod(visible("studioFirstFrame"), "picked",
                                          Q_ARG(QString, QUrl::fromLocalFile(photo).toString())));
        QTRY_VERIFY(visible("studioStartScene"));
        QVERIFY(visible("studioStartPhoto")->property("checked").toBool());
        window->findChild<QObject*>("studioPrompt")->setProperty("text", QStringLiteral("encima de una roca en la playa"));
        QVERIFY(visible("studioGenerate")->isEnabled());

        // Sin un modelo que valga se dice, y se llega al catálogo de los de imagen.
        QVERIFY(press(window, "studioStartScene"));
        QTRY_VERIFY_WITH_TIMEOUT(visible("studioSceneMissing"), 8000);
        QVERIFY(!visible("studioGenerate")->isEnabled());
        shoot(window, QStringLiteral("escena_sin_modelo"));
        QVERIFY(press(window, "studioSceneModels"));
        QTRY_VERIFY(window->property("showSettings").toBool());
        QCOMPARE(window->property("settingsSection").toInt(), 1);
        window->setProperty("showSettings", false);

        m_settings.setStudioImageModel(absolute(QStringLiteral("m/flux2-klein.hnf")));
        QTRY_VERIFY_WITH_TIMEOUT(visible("studioGenerate") && visible("studioGenerate")->isEnabled(), 8000);
        QVERIFY(!visible("studioSceneMissing"));
        QCOMPARE(visible("studioGenerate")->property("text").toString(), QStringLiteral("Crear la escena"));
        shoot(window, QStringLiteral("otra_escena"));
        QVERIFY(press(window, "studioGenerate"));
        QTRY_VERIFY_WITH_TIMEOUT(visible("studioAnimate"), 15000);
        QVariantMap request = studio.requests().first().toMap();
        QCOMPARE(request.value("kind").toString(), QStringLiteral("image"));
        QVERIFY(request.value("form").toMap().value("scene").toBool());
        shoot(window, QStringLiteral("escena_hecha"));

        // Otra: se ve la nueva, no la de antes.
        QVERIFY(press(window, "studioAnotherScene"));
        QTRY_COMPARE_WITH_TIMEOUT(studio.requests().first().toMap().value("results").toList().size(), 2, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(!studio.working() && visible("studioAnimate"), 15000);
        const QVariantMap second = studio.requests().first().toMap().value("results").toList().at(1).toMap();
        QCOMPARE(window->findChild<QObject*>("studioState")->property("result").toMap().value("id"), second.value("id"));

        // «Petición» la vuelve a poner como estaba, para cambiarla.
        QVERIFY(press(window, "studioReuse"));
        QTRY_VERIFY(visible("studioStartScene") && visible("studioStartScene")->property("checked").toBool());

        // Y animarla genera el video sin rellenar nada más.
        QVERIFY(press(window, "studioAnimate"));
        QTRY_COMPARE_WITH_TIMEOUT(studio.requests().size(), 2, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(!studio.working() && studio.pending() == 0, 15000);
        request = studio.requests().first().toMap();
        QCOMPARE(request.value("kind").toString(), QStringLiteral("video"));
        QCOMPARE(request.value("results").toList().size(), 1);
        QCOMPARE(request.value("results").toList().first().toMap().value("state").toString(), QStringLiteral("done"));
        const QVariantMap form = request.value("form").toMap();
        QCOMPARE(form.value("prompt").toString(), QStringLiteral("encima de una roca en la playa"));
        QVERIFY(!form.contains("scene") && !form.contains("references"));
        const QString first = form.value("firstFrame").toString();
        QCOMPARE(QImage(studio.pathOf(first)).size(), QImage(second.value("path").toString()).size());
        QVERIFY(visible("studioStartPhoto")->property("checked").toBool());
    }

    // Lo mismo con los modelos de verdad: solo con HEXCORE_RUNTIME, HEXCORE_IMAGE_MODEL,
    // HEXCORE_VIDEO_MODEL y HEXCORE_PHOTO. HEXCORE_PROMPT es la escena, y HEXCORE_DOCUMENTS
    // la carpeta donde quedan la imagen y el video.
    void otraEscenaConLosModelosDeVerdad() {
        const auto given = [](const char* name) { return qEnvironmentVariable(name); };
        if (given("HEXCORE_RUNTIME").isEmpty() || given("HEXCORE_IMAGE_MODEL").isEmpty() ||
            given("HEXCORE_VIDEO_MODEL").isEmpty() || given("HEXCORE_PHOTO").isEmpty())
            QSKIP("HEXCORE_RUNTIME, HEXCORE_IMAGE_MODEL, HEXCORE_VIDEO_MODEL y HEXCORE_PHOTO sin definir");
        QVERIFY(hexui::installTranslation(QLocale(QLocale::Spanish)));
        ChatSession session;
        m_settings.setEngine(given("HEXCORE_RUNTIME"), QStringLiteral("modelo.hnf"), 0);
        m_settings.setStudioVideoModel(given("HEXCORE_VIDEO_MODEL"));
        m_settings.setStudioImageModel(given("HEXCORE_IMAGE_MODEL"));
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, session, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        window->resize(1280, 900);
        Studio& studio = *engine.findChild<hexcore::HexHost*>()->studio();
        const auto visible = [window](const char* name) { return shown(window->contentItem(), QLatin1String(name)); };
        const auto keep = [&](const char* name) {
            const QVariantMap made = studio.requests().first().toMap().value("results").toList().last().toMap();
            qInfo().noquote() << name << made.value("state").toString() << made.value("width").toInt() << "x"
                              << made.value("height").toInt() << made.value("ms").toLongLong() << "ms" << made.value("error").toString();
            if (!given("HEXCORE_DOCUMENTS").isEmpty())
                QFile::copy(made.value("path").toString(), QDir(given("HEXCORE_DOCUMENTS")).filePath(QLatin1String(name)));
            return made.value("state").toString() == QLatin1String("done");
        };
        QVERIFY(press(window, "modeStudio"));
        QTRY_VERIFY_WITH_TIMEOUT(visible("studioFirstFrame"), 60000);
        QVERIFY(QMetaObject::invokeMethod(visible("studioFirstFrame"), "picked",
                                          Q_ARG(QString, QUrl::fromLocalFile(given("HEXCORE_PHOTO")).toString())));
        QTRY_VERIFY(visible("studioStartScene"));
        QVERIFY(press(window, "studioStartScene"));
        window->findChild<QObject*>("studioForm")->setProperty("seconds", 2);
        window->findChild<QObject*>("studioPrompt")->setProperty("text", given("HEXCORE_PROMPT"));
        QTRY_VERIFY_WITH_TIMEOUT(visible("studioGenerate")->isEnabled(), 60000);
        QVERIFY(press(window, "studioGenerate"));
        QTRY_VERIFY_WITH_TIMEOUT(!studio.working() && studio.pending() == 0, 120000);
        QVERIFY(keep("escena.png"));
        shoot(window, QStringLiteral("escena_de_verdad"));
        QTRY_VERIFY(visible("studioAnimate") && visible("studioAnimate")->isEnabled());
        QVERIFY(press(window, "studioAnimate"));
        QTRY_COMPARE(studio.requests().size(), 2);
        QTRY_VERIFY_WITH_TIMEOUT(!studio.working() && studio.pending() == 0, 280000);
        QVERIFY(keep("escena.mp4"));
        shoot(window, QStringLiteral("escena_animada"));
    }

    // Con los dos en el equipo y elegido el que solo lee texto: el hueco está, y al poner
    // una foto pasa al que sabe partir de ella. Al volver al de texto, la foto se quita.
    void unaFotoEligeElModeloQueLaUsa() {
        QTemporaryDir models;
        const QString text = QStringLiteral("wan2.2-t2v-a.hnf"), fromPhoto = QStringLiteral("wan2.2-i2v-a.hnf");
        QByteArray list;
        for (const QString& name : {text, fromPhoto}) {
            QFile file(models.filePath(name));
            QVERIFY(file.open(QIODevice::WriteOnly) && file.write("x") == 1);
            list += QByteArray(list.isEmpty() ? "" : ", ") + "{\"id\": \"" + name.toUtf8() + "\", \"name\": \"" + name.toUtf8() +
                    "\", \"file\": \"" + name.toUtf8() + "\", \"size\": 1, \"sha256\": \"" +
                    QByteArray(64, list.isEmpty() ? 'a' : 'b') + "\"}";
        }
        const QString catalog = models.filePath(QStringLiteral("catalog.json"));
        QFile file(catalog);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("{\"format\": \"hex-catalog\", \"version\": 1, \"models\": [], \"video_models\": [" + list + "]}");
        file.close();
        const QString photo = m_folder.filePath(QStringLiteral("gato.png"));
        QImage image(64, 64, QImage::Format_RGB888);
        image.fill(Qt::gray);
        QVERIFY(image.save(photo));
        const QString before = m_settings.catalogUrl();
        m_settings.setCatalogUrl(QUrl::fromLocalFile(catalog).toString());
        m_settings.setModelsFolder(models.path());
        const auto restore = qScopeGuard([&] { m_settings.setCatalogUrl(before); });
        m_settings.setStudioVideoModel(models.filePath(text));
        ChatSession session;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, session, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        window->resize(1280, 860);
        QVERIFY(press(window, "modeStudio"));
        QTRY_VERIFY_WITH_TIMEOUT(shown(window->contentItem(), QStringLiteral("studioFirstFrame")), 8000);
        QCOMPARE(textOf(window, "studioModelName"), text);
        QCOMPARE(QFileInfo(m_settings.studioVideoModel()).fileName(), text);
        QVERIFY(QMetaObject::invokeMethod(shown(window->contentItem(), QStringLiteral("studioFirstFrame")), "picked",
                                          Q_ARG(QString, QUrl::fromLocalFile(photo).toString())));
        QTRY_COMPARE(textOf(window, "studioModelName"), fromPhoto);
        QVERIFY(shown(window->contentItem(), QStringLiteral("studioFirstFrame"))->property("full").toBool());
        m_settings.setStudioVideoModel(models.filePath(text));
        QTRY_VERIFY(!shown(window->contentItem(), QStringLiteral("studioFirstFrame"))->property("full").toBool());
        QCOMPARE(textOf(window, "studioModelName"), text);
    }

    // Con un modelo que solo parte de texto: sin huecos para imágenes ni «Animar», con sus
    // calidades y sus LoRA.
    void unModeloSoloDeTexto() {
        QVERIFY(hexui::installTranslation(QLocale(QLocale::Spanish)));
        for (const char* name : {"acuarela_high_noise.safetensors", "acuarela_low_noise.safetensors", "zoom.safetensors"}) {
            QFile file(m_folder.filePath(QLatin1String(name)));
            QVERIFY(file.open(QIODevice::WriteOnly));
        }
        ChatSession session;
        m_settings.setEngine(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"), 0);
        m_settings.setStudioVideoModel(absolute(QStringLiteral("m/wan2.2-t2v-a14b-4steps.v10.hnf")));
        m_settings.setStudioImageModel(absolute(QStringLiteral("m/flux2-klein.hnf")));
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, session, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        window->resize(1280, 860);
        Studio& studio = *engine.findChild<hexcore::HexHost*>()->studio();
        QVERIFY(press(window, "modeStudio"));
        QTRY_VERIFY_WITH_TIMEOUT(shown(window->contentItem(), QStringLiteral("studioLoraAdd")), 5000);
        QVERIFY(!shown(window->contentItem(), QStringLiteral("studioFirstFrame")));
        QVERIFY(!shown(window->contentItem(), QStringLiteral("studioReferencePicture")));
        QObject* loras = window->findChild<QObject*>("studioLoras");
        QVERIFY(QMetaObject::invokeMethod(loras, "add", Q_ARG(QVariant, QVariant(QStringList{
            QUrl::fromLocalFile(m_folder.filePath("acuarela_low_noise.safetensors")).toString(),
            QUrl::fromLocalFile(m_folder.filePath("zoom.safetensors")).toString()}))));
        QTRY_VERIFY(paintedWith(window->contentItem(), QStringLiteral("studioLoraName"), QStringLiteral("zoom")));
        QVERIFY(paintedWith(window->contentItem(), QStringLiteral("studioLoraName"), QStringLiteral("acuarela")));
        window->findChild<QObject*>("studioPrompt")->setProperty("text", QStringLiteral("Un perro corre por la playa, lento"));
        QVERIFY(textOf(window, "studioOutcome").contains(QStringLiteral("81 fotogramas · 832 × 480")));
        QVERIFY(press(window, "studioGenerate"));
        QTRY_VERIFY_WITH_TIMEOUT(textOf(window, "studioStateText").contains(QStringLiteral("Paso 3 de 4")), 5000);
        shoot(window, QStringLiteral("lora"));
        const QVariantMap form = studio.requests().first().toMap().value("form").toMap();
        QCOMPARE(form.value("loras").toList().size(), 2);
        QVERIFY(press(window, "studioStop"));
        QTRY_VERIFY_WITH_TIMEOUT(!session.aside(), 5000);

        // «Petición» las devuelve al formulario, y se quitan con su equis.
        QVERIFY(press(window, "studioLoraRemove"));
        QTRY_VERIFY(!paintedWith(window->contentItem(), QStringLiteral("studioLoraName"), QStringLiteral("acuarela")));
        QVERIFY(press(window, "studioReuse"));
        QTRY_VERIFY(paintedWith(window->contentItem(), QStringLiteral("studioLoraName"), QStringLiteral("acuarela")));

        QVERIFY(QMetaObject::invokeMethod(
            paintedWith(window->contentItem(), QStringLiteral("studioKindChoice"), QStringLiteral("Imagen")), "clicked"));
        QVERIFY(!shown(window->contentItem(), QStringLiteral("studioLoraAdd")));
        window->findChild<QObject*>("studioPrompt")->setProperty("text", QStringLiteral("Un zorro"));
        QVERIFY(press(window, "studioGenerate"));
        QTRY_VERIFY_WITH_TIMEOUT(shown(window->contentItem(), QStringLiteral("studioReference")), 10000);
        QVERIFY(!shown(window->contentItem(), QStringLiteral("studioAnimate")));
    }
};

QTEST_MAIN(MainWindowStudioTest)
#include "test_main_window_studio.moc"
