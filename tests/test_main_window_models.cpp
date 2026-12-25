// Ajustes › Modelos: el catálogo, sus variantes y la biblioteca de texto e imagen.
// La ventana de verdad sobre el runtime de mentira; lo común, en window_test_support.
#include "window_test_support.hpp"

class MainWindowModelsTest : public WindowTestBase {
    Q_OBJECT

private slots:
    void init() { resetSettings(); }

    // En Ajustes › Modelos se ve el catálogo, se baja un modelo y se usa.
    void elCatalogoDeModelos() {
        hexui::installTranslation(QLocale("es"));
        QTemporaryDir dir;
        const QByteArray model(200000, 'h');
        ModelSite site;
        site.files.insert("/c/catalog.json",
                          "{\"format\": \"hex-catalog\", \"version\": 1, \"models\": [{\"id\": \"mini\", "
                          "\"name\": \"Mini 1B\", \"parameters\": \"1B\", \"quantization\": \"hq4\", "
                          "\"vision\": true, \"tools\": true, \"memory_gb\": 2, "
                          "\"about\": {\"en\": \"A small one for testing.\", \"es\": \"Uno pequeño para probar.\"}, "
                          "\"file\": \"mini.hnf\", \"size\": " + QByteArray::number(model.size()) +
                          ", \"sha256\": \"" + QCryptographicHash::hash(model, QCryptographicHash::Sha256).toHex() +
                          "\"}]}");
        site.files.insert("/c/mini.hnf", model);
        m_settings.setModelsFolder(dir.filePath(QStringLiteral("modelos")));
        m_settings.setCatalogUrl(site.url(QStringLiteral("/c/catalog.json")));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.start(m_settings.runtimePath(), m_settings.modelPath(), m_settings.engineArguments());
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        auto shownText = [&](const QString& name) {
            QQuickItem* item = painted(window->contentItem(), name);
            return item ? item->property("text").toString() : QStringLiteral("<no se ve>");
        };
        window->setProperty("showSettings", true);
        window->setProperty("settingsSection", 1);
        QTRY_VERIFY(painted(window->contentItem(), QStringLiteral("catalogModel")));
        QTRY_COMPARE(shownText(QStringLiteral("catalogAction")), QStringLiteral("Descargar"));
        QVERIFY(painted(window->contentItem(), QStringLiteral("catalogModel"))->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(painted(window->contentItem(), QStringLiteral("catalogAction")), "clicked"));
        QTRY_VERIFY_WITH_TIMEOUT(painted(window->contentItem(), QStringLiteral("installedModel")), 5000);
        QTRY_COMPARE(shownText(QStringLiteral("catalogProgress")), QStringLiteral("Descargado."));
        const QString path = dir.filePath(QStringLiteral("modelos/mini.hnf"));
        QVERIFY(QFile::exists(path));
        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            window->resize(1280, 800);
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_modelos.png")));
        }
        // En el catálogo no se usa: lleva a Motor y modelo, donde se elige.
        QVERIFY(!painted(window->contentItem(), QStringLiteral("catalogUse")));
        QCOMPARE(shownText(QStringLiteral("catalogChoose")), QStringLiteral("Elegir en Motor y modelo"));
        QVERIFY(QMetaObject::invokeMethod(painted(window->contentItem(), QStringLiteral("catalogChoose")), "clicked"));
        QTRY_COMPARE(window->property("settingsSection").toInt(), 0);
        QQuickItem* installed = painted(window->contentItem(), QStringLiteral("installedModel"), QStringLiteral("Mini 1B"));
        QVERIFY(installed);
        QVERIFY(QMetaObject::invokeMethod(painted(installed, QStringLiteral("useModel")), "clicked"));
        QTRY_COMPARE(m_settings.modelPath(), QDir::fromNativeSeparators(path));
        QTRY_COMPARE(painted(installed, QStringLiteral("useModel"))->property("text").toString(), QStringLiteral("En uso"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
    }

    // Un modelo con variantes: se recomienda la que cabe en la tarjeta, se puede
    // elegir otra y se baja la elegida.
    void lasVariantesDelCatalogo() {
        hexui::installTranslation(QLocale("es"));
        QTemporaryDir dir;
        const QByteArray small(100000, 's');
        const QByteArray big(150000, 'b');
        auto fields = [](const QByteArray& file, const QByteArray& data) {
            return "\"file\": \"" + file + "\", \"size\": " + QByteArray::number(data.size()) + ", \"sha256\": \""
                   + QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex() + "\"";
        };
        ModelSite site;
        site.files.insert("/c/catalog.json",
                          "{\"format\": \"hex-catalog\", \"version\": 1, \"models\": [{\"id\": \"q9\", "
                          "\"name\": \"Qwen 3.5 9B\", \"parameters\": \"9B\", \"vision\": true, \"thinking\": true, \"variants\": ["
                          "{\"id\": \"8gb\", \"name\": {\"en\": \"For 8 GB\", \"es\": \"Para 8 GB\"}, \"vram_gb\": 8, "
                          "\"quantization\": \"hq44\", \"recipe\": \"todo=hq44\", " + fields("q9-8.hnf", small) + "}, "
                          "{\"id\": \"12gb\", \"name\": {\"en\": \"For 12 GB\", \"es\": \"Para 12 GB\"}, \"vram_gb\": 12, "
                          "\"quantization\": \"hq8k\", \"recipe\": \"todo=hq8k\", " + fields("q9-12.hnf", big) + "}]}]}");
        site.files.insert("/c/q9-8.hnf", small);
        site.files.insert("/c/q9-12.hnf", big);
        m_settings.setModelsFolder(dir.filePath(QStringLiteral("modelos")));
        m_settings.setCatalogUrl(site.url(QStringLiteral("/c/catalog.json")));
        qputenv("HEXCORE_VRAM_GB", "12");
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        qunsetenv("HEXCORE_VRAM_GB");
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        QQuickItem* root = window->contentItem();
        window->setProperty("showSettings", true);
        window->setProperty("settingsSection", 1);
        QTRY_VERIFY(painted(root, QStringLiteral("catalogModel")));
        QTRY_VERIFY(paintsIn(root, QStringLiteral("gpuNote"), QStringLiteral("12 GB de VRAM")));
        // La de 12 GB sale recomendada y elegida.
        QQuickItem* twelve = paintedWith(root, QStringLiteral("catalogVariant"), QStringLiteral("Para 12 GB"));
        QQuickItem* eight = paintedWith(root, QStringLiteral("catalogVariant"), QStringLiteral("Para 8 GB"));
        QVERIFY(twelve && eight);
        QVERIFY(twelve->property("text").toString().contains(QStringLiteral("recomendada")));
        QVERIFY(twelve->property("checked").toBool());
        QVERIFY(!eight->property("checked").toBool());
        QVERIFY(paintsIn(root, QStringLiteral("catalogFit"), QStringLiteral("Recomendada para tu tarjeta (12 GB): Para 12 GB.")));
        QQuickItem* card = painted(root, QStringLiteral("catalogModel"));
        QVERIFY(card->property("description").toString().contains(QStringLiteral("hq8")));
        QVERIFY(card->property("description").toString().contains(QStringLiteral("12 GB de VRAM")));
        // Visión y pensar van como iconos, no en el texto; sin herramientas, sin su icono.
        QVERIFY(!card->property("description").toString().contains(QStringLiteral("visión")));
        QVERIFY(painted(card, QStringLiteral("abilityVision"))->isVisible());
        QVERIFY(painted(card, QStringLiteral("abilityThinking"))->isVisible());
        QVERIFY(!painted(card, QStringLiteral("abilityTools"))->isVisible());
        QCOMPARE(painted(card, QStringLiteral("abilityThinking"))->property("tip").toString(), QStringLiteral("Piensa antes de responder"));
        // Se elige la de 8 GB y se baja esa.
        QVERIFY(QMetaObject::invokeMethod(eight, "clicked"));
        QTRY_VERIFY(painted(root, QStringLiteral("catalogModel"))->property("description").toString().contains(QStringLiteral("hq4")));
        QVERIFY(QMetaObject::invokeMethod(painted(root, QStringLiteral("catalogAction")), "clicked"));
        QTRY_VERIFY_WITH_TIMEOUT(painted(root, QStringLiteral("installedModel"), QStringLiteral("Qwen 3.5 9B")), 5000);
        QVERIFY(QFile::exists(dir.filePath(QStringLiteral("modelos/q9-8.hnf"))));
        QVERIFY(!QFile::exists(dir.filePath(QStringLiteral("modelos/q9-12.hnf"))));
        // Sigue elegida la bajada aunque la lista se rehaga.
        QTRY_VERIFY(paintedWith(root, QStringLiteral("catalogVariant"), QStringLiteral("Para 8 GB"))->property("checked").toBool());
        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        // Con la variante cargada, la cabecera dice su nombre del catálogo.
        chat.start(QStringLiteral(FAKE_RUNTIME), dir.filePath(QStringLiteral("modelos/q9-8.hnf")));
        QTRY_COMPARE_WITH_TIMEOUT(textOf(window, "modelInfo"), QStringLiteral("Qwen 3.5 9B · visión"), 5000);
        // La píldora de la cabecera abre los modelos de la carpeta, con el cargado marcado.
        window->setProperty("showSettings", false);
        QObject* modelMenu = window->findChild<QObject*>("modelMenu");
        QVERIFY(modelMenu);
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("modelPill"), "clicked"));
        QTRY_VERIFY(modelMenu->property("opened").toBool());
        auto* menuItem = qobject_cast<QQuickItem*>(modelMenu->property("contentItem").value<QObject*>());
        QQuickItem* loaded = paintedWith(menuItem, QStringLiteral("modelChoice"), QStringLiteral("Qwen 3.5 9B"));
        QVERIFY(loaded);
        QVERIFY(loaded->property("chosen").toBool());
        QVERIFY(paintedWith(menuItem, QStringLiteral("modelSettings"), QStringLiteral("Configuración del motor y el modelo…")));
        QVERIFY(QMetaObject::invokeMethod(loaded, "clicked"));
        QTRY_VERIFY(!modelMenu->property("visible").toBool());
        if (!folder.isEmpty()) {
            window->resize(1280, 800);
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_variantes.png")));
        }
    }

    // La biblioteca separa los modelos de texto y los de imagen; uno de imagen se
    // elige como modelo de imagen (en Ajustes y en la cabecera), nunca como el de chat.
    void bibliotecaDeTextoEImagen() {
        hexui::installTranslation(QLocale("es"));
        QTemporaryDir dir;
        const QByteArray mini(100000, 'm');
        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        // FLUX con su tamaño de verdad (7,6 GB). Solo para las capturas se pone un
        // fichero de ese tamaño, para que salga descargado; si no, uno pequeño, que
        // la carpeta reconoce igual por su nombre.
        const qint64 fluxSize = 8160437862LL;
        ModelSite site;
        site.files.insert("/c/catalog.json",
                          "{\"format\": \"hex-catalog\", \"version\": 1, \"models\": [{\"id\": \"mini\", "
                          "\"name\": \"Mini 1B\", \"parameters\": \"1B\", \"quantization\": \"hq4\", \"vision\": true, \"image_chat\": false, "
                          "\"about\": {\"en\": \"A small one to chat.\", \"es\": \"Uno pequeño para conversar.\"}, "
                          "\"file\": \"mini.hnf\", \"size\": " + QByteArray::number(mini.size()) + ", \"sha256\": \""
                          + QCryptographicHash::hash(mini, QCryptographicHash::Sha256).toHex() + "\"}], "
                          "\"image_models\": [{\"id\": \"flux2-klein-4b\", \"name\": \"FLUX.2 [klein] 4B\", \"parameters\": \"4B\", "
                          "\"vision\": true, \"about\": {\"en\": \"Creates images from what you ask in the chat.\", "
                          "\"es\": \"Crea imágenes a partir de lo que pides en el chat.\"}, \"variants\": [{\"id\": \"hq8\", "
                          "\"name\": {\"en\": \"HQ8\", \"es\": \"HQ8\"}, \"quantization\": \"hq8\", \"vram_gb\": 12, "
                          "\"file\": \"flux2-klein-4b-hq8.hnf\", \"size\": " + QByteArray::number(fluxSize) + ", \"sha256\": \""
                          + QByteArray(64, 'f') + "\"}]}]}");
        QDir().mkpath(dir.filePath(QStringLiteral("modelos")));
        {
            QFile file(dir.filePath(QStringLiteral("modelos/mini.hnf")));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(mini);
        }
        const QString flux = dir.filePath(QStringLiteral("modelos/flux2-klein-4b-hq8.hnf"));
        {
            QFile file(flux);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("flux");
            if (!folder.isEmpty())
                QVERIFY(file.resize(fluxSize));
        }
        m_settings.setModelsFolder(dir.filePath(QStringLiteral("modelos")));
        m_settings.setCatalogUrl(site.url(QStringLiteral("/c/catalog.json")));
        qputenv("HEXCORE_VRAM_GB", "12");
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        qunsetenv("HEXCORE_VRAM_GB");
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        QQuickItem* root = window->contentItem();
        chat.start(m_settings.runtimePath(), m_settings.modelPath(), m_settings.engineArguments());
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        auto capture = [&](const char* name) {
            if (folder.isEmpty())
                return;
            window->resize(1280, 800);
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath(QLatin1String(name))));
        };

        // Modelos es solo el catálogo. Pestaña Texto, la de entrada: solo los de chat.
        window->setProperty("showSettings", true);
        window->setProperty("settingsSection", 1);
        QTRY_VERIFY(painted(root, QStringLiteral("catalogModel"), QStringLiteral("Mini 1B")));
        QVERIFY(painted(root, QStringLiteral("libraryText"))->property("checked").toBool());
        QCOMPARE(painted(root, QStringLiteral("libraryImage"))->property("text").toString(), QStringLiteral("Imagen"));
        QVERIFY(!painted(root, QStringLiteral("catalogModel"), QStringLiteral("FLUX.2 [klein] 4B")));
        QVERIFY(!painted(root, QStringLiteral("catalogUse")));
        capture("hex-core_biblioteca_texto.png");

        // Pestaña Imagen: solo FLUX, sin iconos de chat aunque el catálogo diga visión.
        QVERIFY(QMetaObject::invokeMethod(painted(root, QStringLiteral("libraryImage")), "clicked"));
        QTRY_VERIFY(painted(root, QStringLiteral("catalogModel"), QStringLiteral("FLUX.2 [klein] 4B")));
        QVERIFY(!painted(root, QStringLiteral("catalogModel"), QStringLiteral("Mini 1B")));
        QQuickItem* card = painted(root, QStringLiteral("catalogModel"), QStringLiteral("FLUX.2 [klein] 4B"));
        QVERIFY(card->property("description").toString().contains(QStringLiteral("crea imágenes")));
        QVERIFY(card->property("description").toString().contains(QStringLiteral("7,6 GB")));
        QVERIFY(!painted(card, QStringLiteral("abilityVision"))->isVisible());
        // Cada modelo es una fila cerrada que dice cómo está; al abrirla salen los botones.
        // (Sin capturas el fichero de FLUX es pequeño y no cuenta como bajado: dice su tamaño.)
        const QString state = painted(card, QStringLiteral("catalogState"))->property("text").toString();
        QVERIFY2(state == QStringLiteral("Descargado") || state == QStringLiteral("7,6 GB"), qPrintable(state));
        auto buttonShown = [&] {
            return painted(card, QStringLiteral("catalogChoose"))->isVisible()
                   || painted(card, QStringLiteral("catalogAction"))->isVisible();
        };
        QVERIFY(!buttonShown());
        QQuickItem* settingsView = painted(root, QStringLiteral("settingsView"));
        settingsView->setProperty("openModel", QStringLiteral("flux2-klein-4b"));
        QTRY_VERIFY(buttonShown());
        capture("hex-core_biblioteca_imagen.png");
        settingsView->setProperty("openModel", QString());

        // Los bajados se eligen en Motor y modelo, también separados en Texto / Imagen.
        window->setProperty("settingsSection", 0);
        QTRY_VERIFY(painted(root, QStringLiteral("installedModel"), QStringLiteral("Mini 1B")));
        QVERIFY(painted(root, QStringLiteral("installedText"))->property("checked").toBool());
        QVERIFY(!painted(root, QStringLiteral("installedModel"), QStringLiteral("FLUX.2 [klein] 4B")));
        QVERIFY(QMetaObject::invokeMethod(painted(root, QStringLiteral("installedImage")), "clicked"));
        QTRY_VERIFY(painted(root, QStringLiteral("installedModel"), QStringLiteral("FLUX.2 [klein] 4B")));
        QVERIFY(!painted(root, QStringLiteral("installedModel"), QStringLiteral("Mini 1B")));
        QQuickItem* row = painted(root, QStringLiteral("installedModel"), QStringLiteral("FLUX.2 [klein] 4B"));
        // «Usar» lo elige como modelo de imagen; el de chat no cambia.
        QVERIFY(QMetaObject::invokeMethod(painted(row, QStringLiteral("useModel")), "clicked"));
        QTRY_COMPARE(m_settings.imageModelPath(), QDir::fromNativeSeparators(QDir::toNativeSeparators(flux)));
        QCOMPARE(m_settings.modelPath(), QStringLiteral("modelo.hnf"));
        QTRY_COMPARE(painted(row, QStringLiteral("useModel"))->property("text").toString(), QStringLiteral("En uso"));
        // La página de Motor y modelo, desplazada hasta abajo para ver los bajados.
        QQuickItem* scroll = row;
        while (scroll && !scroll->inherits("QQuickScrollView"))
            scroll = scroll->parentItem();
        QVERIFY(scroll);
        QObject* flick = scroll->property("contentItem").value<QObject*>();
        QVERIFY(flick);
        if (!folder.isEmpty()) {
            window->resize(1280, 800);
            QTest::qWait(200);
            flick->setProperty("contentY", qMax(0.0, flick->property("contentHeight").toDouble()
                                                     - flick->property("height").toDouble()));
            capture("hex-core_motor_bajados.png");
            flick->setProperty("contentY", 0);
        }

        // Motor y modelo: el de chat y el de imagen, cada uno en su sitio.
        window->setProperty("settingsSection", 0);
        QTRY_VERIFY(painted(root, QStringLiteral("settingsImageModel")));
        QQuickItem* box = painted(root, QStringLiteral("settingsImageModel"));
        QTRY_COMPARE(box->property("currentText").toString(), QStringLiteral("FLUX.2 [klein] 4B"));
        // Al volver a mirar la carpeta, el desplegable sigue en el elegido y no
        // vuelve a «Ninguno» (la cabecera sí lo seguía diciendo).
        {
            QObject* page = box;
            while (page && !page->property("models").isValid())
                page = page->parent();
            QVERIFY(page);
            QObject* library = page->property("models").value<QObject*>();
            QVERIFY(library);
            const QString other = dir.filePath(QStringLiteral("modelos/otro.hnf"));
            {
                QFile file(other);
                QVERIFY(file.open(QIODevice::WriteOnly));
                file.write("otro");
            }
            QVERIFY(QMetaObject::invokeMethod(library, "refreshInstalled"));
            QTest::qWait(100);
            QCOMPARE(box->property("currentText").toString(), QStringLiteral("FLUX.2 [klein] 4B"));
            QVERIFY(QFile::remove(other));
            QVERIFY(QMetaObject::invokeMethod(library, "refreshInstalled"));
            QTest::qWait(100);
            QCOMPARE(box->property("currentText").toString(), QStringLiteral("FLUX.2 [klein] 4B"));
            // Como al arrancar: sin catálogo el modelo sale con el nombre del
            // fichero, y cuando llega el catálogo pasa a su nombre sin que el
            // desplegable vuelva a «Ninguno».
            m_settings.setCatalogUrl(site.url(QStringLiteral("/c/no-esta.json")));
            QVERIFY(QMetaObject::invokeMethod(library, "refreshCatalog"));
            QTRY_COMPARE(box->property("currentText").toString(), QStringLiteral("flux2-klein-4b-hq8.hnf"));
            m_settings.setCatalogUrl(site.url(QStringLiteral("/c/catalog.json")));
            QVERIFY(QMetaObject::invokeMethod(library, "refreshCatalog"));
            QTRY_COMPARE(library->property("catalogState").toString(), QStringLiteral("ready"));
            QTRY_COMPARE(box->property("currentText").toString(), QStringLiteral("FLUX.2 [klein] 4B"));
        }
        // El de chat también se elige por su nombre, con el que hay ahora aunque no esté en la carpeta.
        QQuickItem* chatBox = painted(root, QStringLiteral("settingsChatModel"));
        QTRY_COMPARE(chatBox->property("currentText").toString(), QStringLiteral("modelo.hnf"));
        // Un modelo de imagen no se guarda como modelo de chat.
        QQuickItem* model = painted(root, QStringLiteral("settingsModel"));
        model->setProperty("text", flux);
        QVERIFY(QMetaObject::invokeMethod(painted(root, QStringLiteral("settingsSave")), "clicked"));
        QCOMPARE(m_settings.modelPath(), QStringLiteral("modelo.hnf"));
        QTRY_VERIFY(paintsIn(root, QStringLiteral("chatModelNote"), QStringLiteral("modelo de imagen")));
        model->setProperty("text", m_settings.modelPath());
        QTRY_VERIFY(!paintsIn(root, QStringLiteral("chatModelNote"), QStringLiteral("modelo de imagen")));
        capture("hex-core_ajustes_modelos.png");

        // En la lista de la píldora de la cabecera, en su apartado y marcado.
        window->setProperty("showSettings", false);
        QObject* modelMenu = window->findChild<QObject*>("modelMenu");
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("modelPill"), "clicked"));
        QTRY_VERIFY(modelMenu->property("opened").toBool());
        auto* menuItem = qobject_cast<QQuickItem*>(modelMenu->property("contentItem").value<QObject*>());
        QQuickItem* fluxChoice = paintedWith(menuItem, QStringLiteral("imageModelChoice"), QStringLiteral("FLUX.2 [klein] 4B"));
        QVERIFY(fluxChoice);
        QVERIFY(fluxChoice->property("chosen").toBool());
        capture("hex-core_cabecera_imagen.png");
        // «Ninguno», desde la misma lista, lo quita.
        QQuickItem* none = paintedWith(menuItem, QStringLiteral("imageModelChoice"), QStringLiteral("Ninguno"));
        QVERIFY(none && !none->property("chosen").toBool());
        QVERIFY(QMetaObject::invokeMethod(none, "clicked"));
        QTRY_COMPARE(m_settings.imageModelPath(), QString());
        QTRY_VERIFY(!modelMenu->property("visible").toBool());
        window->setProperty("showSettings", true);
        QTRY_COMPARE(box->property("currentText").toString(), QStringLiteral("Ninguno"));

        // Elegir el de chat en el desplegable y guardar: deja de decir «sin guardar»
        // aunque la carpeta dé la ruta con «\» y Settings la guarde con «/».
        window->setProperty("showSettings", true);
        settingsView = painted(root, QStringLiteral("settingsView"));
        // Primero otro modelo guardado, para que elegir «Mini 1B» sea un cambio.
        painted(root, QStringLiteral("settingsModel"))->setProperty("text", QStringLiteral("modelo.hnf"));
        QVERIFY(QMetaObject::invokeMethod(painted(root, QStringLiteral("settingsSave")), "clicked"));
        QTRY_COMPARE(m_settings.modelPath(), QStringLiteral("modelo.hnf"));
        QTRY_VERIFY(!settingsView->property("engineUnsaved").toBool());
        int miniIndex = -1;
        QVERIFY(QMetaObject::invokeMethod(chatBox, "find", Q_RETURN_ARG(int, miniIndex), Q_ARG(QString, QStringLiteral("Mini 1B"))));
        QVERIFY(miniIndex >= 0);
        QVERIFY(QMetaObject::invokeMethod(chatBox, "activated", Q_ARG(int, miniIndex)));
        QTRY_COMPARE(chatBox->property("currentText").toString(), QStringLiteral("Mini 1B"));
        QVERIFY(settingsView->property("engineUnsaved").toBool());
        QVERIFY(QMetaObject::invokeMethod(painted(root, QStringLiteral("settingsSave")), "clicked"));
        QTRY_VERIFY(m_settings.modelPath().endsWith(QStringLiteral("/mini.hnf")));
        QTRY_VERIFY(!settingsView->property("engineUnsaved").toBool());
        QCOMPARE(chatBox->property("currentText").toString(), QStringLiteral("Mini 1B"));

        // Mini 1B, según el catálogo, no conviene para pedirle imágenes: con un
        // modelo de imagen elegido, Ajustes lo avisa; sin él, no.
        QVERIFY(!paintsIn(root, QStringLiteral("imageModelNote"), QStringLiteral("desactivadas con")));
        m_settings.setImageModelPath(flux);
        QTRY_VERIFY(paintsIn(root, QStringLiteral("imageModelNote"), QStringLiteral("Las imágenes están desactivadas con Mini 1B")));
        m_settings.setImageModelPath(QString());
        QTRY_VERIFY(!paintsIn(root, QStringLiteral("imageModelNote"), QStringLiteral("desactivadas con")));
    }

    // La biblioteca de video: su pestaña, lo que dice de cada uno y el motor que pide.
    // Con HEXCORE_CATALOG, el catálogo de ese fichero, para mirar uno antes de publicarlo.
    void bibliotecaDeVideo() {
        hexui::installTranslation(QLocale("es"));
        QTemporaryDir dir;
        ModelSite site;
        QByteArray json = "{\"format\": \"hex-catalog\", \"version\": 1, \"models\": [{\"id\": \"mini\", \"name\": \"Mini 1B\", "
                          "\"file\": \"mini.hnf\", \"size\": 4, \"sha256\": \"" + QByteArray(64, 'a') + "\"}], "
                          "\"video_models\": [{\"id\": \"wan2.2-t2v-a14b\", \"name\": \"Wan 2.2 T2V 14B\", "
                          "\"about\": {\"en\": \"Videos.\", \"es\": \"Crea videos.\"}, \"quantization\": \"hq8/hq5/hq4\", "
                          "\"min_engine\": \"2026.12.25\", \"vram_gb\": 8, \"file\": \"wan2.2-t2v.hnf\", \"size\": 27165000881, "
                          "\"sha256\": \"" + QByteArray(64, 'b') + "\"}]}";
        if (QFile real(qEnvironmentVariable("HEXCORE_CATALOG")); !real.fileName().isEmpty()) {
            QVERIFY(real.open(QIODevice::ReadOnly));
            json = real.readAll();
        }
        site.files.insert("/c/catalog.json", json);
        // Un motor instalado de antes de los videos, y es el que se usa.
        hexcore::Settings settings;
        settings.open(dir.filePath(QStringLiteral("settings.ini")));
        const QString version = QStringLiteral("2026.12.23.1");
        const QString engineDir = QDir(settings.engineFolder()).filePath(version);
        QVERIFY(QDir().mkpath(engineDir));
        const auto write = [](const QString& path, const QByteArray& bytes) {
            QFile file(path);
            return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
        };
        const QString runtime = QDir(engineDir).filePath(QStringLiteral("helios_runtime.exe"));
        QVERIFY(write(runtime, "x"));
        QVERIFY(write(QDir(engineDir).filePath(QStringLiteral("engine.json")),
                      "{\"version\": \"" + version.toUtf8() + "\", \"runtime\": \"helios_runtime.exe\"}"));
        settings.setEngine(runtime, QStringLiteral("modelo.hnf"), 0);
        settings.setCatalogUrl(site.url(QStringLiteral("/c/catalog.json")));
        qputenv("HEXCORE_VRAM_GB", "7.7");
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, settings);
        qunsetenv("HEXCORE_VRAM_GB");
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        QQuickItem* root = window->contentItem();
        window->resize(1280, 800);
        window->setProperty("showSettings", true);
        window->setProperty("settingsSection", 1);
        const QString wan = QStringLiteral("Wan 2.2 T2V 14B");
        QTRY_VERIFY(painted(root, QStringLiteral("libraryVideo")));
        QVERIFY(!painted(root, QStringLiteral("catalogModel"), wan));
        QVERIFY(QMetaObject::invokeMethod(painted(root, QStringLiteral("libraryVideo")), "clicked"));
        QTRY_VERIFY_WITH_TIMEOUT(painted(root, QStringLiteral("catalogModel"), wan), 5000);
        QVERIFY(!painted(root, QStringLiteral("catalogModel"), QStringLiteral("Mini 1B")));
        QQuickItem* card = painted(root, QStringLiteral("catalogModel"), wan);
        const QString facts = card->property("description").toString();
        for (const char* one : {"crea videos", "25,3 GB", "motor 2026.12.25 o posterior"})
            QVERIFY2(facts.contains(QLatin1String(one)), qPrintable(facts));
        painted(root, QStringLiteral("settingsView"))->setProperty("openModel", QStringLiteral("wan2.2-t2v-a14b"));
        QTRY_VERIFY(painted(card, QStringLiteral("catalogEngine"))->isVisible());
        QVERIFY(painted(card, QStringLiteral("catalogEngine"))->property("text").toString().contains(version));
        if (const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT"); !folder.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(400);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath(QStringLiteral("hex-core_biblioteca_video.png"))));
        }
    }

    // Al abrir Hex, un modelo de imagen puesto como modelo de chat (con
    // `--model`, o en unos ajustes de antes) no se carga para conversar.
    void unModeloDeImagenNoSeCargaAlAbrir() {
        QTemporaryDir dir;
        ModelSite site;
        site.files.insert("/c/catalog.json",
                          "{\"format\": \"hex-catalog\", \"version\": 1, \"models\": [], "
                          "\"image_models\": [{\"id\": \"flux2-klein-4b\", \"name\": \"FLUX.2 [klein] 4B\", \"parameters\": \"4B\", "
                          "\"vision\": true, \"about\": {\"en\": \"Images.\", \"es\": \"Imágenes.\"}, \"variants\": [{\"id\": \"hq8\", "
                          "\"name\": {\"en\": \"HQ8\", \"es\": \"HQ8\"}, \"quantization\": \"hq8\", \"vram_gb\": 12, "
                          "\"file\": \"flux2-klein-4b-hq8.hnf\", \"size\": 4, \"sha256\": \"" + QByteArray(64, 'f') + "\"}]}]}");
        QDir().mkpath(dir.filePath(QStringLiteral("modelos")));
        const QString flux = dir.filePath(QStringLiteral("modelos/flux2-klein-4b-hq8.hnf"));
        {
            QFile file(flux);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("flux");
        }
        m_settings.setModelsFolder(dir.filePath(QStringLiteral("modelos")));
        m_settings.setCatalogUrl(site.url(QStringLiteral("/c/catalog.json")));
        {
            // Una ejecución anterior: el catálogo llega y queda guardado.
            ChatSession chat;
            QQmlApplicationEngine engine;
            hexui::loadMainWindow(engine, chat, m_settings);
            auto* library = engine.rootObjects().first()->property("models").value<QObject*>();
            QVERIFY(library);
            QVERIFY(QMetaObject::invokeMethod(library, "refreshCatalog"));
            QTRY_COMPARE_WITH_TIMEOUT(library->property("catalogState").toString(), QStringLiteral("ready"), 5000);
        }
        // Y esta, abierta con el modelo de imagen como modelo de chat.
        m_settings.overrideEngine(QStringLiteral(FAKE_RUNTIME), flux, 0);
        {
            ChatSession chat;
            QQmlApplicationEngine engine;
            hexui::loadMainWindow(engine, chat, m_settings);
            QVERIFY(!hexui::startChat(engine, chat, m_settings));
            QCOMPARE(chat.state(), ChatSession::State::Idle);
        }
        // Con uno de texto, como siempre.
        m_settings.overrideEngine(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"), 0);
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        QVERIFY(hexui::startChat(engine, chat, m_settings));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
    }

    // Un solo Hex por carpeta de datos: el segundo no la toca y lo dice.
    void unSoloHexPorCarpetaDeDatos() {
        QTemporaryDir dir;
        const QDir data(dir.path());
        bool heldByAnother = true;
        std::unique_ptr<QLockFile> first = hexui::lockDataFolder(data, &heldByAnother);
        QVERIFY(first);
        QVERIFY(!heldByAnother);
        QVERIFY(!hexui::lockDataFolder(data, &heldByAnother));
        QVERIFY(heldByAnother);
        // Otra carpeta es de otro.
        QTemporaryDir other;
        QVERIFY(hexui::lockDataFolder(QDir(other.path())));

        hexui::installTranslation(QLocale("es"));
        QQmlApplicationEngine engine;
        hexui::loadAlreadyOpen(engine, QDir::toNativeSeparators(data.absolutePath()));
        QCOMPARE(engine.rootObjects().size(), 1);
        QCOMPARE(textOf(engine.rootObjects().first(), "alreadyOpenTitle"), QStringLiteral("Hex ya está abierto"));
        QVERIFY(textOf(engine.rootObjects().first(), "alreadyOpenText").contains(QDir::toNativeSeparators(data.absolutePath())));
        QVERIFY(textOf(engine.rootObjects().first(), "alreadyOpenText").startsWith(QStringLiteral("Otro Hex está usando")));
        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath(QStringLiteral("hex-core_ya_abierto.png"))));
        }
        hexui::installTranslation(QLocale("en"));

        // Al cerrarse el primero, la carpeta queda libre.
        first.reset();
        QVERIFY(hexui::lockDataFolder(data, &heldByAnother));
    }
};

QTEST_MAIN(MainWindowModelsTest)
#include "test_main_window_models.moc"
