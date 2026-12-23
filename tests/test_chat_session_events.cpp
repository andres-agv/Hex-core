// Lo que la sesión cuenta de la conversación (ChatEvent): en qué orden, y que
// con eso solo basta para tener la misma lista de mensajes que la ventana.
#include "chat_session_fixture.hpp"

using hexcore::ChatEvent;
using Type = hexcore::ChatEvent::Type;

namespace {

// Apunta lo que cuenta la sesión y lo va poniendo en una lista aparte, como
// haría otra pantalla que solo oyera los eventos.
struct Listener {
    QList<ChatEvent> events;
    MessageModel mirror;
    explicit Listener(ChatSession& chat) {
        QObject::connect(&chat, &ChatSession::chatEvent, &mirror, [this](const ChatEvent& event) {
            events.append(event);
            mirror.apply(event);
        });
    }
    QList<Type> types() const {
        QList<Type> out;
        for (const ChatEvent& event : events)
            out.append(event.type);
        return out;
    }
    int count(Type type) const { return int(types().count(type)); }
    const ChatEvent* last(Type type) const {
        for (auto it = events.crbegin(); it != events.crend(); ++it)
            if (it->type == type)
                return &*it;
        return nullptr;
    }
};

// Las dos listas dicen lo mismo, fila a fila y dato a dato.
QString difference(const MessageModel& a, const MessageModel& b) {
    if (a.rowCount() != b.rowCount())
        return QStringLiteral("filas: %1 y %2").arg(a.rowCount()).arg(b.rowCount());
    const QHash<int, QByteArray> roles = a.roleNames();
    for (int row = 0; row < a.rowCount(); ++row)
        for (auto it = roles.cbegin(); it != roles.cend(); ++it)
            if (a.data(a.index(row), it.key()) != b.data(b.index(row), it.key()))
                return QStringLiteral("fila %1, %2").arg(row).arg(QString::fromLatin1(it.value()));
    return {};
}

}

class ChatSessionEventsTest : public QObject {
    Q_OBJECT
private slots:
    // Acaba solo pensando, sin contestar: el aviso no se queda puesto.
    void elAvisoNoSeQuedaPuesto() {
        ChatSession chat;
        QVERIFY(startReady(chat, withTools(QStringLiteral("[{\"name\":\"create_document\",\"arguments\":{\"name\":\"a\",\"format\":\"md\",\"content\":\"b\"}}]"))
                                     + QStringList{"--think", "--drip", "60", "--reply", "solo cavilo"}));
        chat.setThinkingLevel(1);
        chat.send(QStringLiteral("hazlo"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 20000);
        QCOMPARE(textAt(chat, 1, MessageModel::ActivityRole), QString());
    }

    // Cada aviso dice lo que pasa: lo que lee (con cuánto lleva), lo que piensa y
    // en qué fichero trabaja. Nunca «escribiendo la respuesta» sin escribirla.
    void losAvisosDicenLoQueHace() {
        QTemporaryDir dir;
        const QString path = file(dir, QStringLiteral("snake.py"), "x = 1\n");
        ChatSession chat;
        QCOMPARE(chat.desk()->add(path), QString());
        QVERIFY(startReady(chat, withTools(QStringLiteral(
            "[{\"name\":\"desk_read\",\"arguments\":{\"file\":\"snake.py\"}},"
            "{\"name\":\"desk_edit\",\"arguments\":{\"file\":\"snake.py\",\"old_text\":\"x = 1\",\"new_text\":\"x = 2  # %1\"}}]")
                .arg(QString(200, QLatin1Char('z'))))
            + QStringList{"--prefill", "4000", "--think", "--drip", "120", "--reply", "cavilo</think>Listo."}));
        Listener listener(chat);
        chat.setThinkingLevel(1);
        chat.send(QStringLiteral("cámbialo"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        QStringList said;
        for (const ChatEvent& event : listener.events)
            if (event.type == Type::Activity)
                said.append(event.text);
        const QString all = said.join(QStringLiteral(" | "));
        QVERIFY2(said.first() == QStringLiteral("Reading the conversation… 50 %"), qPrintable(all));
        QVERIFY2(said.contains(QStringLiteral("Reading snake.py…")), qPrintable(all));
        QVERIFY2(said.contains(QStringLiteral("Reading snake.py… 50 %")), qPrintable(all));
        QVERIFY2(said.contains(QStringLiteral("Changing snake.py…")), qPrintable(all));
        QVERIFY2(said.contains(QStringLiteral("Checking how snake.py is now… 50 %")), qPrintable(all));
        QVERIFY2(said.contains(QStringLiteral("Thinking about the next step…")), qPrintable(all));
        QVERIFY2(said.contains(QStringLiteral("Writing the change in snake.py…")), qPrintable(all));
        QVERIFY2(!all.contains(QStringLiteral("Planning the steps")), qPrintable(all));
        QVERIFY2(!all.contains(QStringLiteral("next step… 50")), qPrintable(all));
        QVERIFY2(!all.contains(QStringLiteral("Writing the answer")), qPrintable(all));
        QVERIFY2(said.last().isEmpty(), qPrintable(all));
    }

    // Un turno sin más: empieza, llega el texto y acaba. Nada se repite.
    void unTurnoSeCuentaDePrincipioAFin() {
        ChatSession chat;
        Listener listener(chat);
        QVERIFY(startReady(chat));
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        const QList<Type> types = listener.types();
        QVERIFY(types.size() >= 3);
        QCOMPARE(types.first(), Type::TurnStarted);
        QCOMPARE(listener.events.first().text, QStringLiteral("hola"));
        QCOMPARE(types.last(), Type::TurnFinished);
        QCOMPARE(listener.count(Type::TurnStarted), 1);
        QCOMPARE(listener.count(Type::TurnFinished), 1);
        QVERIFY(listener.events.last().note.isEmpty());
        // El texto llega entero cada vez, y el último es la respuesta.
        QVERIFY(listener.count(Type::Text) >= 1);
        QCOMPARE(listener.last(Type::Text)->text, textAt(chat, 1));
        // Dos seguidos nunca dicen lo mismo.
        QString before;
        for (const ChatEvent& event : listener.events) {
            if (event.type != Type::Text)
                continue;
            QVERIFY(event.text != before);
            before = event.text;
        }
        QCOMPARE(difference(*chat.messages(), listener.mirror), QString());
    }

    // Con herramientas: cada llamada se anuncia y se cierra, y llegan las
    // fuentes y el resumen de lo usado.
    void lasHerramientasSeCuentan() {
        CannedWeb web;
        web.results = {{"Precios", "https://example.org/precios", "resumen uno"}};
        web.pages["https://example.org/precios"] = {{"https://example.org/precios", "Precios del cafe",
                                                     "El kilo esta a 9 euros.", false}, {}};
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        chat.setWeb(&web);
        Listener listener(chat);
        QVERIFY(startReady(chat, withTools(kSearchAndRead)));
        chat.send(QStringLiteral("cuanto cuesta el cafe"), {}, {}, true);
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);

        QStringList started, finished;
        for (const ChatEvent& event : listener.events) {
            if (event.type == Type::ToolStarted)
                started << event.name;
            if (event.type == Type::ToolFinished) {
                finished << event.name;
                QVERIFY(!event.failed);
                QVERIFY(event.ms > 0);
            }
        }
        QCOMPARE(started, (QStringList{"web_search", "web_read"}));
        QCOMPARE(finished, started);
        const ChatEvent* search = nullptr;
        for (const ChatEvent& event : listener.events)
            if (event.type == Type::ToolStarted && !search)
                search = &event;
        QCOMPARE(search->arguments.value("query").toString(), QStringLiteral("precio cafe"));
        // Cada llamada se cierra antes de que empiece la siguiente.
        const QList<Type> types = listener.types();
        QVERIFY(types.indexOf(Type::ToolFinished) < types.lastIndexOf(Type::ToolStarted));
        QVERIFY(types.indexOf(Type::ToolStarted) < types.indexOf(Type::ToolFinished));

        QCOMPARE(listener.last(Type::Sources)->items.size(), 1);
        QCOMPARE(listener.last(Type::ToolsUsed)->items.size(), 2);
        // Mientras trabajaba se dijo qué hacía, y al final ya nada.
        QVERIFY(listener.count(Type::Activity) >= 2);
        QVERIFY(listener.last(Type::Activity)->text.isEmpty());
        // El mensaje de la persona quedó guardado, y se dijo con qué id.
        QVERIFY(listener.last(Type::UserStored)->id > 0);
        QCOMPARE(types.last(), Type::TurnFinished);
        QCOMPARE(difference(*chat.messages(), listener.mirror), QString());
    }

    // Parar un turno lo cierra con su porqué.
    void unTurnoParadoAcabaConSuNota() {
        ChatSession chat;
        Listener listener(chat);
        QVERIFY(startReady(chat));
        chat.send(QStringLiteral("lento"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Generating, 5000);
        chat.stop();
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(listener.types().last(), Type::TurnFinished);
        QCOMPARE(listener.events.last().note, QStringLiteral("cancelled"));
        QCOMPARE(difference(*chat.messages(), listener.mirror), QString());
    }

    // Abrir una conversación guardada también se cuenta: se vacía y vuelven sus
    // mensajes, con lo que llevaba cada respuesta.
    void abrirUnaConversacionSeCuenta() {
        CannedWeb web;
        web.results = {{"Precios", "https://example.org/precios", "resumen uno"}};
        web.pages["https://example.org/precios"] = {{"https://example.org/precios", "Precios del cafe",
                                                     "El kilo esta a 9 euros.", false}, {}};
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        chat.setWeb(&web);
        QVERIFY(startReady(chat, withTools(kSearchAndRead)));
        chat.send(QStringLiteral("cuanto cuesta el cafe"), {}, {}, true);
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        const qint64 saved = chat.currentConversation();
        QVERIFY(saved > 0);
        chat.newConversation();

        Listener listener(chat);
        chat.openConversation(saved);
        const QList<Type> types = listener.types();
        QCOMPARE(types.first(), Type::Cleared);
        QCOMPARE(listener.count(Type::MessageRestored), 2);
        QCOMPARE(listener.count(Type::TurnStarted), 0);
        QCOMPARE(listener.last(Type::Sources)->items.size(), 1);
        QCOMPARE(chat.messages()->rowCount(), 2);
        QCOMPARE(difference(*chat.messages(), listener.mirror), QString());
    }
};

QTEST_MAIN(ChatSessionEventsTest)
#include "test_chat_session_events.moc"
