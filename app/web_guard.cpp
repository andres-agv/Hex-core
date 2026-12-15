#include "web_guard.hpp"

#include <QHostAddress>
#include <QQuickWebEngineProfile>
#include <QWebEngineUrlRequestInfo>
#include <QWebEngineUrlRequestInterceptor>

#include "hexcore/web_text.hpp"

namespace hexui {

namespace {

class Filter : public QWebEngineUrlRequestInterceptor {
public:
    using QWebEngineUrlRequestInterceptor::QWebEngineUrlRequestInterceptor;
    bool network = false;
    void interceptRequest(QWebEngineUrlRequestInfo& info) override {
        const bool mainFrame = info.resourceType() == QWebEngineUrlRequestInfo::ResourceTypeMainFrame;
        if (!WebGuard::allows(info.requestUrl(), mainFrame, network))
            info.block(true);
    }
};

}

bool WebGuard::allows(const QUrl& url, bool mainFrame, bool network) {
    const QString scheme = url.scheme().toLower();
    if (scheme == QLatin1String("file") || scheme == QLatin1String("data") || scheme == QLatin1String("blob")
        || scheme == QLatin1String("about"))
        return true;
    if (scheme != QLatin1String("http") && scheme != QLatin1String("https"))
        return false;
    // La página del panel es un fichero: a Internet solo va a por piezas.
    if (!network || mainFrame || !hexcore::webUrlProblem(url).isEmpty())
        return false;
    // Nunca a este equipo ni a la red de casa. Por el nombre o el número que
    // trae la dirección: a qué número lleva un nombre de fuera no se mira aquí.
    const QString host = url.host().toLower();
    if (host == QLatin1String("localhost") || host.endsWith(QLatin1String(".localhost"))
        || host.endsWith(QLatin1String(".local")) || host.endsWith(QLatin1String(".lan"))
        || host.endsWith(QLatin1String(".home.arpa")) || !host.contains(QLatin1Char('.')) && !host.contains(QLatin1Char(':')))
        return false;
    QHostAddress address;
    if (address.setAddress(host) && !hexcore::isPublicAddress(address))
        return false;
    return true;
}

void WebGuard::protect(QObject* profile, bool network) {
    auto* target = qobject_cast<QQuickWebEngineProfile*>(profile);
    if (!target)
        return;
    Filter* filter = nullptr;
    for (QObject* child : target->children())
        if (auto* mine = dynamic_cast<Filter*>(child))
            filter = mine;
    if (!filter) {
        filter = new Filter(target);
        target->setUrlRequestInterceptor(filter);
    }
    filter->network = network;
}

}
