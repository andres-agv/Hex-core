// La ventana principal de verdad, manejada desde fuera sobre el runtime de mentira.
// Con HEXCORE_SCREENSHOT=<carpeta> deja una captura de cada idioma.
#include <QColor>
#include <QDir>
#include <QImage>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

#include "backend.hpp"
#include "hexcore/chat_session.hpp"
#include "hexcore/conversation_store.hpp"

using hexcore::ChatSession;

class MainWindowTest : public QObject {
    Q_OBJECT

    static QString textOf(QObject* root, const char* name) {
        QObject* item = root->findChild<QObject*>(QLatin1String(name));
        return item ? item->property("text").toString() : QStringLiteral("<no existe>");
    }

    // Recorre lo que se pinta (el árbol visual): los elementos de una lista no
    // cuelgan de ella como objetos, solo como hijos visuales.
    static bool paints(QQuickItem* item, const QString& text) {
        if (item->property("text").toString() == text)
            return true;
        for (QQuickItem* child : item->childItems())
            if (paints(child, text))
                return true;
        return false;
    }

    // Un elemento pintado con ese nombre y, si se pide, ese título.
    static QQuickItem* painted(QQuickItem* item, const QString& name, const QString& title = {}) {
        if (item->objectName() == name && (title.isNull() || item->property("title").toString() == title))
            return item;
        for (QQuickItem* child : item->childItems())
            if (QQuickItem* found = painted(child, name, title))
                return found;
        return nullptr;
    }

    void converse(const QString& language, const QString& ready, const QString& send, const QString& you) {
        QCOMPARE(hexui::installTranslation(QLocale(language)), language != QLatin1String("en"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, true);
        QCOMPARE(engine.rootObjects().size(), 1);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);

        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"));
        QTRY_COMPARE_WITH_TIMEOUT(textOf(window, "status"), ready, 5000);
        QCOMPARE(textOf(window, "send"), send);
        QVERIFY(textOf(window, "modelInfo").startsWith(QStringLiteral("fake")));

        QObject* input = window->findChild<QObject*>("input");
        QObject* sendButton = window->findChild<QObject*>("send");
        QObject* list = window->findChild<QObject*>("messages");
        QVERIFY(input && sendButton && list);
        // Sin texto no se puede enviar.
        QVERIFY(!sendButton->property("enabled").toBool());
        input->setProperty("text", QStringLiteral("¿qué tal?"));
        QVERIFY(sendButton->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(sendButton, "clicked"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(list->property("count").toInt(), 2);
        QCOMPARE(input->property("text").toString(), QString());
        QCOMPARE(chat.messages()->data(chat.messages()->index(1), hexcore::MessageModel::TextRole).toString(),
                 QStringLiteral("eco: ¿qué tal?"));

        // El texto de «Tú»/«You» sale de la traducción y está pintado en la lista.
        // La lista crea sus elementos al pintar, no en el momento de añadir la fila.
        QTRY_VERIFY_WITH_TIMEOUT(paints(window->contentItem(), you), 5000);

        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_" + language + ".png")));
        }

        // «Conversación nueva» vacía la lista.
        QObject* fresh = window->findChild<QObject*>("newConversation");
        QVERIFY(fresh && QMetaObject::invokeMethod(fresh, "clicked"));
        QCOMPARE(list->property("count").toInt(), 0);
    }

private slots:
    void enIngles() { converse("en", "Ready", "Send", "You"); }
    void enEspanol() { converse("es", "Listo", "Enviar", QStringLiteral("Tú")); }

    // La misma ventana contra el motor y un modelo de verdad. Necesita GPU.
    void conElMotorReal() {
        const QString runtime = qEnvironmentVariable("HEXCORE_RUNTIME");
        const QString model = qEnvironmentVariable("HEXCORE_MODEL");
        if (runtime.isEmpty() || model.isEmpty())
            QSKIP("HEXCORE_RUNTIME y HEXCORE_MODEL sin definir");
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, true);
        QCOMPARE(engine.rootObjects().size(), 1);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        chat.start(runtime, model);
        QCOMPARE(textOf(window, "status"), QStringLiteral("Cargando el modelo…"));
        QTRY_COMPARE_WITH_TIMEOUT(textOf(window, "status"), QStringLiteral("Listo"), 300000);

        window->findChild<QObject*>("input")->setProperty(
            "text", QStringLiteral("¿Cuál es la capital de Francia? Responde en una frase corta."));
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("send"), "clicked"));
        QCOMPARE(textOf(window, "status"), QStringLiteral("Respondiendo…"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 120000);
        const QString answer =
            chat.messages()->data(chat.messages()->index(1), hexcore::MessageModel::TextRole).toString();
        qInfo() << "respuesta" << answer << "contexto" << chat.contextUsed() << "tok/s" << chat.tokensPerSecond();
        QVERIFY(answer.contains(QStringLiteral("Par")));
        QVERIFY(chat.contextUsed() > 0);
        QTRY_VERIFY_WITH_TIMEOUT(paints(window->contentItem(), answer), 5000);

        // Segundo turno: solo se entiende con el primero delante, y el motor no
        // debe volver a procesar lo que ya tiene.
        qInfo() << "plantilla del modelo:" << chat.usesModelTemplate() << chat.templateNote();
        window->findChild<QObject*>("input")->setProperty("text", QStringLiteral("¿Y la de Italia?"));
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("send"), "clicked"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 120000);
        const QString second =
            chat.messages()->data(chat.messages()->index(3), hexcore::MessageModel::TextRole).toString();
        qInfo() << "segunda" << second << "reutilizados" << chat.lastPrefillReused()
                << "contexto" << chat.contextUsed();
        QVERIFY(second.contains(QStringLiteral("Roma")));
        if (chat.usesModelTemplate())
            QVERIFY(chat.lastPrefillReused() > 0);

        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_real.png")));
        }
    }

    // Guardar, reabrir y borrar desde la ventana, con un almacén en memoria.
    void conversacionesGuardadas() {
        hexui::installTranslation(QLocale("es"));
        hexcore::ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, true);
        QCOMPARE(engine.rootObjects().size(), 1);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);

        QObject* input = window->findChild<QObject*>("input");
        QObject* sendButton = window->findChild<QObject*>("send");
        QObject* messages = window->findChild<QObject*>("messages");
        QObject* saved = window->findChild<QObject*>("conversations");
        QVERIFY(input && sendButton && messages && saved);
        QVERIFY(paints(window->contentItem(), QStringLiteral("Conversaciones")));
        QVERIFY(paints(window->contentItem(), QStringLiteral("Todavía no hay conversaciones guardadas.")));

        const auto say = [&](const QString& text) {
            input->setProperty("text", text);
            QMetaObject::invokeMethod(sendButton, "clicked");
            return QTest::qWaitFor([&] { return chat.state() == ChatSession::State::Ready; }, 5000);
        };
        QVERIFY(say(QStringLiteral("la primera")));
        QCOMPARE(saved->property("count").toInt(), 1);
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("newConversation"), "clicked"));
        QVERIFY(say(QStringLiteral("la segunda")));
        QCOMPARE(saved->property("count").toInt(), 2);

        // Pulsar una conversación de la lista la pone en pantalla.
        QQuickItem* row = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT(row = painted(window->contentItem(), "conversationRow", QStringLiteral("la primera")), 5000);
        QVERIFY(!row->property("highlighted").toBool());
        QVERIFY(QMetaObject::invokeMethod(row, "clicked"));
        QCOMPARE(messages->property("count").toInt(), 2);
        QCOMPARE(chat.messages()->data(chat.messages()->index(1), hexcore::MessageModel::TextRole).toString(),
                 QStringLiteral("eco: la primera"));
        QTRY_VERIFY_WITH_TIMEOUT(row = painted(window->contentItem(), "conversationRow", QStringLiteral("la primera")), 5000);
        QVERIFY(row->property("highlighted").toBool());

        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_conversaciones.png")));
        }

        // Borrar pide confirmación; hasta confirmarla no se borra nada.
        QQuickItem* erase = painted(row, "deleteConversation");
        QVERIFY(erase);
        QObject* confirm = window->findChild<QObject*>("confirmDelete");
        QVERIFY(confirm);
        QVERIFY(QMetaObject::invokeMethod(erase, "clicked"));
        QTRY_VERIFY_WITH_TIMEOUT(confirm->property("opened").toBool(), 5000);
        QCOMPARE(store.conversations().size(), 2);
        QObject* yes = window->findChild<QObject*>("confirmDeleteButton");
        QVERIFY(yes);
        QCOMPARE(yes->property("text").toString(), QStringLiteral("Borrar"));
        QVERIFY(QMetaObject::invokeMethod(yes, "clicked"));
        QCOMPARE(store.conversations().size(), 1);
        QCOMPARE(store.conversations().first().title, QStringLiteral("la segunda"));
        QCOMPARE(saved->property("count").toInt(), 1);
        // Era la que estaba en pantalla: la ventana queda vacía.
        QCOMPARE(messages->property("count").toInt(), 0);
    }

    // Adjuntar imágenes, enviarlas y verlas en la conversación.
    void unMensajeConImagen() {
        hexui::installTranslation(QLocale("es"));
        QTemporaryDir dir;
        QImage picture(160, 100, QImage::Format_RGB888);
        picture.fill(QColor(200, 60, 40));
        const QString path = dir.filePath("foto de prueba.png");
        QVERIFY(picture.save(path));
        picture.fill(QColor(40, 60, 200));
        const QString other = dir.filePath("otra.png");
        QVERIFY(picture.save(other));
        const QStringList both{QUrl::fromLocalFile(path).toString(), QUrl::fromLocalFile(other).toString()};

        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, true);
        QCOMPARE(engine.rootObjects().size(), 1);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"), {"--bos", "<bos>"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);

        QObject* sendButton = window->findChild<QObject*>("send");
        QObject* attach = window->findChild<QObject*>("attach");
        QVERIFY(sendButton && attach);
        QCOMPARE(attach->property("text").toString(), QStringLiteral("Adjuntar imágenes"));
        QVERIFY(attach->property("visible").toBool());
        QVERIFY(!sendButton->property("enabled").toBool());

        // Elegir ficheros deja las imágenes listas, y con ellas solas ya se puede enviar.
        QVERIFY(QMetaObject::invokeMethod(window, "attach", Q_ARG(QVariant, both)));
        QCOMPARE(window->property("attachedImages").toStringList(), both);
        QVERIFY(paints(window->contentItem(), QStringLiteral("foto de prueba.png")));
        QVERIFY(paints(window->contentItem(), QStringLiteral("otra.png")));
        QVERIFY(sendButton->property("enabled").toBool());
        // Elegir otra vez la misma no la repite.
        QVERIFY(QMetaObject::invokeMethod(window, "attach", Q_ARG(QVariant, QStringList{both.first()})));
        QCOMPARE(window->property("attachedImages").toStringList(), both);
        // Quitar una deja la otra; quitar las dos, nada que enviar.
        QQuickItem* remove = painted(window->contentItem(), "removeAttachment");
        QVERIFY(remove);
        QVERIFY(QMetaObject::invokeMethod(remove, "clicked"));
        QCOMPARE(window->property("attachedImages").toStringList(), QStringList{both.last()});
        QVERIFY(QMetaObject::invokeMethod(painted(window->contentItem(), "removeAttachment"), "clicked"));
        QVERIFY(!sendButton->property("enabled").toBool());

        QVERIFY(QMetaObject::invokeMethod(window, "attach", Q_ARG(QVariant, both)));
        window->findChild<QObject*>("input")->setProperty("text", QStringLiteral("¿qué ves?"));
        QVERIFY(QMetaObject::invokeMethod(sendButton, "clicked"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY(window->property("attachedImages").toStringList().isEmpty());
        QCOMPARE(chat.messages()->data(chat.messages()->index(1), hexcore::MessageModel::TextRole).toString(),
                 QStringLiteral("pre{160x100 #c83c28, 160x100 #283cc8}: <bos><user>(img)(img)¿qué ves?\nñ"));
        // Las imágenes están pintadas en el mensaje.
        QQuickItem* shown = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT((shown = painted(window->contentItem(), "messageImage")) &&
                                 shown->property("status").toInt() == 1 /* Image.Ready */, 5000);
        QVERIFY(shown->isVisible());
        QVERIFY(shown->width() > 0 && shown->height() > 0);

        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_imagen.png")));
        }
    }

    void sinVisionNoSeOfreceAdjuntar() {
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, true);
        QCOMPARE(engine.rootObjects().size(), 1);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"), {"--no-vision"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY(!window->findChild<QObject*>("attach")->property("visible").toBool());
    }

    void siNoSePuedeGuardarLoDice() {
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, true, QStringLiteral("disco lleno"));
        QCOMPARE(engine.rootObjects().size(), 1);
        QCOMPARE(textOf(engine.rootObjects().first(), "storageError"),
                 QStringLiteral("Las conversaciones no se están guardando: disco lleno"));
    }

    void sinMotorNiModeloLoDice() {
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, false);
        QCOMPARE(engine.rootObjects().size(), 1);
        QVERIFY(textOf(engine.rootObjects().first(), "status").contains("--runtime"));
    }

    void siElMotorFallaSeVeElMotivo() {
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, true);
        QCOMPARE(engine.rootObjects().size(), 1);
        chat.start(QStringLiteral("no-existe-este-runtime"), QStringLiteral("modelo.hnf"));
        QTRY_VERIFY_WITH_TIMEOUT(textOf(engine.rootObjects().first(), "status").startsWith("Error: No se pudo lanzar"), 5000);
    }
};

QTEST_MAIN(MainWindowTest)
#include "test_main_window.moc"
