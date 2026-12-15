// El panel lateral de la ventana: ficheros del equipo abiertos al lado de la
// conversación, cada clase con su vista, y el encierro del HTML.
#include "window_test_support.hpp"

#include <QFile>
#include <QPainter>
#include <QPdfWriter>
#include <QTemporaryDir>
#include <QtWebEngineQuick>

#include "hexcore/file_preview.hpp"
#include "hexcore/settings.hpp"
#include "web_guard.hpp"

using hexcore::FilePreview;

namespace {

bool write(const QString& path, const QByteArray& content) {
    QFile out(path);
    return out.open(QIODevice::WriteOnly) && out.write(content) == content.size();
}

}

class MainWindowPanelTest : public WindowTestBase {
    Q_OBJECT

private slots:
    void init() { resetSettings(); }

    void cadaFicheroConSuVista() {
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("nota.md"), "# Titulo\n\ntexto **fuerte**\n"));
        QVERIFY(write(dir.filePath("programa.py"), "def hola():\n    return 1\n"));
        QVERIFY(write(dir.filePath("apunte.txt"), "una linea\notra\n"));
        QVERIFY(write(dir.filePath("datos.zip"), QByteArray("PK\x03\x04\0\0\0\0", 8)));
        QVERIFY(write(dir.filePath("raro.py"), QByteArray("\0\0\0\0binario", 11)));
        QImage picture(40, 30, QImage::Format_RGB32);
        picture.fill(Qt::red);
        QVERIFY(picture.save(dir.filePath("foto.png")));
        {
            QPdfWriter pdf(dir.filePath("informe.pdf"));
            QPainter painter(&pdf);
            painter.drawText(200, 300, QStringLiteral("pagina uno"));
            pdf.setPageSize(QPageSize(QPageSize::A3));   // la segunda, más ancha que la primera
            pdf.newPage();
            painter.drawText(200, 300, QStringLiteral("pagina dos"));
        }
        QCOMPARE(FilePreview::kind(dir.filePath("nota.md")), QStringLiteral("markdown"));
        QCOMPARE(FilePreview::kind(dir.filePath("programa.py")), QStringLiteral("code"));
        QCOMPARE(FilePreview::language(dir.filePath("programa.py")), QStringLiteral("python"));
        QCOMPARE(FilePreview::kind(dir.filePath("apunte.txt")), QStringLiteral("text"));
        QCOMPARE(FilePreview::kind(dir.filePath("foto.png")), QStringLiteral("image"));
        QCOMPARE(FilePreview::kind(dir.filePath("informe.pdf")), QStringLiteral("pdf"));
        QCOMPARE(FilePreview::kind(dir.filePath("datos.zip")), QStringLiteral("none"));
        QCOMPARE(FilePreview::kind(dir.filePath("raro.py")), QStringLiteral("none"));   // dice ser código y no es texto
        QCOMPARE(FilePreview::kind(dir.filePath("no-esta.txt")), QStringLiteral("none"));
        // Un fichero largo se enseña por el principio, sin partir una línea.
        QVERIFY(write(dir.filePath("largo.txt"), QByteArray("0123456789abcdef\n").repeated(40000)));
        const QVariantMap longText = FilePreview::text(dir.filePath("largo.txt"));
        QVERIFY(longText.value("truncated").toBool());
        QVERIFY(longText.value("text").toString().size() <= FilePreview::kMaxText);
        QVERIFY(longText.value("text").toString().endsWith(QStringLiteral("abcdef")));

        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
        QVERIFY(window);
        window->resize(1300, 850);
        auto* side = qobject_cast<QQuickItem*>(window->findChild<QObject*>("sidePanel"));
        QVERIFY(side);
        // Sin nada abierto no está.
        QVERIFY(!side->isVisible());
        const auto show = [&](const char* name) {
            return QMetaObject::invokeMethod(window, "showInPanel", Q_ARG(QVariant, dir.filePath(QString::fromLatin1(name))));
        };

        QVERIFY(show("nota.md"));
        QTRY_VERIFY(side->isVisible());
        QTRY_VERIFY(paintsIn(side, QStringLiteral("modelMessage"), QStringLiteral("Titulo")));
        QVERIFY(paints(side, QStringLiteral("nota.md")));
        // La conversación sigue al lado, con sitio.
        auto* messages = qobject_cast<QQuickItem*>(window->findChild<QObject*>("messages"));
        QVERIFY(messages);
        QTRY_VERIFY2(messages->width() >= 380, qPrintable(QString::number(messages->width()) + " / " + QString::number(side->width()) + " / " + QString::number(window->width())));
        QVERIFY(side->width() >= 300);

        QVERIFY(show("apunte.txt"));
        QTRY_COMPARE(side->property("tabs").toList().size(), 2);
        QObject* plain = nullptr;
        QTRY_VERIFY((plain = shown(side, QStringLiteral("panelPlain"))));
        QTRY_COMPARE(plain->property("text").toString(), QStringLiteral("una linea\notra\n"));

        QVERIFY(show("programa.py"));
        QTRY_VERIFY(shown(side, QStringLiteral("panelPlain"))->property("text").toString().contains(QStringLiteral("hola")));
        if (const QString shots = qEnvironmentVariable("HEXCORE_SCREENSHOT"); !shots.isEmpty()) {
            window->show();
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(1200);
            QVERIFY(window->grabWindow().save(QDir(shots).filePath("hex-core_panel_codigo.png")));
        }

        QVERIFY(show("foto.png"));
        QObject* image = nullptr;
        QTRY_VERIFY((image = shown(side, QStringLiteral("panelImage"))));
        QTRY_COMPARE_WITH_TIMEOUT(image->property("status").toInt(), 1, 5000);   // Image.Ready

        QVERIFY(show("informe.pdf"));
        QTRY_VERIFY_WITH_TIMEOUT(shown(side, QStringLiteral("panelPdf")), 5000);
        QTRY_VERIFY_WITH_TIMEOUT(paints(side, QStringLiteral("1 de 2")), 8000);
        // Ajustado al ancho no se mueve de lado, tampoco al estrechar el panel;
        // ampliado sí, que entonces no cabe.
        auto* pages = shown(side, QStringLiteral("panelPdf"));
        QQuickItem* table = nullptr;
        for (QQuickItem* child : pages->childItems())
            if (child->property("columnWidthProvider").isValid())
                table = child;
        QVERIFY(table);
        const auto sideways = [&] { return table->property("contentWidth").toReal() - table->width(); };
        QTRY_VERIFY2(sideways() <= 0.5, qPrintable(QString::number(sideways())));
        const qreal before = pages->property("renderScale").toReal();
        m_settings.setSidePanelWidth(400);
        QTRY_VERIFY(pages->property("renderScale").toReal() < before);
        QTRY_VERIFY2(sideways() <= 0.5, qPrintable(QString::number(sideways())));
        pages->setProperty("renderScale", 2.0);
        QTRY_VERIFY(sideways() > 50);
        QVERIFY(QMetaObject::invokeMethod(pages->parentItem(), "fit"));
        QTRY_VERIFY2(sideways() <= 0.5, qPrintable(QString::number(sideways())));
        m_settings.setSidePanelWidth(520);
        if (const QString shots = qEnvironmentVariable("HEXCORE_SCREENSHOT"); !shots.isEmpty()) {
            window->show();
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(1200);
            QVERIFY(window->grabWindow().save(QDir(shots).filePath("hex-core_panel_pdf.png")));
        }

        QVERIFY(show("datos.zip"));
        QTRY_VERIFY(paints(side, QStringLiteral("Hex no sabe enseñar aquí este tipo de archivo.")));
        QCOMPARE(side->property("tabs").toList().size(), 6);

        // Volver a pedir uno abierto no lo repite: vuelve a su pestaña.
        QVERIFY(show("nota.md"));
        QCOMPARE(side->property("tabs").toList().size(), 6);
        QCOMPARE(side->property("current").toInt(), 0);
        QTRY_VERIFY(paintsIn(side, QStringLiteral("modelMessage"), QStringLiteral("Titulo")));

        // Cerrar una pestaña; cerrarlo todo lo quita de la ventana.
        QVERIFY(QMetaObject::invokeMethod(side, "closeTab", Q_ARG(QVariant, 0)));
        QCOMPARE(side->property("tabs").toList().size(), 5);
        QVERIFY(side->isVisible());
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("panelClose"), "clicked"));
        QTRY_VERIFY(!side->isVisible());

        // El ancho se guarda.
        // El ancho es el guardado, sin quitarle el sitio a la conversación.
        m_settings.setSidePanelWidth(560);
        QVERIFY(show("apunte.txt"));
        QTRY_COMPARE(int(side->width()), 560);
        m_settings.setSidePanelWidth(3000);
        QTRY_VERIFY(side->width() < window->width() - 400);
        QVERIFY(messages->width() >= 380);
    }

    // Lo que el modelo crea y se ve aquí se abre solo; un Word, no.
    void elDocumentoDelModeloSeAbreAlLado() {
        hexui::installTranslation(QLocale("es"));
        UrlCatcher catcher;
        QDesktopServices::setUrlHandler(QStringLiteral("file"), &catcher, "open");
        for (const QString format : {QStringLiteral("md"), QStringLiteral("docx")}) {
            ChatSession chat;
            QQmlApplicationEngine engine;
            hexui::loadMainWindow(engine, chat, m_settings);
            auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
            QVERIFY(window);
            window->resize(1300, 850);
            const QString calls = QStringLiteral("[{\"name\":\"create_document\",\"arguments\":{\"name\":\"Plan\",\"format\":\"%1\","
                                                 "\"content\":\"# Plan de viaje\\n\\nprimer dia\\n\"}}]").arg(format);
            chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"),
                       {"--bos", "<bos>", "--ctx", "30000", "--reply", "Listo.", "--tools", "--calls", calls});
            QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
            window->findChild<QObject*>("input")->setProperty("text", QStringLiteral("hazme un plan"));
            QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("send"), "clicked"));
            QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
            auto* side = qobject_cast<QQuickItem*>(window->findChild<QObject*>("sidePanel"));
            QVERIFY(side);
            if (format == QLatin1String("md")) {
                QTRY_VERIFY(side->isVisible());
                QTRY_VERIFY(paintsIn(side, QStringLiteral("modelMessage"), QStringLiteral("Plan de viaje")));
                QVERIFY(paints(side, QStringLiteral("Plan.md")));
            } else {
                QTest::qWait(300);
                QVERIFY(!side->isVisible());
            }
        }
        QCOMPARE(catcher.urls.size(), 0);
        QDesktopServices::unsetUrlHandler(QStringLiteral("file"));
    }

    // Una página HTML se ve de verdad (corre su script) y no sale de sí misma.
    void elHtmlSeVeYVaEncerrado() {
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("pagina.html"),
                      "<html><head><title>antes</title></head><body style='font-family:sans-serif'><h1>Informe</h1><p>hola</p>"
                      "<button onclick=\"this.textContent='pulsado'\">Pulsa</button>"
                      "<script>document.title = 'script ' + (1 + 1);</script></body></html>"));
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
        QVERIFY(window);
        window->resize(1300, 850);
        window->show();
        QVERIFY(QMetaObject::invokeMethod(window, "showInPanel", Q_ARG(QVariant, dir.filePath("pagina.html"))));
        QObject* web = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT((web = window->findChild<QObject*>("panelWeb")), 10000);
        QTRY_COMPARE_WITH_TIMEOUT(web->property("title").toString(), QStringLiteral("script 2"), 20000);
        if (const QString shots = qEnvironmentVariable("HEXCORE_SCREENSHOT"); !shots.isEmpty()) {
            window->show();
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(1200);
            QVERIFY(window->grabWindow().save(QDir(shots).filePath("hex-core_panel_html.png")));
        }

        // Lo que puede pedir: ficheros sí; Internet solo piezas, solo con la web
        // encendida y nunca a casa; cambiar de página, no.
        using hexui::WebGuard;
        QVERIFY(WebGuard::allows(QUrl("file:///C:/x/pagina.html"), true, false));
        QVERIFY(WebGuard::allows(QUrl("data:image/png;base64,AAAA"), false, false));
        QVERIFY(!WebGuard::allows(QUrl("https://cdn.example/lib.js"), false, false));
        QVERIFY(WebGuard::allows(QUrl("https://cdn.example/lib.js"), false, true));
        QVERIFY(!WebGuard::allows(QUrl("https://example.com/"), true, true));
        QVERIFY(!WebGuard::allows(QUrl("http://192.168.1.1/admin"), false, true));
        QVERIFY(!WebGuard::allows(QUrl("http://localhost/api"), false, true));
        QVERIFY(!WebGuard::allows(QUrl("http://127.0.0.1/"), false, true));
        QVERIFY(!WebGuard::allows(QUrl("http://[::1]/"), false, true));
        QVERIFY(!WebGuard::allows(QUrl("http://router/"), false, true));
        QVERIFY(!WebGuard::allows(QUrl("http://nas.local/"), false, true));
        QVERIFY(!WebGuard::allows(QUrl("https://cdn.example:8443/lib.js"), false, true));
        QVERIFY(!WebGuard::allows(QUrl("ftp://example.com/x"), false, true));
        QVERIFY(!WebGuard::allows(QUrl("chrome://gpu"), true, true));
    }
};

int main(int argc, char* argv[]) {
    // Como en la aplicación: WebEngine se anuncia antes de crearla.
    QtWebEngineQuick::initialize();
    QGuiApplication app(argc, argv);
    MainWindowPanelTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "test_main_window_panel.moc"
