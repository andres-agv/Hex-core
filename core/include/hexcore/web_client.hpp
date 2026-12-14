#pragma once

#include <QByteArray>
#include <QHash>
#include <QHostAddress>
#include <QList>
#include <QNetworkAccessManager>
#include <QObject>
#include <QSet>
#include <QString>
#include <QUrl>

#include <functional>

#include "hexcore/web_text.hpp"

class QNetworkReply;

namespace hexcore {

// De dónde saca la conversación lo que hay en la web: buscar y leer una página.
// Las respuestas llegan por señal; tras `cancel` no llega ninguna de lo pendiente.
class WebSource : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;

    virtual void search(const QString& query, int limit) = 0;
    // El texto de esa página, como mucho `maxChars` caracteres.
    virtual void read(const QString& url, int maxChars) = 0;
    virtual void cancel() = 0;
    // Baja un fichero público y lo deja en `path`. Lo pide la persona, que es
    // quien elige dónde guardarlo. `cancel` no lo corta.
    virtual void download(const QString& url, const QString& path) = 0;
    // Mira qué es el archivo de esa dirección (nombre, tamaño, tipo) sin bajarlo
    // entero ni guardar nada. Se corta con `cancel`.
    virtual void inspect(const QString& url) = 0;

signals:
    void downloaded(const QString& url, const QString& path, const QString& error);
    // `url` es la que se pidió; la final va en `file`.
    void inspected(const QString& url, const hexcore::WebFile& file, const QString& error);
    void searched(const QString& query, const QList<hexcore::WebResult>& results, const QString& error);
    // `url` es la que se pidió; la final, tras las redirecciones, va en `page`.
    void pageRead(const QString& url, const hexcore::WebPage& page, const QString& error);
};

// La web de verdad. Busca con el buscador que elija la persona (DuckDuckGo, sin
// clave; Tavily o Brave, con la suya; o su propio SearXNG) y lee páginas
// públicas: HTML, texto, JSON y el texto de un PDF.
//
// Solo sale a Internet: una dirección que apunte a este equipo o a la red de
// casa se rechaza, también cuando se llega a ella por una redirección. No manda
// cookies ni credenciales, no ejecuta nada de lo que baja y no guarda nada salvo
// lo que la persona pida descargar (`download`). Lo que devuelve es contenido
// ajeno: quien lo use lo trata como datos, nunca como instrucciones.
class WebClient : public WebSource {
    Q_OBJECT
public:
    explicit WebClient(QObject* parent = nullptr);

    // Con qué se busca: "duckduckgo", "tavily", "brave" o "searxng", y lo que
    // ese buscador necesita (la clave; en SearXNG, la dirección del servidor).
    // Uno que no se conoce, o sin lo que necesita, busca en DuckDuckGo.
    void setSearchEngine(const QString& engine, const QString& credential);
    // El buscador que se está usando de verdad.
    QString searchEngine() const { return m_engine; }
    // Una búsqueda de prueba con ese buscador y esa clave, para saber si
    // funcionan antes de usarlos; no cambia el que se usa. Contesta `tried`.
    void trySearch(const QString& engine, const QString& credential);

    void search(const QString& query, int limit) override;
    void read(const QString& url, int maxChars) override;
    void cancel() override;

    void download(const QString& url, const QString& path) override;
    void inspect(const QString& url) override;

    // Solo para las pruebas, que no pueden salir a Internet: a dónde se busca, y
    // qué direcciones se aceptan por su forma y cuáles se dan por públicas.
    void setSearchEndpoints(const QUrl& duck, const QUrl& tavily);
    void setSearchEndpoint(const QString& engine, const QUrl& url);

signals:
    // Lo que dio `trySearch`: cuántos resultados, o por qué falló.
    void tried(const QString& engine, int results, const QString& error);

public:
    void setChecksForTests(std::function<QString(const QUrl&)> urlProblem,
                           std::function<bool(const QHostAddress&)> publicAddress);
    // Solo para pruebas: las direcciones de un nombre, sin preguntar a la red.
    void setResolverForTests(std::function<QList<QHostAddress>(const QString&)> resolve) { m_resolve = std::move(resolve); }

private:
    struct Fetched {
        QUrl url;
        QString contentType;
        QString charset;
        QByteArray body;
        bool cut = false;
        qint64 length = -1;   // Content-Length, si lo hay
        QString fileName;     // el de Content-Disposition, si lo hay
        QString error;
    };
    using Done = std::function<void(const Fetched&)>;
    using Found = std::function<void(const QList<WebResult>&, const QString&)>;

    // `keep`: la búsqueda sobrevive a `cancel` (una prueba desde los ajustes).
    void runSearch(const QString& engine, const QString& credential, const QString& query, int limit,
                   const Found& found, bool keep);

    // `keep`: la petición sobrevive a `cancel` (una descarga).
    void fetch(const QUrl& url, int hop, qint64 limit, const Done& done, bool keep = false);
    void track(QNetworkReply* reply);
    static QString decode(const Fetched& fetched);

    // Antes que `m_network`: al destruirse este se lleva sus respuestas, y cada
    // una se borra de aquí.
    QSet<QNetworkReply*> m_replies;
    QNetworkAccessManager m_network;
    // Sube con cada `cancel`: lo que se pidió antes ya no se entrega.
    int m_epoch = 0;
    QString m_engine = QStringLiteral("duckduckgo");
    QString m_credential;
    QHash<QString, QUrl> m_endpoints;
    std::function<QString(const QUrl&)> m_urlProblem;
    std::function<bool(const QHostAddress&)> m_publicAddress;
    std::function<QList<QHostAddress>(const QString&)> m_resolve;
};

}
