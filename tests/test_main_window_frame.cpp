// La barra de arriba: el modelo y el botón del panel lateral donde el sistema
// pondría el título, y la ventana sin esa franja.
// La ventana de verdad sobre el runtime de mentira; lo común, en window_test_support.
#include "window_test_support.hpp"

#include <QScreen>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

class MainWindowFrameTest : public WindowTestBase {
    Q_OBJECT
private slots:
    void init() { resetSettings(); }

    void laBarraDeArriba() {
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
        QVERIFY(window);
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
#ifdef Q_OS_WIN
        // Sin la franja del sistema: la quita `TitleBar.hideCaption`, no
        // `ExpandedClientAreaHint` (con él la ventana perdía clics). Lo de Hex
        // empieza en el borde de arriba de la ventana.
        QVERIFY(!window->flags().testFlag(Qt::ExpandedClientAreaHint));
        QVERIFY(QTest::qWaitForWindowExposed(window));
        const HWND hwnd = reinterpret_cast<HWND>(window->winId());
        const auto topGap = [hwnd] {
            RECT outer;
            GetWindowRect(hwnd, &outer);
            POINT origin{0, 0};
            ClientToScreen(hwnd, &origin);
            return origin.y - outer.top;
        };
        QTRY_COMPARE(topGap(), 0L);
        // Los tres botones son de Hex: los de Windows no siguen el tema.
        QObject* maximize = window->findChild<QObject*>("windowMaximize");
        QVERIFY(maximize && window->findChild<QObject*>("windowMinimize") && window->findChild<QObject*>("windowClose"));
        QVERIFY(window->property("frameButtons").toReal() > 100);
        QVERIFY(QMetaObject::invokeMethod(maximize, "clicked"));
        QTRY_COMPARE(window->visibility(), QWindow::Maximized);
        QCOMPARE(maximize->property("hint").toString(), QStringLiteral("Restaurar"));
        QVERIFY(QMetaObject::invokeMethod(maximize, "clicked"));
        QTRY_COMPARE(window->visibility(), QWindow::Windowed);
#endif
        // El modelo va arriba del todo, fuera del panel de la conversación.
        QQuickItem* pill = painted(window->contentItem(), QStringLiteral("modelPill"));
        QQuickItem* panel = painted(window->contentItem(), QStringLiteral("panel"));
        QVERIFY(pill && panel && pill->isVisible());
        const qreal pillBottom = pill->mapToItem(nullptr, QPointF(0, pill->height())).y();
        QVERIFY2(pillBottom <= panel->mapToItem(nullptr, QPointF(0, 0)).y(), "el modelo pisa el panel");

        // El panel lateral se abre vacío con su botón, y se dice que no hay nada.
        auto* side = qobject_cast<QQuickItem*>(window->findChild<QObject*>("sidePanel"));
        QObject* toggle = window->findChild<QObject*>("sidePanelToggle");
        QQuickItem* empty = window->findChild<QQuickItem*>("panelEmpty");
        QVERIFY(side && toggle && empty && !side->isVisible());
        QVERIFY(QMetaObject::invokeMethod(toggle, "clicked"));
        QVERIFY(side->isVisible() && empty->isVisible());
        QCOMPARE(toggle->property("hint").toString(), QStringLiteral("Ocultar el panel lateral"));
        // Ni él ni los botones de la ventana se pisan.
        auto* toggleItem = qobject_cast<QQuickItem*>(toggle);
        const qreal toggleRight = toggleItem->mapToItem(nullptr, QPointF(toggleItem->width(), 0)).x();
        QVERIFY(toggleRight <= window->width() - window->property("frameButtons").toReal());
        const QString shots = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!shots.isEmpty()) {
            // La pantalla y no la ventana: así sale con su marco.
            window->setPosition(120, 90);
            window->resize(1100, 700);
            window->raise();
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(900);
            const QRect frame = window->frameGeometry().adjusted(-12, -12, 12, 12);
            QVERIFY(window->screen()->grabWindow(0, frame.x(), frame.y(), frame.width(), frame.height())
                        .save(QDir(shots).filePath("hex-core_marco.png")));
            window->showMaximized();
            QTest::qWait(900);
            QVERIFY(window->screen()->grabWindow(0).save(QDir(shots).filePath("hex-core_marco_max.png")));
            window->showNormal();
            QTest::qWait(500);
        }
        QVERIFY(QMetaObject::invokeMethod(toggle, "clicked"));
        // Se cierra deslizándose: deja de verse al acabar.
        QTRY_VERIFY(!side->isVisible());

        // Abrir algo lo enseña; cerrar lo último lo esconde.
        QTemporaryDir dir;
        QFile note(dir.filePath("nota.txt"));
        QVERIFY(note.open(QIODevice::WriteOnly) && note.write("hola\n") > 0);
        note.close();
        QObject* tabs = window->findChild<QObject*>("openTabs");
        QVERIFY(tabs && QMetaObject::invokeMethod(tabs, "openFile", Q_ARG(QString, note.fileName())));
        QVERIFY(side->isVisible() && !empty->isVisible());
        QVERIFY(QMetaObject::invokeMethod(tabs, "closeAll"));
        QTRY_VERIFY(!side->isVisible());

        // En los ajustes no hay modelo ni panel que enseñar arriba.
        window->setProperty("showSettings", true);
        QVERIFY(!pill->isVisible() && !toggleItem->isVisible());
    }
};

QTEST_MAIN(MainWindowFrameTest)
#include "test_main_window_frame.moc"
