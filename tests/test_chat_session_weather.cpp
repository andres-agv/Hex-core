// El tiempo: la herramienta `weather` y la tarjeta que deja con la respuesta.
#include "chat_session_fixture.hpp"
#include "weather_web.hpp"

#include "hexcore/weather_tool.hpp"

using hexcore::WeatherTool;

class ChatSessionWeatherTest : public QObject {
    Q_OBJECT

    static QVariantList cardsAt(ChatSession& chat, int row) {
        return chat.messages()->data(chat.messages()->index(row), MessageModel::CardsRole).toList();
    }
    static QStringList asks(const QString& place, const QString& day = {}) {
        QJsonObject arguments{{"place", place}};
        if (!day.isEmpty())
            arguments.insert("day", day);
        return withTools(QString::fromUtf8(
            QJsonDocument(QJsonArray{QJsonObject{{"name", "weather"}, {"arguments", arguments}}}).toJson(QJsonDocument::Compact)));
    }

private slots:
    void initTestCase() { QLocale::setDefault(QLocale(QStringLiteral("es_ES"))); }

    // Los códigos del servicio, en las ocho clases que se dibujan.
    void elCieloDeCadaCodigo() {
        QCOMPARE(WeatherTool::sky(0), QStringLiteral("clear"));
        QCOMPARE(WeatherTool::sky(1), QStringLiteral("clear"));
        QCOMPARE(WeatherTool::sky(2), QStringLiteral("partly"));
        QCOMPARE(WeatherTool::sky(3), QStringLiteral("cloudy"));
        QCOMPARE(WeatherTool::sky(48), QStringLiteral("fog"));
        QCOMPARE(WeatherTool::sky(55), QStringLiteral("drizzle"));
        QCOMPARE(WeatherTool::sky(65), QStringLiteral("rain"));
        QCOMPARE(WeatherTool::sky(81), QStringLiteral("rain"));
        QCOMPARE(WeatherTool::sky(75), QStringLiteral("snow"));
        QCOMPARE(WeatherTool::sky(86), QStringLiteral("snow"));
        QCOMPARE(WeatherTool::sky(96), QStringLiteral("storm"));
    }

    // Mañana en un sitio con tocayos: se elige el del país dicho (en inglés,
    // aunque el servicio conteste «España»), el modelo
    // recibe el pronóstico en texto y la persona, la tarjeta; y queda guardada.
    void elTiempoDeMananaDejaUnaTarjeta() {
        WeatherWeb web;
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        chat.setWeb(&web);
        QVERIFY(startReady(chat, asks(QStringLiteral("Toledo, Spain"), QStringLiteral("tomorrow"))));
        chat.send(QStringLiteral("que tiempo hara manana en Toledo"), {}, {}, true);
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);

        // Dos preguntas al servicio: dónde está y, con eso, su pronóstico.
        QCOMPARE(web.readUrls.size(), 2);
        QVERIFY2(web.readUrls[0].startsWith(QStringLiteral("https://geocoding-api.open-meteo.com/v1/search?name=Toledo&count=10&language=es")),
                 qPrintable(web.readUrls[0]));
        QVERIFY2(web.readUrls[1].startsWith(QStringLiteral("https://api.open-meteo.com/v1/forecast?latitude=39.8581&longitude=-4.0226")),
                 qPrintable(web.readUrls[1]));
        QVERIFY(web.asked.isEmpty());

        const QString prompt = textAt(chat, 1);
        QVERIFY2(prompt.startsWith(QStringLiteral("pre: <bos>(tools)update_plan;web_search;web_read;web_download;web_open;weather;create_document;create_zip;to_desk;desk_read;desk_edit;desk_write;desk_create;</tools><system>")),
                 qPrintable(prompt.left(200)));
        QVERIFY2(prompt.contains(QStringLiteral("Weather in Toledo (Castilla-La Mancha, España), from Open-Meteo.")), qPrintable(prompt));
        QVERIFY(prompt.contains(WeatherWeb::day(1) + QStringLiteral(" (") +
                                QLocale::c().toString(QDate::currentDate().addDays(1), QStringLiteral("dddd")) +
                                QStringLiteral("): rain, high 13°C, low 5°C, chance of rain 10%, wind up to 9 km/h")));
        // Lo de ahora mismo no se le da de otro día.
        QVERIFY(!prompt.contains(QStringLiteral("Right now")));

        const QVariantList cards = cardsAt(chat, 1);
        QCOMPARE(cards.size(), 1);
        const QVariantMap card = cards.first().toMap();
        QCOMPARE(card.value("kind").toString(), QStringLiteral("weather"));
        QCOMPARE(card.value("place").toString(), QStringLiteral("Toledo"));
        QCOMPARE(card.value("region").toString(), QStringLiteral("Castilla-La Mancha, España"));
        QCOMPARE(card.value("date").toString(), WeatherWeb::day(1));
        QCOMPARE(card.value("sky").toString(), QStringLiteral("rain"));
        QCOMPARE(card.value("max").toInt(), 13);
        QCOMPARE(card.value("min").toInt(), 5);
        QCOMPARE(card.value("rain").toInt(), 10);
        QCOMPARE(card.value("wind").toInt(), 9);
        QVERIFY(!card.contains("temp"));
        QCOMPARE(card.value("source").toString(), QStringLiteral("Open-Meteo"));
        QVERIFY(card.value("asked").toString().startsWith(WeatherWeb::day(0) + QLatin1Char('T')));
        const QVariantList next = card.value("days").toList();
        QCOMPARE(next.size(), 3);
        QCOMPARE(next[0].toMap().value("date").toString(), WeatherWeb::day(2));
        QCOMPARE(next[0].toMap().value("sky").toString(), QStringLiteral("clear"));
        QCOMPARE(next[1].toMap().value("sky").toString(), QStringLiteral("storm"));
        // No es una página leída ni un archivo: ni fuentes ni fichas.
        QVERIFY(chat.messages()->index(1).data(MessageModel::SourcesRole).toList().isEmpty());
        QVERIFY(chat.messages()->index(1).data(MessageModel::FilesRole).toList().isEmpty());
        const QVariantList used = chat.messages()->index(1).data(MessageModel::ToolsUsedRole).toList();
        QCOMPARE(used.size(), 1);
        QCOMPARE(used[0].toMap().value("name").toString(), QStringLiteral("weather"));

        // Al reabrir la conversación la tarjeta sigue ahí, igual.
        ChatSession other;
        other.setStore(&store);
        QVERIFY(startReady(other, {"--bos", "<bos>", "--tools"}));
        other.openConversation(chat.currentConversation());
        QCOMPARE(cardsAt(other, 1).size(), 1);
        QCOMPARE(cardsAt(other, 1).first().toMap(), card);
    }

    // Sin decir día es hoy, y entonces va también lo de ahora mismo. Sin región,
    // el primero de los que se llaman así.
    void hoyTraeLoDeAhora() {
        WeatherWeb web;
        ChatSession chat;
        chat.setWeb(&web);
        QVERIFY(startReady(chat, asks(QStringLiteral("Toledo"))));
        chat.send(QStringLiteral("que tiempo hace en Toledo"), {}, {}, true);
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY2(web.readUrls.value(0).contains(QStringLiteral("name=Toledo&count=1&")), qPrintable(web.readUrls.value(0)));
        QVERIFY(textAt(chat, 1).contains(QStringLiteral("Right now: 10°C, clear, wind 6 km/h.")));
        const QVariantMap card = cardsAt(chat, 1).value(0).toMap();
        QCOMPARE(card.value("region").toString(), QStringLiteral("Ohio, Estados Unidos"));
        QCOMPARE(card.value("date").toString(), WeatherWeb::day(0));
        QCOMPARE(card.value("temp").toInt(), 10);
        // El cielo de ahora (despejado, de noche), no el del día entero.
        QCOMPARE(card.value("sky").toString(), QStringLiteral("clear"));
        QCOMPARE(card.value("night").toBool(), true);
        QCOMPARE(card.value("max").toInt(), 12);
    }

    // Un sitio que no existe, un día fuera del pronóstico o el servicio caído:
    // el modelo recibe el porqué y no hay tarjeta.
    void loQueNoSePuedeSeLeDiceAlModelo() {
        const auto fails = [](WeatherWeb& web, const QStringList& script, const QString& why, int reads) {
            ChatSession chat;
            chat.setWeb(&web);
            QVERIFY(startReady(chat, script));
            chat.send(QStringLiteral("que tiempo hace"), {}, {}, true);
            QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
            QVERIFY2(textAt(chat, 1).contains(why), qPrintable(textAt(chat, 1)));
            QVERIFY(cardsAt(chat, 1).isEmpty());
            QCOMPARE(web.readUrls.size(), reads);
            const QVariantList used = chat.messages()->index(1).data(MessageModel::ToolsUsedRole).toList();
            QCOMPARE(used.value(0).toMap().value("failed").toInt(), 1);
        };
        WeatherWeb nowhere;
        nowhere.places = {};
        fails(nowhere, asks(QStringLiteral("Zzqx")), QStringLiteral("Error: no place called \"Zzqx\" was found."), 1);
        WeatherWeb far;
        fails(far, asks(QStringLiteral("Toledo"), WeatherWeb::day(30)),
              QStringLiteral("Error: the forecast only covers from %1 (today there) to %2.").arg(WeatherWeb::day(0), WeatherWeb::day(9)), 2);
        WeatherWeb down;
        down.weatherError = QStringLiteral("sin red");
        fails(down, asks(QStringLiteral("Toledo")), QStringLiteral("Error: the weather service could not be reached (sin red)."), 1);
        WeatherWeb unnamed;
        fails(unnamed, asks(QStringLiteral(" ")), QStringLiteral("Error: weather needs the name of a town or city"), 0);
    }

    // Sale a Internet: sin la web puesta para el mensaje, no se ofrece.
    void sinLaWebNoSeOfrece() {
        WeatherWeb web;
        ChatSession chat;
        chat.setWeb(&web);
        QVERIFY(startReady(chat, asks(QStringLiteral("Toledo"))));
        chat.send(QStringLiteral("que tiempo hace en Toledo"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY2(textAt(chat, 1).startsWith(QStringLiteral("pre: <bos>(tools)update_plan;create_document;create_zip;to_desk;desk_read;desk_edit;desk_write;desk_create;</tools><system>")),
                 qPrintable(textAt(chat, 1).left(200)));
        QVERIFY(web.readUrls.isEmpty());
        QVERIFY(cardsAt(chat, 1).isEmpty());
    }
};

QTEST_MAIN(ChatSessionWeatherTest)
#include "test_chat_session_weather.moc"
