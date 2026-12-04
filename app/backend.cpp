#include "backend.hpp"

#include <QCoreApplication>
#include <QQuickStyle>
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

void loadMainWindow(QQmlApplicationEngine& engine, hexcore::ChatSession& chat, bool configured,
                    const QString& storageError) {
    // Un estilo fijo, el mismo en Windows y en Linux, que sigue entero el tema
    // claro u oscuro del sistema. El que Qt elige por defecto en Windows mezclaba
    // fondo oscuro con texto negro. Solo se puede elegir antes de cargar QML.
    static bool styled = false;
    if (!styled) {
        QQuickStyle::setStyle(QStringLiteral("Fusion"));
        styled = true;
    }
    qmlRegisterUncreatableType<hexcore::ChatSession>("HexCore.Backend", 1, 0, "ChatSession",
                                                     QStringLiteral("la crea la aplicación"));
    engine.setInitialProperties({{QStringLiteral("chat"), QVariant::fromValue(&chat)},
                                 {QStringLiteral("configured"), configured},
                                 {QStringLiteral("storageError"), storageError}});
    engine.loadFromModule("HexCore", "Main");
}

}
