#include "links.hpp"

#include <QGuiApplication>

#include "hexcore/web_address.hpp"

namespace hexui {

bool Links::isPublicPage(const QUrl& url) {
    return hexcore::isWebPage(url) && !hexcore::isHomeAddress(url);
}

bool Links::wantsOutside() {
    return QGuiApplication::keyboardModifiers().testFlag(Qt::ControlModifier);
}

QUrl Links::typed(const QString& text) {
    return hexcore::addressFromText(text);
}

}
