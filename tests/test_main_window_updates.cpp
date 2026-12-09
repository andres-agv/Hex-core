// Instalar y actualizar: Hex, el motor y la entrada de escritorio del AppImage.
// La ventana de verdad sobre el runtime de mentira; lo común, en window_test_support.
#include "window_test_support.hpp"

class MainWindowUpdatesTest : public WindowTestBase {
    Q_OBJECT

private slots:
    void init() { resetSettings(); }

    // Un AppImage se registra en el escritorio: su .desktop abre el AppImage y
    // lleva el icono, con el mismo nombre que la ventana.
    void elAppImageSeRegistraEnElEscritorio() {
        QTemporaryDir home;
        const QString appImage = QStringLiteral("/home/ana/Apps/Hex $1.AppImage");
        QVERIFY(hexui::installDesktopEntry(appImage, home.path()));
        QFile entry(home.filePath(QStringLiteral("applications/hex-core.desktop")));
        QVERIFY(entry.open(QIODevice::ReadOnly));
        const QString text = QString::fromUtf8(entry.readAll());
        QVERIFY(text.contains(QStringLiteral("Exec=\"/home/ana/Apps/Hex \\$1.AppImage\"\n")));
        QVERIFY(text.contains(QStringLiteral("Icon=hex-core\n")));
        QVERIFY(text.contains(QStringLiteral("StartupWMClass=Hex-core\n")));
        QImage icon(home.filePath(QStringLiteral("icons/hicolor/256x256/apps/hex-core.png")));
        QCOMPARE(icon.size(), QSize(256, 256));
        // Movido a otra carpeta: la entrada apunta al sitio nuevo.
        entry.close();
        QVERIFY(hexui::installDesktopEntry(QStringLiteral("/opt/Hex.AppImage"), home.path()));
        QVERIFY(entry.open(QIODevice::ReadOnly));
        QVERIFY(QString::fromUtf8(entry.readAll()).contains(QStringLiteral("Exec=\"/opt/Hex.AppImage\"\n")));
    }

    // Una versión nueva de Hex: se avisa en la barra lateral, lleva a Ajustes ›
    // Actualizaciones y desde ahí se baja y se abre el instalador.
    void hexSeActualizaDesdeAjustes() {
        hexui::installTranslation(QLocale("es"));
        QTemporaryDir dir;
        const QByteArray setup(120000, 'h');
        // En Linux, el AppImage; en Windows, el instalador.
        const bool onLinux = hexcore::enginePlatform().startsWith(QLatin1String("linux"));
        const QByteArray name = onLinux ? "Hex-x86_64.AppImage" : "Hex-setup-x64.exe";
        ModelSite site;
        site.files.insert("/u/hex.json",
                          "{\"format\": \"hex-app\", \"version\": 1, \"app\": {\"version\": \"99.0.0\", \"platform\": \""
                          + hexcore::enginePlatform().toLatin1() + "\", \"notes\": {\"en\": \"New.\", \"es\": \"Nuevo.\"}, "
                          "\"installer\": {\"name\": \"" + name + "\", \"size\": " + QByteArray::number(setup.size())
                          + ", \"sha256\": \"" + QCryptographicHash::hash(setup, QCryptographicHash::Sha256).toHex() + "\"}}}");
        site.files.insert("/u/" + name, setup);
        qputenv("HEXCORE_UPDATE_MANIFEST", site.url(QStringLiteral("/u/hex.json")).toUtf8());
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        qputenv("HEXCORE_UPDATE_MANIFEST", "off");
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        auto* updater = window->property("updater").value<hexcore::AppUpdater*>();
        QVERIFY(updater);
        updater->setFolder(dir.filePath(QStringLiteral("updates")));
        updater->setProgressInterval(0);
        QStringList launched;
        updater->setLauncher([&launched](const QString& program, const QStringList& arguments) {
            launched = QStringList{program} + arguments;
            return true;
        });
        // Aquí no se cierra nada: solo se mira que lo pide.
        QObject::disconnect(updater, &hexcore::AppUpdater::quitRequested, qApp, nullptr);
        QSignalSpy quit(updater, &hexcore::AppUpdater::quitRequested);
        QQuickItem* root = window->contentItem();
        updater->check();
        QTRY_VERIFY(painted(root, QStringLiteral("updateNotice"))->isVisible());
        QCOMPARE(textOf(window, "updateNotice"), QStringLiteral("Hex 99.0.0 disponible"));
        // Y un cartel arriba del todo, en el chat, que lleva a Actualizaciones.
        QQuickItem* banner = shown(root, QStringLiteral("updateBanner"));
        QVERIFY(banner);
        QCOMPARE(painted(banner, QStringLiteral("updateBannerText"))->property("text").toString(),
                 QStringLiteral("Nueva versión de Hex: 99.0.0"));
        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            window->resize(1280, 800);
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_cartel_actualizacion.png")));
        }
        QVERIFY(QMetaObject::invokeMethod(painted(banner, QStringLiteral("updateBannerShow")), "clicked"));
        QVERIFY(window->property("showSettings").toBool());
        QCOMPARE(window->property("settingsSection").toInt(), 6);
        // En Ajustes sigue arriba; en Actualizaciones, sin el botón que lleva a ella.
        QQuickItem* settingsBanner = shown(root, QStringLiteral("updateBanner"));
        QVERIFY(settingsBanner && settingsBanner != banner);
        QVERIFY(!painted(settingsBanner, QStringLiteral("updateBannerShow"))->isVisible());
        // Se cierra hasta el próximo arranque.
        QVERIFY(QMetaObject::invokeMethod(painted(settingsBanner, QStringLiteral("updateBannerClose")), "clicked"));
        QVERIFY(!shown(root, QStringLiteral("updateBanner")));
        window->setProperty("showSettings", false);
        QVERIFY(!shown(root, QStringLiteral("updateBanner")));
        QVERIFY(painted(root, QStringLiteral("updateNotice"))->isVisible());
        QVERIFY(QMetaObject::invokeMethod(painted(root, QStringLiteral("updateNotice")), "clicked"));
        QVERIFY(window->property("showSettings").toBool());
        QCOMPARE(window->property("settingsSection").toInt(), 6);
        QTRY_VERIFY(paintsIn(root, QStringLiteral("appAvailable"), QStringLiteral("Está disponible la versión 99.0.0")));
        QVERIFY(paintsIn(root, QStringLiteral("appAvailable"), QStringLiteral("Nuevo.")));
        QQuickItem* action = painted(root, QStringLiteral("appAction"));
        QCOMPARE(action->property("text").toString(), QStringLiteral("Descargar actualización"));
        QVERIFY(QMetaObject::invokeMethod(action, "clicked"));
        QTRY_COMPARE(updater->state(), QStringLiteral("ready"));
        QTRY_COMPARE(painted(root, QStringLiteral("appAction"))->property("text").toString(),
                     updater->installed() ? QStringLiteral("Reiniciar y actualizar")
                     : onLinux            ? QStringLiteral("Abrir la versión nueva")
                                          : QStringLiteral("Abrir el instalador"));
        QVERIFY(QMetaObject::invokeMethod(painted(root, QStringLiteral("appAction")), "clicked"));
        QCOMPARE(quit.count(), 1);
        // En Linux se abre con un sh que espera a que Hex se cierre: el AppImage va al final.
        QVERIFY(launched.value(onLinux ? launched.size() - 1 : 0)
                    .endsWith(onLinux ? QStringLiteral("Hex-x86_64-99.0.0.AppImage") : QStringLiteral("Hex-setup-x64-99.0.0.exe")));
    }

    // Al abrir, Hex usa el más nuevo de los motores que instaló él: si se cerró
    // mientras instalaba uno (al actualizarse Hex), seguía con el anterior.
    void alAbrirUsaElMotorInstaladoMasNuevo() {
        QTemporaryDir dir;
        const auto install = [&dir](const QString& version) {
            const QString folder = dir.filePath(QStringLiteral("engine/") + version);
            QDir().mkpath(folder);
            QFile marker(QDir(folder).filePath(QStringLiteral("engine.json")));
            if (!marker.open(QIODevice::WriteOnly))
                return QString();
            marker.write("{\"version\": \"" + version.toLatin1() + "\", \"runtime\": \"helios_runtime.exe\"}");
            QFile exe(QDir(folder).filePath(QStringLiteral("helios_runtime.exe")));
            if (!exe.open(QIODevice::WriteOnly))
                return QString();
            exe.write("e");
            return QDir::toNativeSeparators(exe.fileName());
        };
        const QString old = install(QStringLiteral("2026.12.08"));
        const QString newest = install(QStringLiteral("2026.12.08.1"));
        QVERIFY(!old.isEmpty() && !newest.isEmpty());
        hexcore::Settings settings;
        settings.open(dir.filePath(QStringLiteral("settings.ini")));
        settings.setEngine(old, QStringLiteral("modelo.hnf"), 0);
        {
            ChatSession chat;
            QQmlApplicationEngine engine;
            hexui::loadMainWindow(engine, chat, settings);
        }
        QCOMPARE(QDir::fromNativeSeparators(settings.runtimePath()), QDir::fromNativeSeparators(newest));
        QCOMPARE(settings.modelPath(), QStringLiteral("modelo.hnf"));
        // Uno elegido a mano, fuera de esa carpeta, no se cambia.
        settings.setEngine(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"), 0);
        {
            ChatSession chat;
            QQmlApplicationEngine engine;
            hexui::loadMainWindow(engine, chat, settings);
        }
        QCOMPARE(settings.runtimePath(), QStringLiteral(FAKE_RUNTIME));
    }

    // El motor se baja e instala desde Ajustes › Motor y modelo.
    void elMotorSeInstalaDesdeAjustes() {
        hexui::installTranslation(QLocale("es"));
        QTemporaryDir dir;
        const QByteArray exe(150000, 'e'), dll(90000, 'd');
        const auto sum = [](const QByteArray& data) {
            return QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex();
        };
        ModelSite site;
        site.files.insert("/r/engine.json",
                          "{\"format\": \"hex-engine\", \"version\": 1, \"engine\": {\"version\": \"2026.12.05\", "
                          "\"platform\": \"" + hexcore::enginePlatform().toLatin1() + "\", \"runtime\": \"helios_runtime.exe\", "
                          "\"notes\": {\"en\": \"For testing.\", \"es\": \"Para probar.\"}, \"files\": ["
                          "{\"name\": \"helios_runtime.exe\", \"size\": " + QByteArray::number(exe.size()) + ", \"sha256\": \"" + sum(exe) + "\"}, "
                          "{\"name\": \"cublas64_13.dll\", \"size\": " + QByteArray::number(dll.size()) + ", \"sha256\": \"" + sum(dll) + "\"}]}}");
        site.files.insert("/r/helios_runtime.exe", exe);
        site.files.insert("/r/cublas64_13.dll", dll);
        hexcore::Settings settings;
        settings.open(dir.filePath(QStringLiteral("settings.ini")));
        settings.overrideEngine(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"), 0);
        settings.setEngineManifest(site.url(QStringLiteral("/r/engine.json")));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        auto shownText = [&](const QString& name) {
            QQuickItem* item = painted(window->contentItem(), name);
            return item ? item->property("text").toString() : QStringLiteral("<no se ve>");
        };
        window->setProperty("showSettings", true);
        window->setProperty("settingsSection", 0);
        QTRY_VERIFY(painted(window->contentItem(), QStringLiteral("engineCard")));
        QTRY_COMPARE(shownText(QStringLiteral("engineInstalled")), QStringLiteral("No está instalado en este equipo."));
        QTRY_VERIFY(shownText(QStringLiteral("engineAvailable")).contains(QStringLiteral("2026.12.05")));
        QVERIFY(shownText(QStringLiteral("engineAvailable")).contains(QStringLiteral("Para probar.")));
        QCOMPARE(shownText(QStringLiteral("engineAction")), QStringLiteral("Descargar e instalar"));
        QVERIFY(QMetaObject::invokeMethod(painted(window->contentItem(), QStringLiteral("engineAction")), "clicked"));
        QTRY_COMPARE_WITH_TIMEOUT(shownText(QStringLiteral("engineInstalled")), QStringLiteral("Instalado: versión 2026.12.05"), 5000);
        QVERIFY(QFile::exists(dir.filePath(QStringLiteral("engine/2026.12.05/helios_runtime.exe"))));
        // Había un motor elegido a mano: no se cambia solo, se ofrece.
        QCOMPARE(settings.runtimePath(), QStringLiteral(FAKE_RUNTIME));
        QTRY_COMPARE(shownText(QStringLiteral("engineUse")), QStringLiteral("Usar este motor"));
        QCOMPARE(shownText(QStringLiteral("engineAvailable")), QStringLiteral("Es la última versión."));
        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            window->resize(1280, 800);
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_motor.png")));
        }

        // Ya instalado y en uso, en Motor y modelo no queda nada del motor: sus
        // actualizaciones van en Actualizaciones, y un motor nuevo da el aviso.
        QVERIFY(QMetaObject::invokeMethod(painted(window->contentItem(), QStringLiteral("engineUse")), "clicked"));
        QTRY_VERIFY(!painted(window->contentItem(), QStringLiteral("engineInstall"))->isVisible());
        const QByteArray exe2(160000, 'f');
        site.files.insert("/r/engine.json",
                          "{\"format\": \"hex-engine\", \"version\": 1, \"engine\": {\"version\": \"2026.12.06\", "
                          "\"platform\": \"" + hexcore::enginePlatform().toLatin1() + "\", \"runtime\": \"helios_runtime.exe\", "
                          "\"files\": [{\"name\": \"helios_runtime.exe\", \"size\": " + QByteArray::number(exe2.size()) +
                          ", \"sha256\": \"" + sum(exe2) + "\"}]}}");
        site.files.insert("/r/helios_runtime.exe", exe2);
        auto* engines = window->property("engines").value<QObject*>();
        QVERIFY(engines);
        QVERIFY(QMetaObject::invokeMethod(engines, "check"));
        window->setProperty("showSettings", false);
        QTRY_VERIFY(shown(window->contentItem(), QStringLiteral("updateBanner")));
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("updateBannerText"),
                         QStringLiteral("Versión nueva del motor Héctor: 2026.12.06")));
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("updateNotice"), QStringLiteral("Motor 2026.12.06 disponible")));
        QVERIFY(QMetaObject::invokeMethod(painted(window->contentItem(), QStringLiteral("updateBannerShow")), "clicked"));
        QCOMPARE(window->property("settingsSection").toInt(), 6);
        QQuickItem* updates = painted(window->contentItem(), QStringLiteral("engineUpdates"));
        QVERIFY(updates && updates->isVisible());
        QQuickItem* update = painted(updates, QStringLiteral("engineAction"));
        QTRY_COMPARE(update->property("text").toString(), QStringLiteral("Actualizar"));
        QVERIFY(QMetaObject::invokeMethod(update, "clicked"));
        QTRY_COMPARE_WITH_TIMEOUT(painted(updates, QStringLiteral("engineInstalled"))->property("text").toString(),
                                  QStringLiteral("Instalado: versión 2026.12.06 · en uso"), 5000);
        QTRY_VERIFY(!shown(window->contentItem(), QStringLiteral("updateBanner")));
        if (!folder.isEmpty()) {
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_actualizaciones_motor.png")));
        }
    }
};

QTEST_MAIN(MainWindowUpdatesTest)
#include "test_main_window_updates.moc"
