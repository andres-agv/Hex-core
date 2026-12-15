#include <QFile>
#include <QHash>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>

#include "hexcore/web_client.hpp"
#include "hexcore/web_text.hpp"
#include "pdf_fixture.hpp"

using hexcore::WebClient;
using hexcore::WebPage;
using hexcore::WebResult;

namespace {

// Un servidor web de mentira en este equipo: contesta a cada ruta lo que se le
// haya dicho, y apunta lo que le piden.
class Site : public QTcpServer {
public:
    struct Answer {
        int status = 200;
        QByteArray type = "text/html; charset=utf-8";
        QByteArray body;
        QByteArray location;
        QByteArray headers;   // más cabeceras, cada una acabada en \r\n
    };
    QHash<QByteArray, Answer> pages;
    QList<QByteArray> requests;   // cabeceras y cuerpo, tal cual

    Site() {
        listen(QHostAddress::LocalHost);
        connect(this, &QTcpServer::newConnection, this, [this] {
            QTcpSocket* socket = nextPendingConnection();
            connect(socket, &QTcpSocket::readyRead, socket, [this, socket] {
                QByteArray data = socket->property("data").toByteArray() + socket->readAll();
                socket->setProperty("data", data);
                const qsizetype head = data.indexOf("\r\n\r\n");
                if (head < 0)
                    return;
                const qsizetype lengthAt = data.toLower().indexOf("content-length:");
                const qsizetype length = lengthAt < 0 || lengthAt > head
                                             ? 0 : data.mid(lengthAt + 15, data.indexOf('\r', lengthAt) - lengthAt - 15).trimmed().toLongLong();
                if (data.size() < head + 4 + length)
                    return;
                requests.append(data);
                const QByteArray path = data.split(' ').value(1);
                const Answer answer = pages.value(path, Answer{404, "text/plain", "no hay", {}});
                QByteArray out = "HTTP/1.1 " + QByteArray::number(answer.status) + " X\r\nContent-Type: " + answer.type +
                                 "\r\nContent-Length: " + QByteArray::number(answer.body.size()) + "\r\nConnection: close\r\n";
                if (!answer.location.isEmpty())
                    out += "Location: " + answer.location + "\r\n";
                out += answer.headers;
                socket->write(out + "\r\n" + answer.body);
                socket->disconnectFromHost();
            });
            connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        });
    }
    QString url(const QString& path) const {
        return QStringLiteral("http://127.0.0.1:%1%2").arg(serverPort()).arg(path);
    }
};

}

class WebTest : public QObject {
    Q_OBJECT

    // Un cliente que además de Internet acepta este equipo, en cualquier puerto,
    // para hablar con `Site`. Todo lo demás se juzga como siempre.
    static void trustLocal(WebClient& web) {
        web.setChecksForTests(
            [](const QUrl& url) {
                return url.host() == QLatin1String("127.0.0.1") ? QString() : hexcore::webUrlProblem(url);
            },
            [](const QHostAddress& address) { return address.isLoopback() || hexcore::isPublicAddress(address); });
    }

    struct Read {
        WebPage page;
        QString error;
    };
    static Read read(WebClient& web, const QString& url, int maxChars = 12000) {
        Read out;
        bool done = false;
        const auto connection = connect(&web, &WebClient::pageRead, &web,
                                        [&](const QString&, const WebPage& page, const QString& error) {
            out = {page, error};
            done = true;
        });
        web.read(url, maxChars);
        const bool ok = QTest::qWaitFor([&] { return done; }, 20000);
        disconnect(connection);
        if (!ok)
            out.error = QStringLiteral("<sin respuesta>");
        return out;
    }

private slots:
    // ---- Lo que no toca la red ----

    void elTextoDeUnaPagina() {
        const WebPage page = hexcore::htmlToText(QStringLiteral(
            "<!doctype html><html><head><title>Caf&eacute; &amp; t&#233;</title>"
            "<style>p { color: red }</style><script>var a = '<p>no</p>';</script></head>"
            "<body><!-- nota --><h1>Uno</h1><p>Dos   <b>tres</b>\n cuatro</p>"
            "<ul><li>a &lt; b</li><li>5 < 6</li></ul><noscript>activa js</noscript></body></html>"));
        QCOMPARE(page.title, QStringLiteral("Café & té"));
        QCOMPARE(page.text, QStringLiteral("Café & té\nUno\nDos tres cuatro\na < b\n5 < 6"));
    }

    // De una página con todo lo de alrededor solo queda el artículo: sin la
    // cabecera del sitio, el aviso de cookies, el índice de enlaces, los botones
    // de compartir, la barra lateral ni el pie. Las tablas, fila a fila.
    void seQuitaLoQueNoEsContenido() {
        const WebPage page = hexcore::htmlToText(QStringLiteral(
            "<html><head><title>Receta de pan</title></head><body>"
            "<header class=\"site-header\"><a href=\"/\">Inicio</a> <a href=\"/blog\">Blog</a></header>"
            "<div class=\"cookie-banner\"><p>Usamos cookies para mejorar tu experiencia.</p><button>Aceptar</button></div>"
            "<main><article>"
            "<header><h1>Pan casero</h1><p class=\"meta\">Por Ana, 3 de marzo</p></header>"
            "<nav class=\"toc\"><a href=\"#a\">Ingredientes</a></nav>"
            "<p>Mezcla la harina con el agua y la sal.</p>"
            "<ul><li><a href=\"#paso1\">Ir al primer paso</a></li></ul>"
            "<p>Amasa diez minutos y deja reposar, como explica <a href=\"/guia\">nuestra gu&iacute;a</a> de masas.</p>"
            "<table><tr><th>Ingrediente</th><th>Gramos</th></tr><tr><td>Harina</td><td>500</td></tr></table>"
            "<pre><code>masa = harina + agua\n  reposa(30)\n</code></pre>"
            "<div class=\"share-buttons\"><a href=\"x\">Compartir</a></div>"
            "<footer>Etiquetas: pan</footer>"
            "</article></main>"
            "<aside><h2>Relacionadas</h2><p>Otra receta</p></aside>"
            "<footer><p>&copy; 2026 Ejemplo</p></footer>"
            "</body></html>"));
        QCOMPARE(page.title, QStringLiteral("Receta de pan"));
        QCOMPARE(page.text, QStringLiteral("Receta de pan\nPan casero\nPor Ana, 3 de marzo\n"
                                           "Mezcla la harina con el agua y la sal.\n"
                                           "Amasa diez minutos y deja reposar, como explica nuestra guía de masas.\n"
                                           "Ingrediente | Gramos\nHarina | 500\n"
                                           "masa = harina + agua\n  reposa(30)"));
    }

    // Sin `main` ni `article` también se quitan los menús, lo oculto y la barra
    // lateral, pero no un titular aunque sea enlace; y el envoltorio de toda la página no se toma por una barra
    // aunque se llame «has-sidebar».
    void sinMarcarElContenidoTambienSeLimpia() {
        const WebPage page = hexcore::htmlToText(QStringLiteral(
            "<html><head><title>Noticias</title></head><body><div id=\"page\" class=\"has-sidebar\">"
            "<a class=\"skip-link\" href=\"#c\">Saltar al contenido</a>"
            "<div class=\"masthead\"><a href=\"/\">Diario</a></div>"
            "<ul><li><a href=\"/a\">Portada</a></li><li><a href=\"/b\">Deportes</a></li></ul>"
            "<h2><a href=\"/rio\">El río crece</a></h2>"
            "<p>El caudal subió dos metros durante la noche y se cortaron tres carreteras.</p>"
            "<div hidden>Texto oculto</div><div aria-hidden=\"true\">Oculto también</div>"
            "<div style=\"display: none\">Nada</div>"
            "<p>Protección Civil pide no acercarse a la orilla.</p>"
            "<div class=\"sidebar\"><p>Lo más leído</p></div>"
            "</div></body></html>"));
        QCOMPARE(page.text, QStringLiteral("Noticias\nEl río crece\n"
                                           "El caudal subió dos metros durante la noche y se cortaron tres carreteras.\n"
                                           "Protección Civil pide no acercarse a la orilla."));
    }

    // Una página que es solo enlaces se da entera: limpia no quedaría nada.
    void siLimpiarlaNoDejaNadaSeDaEntera() {
        const WebPage page = hexcore::htmlToText(QStringLiteral(
            "<html><head><title>Índice</title></head><body><ul>"
            "<li><a href=\"/1\">Capítulo uno</a></li><li><a href=\"/2\">Capítulo dos</a></li>"
            "</ul></body></html>"));
        QCOMPARE(page.text, QStringLiteral("Índice\nCapítulo uno\nCapítulo dos"));
    }

    // Los enlaces a archivos de una página: resueltos contra su dirección, sin
    // repetir, sin lo que no es un archivo y hasta el límite.
    void losEnlacesAArchivos() {
        const QList<hexcore::WebFileLink> links = hexcore::fileLinks(QStringLiteral(
            "<p><a href=\"/download/manual/Apple%20I%20manual.pdf\">PDF</a> "
            "<a class=x href='fotos.zip'>ZIP</a> <a href=\"/download/manual/Apple%20I%20manual.pdf#p2\">otra vez</a>"
            "<a href=\"/details/otro\">página</a> <a href=\"#arriba\">arriba</a> <a href=\"mailto:a@b.es\">correo</a>"
            "<a href=\"ftp://x.es/a.zip\">ftp</a> <a href=\"https://cdn.es/img/foto.JPG?v=2&amp;t=1\">foto</a>"
            "<a href=\"https://cdn.es/a.tar.gz\">tar</a></p>"),
            QUrl(QStringLiteral("https://archivo.org/details/manual/")), 3);
        QCOMPARE(links.size(), 3);
        QCOMPARE(links.at(0).name, QStringLiteral("Apple I manual.pdf"));
        QCOMPARE(links.at(0).url, QStringLiteral("https://archivo.org/download/manual/Apple%20I%20manual.pdf"));
        QCOMPARE(links.at(1).url, QStringLiteral("https://archivo.org/details/manual/fotos.zip"));
        QCOMPARE(links.at(2).name, QStringLiteral("foto.JPG"));
        QCOMPARE(links.at(2).url, QStringLiteral("https://cdn.es/img/foto.JPG?v=2&t=1"));
        QCOMPARE(hexcore::fileLinks(QStringLiteral("<a href=\"https://cdn.es/a.tar.gz\">x</a>"), QUrl(), 5).first().name,
                 QStringLiteral("a.tar.gz"));
    }

    void losResultadosDelBuscador() {
        const QString html = QStringLiteral(
            "<div class=\"result results_links\"><h2 class=\"result__title\">"
            "<a rel=\"nofollow\" class=\"result__a\" href=\"//duckduckgo.com/l/?uddg=https%3A%2F%2Fexample.org%2Funo%3Fa%3D1%26b%3D2&amp;rut=x\">"
            "El <b>primero</b></a></h2>"
            "<a class=\"result__snippet\" href=\"x\">Resumen del <b>primero</b>.</a></div>"
            "<div class=\"result result--ad\"><a class=\"result__a\" href=\"https://duckduckgo.com/y.js?ad=1\">Anuncio</a>"
            "<a class=\"result__snippet\">compra</a></div>"
            "<div class=\"result\"><a class=\"result__a\" href=\"https://example.com/dos\">Segundo</a></div>"
            "<div class=\"result\"><a class=\"result__a\" href=\"https://example.net/tres\">Tercero</a>"
            "<div class=\"result__snippet\">Resumen del tercero.</div></div>");
        const QList<WebResult> results = hexcore::parseDuckResults(html, 8);
        QCOMPARE(results.size(), 3);
        QCOMPARE(results[0].title, QStringLiteral("El primero"));
        QCOMPARE(results[0].url, QStringLiteral("https://example.org/uno?a=1&b=2"));
        QCOMPARE(results[0].snippet, QStringLiteral("Resumen del primero."));
        QCOMPARE(results[1].url, QStringLiteral("https://example.com/dos"));
        // El resumen del tercero no es del segundo.
        QVERIFY(results[1].snippet.isEmpty());
        QCOMPARE(results[2].snippet, QStringLiteral("Resumen del tercero."));
        QCOMPARE(hexcore::parseDuckResults(html, 1).size(), 1);
    }

    void unaPaginaDeControlNoEsContenido() {
        QVERIFY(hexcore::looksLikeBotWall({{}, QStringLiteral("Just a moment..."), QStringLiteral("Checking your browser"), false}));
        QVERIFY(!hexcore::looksLikeBotWall({{}, QStringLiteral("Receta"), QStringLiteral("Pan con tomate"), false}));
        // Un artículo largo que menciona un captcha es un artículo.
        QVERIFY(!hexcore::looksLikeBotWall({{}, {}, QStringLiteral("captcha ") + QString(500, QLatin1Char('x')), false}));
    }

    void soloDireccionesWebPublicas_data() {
        QTest::addColumn<QString>("url");
        QTest::addColumn<bool>("ok");
        QTest::newRow("https") << "https://example.org/a?b=c" << true;
        QTest::newRow("http, puerto 80") << "http://example.org:80/" << true;
        QTest::newRow("fichero") << "file:///C:/Windows/win.ini" << false;
        QTest::newRow("ftp") << "ftp://example.org/x" << false;
        QTest::newRow("otro puerto") << "http://example.org:8080/" << false;
        QTest::newRow("credenciales") << "https://yo:clave@example.org/" << false;
        QTest::newRow("sin sitio") << "https:///x" << false;
        QTest::newRow("relativa") << "/etc/passwd" << false;
    }
    void soloDireccionesWebPublicas() {
        QFETCH(QString, url);
        QFETCH(bool, ok);
        QCOMPARE(hexcore::webUrlProblem(QUrl(url)).isEmpty(), ok);
    }

    void niEsteEquipoNiLaRedDeCasa_data() {
        QTest::addColumn<QString>("address");
        QTest::addColumn<bool>("isPublic");
        QTest::newRow("internet") << "93.184.216.34" << true;
        QTest::newRow("internet v6") << "2606:2800:220:1:248:1893:25c8:1946" << true;
        QTest::newRow("este equipo") << "127.0.0.1" << false;
        QTest::newRow("este equipo v6") << "::1" << false;
        QTest::newRow("casa 192.168") << "192.168.1.10" << false;
        QTest::newRow("casa 10") << "10.0.0.5" << false;
        QTest::newRow("casa 172.16") << "172.20.3.4" << false;
        QTest::newRow("enlace local") << "169.254.169.254" << false;
        QTest::newRow("tailscale") << "100.101.102.103" << false;
        QTest::newRow("cero") << "0.0.0.0" << false;
        QTest::newRow("v4 dentro de v6") << "::ffff:192.168.1.10" << false;
        QTest::newRow("local unica v6") << "fd12:3456::1" << false;
        QTest::newRow("enlace local v6") << "fe80::1" << false;
        QTest::newRow("multidifusion") << "224.0.0.1" << false;
        // Túneles que llevan una IPv4 dentro (aquí, 192.168.1.10).
        QTest::newRow("6to4") << "2002:c0a8:010a::1" << false;
        QTest::newRow("teredo") << "2001:0:4136:e378:8000:63bf:3f57:fef5" << false;
        QTest::newRow("global v6") << "2a00:1450:4003:80e::200e" << true;
    }
    void niEsteEquipoNiLaRedDeCasa() {
        QFETCH(QString, address);
        QFETCH(bool, isPublic);
        QCOMPARE(hexcore::isPublicAddress(QHostAddress(address)), isPublic);
    }

    // ---- El cliente, contra un servidor en este equipo ----

    // Tal cual sale de fábrica, no lee nada de este equipo.
    void porDefectoNoLeeDeEsteEquipo() {
        Site site;
        site.pages["/"] = {200, "text/html", "<p>secreto de casa</p>", {}};
        WebClient web;
        // La dirección con forma válida (puerto 80) y que resuelve a este equipo.
        const Read local = read(web, QStringLiteral("http://localhost/"));
        QVERIFY(!local.error.isEmpty());
        QVERIFY(local.page.text.isEmpty());
        // Y con el puerto del servidor, ni se intenta.
        QVERIFY(!read(web, site.url("/")).error.isEmpty());
        QVERIFY(site.requests.isEmpty());
    }

    void leeUnaPagina() {
        Site site;
        site.pages["/articulo"] = {200, "text/html; charset=iso-8859-1",
                                   "<html><head><title>T\xEDtulo</title></head><body><p>Ma\xF1" "ana</p></body></html>", {}};
        WebClient web;
        trustLocal(web);
        const Read got = read(web, site.url("/articulo"));
        QVERIFY2(got.error.isEmpty(), qPrintable(got.error));
        QCOMPARE(got.page.title, QStringLiteral("Título"));
        QCOMPARE(got.page.text, QStringLiteral("Título\nMañana"));
        QVERIFY(!got.page.pdf);
        QVERIFY(got.page.files.isEmpty());
        // No manda cookies ni nada que identifique a la persona.
        QCOMPARE(site.requests.size(), 1);
        QVERIFY(!site.requests.first().toLower().contains("cookie"));
        QVERIFY(site.requests.first().contains("User-Agent: Mozilla/5.0 (compatible; Hex-core/"));
    }

    // Se conecta a la dirección que se comprobó, no al nombre: «cambia.example»
    // no existe en la red, así que si se resolviera otra vez no se llegaría.
    // El nombre viaja en `Host`, y una redirección relativa sigue en él.
    void conectaALaDireccionComprobada() {
        Site site;
        site.pages["/a"] = {302, "text/plain", "", "/b", {}};
        site.pages["/b"] = {200, "text/html", "<p>llega</p>", {}, {}};
        WebClient web;
        web.setChecksForTests([](const QUrl& url) {
                                  return url.host() == QLatin1String("cambia.example") ? QString() : hexcore::webUrlProblem(url);
                              },
                              [](const QHostAddress& address) { return address.isLoopback(); });
        QStringList asked;
        web.setResolverForTests([&](const QString& name) {
            asked.append(name);
            return QList<QHostAddress>{QHostAddress(QHostAddress::LocalHost)};
        });
        const Read got = read(web, QStringLiteral("http://cambia.example:%1/a").arg(site.serverPort()));
        QVERIFY2(got.error.isEmpty(), qPrintable(got.error));
        QCOMPARE(got.page.text, QStringLiteral("llega"));
        QCOMPARE(got.page.url, QStringLiteral("http://cambia.example:%1/b").arg(site.serverPort()));
        QCOMPARE(asked, (QStringList{"cambia.example", "cambia.example"}));
        QCOMPARE(site.requests.size(), 2);
        for (const QByteArray& request : std::as_const(site.requests))
            QVERIFY2(request.contains("Host: cambia.example:" + QByteArray::number(site.serverPort()) + "\r\n"), request.constData());
        // Y si el nombre pasa a dar una dirección de casa, no se lee.
        web.setChecksForTests([](const QUrl&) { return QString(); }, hexcore::isPublicAddress);
        const Read home = read(web, QStringLiteral("http://cambia.example:%1/b").arg(site.serverPort()));
        QVERIFY(!home.error.isEmpty());
        QCOMPARE(site.requests.size(), 2);
    }

    // Un sitio que solo tiene dirección IPv6 también se lee.
    void conectaPorIPv6() {
        Site site;
        site.close();
        if (!site.listen(QHostAddress::LocalHostIPv6))
            QSKIP("Este equipo no tiene IPv6.");
        site.pages["/a"] = {200, "text/html", "<p>por la seis</p>", {}, {}};
        WebClient web;
        web.setChecksForTests([](const QUrl&) { return QString(); }, [](const QHostAddress& a) { return a.isLoopback(); });
        web.setResolverForTests([](const QString&) { return QList<QHostAddress>{QHostAddress(QHostAddress::LocalHostIPv6)}; });
        const Read got = read(web, QStringLiteral("http://solo-seis.example:%1/a").arg(site.serverPort()));
        QVERIFY2(got.error.isEmpty(), qPrintable(got.error));
        QCOMPARE(got.page.text, QStringLiteral("por la seis"));
        QVERIFY(site.requests.value(0).contains("Host: solo-seis.example:"));
    }

    // Las cookies que ponga una página no se guardan: la siguiente petición
    // al mismo sitio no las lleva.
    void noGuardaCookies() {
        Site site;
        site.pages["/uno"] = {200, "text/html", "<p>uno</p>", {}, "Set-Cookie: rastro=1; Path=/\r\n"};
        site.pages["/dos"] = {200, "text/html", "<p>dos</p>", {}, {}};
        WebClient web;
        trustLocal(web);
        QVERIFY(read(web, site.url("/uno")).error.isEmpty());
        QVERIFY(read(web, site.url("/dos")).error.isEmpty());
        QCOMPARE(site.requests.size(), 2);
        QVERIFY2(!site.requests.last().toLower().contains("cookie"), site.requests.last().constData());
    }

    void unaPaginaDaLosArchivosQueEnlaza() {
        Site site;
        site.pages["/details/manual"] = {200, "text/html",
                                         "<html><body><p>El manual original.</p>"
                                         "<a href=\"/download/manual.pdf\">PDF</a></body></html>", {}};
        WebClient web;
        trustLocal(web);
        const Read got = read(web, site.url("/details/manual"));
        QVERIFY2(got.error.isEmpty(), qPrintable(got.error));
        QCOMPARE(got.page.files.size(), 1);
        QCOMPARE(got.page.files.first().url, site.url("/download/manual.pdf"));
    }

    // Mirar un archivo no lo baja entero: con el principio basta para saber
    // su nombre, su tamaño y su tipo. El nombre del servidor gana al de la
    // dirección, sin carpetas.
    void miraUnArchivoSinBajarlo() {
        Site site;
        site.pages["/d/123"] = {200, "application/zip", QByteArray(2 * 1024 * 1024, 'z'), {},
                                "Content-Disposition: attachment; filename*=UTF-8''..%2Fcaf%C3%A9.zip\r\n"};
        site.pages["/d/nota.txt"] = {200, "text/plain", "hola", {}};
        site.pages["/d/salta"] = {302, "text/plain", "", "/d/nota.txt"};
        WebClient web;
        trustLocal(web);
        QSignalSpy spy(&web, &WebClient::inspected);
        web.inspect(site.url("/d/123"));
        QVERIFY(spy.wait(5000));
        QVERIFY2(spy.first().at(2).toString().isEmpty(), qPrintable(spy.first().at(2).toString()));
        hexcore::WebFile file = spy.first().at(1).value<hexcore::WebFile>();
        QCOMPARE(file.name, QStringLiteral("café.zip"));
        QCOMPARE(file.size, qint64(2 * 1024 * 1024));
        QCOMPARE(file.type, QStringLiteral("application/zip"));

        web.inspect(site.url("/d/salta"));
        QVERIFY(spy.wait(5000));
        file = spy.last().at(1).value<hexcore::WebFile>();
        QCOMPARE(spy.last().at(0).toString(), site.url("/d/salta"));
        QCOMPARE(file.url, site.url("/d/nota.txt"));
        QCOMPARE(file.name, QStringLiteral("nota.txt"));
        QCOMPARE(file.size, qint64(4));

        web.inspect(site.url("/d/no-esta"));
        QVERIFY(spy.wait(5000));
        QVERIFY(!spy.last().at(2).toString().isEmpty());
    }

    void sigueRedireccionesYDaLaDireccionFinal() {
        Site site;
        site.pages["/viejo"] = {302, "text/plain", "", "/nuevo"};
        site.pages["/nuevo"] = {200, "text/plain", "hola", {}};
        WebClient web;
        trustLocal(web);
        const Read got = read(web, site.url("/viejo"));
        QVERIFY2(got.error.isEmpty(), qPrintable(got.error));
        QCOMPARE(got.page.text, QStringLiteral("hola"));
        QCOMPARE(got.page.url, site.url("/nuevo"));
    }

    // Una redirección hacia la red de casa se corta, aunque la primera fuera pública.
    void unaRedireccionAUnaDireccionPrivadaSeCorta() {
        Site site;
        site.pages["/salto"] = {302, "text/plain", "", "http://192.168.1.1/admin"};
        WebClient web;
        trustLocal(web);
        const Read got = read(web, site.url("/salto"));
        QVERIFY(!got.error.isEmpty());
        QVERIFY(got.page.text.isEmpty());
    }

    void unBucleDeRedireccionesTermina() {
        Site site;
        site.pages["/a"] = {302, "text/plain", "", "/a"};
        WebClient web;
        trustLocal(web);
        QVERIFY(!read(web, site.url("/a")).error.isEmpty());
        QVERIFY(site.requests.size() <= 8);
    }

    void losErroresDelSitioSeDicen() {
        Site site;
        site.pages["/prohibido"] = {403, "text/html", "<p>no</p>", {}};
        site.pages["/muro"] = {200, "text/html", "<title>Just a moment...</title><p>Checking your browser</p>", {}};
        site.pages["/binario"] = {200, "application/zip", "PK\x03\x04", {}};
        site.pages["/vacio"] = {200, "text/html", "<script>x()</script>", {}};
        WebClient web;
        trustLocal(web);
        for (const char* path : {"/prohibido", "/muro", "/binario", "/vacio", "/no-existe"}) {
            const Read got = read(web, site.url(path));
            QVERIFY2(!got.error.isEmpty(), path);
            QVERIFY2(got.page.text.isEmpty(), path);
        }
    }

    void unaPaginaLargaSeRecorta() {
        Site site;
        site.pages["/largo"] = {200, "text/plain", QByteArray(5000, 'a'), {}};
        WebClient web;
        trustLocal(web);
        const Read got = read(web, site.url("/largo"), 100);
        QVERIFY(got.error.isEmpty());
        QCOMPARE(got.page.text, QString(100, QLatin1Char('a')) + QStringLiteral("\n[…]"));
    }

    void leeElTextoDeUnPdf() {
        Site site;
        site.pages["/docs/informe.pdf"] = {200, "application/pdf", pdfWithPages({"Ventas: 42"}), {}};
        WebClient web;
        trustLocal(web);
        const Read got = read(web, site.url("/docs/informe.pdf"));
        QVERIFY2(got.error.isEmpty(), qPrintable(got.error));
        QVERIFY(got.page.pdf);
        QCOMPARE(got.page.title, QStringLiteral("informe.pdf"));
        QCOMPARE(got.page.text, QStringLiteral("Ventas: 42"));
    }

    // Un manual con fotos pasa de los 8 MB de una página: se lee igual.
    void leeUnPdfGrande() {
        Site site;
        site.pages["/manual.pdf"] = {200, "application/pdf", pdfWithPages({"Ventas: 42"}, 10 * 1024 * 1024), {}};
        WebClient web;
        trustLocal(web);
        const Read got = read(web, site.url("/manual.pdf"));
        QVERIFY2(got.error.isEmpty(), qPrintable(got.error));
        QCOMPARE(got.page.text, QStringLiteral("Ventas: 42"));
    }

    void buscaEnDuckDuckGo() {
        Site site;
        site.pages["/html/"] = {200, "text/html",
                                "<a class=\"result__a\" href=\"https://example.org/a\">Uno</a>"
                                "<a class=\"result__snippet\">resumen</a>"
                                "<a class=\"result__a\" href=\"ftp://example.org/b\">No web</a>", {}};
        WebClient web;
        web.setSearchEndpoints(QUrl(site.url("/html/")), {});
        QSignalSpy spy(&web, &WebClient::searched);
        web.search(QStringLiteral("precio del café & té"), 5);
        QVERIFY(spy.wait(5000));
        QCOMPARE(spy.first().at(0).toString(), QStringLiteral("precio del café & té"));
        const auto results = spy.first().at(1).value<QList<WebResult>>();
        QVERIFY2(spy.first().at(2).toString().isEmpty(), qPrintable(spy.first().at(2).toString()));
        QCOMPARE(results.size(), 1);
        QCOMPARE(results.first().url, QStringLiteral("https://example.org/a"));
        QVERIFY(site.requests.first().startsWith("POST /html/ "));
        QVERIFY(site.requests.first().endsWith("\r\n\r\nq=precio%20del%20caf%C3%A9%20%26%20t%C3%A9"));
    }

    void sinResultadosOSinBuscadorLoDice() {
        Site site;
        site.pages["/html/"] = {200, "text/html", "<p>nada</p>", {}};
        WebClient web;
        web.setSearchEndpoints(QUrl(site.url("/html/")), {});
        QSignalSpy spy(&web, &WebClient::searched);
        web.search(QStringLiteral("algo"), 5);
        QVERIFY(spy.wait(5000));
        QVERIFY(!spy.first().at(2).toString().isEmpty());
        web.setSearchEndpoints(QUrl(site.url("/no-esta")), {});
        web.search(QStringLiteral("algo"), 5);
        QVERIFY(spy.wait(5000));
        QVERIFY(!spy.last().at(2).toString().isEmpty());
    }

    // Con clave, la búsqueda va a Tavily, con la clave en la cabecera y no en la dirección.
    void conClaveBuscaEnTavily() {
        Site site;
        site.pages["/search"] = {200, "application/json",
                                 "{\"results\":[{\"title\":\"Uno\",\"url\":\"https://example.org/a\",\"content\":\"resumen\"},"
                                 "{\"title\":\"Dos\",\"url\":\"https://example.org/b\",\"content\":\"otro\"}]}", {}};
        WebClient web;
        web.setSearchEndpoints({}, QUrl(site.url("/search")));
        web.setSearchEngine(QStringLiteral("tavily"), QStringLiteral(" clave-de-prueba "));
        QCOMPARE(web.searchEngine(), QStringLiteral("tavily"));
        QSignalSpy spy(&web, &WebClient::searched);
        web.search(QStringLiteral("algo"), 1);
        QVERIFY(spy.wait(5000));
        const auto results = spy.first().at(1).value<QList<WebResult>>();
        QCOMPARE(results.size(), 1);
        QCOMPARE(results.first().snippet, QStringLiteral("resumen"));
        const QByteArray sent = site.requests.first();
        QVERIFY(sent.startsWith("POST /search "));
        QVERIFY(sent.contains("Authorization: Bearer clave-de-prueba\r\n"));
        QVERIFY(sent.endsWith("{\"max_results\":1,\"query\":\"algo\"}"));
    }

    // Brave: GET con la clave en su cabecera; el resumen llega con <strong>.
    void conClaveBuscaEnBrave() {
        Site site;
        site.pages["/brave?q=caf%C3%A9%20%26%20t%C3%A9&count=2"] = {
            200, "application/json",
            "{\"web\":{\"results\":[{\"title\":\"Uno\",\"url\":\"https://example.org/a\","
            "\"description\":\"el <strong>caf&eacute;</strong> bueno\"}]}}", {}};
        WebClient web;
        web.setSearchEndpoint(QStringLiteral("brave"), QUrl(site.url("/brave")));
        web.setSearchEngine(QStringLiteral("brave"), QStringLiteral("BSAclave"));
        QSignalSpy spy(&web, &WebClient::searched);
        web.search(QStringLiteral("café & té"), 2);
        QVERIFY(spy.wait(5000));
        QCOMPARE(spy.first().at(2).toString(), QString());
        const auto results = spy.first().at(1).value<QList<WebResult>>();
        QCOMPARE(results.size(), 1);
        QCOMPARE(results.first().snippet, QStringLiteral("el café bueno"));
        QVERIFY(site.requests.first().startsWith("GET /brave?"));
        QVERIFY(site.requests.first().contains("X-Subscription-Token: BSAclave\r\n"));
    }

    // SearXNG: la dirección del servidor de la persona, con /search y formato JSON.
    void conSearxngBuscaEnSuServidor() {
        Site site;
        site.pages["/sx/search?q=algo&format=json"] = {
            200, "application/json",
            "{\"results\":[{\"title\":\"Uno\",\"url\":\"https://example.org/a\",\"content\":\"resumen\"}]}", {}};
        WebClient web;
        web.setSearchEngine(QStringLiteral("searxng"), site.url("/sx/"));
        QSignalSpy spy(&web, &WebClient::searched);
        web.search(QStringLiteral("algo"), 5);
        QVERIFY(spy.wait(5000));
        QCOMPARE(spy.first().at(1).value<QList<WebResult>>().size(), 1);
        // Sin el formato JSON activado, el servidor dice 403: se explica.
        site.pages["/sx/search?q=algo&format=json"] = {403, "text/html", "no", {}};
        web.search(QStringLiteral("algo"), 5);
        QVERIFY(spy.wait(5000));
        QVERIFY(spy.last().at(2).toString().contains("JSON"));
    }

    // Una clave mala o el cupo agotado se dicen como lo que son.
    void laClaveMalaYElCupoSeDicen() {
        Site site;
        site.pages["/search"] = {401, "application/json", "{}", {}};
        WebClient web;
        web.setSearchEndpoints({}, QUrl(site.url("/search")));
        web.setSearchEngine(QStringLiteral("tavily"), QStringLiteral("tvly-mala"));
        QSignalSpy spy(&web, &WebClient::searched);
        web.search(QStringLiteral("algo"), 1);
        QVERIFY(spy.wait(5000));
        QVERIFY(spy.last().at(2).toString().contains("key"));
        site.pages["/search"] = {432, "application/json", "{}", {}};
        web.search(QStringLiteral("algo"), 1);
        QVERIFY(spy.wait(5000));
        QVERIFY(spy.last().at(2).toString().contains("used up"));
    }

    // Sin clave no se puede buscar con Tavily: se busca en DuckDuckGo. Y la prueba
    // de los ajustes no cambia el buscador en uso ni la corta `cancel`.
    void sinClaveYLaPrueba() {
        Site site;
        site.pages["/search"] = {200, "application/json",
                                 "{\"results\":[{\"title\":\"Uno\",\"url\":\"https://example.org/a\",\"content\":\"x\"}]}", {}};
        WebClient web;
        web.setSearchEndpoints({}, QUrl(site.url("/search")));
        web.setSearchEngine(QStringLiteral("tavily"), QStringLiteral("  "));
        QCOMPARE(web.searchEngine(), QStringLiteral("duckduckgo"));
        QSignalSpy tried(&web, &WebClient::tried);
        web.trySearch(QStringLiteral("tavily"), QStringLiteral("tvly-buena"));
        web.cancel();
        QVERIFY(tried.wait(5000));
        QCOMPARE(tried.first().at(0).toString(), QStringLiteral("tavily"));
        QCOMPARE(tried.first().at(1).toInt(), 1);
        QCOMPARE(tried.first().at(2).toString(), QString());
        QCOMPARE(web.searchEngine(), QStringLiteral("duckduckgo"));
    }

    void cancelarCallaLoPendiente() {
        Site site;
        site.pages["/a"] = {200, "text/plain", "hola", {}};
        WebClient web;
        trustLocal(web);
        QSignalSpy spy(&web, &WebClient::pageRead);
        web.read(site.url("/a"), 100);
        web.cancel();
        QTest::qWait(300);
        QCOMPARE(spy.count(), 0);
        // Y sigue sirviendo.
        QVERIFY(read(web, site.url("/a")).error.isEmpty());
    }

    // Contra Internet de verdad, solo si se pide con HEXCORE_WEB_LIVE=1: busca y
    // lee el primer resultado que se deje. Es la única prueba que sale a la red.
    void conInternetDeVerdad() {
        if (qEnvironmentVariable("HEXCORE_WEB_LIVE") != QLatin1String("1"))
            QSKIP("HEXCORE_WEB_LIVE sin definir");
        WebClient web;
        QSignalSpy spy(&web, &WebClient::searched);
        web.search(QStringLiteral("Qt QML ListView documentation"), 5);
        QVERIFY(spy.wait(20000));
        const auto results = spy.first().at(1).value<QList<WebResult>>();
        QVERIFY2(!results.isEmpty(), qPrintable(spy.first().at(2).toString()));
        for (const WebResult& result : results)
            qInfo().noquote() << result.title << "|" << result.url << "|" << result.snippet.left(60);
        QString read;
        for (const WebResult& result : results) {
            const Read got = read.isEmpty() ? WebTest::read(web, result.url, 2000) : Read{};
            if (read.isEmpty() && got.error.isEmpty())
                read = got.page.title + QStringLiteral(" :: ") + got.page.text.left(200).simplified();
            else if (read.isEmpty())
                qInfo().noquote() << "no leída:" << result.url << got.error;
        }
        QVERIFY(!read.isEmpty());
        qInfo().noquote() << read;
    }

    void descargaUnFichero() {
        Site site;
        const QByteArray pdf = pdfWithPages({"Hola"});
        site.pages["/informe.pdf"] = {200, "application/pdf", pdf, {}};
        QTemporaryDir dir;
        WebClient web;
        trustLocal(web);
        QSignalSpy spy(&web, &WebClient::downloaded);
        web.download(site.url("/informe.pdf"), dir.filePath("guardado.pdf"));
        QVERIFY(spy.wait(5000));
        QVERIFY2(spy.first().at(2).toString().isEmpty(), qPrintable(spy.first().at(2).toString()));
        QFile saved(dir.filePath("guardado.pdf"));
        QVERIFY(saved.open(QIODevice::ReadOnly));
        QCOMPARE(saved.readAll(), pdf);
        // Lo que no se puede bajar no deja un fichero a medias.
        web.download(site.url("/no-existe"), dir.filePath("nada.bin"));
        QVERIFY(spy.wait(5000));
        QVERIFY(!spy.last().at(2).toString().isEmpty());
        QVERIFY(!QFile::exists(dir.filePath("nada.bin")));
    }
};

QTEST_GUILESS_MAIN(WebTest)
#include "test_web.moc"
