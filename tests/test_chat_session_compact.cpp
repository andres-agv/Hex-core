// ChatSession sobre el runtime de mentira: compactar la conversación con una ficha
// que escribe el modelo (chat_session_card.cpp).
#include "../core/src/conversation_card.hpp"
#include "chat_session_fixture.hpp"

namespace {
// 4096 tokens de 3 letras. Cada turno ocupa unos 400: hacia el sexto se pide la ficha.
const QStringList kModel{"--bos", "<bos>", "--ctx", "4096", "--chars-per-token", "3"};
const QString kReply = QStringLiteral("respuesta larga ").repeated(20);

QString message(int i) {
    return QStringLiteral("mensaje %1 ").arg(i, 2, 10, QLatin1Char('0')) + QStringLiteral("con relleno ").repeated(70).trimmed();
}
bool compactedAt(ChatSession& chat, int row) {
    return chat.messages()->data(chat.messages()->index(row), MessageModel::CompactedRole).toBool();
}
QList<int> notices(ChatSession& chat) {
    QList<int> rows;
    for (int row = 0; row < chat.messages()->rowCount(); ++row)
        if (compactedAt(chat, row))
            rows.append(row);
    return rows;
}
int asked(const QString& log, const char* what) {
    QFile file(log);
    return file.open(QIODevice::ReadOnly) ? int(file.readAll().count(what)) : -1;
}
}

class TestChatSessionCompact : public QObject {
    Q_OBJECT

    // Habla hasta que el contexto pasa de donde se pide la ficha (2160 tokens con este tamaño).
    static void fill(ChatSession& chat, int* sent = nullptr) {
        int i = sent ? *sent : 0;
        do {
            chat.send(message(i++));
            QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
            QCOMPARE(textAt(chat, chat.messages()->rowCount() - 1), kReply);
        } while (chat.contextUsed() < 2160 && chat.compactions() == 0 && i < 40);
        if (sent)
            *sent = i;
    }

private slots:
    // La ficha se pide en español a quien escribe en español y, a los demás, con
    // la petición que deja el idioma a la conversación.
    void laFichaSePideEnSuIdioma_data() {
        QTest::addColumn<QString>("said");
        QTest::addColumn<bool>("spanish");
        QTest::newRow("es") << "Vamos a preparar la mudanza, el camión llega el lunes" << true;
        QTest::newRow("es corto") << "¿Cuánto falta?" << true;
        QTest::newRow("es con código") << "arregla los fallos de is_ready y mira qué pasa con the_list" << true;
        QTest::newRow("en") << "Let's plan the move, my budget is 4370 euros" << false;
        QTest::newRow("en con nombres") << "What is the best way to get from Los Angeles to El Paso?" << false;
        QTest::newRow("pt") << "Você pode me ajudar com uma mudança? Os móveis não cabem" << false;
        QTest::newRow("fr") << "Je veux préparer le déménagement et les cartons" << false;
        QTest::newRow("nada") << "4370 / 12" << false;
    }
    void laFichaSePideEnSuIdioma() {
        QFETCH(QString, said);
        // Lo que conteste el modelo no cuenta.
        const QJsonArray history = {QJsonObject{{"role", "user"}, {"content", said}},
                                    QJsonObject{{"role", "assistant"}, {"content", "el los las and the of to is it"}}};
        QTEST(hexcore::detail::writesSpanish(history), "spanish");
        for (const bool update : {false, true})
            for (const bool shorter : {false, true}) {
                const QString es = hexcore::detail::cardRequest(true, update, shorter);
                const QString any = hexcore::detail::cardRequest(false, update, shorter);
                QCOMPARE(es.contains(QStringLiteral("Ya hay una ficha")), update);
                QCOMPARE(any.contains(QStringLiteral("There is already a card")), update);
                QCOMPARE(es.count(QStringLiteral("\n## ")), 6);
                QCOMPARE(any.count(QStringLiteral("\n## ")), 6);
                QVERIFY(!es.contains(QLatin1Char('\r')) && !any.contains(QLatin1Char('\r')));
            }
    }

    void alAcabarLaRespuestaPideLaFichaYSueltaLoAntiguo() {
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        QTemporaryDir dir;
        const QString log = dir.filePath("peticiones.txt");
        qint64 id = 0;
        int rows = 0, trimmed = 0;
        {
            ChatSession chat;
            chat.setStore(&store);
            QVERIFY(startReady(chat, kModel + QStringList{"--reply", kReply, "--log", log}));
            fill(chat);
            QTRY_COMPARE_WITH_TIMEOUT(chat.compactions(), 1, 5000);
            QVERIFY(chat.summarized());
            QCOMPARE(asked(log, "ficha "), 1);
            trimmed = chat.trimmedMessages();
            QVERIFY(trimmed >= 2 && trimmed % 2 == 0);
            QVERIFY(chat.contextUsed() > 0 && chat.contextUsed() < 2048 + 512);
            // La ficha no es un mensaje: el aviso va tras el último que había.
            rows = chat.messages()->rowCount();
            QCOMPARE(notices(chat), QList<int>{rows - 1});

            id = chat.currentConversation();
        }
        const auto cards = store.cards(id);
        QCOMPARE(cards.size(), 1);
        QVERIFY(cards.first().text.startsWith(QStringLiteral("ficha 1")));
        // En el almacén siguen todos los mensajes, y al reabrir sigue con la ficha.
        QCOMPARE(store.messages(id).size(), rows);
        ChatSession chat;
        chat.setStore(&store);
        QVERIFY(startReady(chat, {"--bos", "<bos>", "--ctx", "60000"}));
        chat.openConversation(id);
        QCOMPARE(notices(chat), QList<int>{rows - 1});
        QCOMPARE(chat.trimmedMessages(), trimmed);
        QCOMPARE(chat.compactions(), 1);
        chat.send(QStringLiteral("sigue"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        const QString prompt = textAt(chat, rows + 1);
        QVERIFY(prompt.contains(QStringLiteral("ficha 1 de la conversación")));
        QVERIFY(!prompt.contains(QStringLiteral("mensaje 00")));
        QVERIFY(prompt.contains(message(rows / 2 - 1)));
        // Una conversación nueva no se la lleva.
        chat.newConversation();
        QVERIFY(!chat.summarized());
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 1), QStringLiteral("pre: <bos><user>hola\nñ"));
    }

    // En el recorte siguiente se pone al día la que ya hay.
    void laSiguienteFichaPartedeLaAnterior() {
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        QVERIFY(startReady(chat, kModel + QStringList{"--reply", kReply}));
        for (int i = 0; i < 40 && chat.compactions() < 2; ++i) {
            chat.send(message(i));
            QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
            QCOMPARE(textAt(chat, 2 * i + 1), kReply);
            QVERIFY(textAt(chat, 2 * i + 1, MessageModel::NoteRole).isEmpty());
            QTest::qWait(30);
        }
        QCOMPARE(chat.compactions(), 2);
        const auto cards = store.cards(chat.currentConversation());
        QCOMPARE(cards.size(), 2);
        QVERIFY(!cards.first().text.contains(QStringLiteral("(al día)")));
        QVERIFY(cards.last().text.startsWith(QStringLiteral("ficha 2 de la conversación (al día)")));
        QVERIFY(cards.last().upTo > cards.first().upTo);
        QCOMPARE(notices(chat).size(), 2);
    }

    // Una ficha cortada no vale: se pide otra vez.
    void unaFichaCortadaSeRepite() {
        QTemporaryDir dir;
        const QString log = dir.filePath("peticiones.txt");
        ChatSession chat;
        QVERIFY(startReady(chat, kModel + QStringList{"--reply", kReply, "--card-cut", "1", "--log", log}));
        fill(chat);
        QTRY_COMPARE_WITH_TIMEOUT(chat.compactions(), 1, 5000);
        QCOMPARE(asked(log, "ficha "), 2);
        // Lo que se le manda desde entonces: la ficha en el sistema y los últimos turnos.
        const int rows = chat.messages()->rowCount();
        chat.send(QStringLiteral("enseña el prompt"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        const QString prompt = textAt(chat, rows + 1);
        QVERIFY(prompt.contains(QStringLiteral("ficha 2 de la conversación")));
        QVERIFY(prompt.indexOf(QStringLiteral("ficha 2")) < prompt.indexOf(QStringLiteral("<user>")));
        QVERIFY(!prompt.contains(QStringLiteral("mensaje 00")));
        QVERIFY(prompt.contains(message(rows / 2 - 1)));
        QVERIFY(!prompt.contains(QStringLiteral("va a quitar los mensajes")));
    }

    // Sin ficha válida no se suelta nada, y si un mensaje ya no cabe se dice por qué.
    void sinFichaValidaNoSeSueltaNada_data() {
        QTest::addColumn<QStringList>("options");
        QTest::newRow("cortada") << QStringList{"--card-cut", "99"};
        QTest::newRow("no es una ficha") << QStringList{"--card", "Vale."};
    }
    void sinFichaValidaNoSeSueltaNada() {
        QFETCH(QStringList, options);
        QTemporaryDir dir;
        const QString log = dir.filePath("peticiones.txt");
        ChatSession chat;
        QVERIFY(startReady(chat, kModel + QStringList{"--reply", kReply, "--log", log} + options));
        fill(chat);
        QTRY_COMPARE_WITH_TIMEOUT(asked(log, "ficha "), 2, 5000);
        const int rows = chat.messages()->rowCount();
        chat.send(message(90).repeated(8));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY(!textAt(chat, rows + 1, MessageModel::NoteRole).isEmpty());
        QCOMPARE(chat.compactions(), 0);
        QCOMPARE(chat.trimmedMessages(), 0);
        QVERIFY(notices(chat).isEmpty());
        // Y uno que cabe se contesta, con toda la conversación.
        chat.send(QStringLiteral("corto"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, rows + 3), kReply);
        QCOMPARE(chat.trimmedMessages(), 0);
    }

    // Un mensaje que cabe no espera: la ficha se deja para después.
    void siLaPersonaEscribeYCabeLaFichaSeDeja() {
        ChatSession chat;
        QVERIFY(startReady(chat, kModel + QStringList{"--reply", kReply, "--card-slow"}));
        fill(chat);
        const int rows = chat.messages()->rowCount();
        chat.send(QStringLiteral("corto"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, rows + 1), kReply);
        QCOMPARE(chat.trimmedMessages(), 0);
    }

    // Uno que no cabe espera a que se compacte, y luego se contesta.
    void unMensajeQueNoCabeEsperaALaFicha() {
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        QVERIFY(startReady(chat, kModel + QStringList{"--reply", kReply}));
        for (int i = 0; i < 5; ++i) {
            chat.send(message(i));
            QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        }
        QCOMPARE(chat.compactions(), 0);
        QStringList activity;
        connect(chat.messages(), &QAbstractItemModel::dataChanged, &chat, [&] {
            activity.append(textAt(chat, chat.messages()->rowCount() - 1, MessageModel::ActivityRole));
        });
        chat.send(message(5).repeated(8));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 11), kReply);
        QVERIFY(textAt(chat, 11, MessageModel::NoteRole).isEmpty());
        QCOMPARE(chat.compactions(), 1);
        QVERIFY2(activity.contains(QStringLiteral("Summarizing the conversation to make room…")), qPrintable(activity.join('|')));
        // El aviso, antes de ese mensaje; y al reabrir, en el mismo sitio.
        QCOMPARE(notices(chat), QList<int>{9});
        const qint64 id = chat.currentConversation();
        chat.newConversation();
        chat.openConversation(id);
        QCOMPARE(notices(chat), QList<int>{9});
    }

    // Una larga reabierta con mucho menos contexto no cabe ni para resumirla: se
    // resume por partes, y se contesta con lo último delante.
    void unaQueNoCabeSeResumePorPartes() {
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        qint64 id = 0;
        {
            ChatSession chat;
            chat.setStore(&store);
            QVERIFY(startReady(chat, {"--bos", "<bos>", "--ctx", "60000", "--chars-per-token", "3", "--reply", kReply}));
            for (int i = 0; i < 30; ++i) {
                chat.send(message(i));
                QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
            }
            QCOMPARE(chat.compactions(), 0);
            id = chat.currentConversation();
        }
        QTemporaryDir dir;
        const QString log = dir.filePath("peticiones.txt");
        ChatSession chat;
        chat.setStore(&store);
        QVERIFY(startReady(chat, kModel + QStringList{"--log", log, "--reply", kReply}));
        chat.openConversation(id);
        chat.send(QStringLiteral("sigue"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 61), kReply);
        QVERIFY(chat.compactions() >= 2 && chat.compactions() < 8);
        QCOMPARE(asked(log, "turno "), 1);
        QCOMPARE(asked(log, "ficha "), chat.compactions());
        // Quedan turnos enteros, no solo la ficha.
        QVERIFY(chat.trimmedMessages() > 40 && chat.trimmedMessages() <= 58);
        QCOMPARE(notices(chat), QList<int>{59});
    }

    // Parar mientras compacta: no se ha soltado nada y se puede seguir.
    void pararMientrasCompacta() {
        ChatSession chat;
        QVERIFY(startReady(chat, kModel + QStringList{"--reply", kReply, "--card-slow"}));
        for (int i = 0; i < 5; ++i) {
            chat.send(message(i));
            QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        }
        chat.send(message(5).repeated(8));
        QTest::qWait(100);
        QCOMPARE(chat.state(), ChatSession::State::Generating);
        chat.stop();
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 11, MessageModel::NoteRole), QStringLiteral("cancelled"));
        QCOMPARE(chat.trimmedMessages(), 0);
        chat.send(QStringLiteral("corto"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 13), kReply);
    }

    // Pensando: la ficha se pide con el razonamiento cerrado, y lo que piense no va en ella.
    void laFichaDeUnModeloQuePiensa() {
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        for (const char* kind : {"--think", "--think-inline"}) {
            ChatSession chat;
            chat.setStore(&store);
            QVERIFY(startReady(chat, kModel + QStringList{kind, "--card",
                "<think>a ver</think>\n\nLa persona se llama Ana y quiere arreglar el tejado antes del invierno."}));
            chat.setThinkingLevel(1);
            for (int i = 0; i < 12 && chat.compactions() == 0; ++i) {
                chat.send(QStringLiteral("mensaje %1 ").arg(i) + QStringLiteral("relleno ").repeated(40));
                QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
                QTest::qWait(30);
            }
            QVERIFY(chat.compactions() >= 1);
            QCOMPARE(store.cards(chat.currentConversation()).first().text,
                     QStringLiteral("La persona se llama Ana y quiere arreglar el tejado antes del invierno."));
        }
    }
};

QTEST_MAIN(TestChatSessionCompact)
#include "test_chat_session_compact.moc"
