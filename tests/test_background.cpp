// Hex en segundo plano: cerrar la ventana la esconde, otro Hex la vuelve a
// enseñar, y abrir Hex al iniciar sesión se apunta y se quita.
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

#include "background.hpp"
#include "desktop_entry.hpp"
#include "system_start.hpp"

#include "hexcore/settings.hpp"

class BackgroundTest : public QObject {
    Q_OBJECT

private slots:
    void losAjustesVienenEncendidosYSeGuardan() {
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("settings.ini"));
        {
            hexcore::Settings settings;
            settings.open(file);
            QVERIFY(settings.startWithSystem());
            QVERIFY(settings.keepInBackground());
            settings.setStartWithSystem(false);
            settings.setKeepInBackground(false);
        }
        hexcore::Settings again;
        again.open(file);
        QVERIFY(!again.startWithSystem());
        QVERIFY(!again.keepInBackground());
    }

    void cerrarLaEscondeYOtroHexLaEnsena() {
        QTemporaryDir dir;
        hexcore::Settings settings;
        settings.open(dir.filePath(QStringLiteral("settings.ini")));
        QQuickWindow window;
        window.resize(300, 200);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        const QString name = hexui::Background::serverName(QDir(dir.path()));
        hexui::Background background(&window, settings, name);
        QVERIFY(!QGuiApplication::quitOnLastWindowClosed());

        // Cerrar no la cierra: se esconde (con icono) o se minimiza (sin él).
        QVERIFY(!window.close());
        if (background.hasTray())
            QTRY_VERIFY(!window.isVisible());
        else
            QTRY_COMPARE(window.visibility(), QWindow::Minimized);

        // Abrir Hex otra vez: el primero enseña la ventana.
        QVERIFY(hexui::Background::askToShow(name));
        QTRY_VERIFY(window.isVisible() && window.visibility() != QWindow::Minimized);
        // Con otra carpeta de datos no hay nadie al otro lado.
        QVERIFY(!hexui::Background::askToShow(hexui::Background::serverName(QDir(dir.filePath(QStringLiteral("otra"))))));
    }

    // Los avisos: con la ventana delante solo los de los observadores, y pulsar
    // uno la abre. Usar la ventana se cuenta.
    void avisaSiNoSeEstaMirando() {
        QTemporaryDir dir;
        hexcore::Settings settings;
        settings.open(dir.filePath(QStringLiteral("settings.ini")));
        QVERIFY(settings.notifications());
        QQuickWindow window;
        window.resize(300, 200);
        window.show();
        window.requestActivate();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        hexui::Background background(&window, settings, hexui::Background::serverName(QDir(dir.path())));
        QSignalSpy used(&background, &hexui::Background::used);
        QTest::mouseClick(&window, Qt::LeftButton, {}, QPoint(20, 20));
        QCOMPARE(used.size(), 1);
        const hexcore::Notice answer{QStringLiteral("answer"), QStringLiteral("Prueba de Hex"), QStringLiteral("Una respuesta"), 0};
        if (QTest::qWaitForWindowActive(&window, 2000))
            QVERIFY(!background.notify(answer));
        window.hide();
        if (background.hasTray())
            QVERIFY(background.notify(answer));
    }

    void abrirAlIniciarSeApuntaYSeQuita() {
        QTemporaryDir dir;
#if defined(Q_OS_WIN)
        // Una clave de pruebas, no la Run de verdad.
        const QString place = QStringLiteral("HKEY_CURRENT_USER\\Software\\Hex-core-tests\\Run");
        const QString program = QStringLiteral("C:/Programas/Hex/hex-core.exe");
#else
        const QString place = dir.path();
        const QString program = QStringLiteral("/home/ana/Hex \"nuevo\".AppImage");
#endif
        hexui::SystemStart start(program, place);
        QVERIFY(start.available());
        QVERIFY(start.apply(true));
        QVERIFY(start.isRegistered());
#if defined(Q_OS_WIN)
        QCOMPARE(QSettings(place, QSettings::NativeFormat).value(QStringLiteral("Hex")).toString(),
                 QStringLiteral("\"C:\\Programas\\Hex\\hex-core.exe\" --background"));
#else
        QFile entry(dir.filePath(QStringLiteral("autostart/hex-core.desktop")));
        QVERIFY(entry.open(QIODevice::ReadOnly));
        QVERIFY(entry.readAll().contains("Exec=\"/home/ana/Hex \\\"nuevo\\\".AppImage\" --background\n"));
#endif
        // Si Hex se mueve, deja de estar apuntado tal cual.
        QVERIFY(!hexui::SystemStart(program + QStringLiteral("x"), place).isRegistered());

        // Sigue a los ajustes.
        hexcore::Settings settings;
        settings.open(dir.filePath(QStringLiteral("settings.ini")));
        settings.setStartWithSystem(false);
        start.follow(settings);
        QVERIFY(!start.isRegistered());
        settings.setStartWithSystem(true);
        QVERIFY(start.isRegistered());
        QVERIFY(start.apply(false));
        QVERIFY(!start.isRegistered());

        // Un Hex sin instalar no toca nada.
        hexui::SystemStart loose(QString(), place);
        QVERIFY(!loose.available());
        QVERIFY(start.apply(true));
        QVERIFY(!loose.apply(false));
        QVERIFY(start.isRegistered());
        QVERIFY(start.apply(false));
#if defined(Q_OS_WIN)
        QSettings(QStringLiteral("HKEY_CURRENT_USER\\Software"), QSettings::NativeFormat)
            .remove(QStringLiteral("Hex-core-tests"));
#endif
    }
};

QTEST_MAIN(BackgroundTest)
#include "test_background.moc"
