#include "web_guard.hpp"

#include <QLocale>
#include <QQmlEngine>
#include <QQuickWebEngineProfile>
#include <QWebEngineUrlRequestInfo>
#include <QWebEngineUrlRequestInterceptor>

#include "hexcore/web_address.hpp"
#include "hexcore/web_text.hpp"

namespace hexui {

namespace {

class FileFilter : public QWebEngineUrlRequestInterceptor {
public:
    using QWebEngineUrlRequestInterceptor::QWebEngineUrlRequestInterceptor;
    bool network = false;
    void interceptRequest(QWebEngineUrlRequestInfo& info) override {
        const bool mainFrame = info.resourceType() == QWebEngineUrlRequestInfo::ResourceTypeMainFrame;
        if (!WebGuard::fileMayAsk(info.requestUrl(), mainFrame, network))
            info.block(true);
    }
};

class BrowserFilter : public QWebEngineUrlRequestInterceptor {
public:
    using QWebEngineUrlRequestInterceptor::QWebEngineUrlRequestInterceptor;
    QSet<QString> trusted;
    void interceptRequest(QWebEngineUrlRequestInfo& info) override {
        const bool mainFrame = info.resourceType() == QWebEngineUrlRequestInfo::ResourceTypeMainFrame;
        if (!WebGuard::browserMayAsk(info.requestUrl(), info.initiator(), mainFrame, trusted))
            info.block(true);
    }
};

// El filtro de un perfil hecho aquí, si es de esa clase.
template <class Filter>
Filter* filterOf(QObject* profile) {
    if (profile)
        for (QObject* child : profile->children())
            if (auto* filter = dynamic_cast<Filter*>(child))
                return filter;
    return nullptr;
}

template <class Filter>
QQuickWebEngineProfile* newProfile(QObject* owner) {
    auto* profile = new QQuickWebEngineProfile(owner);
    // Sin nombre de almacén no guarda nada en el disco; si Qt lo cambiara, se pide.
    if (!profile->isOffTheRecord())
        profile->setOffTheRecord(true);
    profile->setUrlRequestInterceptor(new Filter(profile));
    return profile;
}

const QLatin1String kBrowser("hexBrowserProfile");

bool isOneOf(const QString& scheme, std::initializer_list<const char*> schemes) {
    for (const char* one : schemes)
        if (scheme == QLatin1String(one))
            return true;
    return false;
}

}

bool WebGuard::fileMayAsk(const QUrl& url, bool mainFrame, bool network) {
    const QString scheme = url.scheme().toLower();
    if (isOneOf(scheme, {"file", "data", "blob", "about"}))
        return true;
    return isOneOf(scheme, {"http", "https"}) && network && !mainFrame && hexcore::webUrlProblem(url).isEmpty()
           && !hexcore::isHomeAddress(url);
}

bool WebGuard::browserMayAsk(const QUrl& url, const QUrl& initiator, bool mainFrame, const QSet<QString>& trusted) {
    const QString scheme = url.scheme().toLower();
    // Lo que la página lleva dentro, y las piezas del visor de PDF de Chromium.
    if (isOneOf(scheme, {"data", "blob", "about", "chrome-extension", "chrome"}))
        return true;
    if (!isOneOf(scheme, {"http", "https", "ws", "wss"}))
        return false;
    if (!hexcore::isHomeAddress(url))
        return true;
    // De casa, solo lo que escribió la persona, y pedido por ella o desde allí:
    // una página de fuera no puede aprovechar que ese sitio ya valga.
    const bool fromPerson = initiator.isEmpty() && mainFrame;
    const bool fromHome = hexcore::isWebPage(initiator) && hexcore::isHomeAddress(initiator);
    return trusted.contains(site(url)) && (fromPerson || fromHome);
}

QString WebGuard::site(const QUrl& url) {
    const bool secure = isOneOf(url.scheme().toLower(), {"https", "wss"});
    return url.host().toLower() + QLatin1Char(':') + QString::number(url.port(secure ? 443 : 80));
}

QObject* WebGuard::fileProfile(QObject* owner, bool network) {
    auto* profile = newProfile<FileFilter>(owner);
    setNetwork(profile, network);
    return profile;
}

void WebGuard::setNetwork(QObject* profile, bool network) {
    if (auto* filter = filterOf<FileFilter>(profile))
        filter->network = network;
}

QObject* WebGuard::browserProfile(QObject* view) {
    // Cuelga del motor de QML: se va después que la última página.
    QObject* engine = qmlEngine(view);
    if (!engine)
        return nullptr;
    if (auto* made = engine->findChild<QQuickWebEngineProfile*>(kBrowser, Qt::FindDirectChildrenOnly))
        return made;
    auto* profile = newProfile<BrowserFilter>(engine);
    profile->setObjectName(kBrowser);
    profile->setHttpAcceptLanguage(QLocale().bcp47Name());
    return profile;
}

void WebGuard::trust(QObject* profile, const QUrl& url) {
    if (!hexcore::isWebPage(url) || !hexcore::isHomeAddress(url))
        return;
    if (auto* filter = filterOf<BrowserFilter>(profile))
        filter->trusted.insert(site(url));
}

}
