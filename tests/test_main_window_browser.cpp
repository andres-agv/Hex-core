// El navegador del panel lateral: por dónde se abre un enlace, la barra de la
// dirección y lo que una página puede y no puede pedir. Contra servidores de
// este equipo: ninguna prueba sale a Internet («.invalid» no existe nunca).
#include "window_test_support.hpp"

#include <QBuffer>
#include <QHostAddress>
#include <QPainter>
#include <QPdfWriter>
#include <QQuickWebEngineProfile>
#include <QtWebEngineQuick>

#include "panel_tabs.hpp"
#include "web_guard.hpp"

using hexui::PanelTabs;
using hexui::WebGuard;

namespace {

// Un sitio web de mentira: contesta lo que se le diga y apunta lo que le piden.
class Site : public QTcpServer {
public:
    struct Reply {
        QByteArray body;
        QByteArray headers = "Content-Type: text/html; charset=utf-8\r\n";
        QByteArray status = "200 OK";
    };
    QHash<QByteArray, Reply> pages;
    QList<QByteArray> asked;

    Site() {
        listen(QHostAddress::LocalHost);
        connect(this, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket* socket = nextPendingConnection()) {
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                connect(socket, &QTcpSocket::readyRead, socket, [this, socket] {
                    const QByteArray path = socket->readAll().split('\r').first().split(' ').value(1);
                    asked.append(path);
                    const Reply reply = pages.value(path, {"no", "Content-Type: text/plain\r\n", "404 Not Found"});
                    socket->write("HTTP/1.1 " + reply.status + "\r\n" + reply.headers + "Content-Length: "
                                  + QByteArray::number(reply.body.size()) + "\r\nConnection: close\r\n\r\n" + reply.body);
                    socket->disconnectFromHost();
                });
            }
        });
    }
    QByteArray at(const QByteArray& path) const {
        return "http://127.0.0.1:" + QByteArray::number(serverPort()) + path;
    }
};

}

class MainWindowBrowserTest : public WindowTestBase {
    Q_OBJECT

    static QQuickItem* browser(QQuickWindow* window) {
        return shown(window->contentItem(), QStringLiteral("panelBrowser"));
    }
    // Escribe en la barra y pulsa Intro.
    static bool type(QQuickWindow* window, const QByteArray& address) {
        QQuickItem* field = shown(window->contentItem(), QStringLiteral("browserAddress"));
        return field && field->setProperty("text", QString::fromLatin1(address))
               && QMetaObject::invokeMethod(field, "accepted");
    }

private slots:
    void init() { resetSettings(); }

    // Las reglas, sin navegador.
    void loQuePuedePedirUnaPagina() {
        const QUrl person, outside("https://example.com/a"), router("http://192.168.1.1/admin");
        const QSet<QString> none, trusted{WebGuard::site(router)};
        QVERIFY(WebGuard::browserMayAsk(QUrl("https://example.com:8443/x"), person, true, none));
        QVERIFY(WebGuard::browserMayAsk(QUrl("wss://example.com/x"), outside, false, none));
        for (const char* no : {"file:///C:/secreto.txt", "ftp://example.com/", "hex://algo", "http://localhost:47860/api",
                               "http://127.0.0.1/", "http://[::1]/", "http://router/", "http://nas.local/", "ws://10.0.0.2/"})
            QVERIFY2(!WebGuard::browserMayAsk(QUrl(QLatin1String(no)), outside, false, none), no);
        // Lo que escribe la persona vale; y vale para ella y para ese sitio.
        QVERIFY(!WebGuard::browserMayAsk(router, person, true, none));
        QVERIFY(WebGuard::browserMayAsk(router, person, true, trusted));
        QVERIFY(WebGuard::browserMayAsk(QUrl("http://192.168.1.1/estilo.css"), router, false, trusted));
        QVERIFY(!WebGuard::browserMayAsk(router, outside, false, trusted));
        QVERIFY(!WebGuard::browserMayAsk(router, outside, true, trusted));
        QVERIFY(!WebGuard::browserMayAsk(router, person, false, trusted));   // quien no dice quién es
        QVERIFY(!WebGuard::browserMayAsk(QUrl("http://192.168.1.1:8080/"), person, true, trusted));
    }

    // Un enlace de Internet va al panel; lo de casa y los correos, fuera; lo
    // demás, a ningún sitio.
    void cadaEnlaceASuSitio() {
        hexui::installTranslation(QLocale("es"));
        UrlCatcher catcher;
        for (const char* scheme : {"http", "https", "mailto", "file"})
            QDesktopServices::setUrlHandler(QLatin1String(scheme), &catcher, "open");
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
        QVERIFY(window);
        window->resize(1300, 850);
        auto* tabs = window->findChild<PanelTabs*>("openTabs");
        QVERIFY(tabs);
        window->setProperty("showSettings", true);

        emit chat.showRequested({{"page", "https://uno.invalid/guia"}});
        QCOMPARE(tabs->count(), 1);
        QCOMPARE(tabs->currentKind(), QStringLiteral("web"));
        QVERIFY(!window->property("showSettings").toBool());
        QTRY_VERIFY_WITH_TIMEOUT(browser(window), 10000);
        // La misma no se repite.
        emit chat.showRequested({{"page", "https://uno.invalid/guia"}});
        QCOMPARE(tabs->count(), 1);

        auto* actions = qvariant_cast<QObject*>(window->findChild<QObject*>("sidePanel")->property("fileActions"));
        QVERIFY(actions);
        const auto open = [&](const char* link) {
            QMetaObject::invokeMethod(actions, "openLink", Q_ARG(QVariant, QString::fromLatin1(link)));
        };
        open("https://dos.invalid/");
        QCOMPARE(tabs->count(), 2);
        QCOMPARE(catcher.urls.size(), 0);
        // Lo de su red, si lo pulsa la persona, también al panel (un servidor
        // que se acaba de arrancar), y ese sitio vale; si lo pide el modelo, no.
        open("http://192.168.1.1/");
        QCOMPARE(tabs->count(), 3);
        QVERIFY(tabs->askedByPerson(QStringLiteral("http://192.168.1.1/")));
        emit chat.showRequested({{"page", "http://127.0.0.1:8384/"}});
        QVERIFY(!tabs->askedByPerson(QStringLiteral("http://127.0.0.1:8384/")));
        open("mailto:alguien@example.com");
        open("file:///C:/Windows");
        open("javascript:alert(1)");
        QCOMPARE(tabs->count(), 4);
        QCOMPARE(catcher.urls, (QList<QUrl>{QUrl("mailto:alguien@example.com")}));
        // El botón de abrir fuera, con la dirección que se ve.
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("panelOutside"), "clicked"));
        QCOMPARE(catcher.urls.last(), QUrl("http://127.0.0.1:8384/"));
        for (const char* scheme : {"http", "https", "mailto", "file"})
            QDesktopServices::unsetUrlHandler(QLatin1String(scheme));
    }

    // De verdad, con WebEngine: se escribe una dirección de este equipo, se
    // navega, se vuelve, y la página no llega a otro sitio de casa.
    void seNavegaDeVerdad() {
        Site site, other;
        site.pages["/"] = {"<title>Portada</title><h1>Portada</h1><a href='/dos'>dos</a>"
                           "<script>window.open('/sola');"
                           "fetch('" + other.at("/robo") + "',{mode:'no-cors'}).catch(()=>{});"
                           "fetch('/mio').then(r=>r.text()).then(t=>{document.title='Portada '+t});</script>"};
        site.pages["/mio"] = {"lista"};
        site.pages["/dos"] = {"<title>La segunda</title><p>dos</p>"};
        site.pages["/salto"] = {"", "Location: " + other.at("/robo") + "\r\n", "302 Found"};
        site.pages["/archivo"] = {"datos", "Content-Type: application/octet-stream\r\n"
                                           "Content-Disposition: attachment; filename=\"cosas.zip\"\r\n"};
        site.pages["/aparte"] = {"<title>Aparte</title><a href='https://tres.invalid/' target='_blank' "
                                 "style='position:fixed;inset:0'>aparte</a>"};
        {
            QBuffer pdf(&site.pages["/doc.pdf"].body);
            pdf.open(QIODevice::WriteOnly);
            QPdfWriter writer(&pdf);
            QPainter painter(&writer);
            painter.drawText(800, 1200, QStringLiteral("pagina uno"));
        }
        site.pages["/doc.pdf"].headers = "Content-Type: application/pdf\r\n";
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
        QVERIFY(window);
        window->resize(1300, 850);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        auto* tabs = window->findChild<PanelTabs*>("openTabs");
        QVERIFY(tabs);
        tabs->openPage(QUrl("https://nada.invalid/"));
        QQuickItem* web = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT((web = browser(window)), 10000);
        // La sesión no queda en el disco.
        auto* profile = qvariant_cast<QQuickWebEngineProfile*>(web->property("profile"));
        QVERIFY(profile && profile->isOffTheRecord());

        QVERIFY(type(window, "127.0.0.1:" + QByteArray::number(site.serverPort())));
        const auto title = [&] { return tabs->data(tabs->index(0), PanelTabs::TitleRole).toString(); };
        QTRY_COMPARE_WITH_TIMEOUT(title(), QStringLiteral("Portada lista"), 20000);
        QCOMPARE(tabs->currentLocation(), QString::fromLatin1(site.at("/")));
        // Ni abrió otra ventana sola ni llegó al otro sitio de casa.
        QTest::qWait(300);
        QCOMPARE(tabs->count(), 1);
        QCOMPARE(other.asked.size(), 0);

        const QString shots = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!shots.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(1000);
            QVERIFY(window->grabWindow().save(QDir(shots).filePath("hex-core_panel_navegador.png")));
        }

        // Otra página, y atrás con el botón.
        QVERIFY(type(window, site.at("/dos")));
        QTRY_COMPARE_WITH_TIMEOUT(title(), QStringLiteral("La segunda"), 10000);
        QQuickItem* back = shown(window->contentItem(), QStringLiteral("browserBack"));
        QTRY_VERIFY(back && back->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(back, "clicked"));
        QTRY_VERIFY_WITH_TIMEOUT(title().startsWith(QStringLiteral("Portada")), 10000);

        // Un PDF se ve ahí mismo, no se ofrece para bajar.
        QVERIFY(type(window, site.at("/doc.pdf")));
        QTRY_VERIFY_WITH_TIMEOUT(tabs->currentLocation().endsWith(QStringLiteral("/doc.pdf")), 10000);
        QTest::qWait(shots.isEmpty() ? 300 : 2000);
        QVERIFY(!shown(window->contentItem(), QStringLiteral("browserDownload")));
        if (!shots.isEmpty())
            QVERIFY(window->grabWindow().save(QDir(shots).filePath("hex-core_panel_navegador_pdf.png")));

        // Un enlace que se abre aparte, pulsado de verdad: otra pestaña.
        QVERIFY(type(window, site.at("/aparte")));
        QTRY_COMPARE_WITH_TIMEOUT(title(), QStringLiteral("Aparte"), 10000);
        QTest::qWait(300);
        QTest::mouseClick(window, Qt::LeftButton, {}, web->mapToScene({web->width() / 2, web->height() / 2}).toPoint());
        QTRY_COMPARE_WITH_TIMEOUT(tabs->count(), 2, 10000);
        QCOMPARE(tabs->currentLocation(), QStringLiteral("https://tres.invalid/"));
        tabs->close(1);
        QTRY_COMPARE(browser(window), web);

        // Una redirección tampoco llega al otro.
        QVERIFY(type(window, site.at("/salto")));
        QTRY_VERIFY_WITH_TIMEOUT(site.asked.contains("/salto"), 10000);
        QTest::qWait(500);
        QCOMPARE(other.asked.size(), 0);

        // Un archivo no se baja solo: se dice, y de casa no lo baja Hex.
        QVERIFY(type(window, site.at("/archivo")));
        QQuickItem* offer = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT((offer = shown(window->contentItem(), QStringLiteral("browserDownload"))), 10000);
        QVERIFY(paints(offer, QStringLiteral("cosas.zip solo se puede descargar desde tu navegador.")));
        QVERIFY(!shown(offer, QStringLiteral("browserSave")));

        // Detrás de otra pestaña sigue viva, donde estaba.
        tabs->openPage(QUrl("https://nada.invalid/otra"));
        QCOMPARE(tabs->count(), 2);
        QTRY_VERIFY(browser(window) && browser(window) != web);
        tabs->setCurrent(0);
        QTRY_COMPARE(browser(window), web);
        tabs->closeAll();
        QTRY_VERIFY(!browser(window));
    }

    // Un sitio de Internet, a mano: con HEXCORE_URL=<dirección> y
    // HEXCORE_SCREENSHOT=<carpeta> deja una captura. Sin ellas no corre.
    void unSitioDeVerdad() {
        const QString url = qEnvironmentVariable("HEXCORE_URL"), shots = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (url.isEmpty() || shots.isEmpty())
            QSKIP("sin HEXCORE_URL y HEXCORE_SCREENSHOT");
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
        QVERIFY(window);
        window->resize(1500, 900);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->findChild<PanelTabs*>("openTabs")->openPage(QUrl(url));
        QQuickItem* web = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT((web = browser(window)), 10000);
        QTRY_VERIFY_WITH_TIMEOUT(!web->property("title").toString().isEmpty() && !web->property("loading").toBool(), 30000);
        QTest::qWait(1500);
        QVERIFY(window->grabWindow().save(QDir(shots).filePath("hex-core_panel_sitio.png")));
    }
};

int main(int argc, char* argv[]) {
    // Como en la aplicación: WebEngine se anuncia antes de crearla.
    QtWebEngineQuick::initialize();
    QGuiApplication app(argc, argv);
    MainWindowBrowserTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "test_main_window_browser.moc"
