#include "backend.hpp"

#include <QCoreApplication>
#include <QTranslator>
#include <QtQml>

namespace hexui {

bool installTranslation(const QLocale& locale) {
    static QTranslator* current = nullptr;
    if (current) {
        QCoreApplication::removeTranslator(current);
        delete current;
        current = nullptr;
    }
    auto* translator = new QTranslator(QCoreApplication::instance());
    if (!translator->load(locale, QStringLiteral("hexcore"), QStringLiteral("_"), QStringLiteral(":/i18n"))) {
        delete translator;
        return false;
    }
    QCoreApplication::installTranslator(translator);
    current = translator;
    return true;
}

void loadMainWindow(QQmlApplicationEngine& engine, hexcore::ChatSession& chat, bool configured) {
    qmlRegisterUncreatableType<hexcore::ChatSession>("HexCore.Backend", 1, 0, "ChatSession",
                                                     QStringLiteral("la crea la aplicación"));
    engine.setInitialProperties({{QStringLiteral("chat"), QVariant::fromValue(&chat)},
                                 {QStringLiteral("configured"), configured}});
    engine.loadFromModule("HexCore", "Main");
}

}
