// La ventana principal de verdad, manejada desde fuera sobre el runtime de mentira.
// Con HEXCORE_SCREENSHOT=<carpeta> deja una captura de cada idioma.
#include <QClipboard>
#include <QColor>
#include <QDesktopServices>
#include <QGuiApplication>
#include <QDir>
#include <QImage>
#include "pdf_fixture.hpp"
#include "canned_web.hpp"
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QCryptographicHash>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>

#include "hexcore/app_updater.hpp"
#include "hexcore/engine_manager.hpp"
#include <QTest>
#include <QUrl>

#include "backend.hpp"
#include "desktop_entry.hpp"
#include "hexcore/chat_session.hpp"
#include "hexcore/conversation_store.hpp"
#include "hexcore/memory/memory_service.hpp"
#include "hexcore/memory/memory_store.hpp"

using hexcore::ChatSession;

// Una ruta absoluta en este sistema: las pruebas corren en Windows y en Linux.
static QString absolute(const QString& rest) {
#ifdef Q_OS_WIN
    return QStringLiteral("C:/") + rest;
#else
    return QStringLiteral("/") + rest;
#endif
}

// Un sitio de ficheros de mentira en este equipo, para el catálogo de modelos.
class ModelSite : public QTcpServer {
public:
    QHash<QByteArray, QByteArray> files;
    ModelSite() {
        listen(QHostAddress::LocalHost);
        connect(this, &QTcpServer::newConnection, this, [this] {
            QTcpSocket* socket = nextPendingConnection();
            connect(socket, &QTcpSocket::readyRead, socket, [this, socket] {
                QByteArray data = socket->property("data").toByteArray() + socket->readAll();
                socket->setProperty("data", data);
                if (!data.contains("\r\n\r\n"))
                    return;
                const QByteArray path = data.split(' ').value(1);
                const QByteArray body = files.value(path);
                socket->write((files.contains(path) ? "HTTP/1.1 200 X\r\n" : "HTTP/1.1 404 X\r\n") +
                              QByteArray("Content-Length: ") + QByteArray::number(body.size()) +
                              "\r\nConnection: close\r\n\r\n" + body);
                socket->disconnectFromHost();
            });
            connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        });
    }
    QString url(const QString& path) const {
        return QStringLiteral("http://127.0.0.1:%1%2").arg(serverPort()).arg(path);
    }
};

// Recoge las direcciones que la ventana manda abrir fuera, en vez de abrirlas.
class UrlCatcher : public QObject {
    Q_OBJECT
public:
    QList<QUrl> urls;
    Q_INVOKABLE void open(const QUrl& url) { urls.append(url); }
};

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

    // Hay pintado un elemento con ese nombre cuyo texto contiene eso.
    static QQuickItem* paintedWith(QQuickItem* item, const QString& name, const QString& fragment) {
        if (item->objectName() == name && item->property("text").toString().contains(fragment))
            return item;
        for (QQuickItem* child : item->childItems())
            if (QQuickItem* found = paintedWith(child, name, fragment))
                return found;
        return nullptr;
    }
    static bool paintsIn(QQuickItem* item, const QString& name, const QString& fragment) {
        return paintedWith(item, name, fragment) != nullptr;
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

    // Uno de los elementos con ese nombre que se ve (cada mensaje lleva los suyos).
    static QQuickItem* shown(QQuickItem* item, const QString& name) {
        if (item->objectName() == name && item->isVisible())
            return item;
        for (QQuickItem* child : item->childItems())
            if (QQuickItem* found = shown(child, name))
                return found;
        return nullptr;
    }

    void converse(const QString& language, const QString& ready, const QString& send) {
        QCOMPARE(hexui::installTranslation(QLocale(language)), language != QLatin1String("en"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        QCOMPARE(engine.rootObjects().size(), 1);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);

        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"));
        QTRY_COMPARE_WITH_TIMEOUT(textOf(window, "status"), ready, 5000);
        QCOMPARE(textOf(window, "send"), send);
        // Fuera del catálogo, el nombre del fichero; la arquitectura del motor («fake») no se enseña.
        QVERIFY(textOf(window, "modelInfo").startsWith(QStringLiteral("modelo · ")));
        // Listo lo dice el icono; los recortes, junto al rosco de arriba (0, sin enseñarse).
        QVERIFY(!window->findChild<QObject*>("status")->property("visible").toBool());
        QVERIFY(window->findChild<QObject*>("engineIcon"));
        QCOMPARE(textOf(window, "compactions"), QStringLiteral("0"));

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

        // La lista crea sus elementos al pintar, no en el momento de añadir la fila.
        // Lo de la persona va en su burbuja; lo del modelo, suelto.
        QTRY_VERIFY_WITH_TIMEOUT(painted(window->contentItem(), QStringLiteral("userBubble")), 5000);
        QVERIFY(paints(window->contentItem(), QStringLiteral("¿qué tal?")));
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("modelMessage"), QStringLiteral("eco:")));

        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_" + language + ".png")));
        }

        // La barra lateral se pliega y se despliega con su botón.
        QQuickItem* sidebar = painted(window->contentItem(), QStringLiteral("sidebar"));
        QObject* reopen = window->findChild<QObject*>("openSidebar");
        QVERIFY(sidebar && reopen && sidebar->isVisible() && !reopen->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("closeSidebar"), "clicked"));
        QVERIFY(!sidebar->isVisible() && reopen->property("visible").toBool());
        // Los ajustes la necesitan: es su menú.
        window->setProperty("showSettings", true);
        QVERIFY(sidebar->isVisible() && !reopen->property("visible").toBool());
        window->setProperty("showSettings", false);
        if (!folder.isEmpty()) {
            QTest::qWait(200);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_plegada.png")));
        }
        // Plegada, conversación nueva sigue a mano, solo con su icono.
        QVERIFY(window->findChild<QQuickItem*>("newConversationFolded")->isVisible());
        QVERIFY(QMetaObject::invokeMethod(reopen, "clicked"));
        QVERIFY(sidebar->isVisible());
        QVERIFY(!window->findChild<QQuickItem*>("newConversationFolded")->isVisible());

        // «Conversación nueva» vacía la lista.
        QObject* fresh = window->findChild<QObject*>("newConversation");
        QVERIFY(fresh && QMetaObject::invokeMethod(fresh, "clicked"));
        QCOMPARE(list->property("count").toInt(), 0);
    }

    // Ajustes con motor y modelo elegidos, como tras configurar la aplicación.
    hexcore::Settings m_settings;

private slots:
    // Un AppImage se registra en el escritorio: su .desktop abre el AppImage y
    // lleva el icono, con el mismo nombre que la ventana.
    void elAppImageSeRegistraEnElEscritorio() {
        QTemporaryDir home;
        const QString appImage = QStringLiteral("/home/ana/Apps/Hex $1.AppImage");
        QVERIFY(hexui::installDesktopEntry(appImage, home.path()));
        QFile entry(home.filePath(QStringLiteral("applications/hex-core.desktop")));
        QVERIFY(entry.open(QIODevice::ReadOnly));
        const QString text = QString::fromUtf8(entry.readAll());
        QVERIFY(text.contains(QStringLiteral("Exec=\"/home/ana/Apps/Hex \\$1.AppImage\"\n")));
        QVERIFY(text.contains(QStringLiteral("Icon=hex-core\n")));
        QVERIFY(text.contains(QStringLiteral("StartupWMClass=Hex-core\n")));
        QImage icon(home.filePath(QStringLiteral("icons/hicolor/256x256/apps/hex-core.png")));
        QCOMPARE(icon.size(), QSize(256, 256));
        // Movido a otra carpeta: la entrada apunta al sitio nuevo.
        entry.close();
        QVERIFY(hexui::installDesktopEntry(QStringLiteral("/opt/Hex.AppImage"), home.path()));
        QVERIFY(entry.open(QIODevice::ReadOnly));
        QVERIFY(QString::fromUtf8(entry.readAll()).contains(QStringLiteral("Exec=\"/opt/Hex.AppImage\"\n")));
    }

    void init() {
        // Sin mirar en GitHub si hay un Hex más nuevo.
        qputenv("HEXCORE_UPDATE_MANIFEST", "off");
        m_settings.overrideEngine(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"), 0);
        m_settings.setTemperature(-1);
        m_settings.setThinking(0);
        m_settings.setUnloadMinutes(hexcore::Settings::kDefaultUnloadMinutes);
        m_settings.setLanguage(QString());
        m_settings.setWebAllowed(true);
        m_settings.setTheme(QStringLiteral("graphite"));
        m_settings.setAccent(QStringLiteral("mint"));
        m_settings.setModelsFolder(QString());
        m_settings.setCatalogUrl(QString());
        m_settings.setEngineManifest(QString());
        m_settings.setImageModelPath(QString());
    }

    void enIngles() { converse("en", "Ready", "Send"); }
    void enEspanol() { converse("es", "Listo", "Enviar"); }

    // La misma ventana contra el motor y un modelo de verdad. Necesita GPU.
    void conElMotorReal() {
        const QString runtime = qEnvironmentVariable("HEXCORE_RUNTIME");
        const QString model = qEnvironmentVariable("HEXCORE_MODEL");
        if (runtime.isEmpty() || model.isEmpty())
            QSKIP("HEXCORE_RUNTIME y HEXCORE_MODEL sin definir");
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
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
        // La respuesta está pintada (como Markdown: su texto ya no es el literal).
        QTRY_VERIFY_WITH_TIMEOUT(
            paintsIn(window->contentItem(), QStringLiteral("modelMessage"), QStringLiteral("Par")), 5000);

        // Segundo turno: solo se entiende con el primero delante, y el motor no
        // debe volver a procesar lo que ya tiene.
        qInfo() << "plantilla del modelo:" << chat.usesModelTemplate() << chat.templateNote();
        window->findChild<QObject*>("input")->setProperty(
            "text", QStringLiteral("¿Y la de Italia? Ahora en una lista con dos datos más, con negritas."));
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
        hexui::loadMainWindow(engine, chat, m_settings);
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

    // Buscar en la lista y renombrar una conversación desde la barra lateral.
    void buscarYRenombrarEnLaLista() {
        hexui::installTranslation(QLocale("es"));
        hexcore::ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QObject* saved = window->findChild<QObject*>("conversations");
        QObject* search = window->findChild<QObject*>("conversationSearch");
        QVERIFY(saved && search);
        // Sin conversaciones no hay nada que buscar.
        QVERIFY(!search->property("visible").toBool());
        for (const char* text : {"una receta de pan", "el horario del tren a Lisboa", "dudas de cálculo"}) {
            chat.send(QString::fromUtf8(text));
            QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
            chat.newConversation();
        }
        QCOMPARE(saved->property("count").toInt(), 3);
        QVERIFY(search->property("visible").toBool());
        QCOMPARE(search->property("placeholderText").toString(), QStringLiteral("Buscar conversaciones"));

        search->setProperty("text", QStringLiteral("CALCULO"));
        QCOMPARE(saved->property("count").toInt(), 1);
        search->setProperty("text", QStringLiteral("eco: el horario"));
        QCOMPARE(saved->property("count").toInt(), 1);
        QQuickItem* snippet = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT(
            snippet = paintedWith(window->contentItem(), QStringLiteral("conversationSnippet"),
                                  QStringLiteral("eco: el horario del tren a Lisboa")),
            5000);
        QVERIFY(snippet->isVisible());
        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_buscar.png")));
        }
        search->setProperty("text", QStringLiteral("nada de esto"));
        QCOMPARE(saved->property("count").toInt(), 0);
        QVERIFY(search->property("visible").toBool());
        QVERIFY(paints(window->contentItem(), QStringLiteral("No se encontró nada.")));
        search->setProperty("text", QString());
        QCOMPARE(saved->property("count").toInt(), 3);

        // Renombrar: el lápiz abre el campo con el título; Intro lo guarda.
        QQuickItem* row = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT(row = painted(window->contentItem(), "conversationRow", QStringLiteral("una receta de pan")), 5000);
        QQuickItem* pencil = painted(row, "renameConversation");
        QQuickItem* field = painted(row, "renameField");
        QVERIFY(pencil && field);
        QVERIFY(!field->isVisible());
        QVERIFY(QMetaObject::invokeMethod(pencil, "clicked"));
        QTRY_VERIFY_WITH_TIMEOUT(field->isVisible(), 5000);
        QCOMPARE(field->property("text").toString(), QStringLiteral("una receta de pan"));
        if (!folder.isEmpty()) {
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_renombrar.png")));
        }
        field->setProperty("text", QStringLiteral("Pan de masa madre"));
        QVERIFY(QMetaObject::invokeMethod(field, "editingFinished"));
        QTRY_VERIFY_WITH_TIMEOUT(painted(window->contentItem(), "conversationRow", QStringLiteral("Pan de masa madre")), 5000);
        QCOMPARE(saved->property("count").toInt(), 3);
        bool renamed = false;
        for (const auto& c : store.conversations())
            renamed = renamed || c.title == QStringLiteral("Pan de masa madre");
        QVERIFY(renamed);

        // Esc deja el título como estaba: cierra el campo sin guardar, y lo que
        // luego dé el campo al perder el foco ya no cuenta.
        QTRY_VERIFY_WITH_TIMEOUT(row = painted(window->contentItem(), "conversationRow", QStringLiteral("dudas de cálculo")), 5000);
        field = painted(row, "renameField");
        QVERIFY(QMetaObject::invokeMethod(painted(row, "renameConversation"), "clicked"));
        QTRY_VERIFY_WITH_TIMEOUT(field->isVisible(), 5000);
        field->setProperty("text", QStringLiteral("otro título"));
        row->setProperty("editing", false);
        QTRY_VERIFY_WITH_TIMEOUT(!field->isVisible(), 5000);
        QVERIFY(QMetaObject::invokeMethod(field, "editingFinished"));
        QVERIFY(painted(window->contentItem(), "conversationRow", QStringLiteral("dudas de cálculo")));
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
        hexui::loadMainWindow(engine, chat, m_settings);
        QCOMPARE(engine.rootObjects().size(), 1);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"), {"--bos", "<bos>"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);

        QObject* sendButton = window->findChild<QObject*>("send");
        QObject* attach = window->findChild<QObject*>("attach");
        QVERIFY(sendButton && attach);
        // Adjuntar es el +.
        QVERIFY(attach->property("visible").toBool());
        QCOMPARE(attach->property("hint").toString(), QStringLiteral("Adjuntar imágenes, PDF o texto"));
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
        hexui::loadMainWindow(engine, chat, m_settings);
        QCOMPARE(engine.rootObjects().size(), 1);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"), {"--no-vision"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        // Documentos sí se pueden adjuntar; una imagen se ignora.
        QVERIFY(window->findChild<QObject*>("attach")->property("visible").toBool());
        QCOMPARE(window->findChild<QObject*>("attach")->property("hint").toString(), QStringLiteral("Adjuntar PDF o texto"));
        QVERIFY(QMetaObject::invokeMethod(window, "attach",
                                          Q_ARG(QVariant, QStringList{QStringLiteral("file:///C:/x/foto.PNG")})));
        QVERIFY(window->property("attachedImages").toStringList().isEmpty());
        QVERIFY(window->property("attachedDocuments").toStringList().isEmpty());
    }

    // El botón Web: con él puesto el modelo puede buscar y leer antes de
    // contestar, y las páginas que leyó se ven con la respuesta. Un PDF se
    // puede guardar donde la persona diga.
    void conWebSeVenLasFuentes() {
        hexui::installTranslation(QLocale("es"));
        CannedWeb web;
        web.results = {{"Precios del café", "https://example.org/precios", "resumen"},
                       {"Informe anual", "https://example.net/docs/informe.pdf", "resumen"}};
        web.pages["https://example.org/precios"] = {{"https://example.org/precios", "Precios del café", "El kilo está a 9 €.", false}, {}};
        web.pages["https://example.net/docs/informe.pdf"] = {{"https://example.net/docs/informe.pdf", "informe.pdf", "Subió un 4 %.", true}, {}};
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        QCOMPARE(engine.rootObjects().size(), 1);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"),
                   {"--bos", "<bos>", "--ctx", "30000", "--reply", "El kilo está a **9 €** [1] y subió un 4 % [2].",
                    "--tools", "--calls",
                    "[{\"name\":\"web_search\",\"arguments\":{\"query\":\"precio cafe\"}},"
                    "[{\"name\":\"web_read\",\"arguments\":{\"url\":\"https://example.org/precios\"}},"
                    "{\"name\":\"web_read\",\"arguments\":{\"url\":\"https://example.net/docs/informe.pdf\"}}]]"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);

        chat.setWeb(&web);
        // Con la web no permitida en Ajustes, un mensaje no la toca.
        m_settings.setWebAllowed(false);
        window->findChild<QObject*>("input")->setProperty("text", QStringLiteral("hola"));
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("send"), "clicked"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY(web.asked.isEmpty());

        // Permitida (lo de entrada), el modelo la usa cuando quiere, sin botón.
        m_settings.setWebAllowed(true);
        window->findChild<QObject*>("input")->setProperty("text", QStringLiteral("¿cuánto cuesta el café?"));
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("send"), "clicked"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(web.asked.size(), 1);
        QTRY_VERIFY_WITH_TIMEOUT(paintsIn(window->contentItem(), QStringLiteral("sourceLink"),
                                          QStringLiteral("Precios del café")), 5000);
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("sourceLink"), QStringLiteral("example.net")));
        // Recogidas en un contador encima de la respuesta; pulsarlo las despliega.
        QQuickItem* toggle = paintedWith(window->contentItem(), QStringLiteral("sourcesToggle"),
                                         QStringLiteral("Páginas visitadas: 2"));
        QVERIFY(toggle && toggle->isVisible());
        // La respuesta de ese mismo mensaje: cuelga del mismo cuerpo que el contador.
        QQuickItem* answer = paintedWith(toggle->parentItem()->parentItem(), QStringLiteral("modelMessage"), QStringLiteral("subió"));
        QQuickItem* link = paintedWith(window->contentItem(), QStringLiteral("sourceLink"), QStringLiteral("example.net"));
        QVERIFY(answer && link);
        // La respuesta va en trozos que se colocan un instante después.
        QTRY_VERIFY(toggle->mapToScene({0, 0}).y() < answer->mapToScene({0, 0}).y());
        QVERIFY(!link->isVisible());
        QVERIFY(QMetaObject::invokeMethod(toggle, "clicked"));
        QVERIFY(link->isVisible());
        QVERIFY(link->mapToScene({0, 0}).y() < answer->mapToScene({0, 0}).y());

        // Guardar el PDF: va a donde se elija, y se dice cómo acabó.
        QVERIFY(chat.metaObject()->indexOfMethod("saveSource(QString,QUrl)") >= 0);
        const QString report = absolute("tmp/informe.pdf");
        chat.saveSource(QStringLiteral("https://example.net/docs/informe.pdf"), QUrl::fromLocalFile(report));
        QCOMPARE(web.downloads, QStringList{"https://example.net/docs/informe.pdf -> " + report});
        QTRY_VERIFY(paintsIn(window->contentItem(), QStringLiteral("downloadNote"), "Guardado en " + report));
        web.downloadError = QStringLiteral("no está");
        chat.saveSource(QStringLiteral("https://example.net/docs/informe.pdf"), QUrl::fromLocalFile(report));
        QTRY_VERIFY(paintsIn(window->contentItem(), QStringLiteral("downloadNote"), QStringLiteral("No se pudo descargar: no está")));

        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_web.png")));
        }
    }

    // Un documento que crea el modelo sale como un archivo, con «Ver» y
    // «Guardar…»: se ve sin guardarlo y se guarda donde se elija.
    void elModeloCreaUnDocumento() {
        hexui::installTranslation(QLocale("es"));
        UrlCatcher catcher;
        QDesktopServices::setUrlHandler(QStringLiteral("file"), &catcher, "open");
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"),
                   {"--bos", "<bos>", "--ctx", "30000", "--reply", "Listo: una carta con saludo y despedida.",
                    "--tools", "--calls",
                    "[{\"name\":\"create_document\",\"arguments\":{\"name\":\"Carta al casero\",\"format\":\"docx\","
                    "\"content\":\"# Carta\n\nEstimado señor:\n\n**Un saludo.**\n\"}}]"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        window->findChild<QObject*>("input")->setProperty("text", QStringLiteral("hazme una carta en word"));
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("send"), "clicked"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(paintsIn(window->contentItem(), QStringLiteral("fileName"),
                                          QStringLiteral("Carta al casero.docx")), 5000);
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("fileDetails"), QStringLiteral("Escrito por el modelo")));
        // Mientras trabaja con un documento, la hoja y no el globo.
        auto* model = chat.messages();
        model->setActivity(1, QStringLiteral("Escribiendo el documento…"), QStringLiteral("document"));
        QTRY_VERIFY(shown(window->contentItem(), QStringLiteral("documentIcon")));
        QVERIFY(!shown(window->contentItem(), QStringLiteral("webIcon")));
        const QString shots = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!shots.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(shots).filePath("hex-core_escribiendo_documento.png")));
        }
        model->setActivity(1, QStringLiteral("Buscando en la web: algo"));
        QTRY_VERIFY(shown(window->contentItem(), QStringLiteral("webIcon")));
        QVERIFY(!shown(window->contentItem(), QStringLiteral("documentIcon")));
        model->setActivity(1, {});
        QQuickItem* view = paintedWith(window->contentItem(), QStringLiteral("viewDocument"), QStringLiteral("Ver"));
        QVERIFY(view && view->isVisible());
        QQuickItem* save = paintedWith(window->contentItem(), QStringLiteral("saveFile"), QStringLiteral("Guardar…"));
        QVERIFY(save && save->isVisible());

        // Ver: se escribe aparte y se abre con lo que tenga el equipo.
        QVERIFY(QMetaObject::invokeMethod(view, "clicked"));
        QCOMPARE(catcher.urls.size(), 1);
        const QString preview = catcher.urls.first().toLocalFile();
        QVERIFY2(preview.endsWith(QStringLiteral("/Carta al casero.docx")), qPrintable(preview));
        QVERIFY(QFileInfo(preview).size() > 0);

        // Guardar: como una descarga, con su nota debajo y el botón de abrir.
        const QVariantList files = chat.messages()->data(chat.messages()->index(1), hexcore::MessageModel::FilesRole).toList();
        QCOMPARE(files.size(), 1);
        QTemporaryDir dir;
        const QString target = QDir::toNativeSeparators(dir.filePath("Carta al casero.docx"));
        chat.saveDocument(files.first().toMap(), QUrl::fromLocalFile(target));
        QVERIFY(QFileInfo(target).size() > 0);
        QTRY_VERIFY(paintsIn(window->contentItem(), QStringLiteral("downloadNote"), "Guardado en " + target));
        QQuickItem* open = paintedWith(window->contentItem(), QStringLiteral("openFile"), QStringLiteral("Abrir"));
        QTRY_VERIFY(open && open->isVisible());

        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_documento.png")));
        }
        QDesktopServices::unsetUrlHandler(QStringLiteral("file"));
    }

    // Con un modelo de imagen, la imagen que pide el modelo de texto sale debajo
    // de su respuesta, con «Detalles» plegado (lo que pidió la persona, el prompt,
    // la semilla…) y para guardarla.
    void elModeloCreaUnaImagen() {
        hexui::installTranslation(QLocale("es"));
        QTemporaryDir dir;
        const QString flux = dir.filePath(QStringLiteral("flux2-prueba.hnf"));
        {
            QFile model(flux);
            QVERIFY(model.open(QIODevice::WriteOnly) && model.write("x") == 1);
        }
        m_settings.setImageModelPath(flux);
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        QCOMPARE(chat.imageModel(), flux);
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"),
                   {"--bos", "<bos>", "--ctx", "30000", "--reply", "Aquí tienes el zorro en la nieve.", "--tools",
                    "--calls",
                    "[{\"name\":\"create_image\",\"arguments\":{\"prompt\":\"a red fox in the snow, soft morning "
                    "light\",\"aspect\":\"landscape\"}}]"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        window->findChild<QObject*>("input")->setProperty("text", QStringLiteral("dibújame un zorro en la nieve"));
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("send"), "clicked"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        QTRY_VERIFY_WITH_TIMEOUT(shown(window->contentItem(), QStringLiteral("generatedPicture")), 5000);
        QVERIFY(!shown(window->contentItem(), QStringLiteral("imageDetails")));
        // Los botones, dentro de la imagen.
        QQuickItem* toggle = shown(window->contentItem(), QStringLiteral("imageDetailsToggle"));
        QVERIFY(toggle);
        QQuickItem* picture = shown(window->contentItem(), QStringLiteral("generatedPicture"));
        QVERIFY(picture->isAncestorOf(toggle));
        QVERIFY(picture->isAncestorOf(shown(window->contentItem(), QStringLiteral("saveImage"))));
        QVERIFY(picture->isAncestorOf(shown(window->contentItem(), QStringLiteral("enlargeImage"))));
        QVERIFY(QMetaObject::invokeMethod(toggle, "clicked"));
        QTRY_VERIFY(shown(window->contentItem(), QStringLiteral("imageDetails")));
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("imageDetails"),
                         QStringLiteral("a red fox in the snow, soft morning light")));
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("imageDetails"),
                         QStringLiteral("Pediste: dibújame un zorro en la nieve")));
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("imageDetails"), QStringLiteral("1344×768")));
        // Lo que usó queda escrito con la respuesta.
        QTRY_VERIFY(paintsIn(window->contentItem(), QStringLiteral("toolsUsedText"), QStringLiteral("Imagen creada")));

        // Guardar: una copia donde se elija, con su nota al lado.
        const QVariantMap image = chat.messages()->data(chat.messages()->index(1),
                                                        hexcore::MessageModel::GeneratedRole).toList().value(0).toMap();
        const QString target = QDir::toNativeSeparators(dir.filePath(QStringLiteral("zorro.png")));
        chat.saveImage(image.value("url").toString(), QUrl::fromLocalFile(target));
        QCOMPARE(QImage(target).size(), QSize(1344, 768));
        QTRY_VERIFY(paintsIn(window->contentItem(), QStringLiteral("downloadNote"), "Guardado en " + target));

        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_imagen.png")));
        }
        // Agrandar: el visor, sobre el chat, con la imagen; Escape lo cierra.
        QObject* viewer = window->findChild<QObject*>("imageViewer");
        QVERIFY(viewer);
        QVERIFY(!viewer->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(shown(window->contentItem(), QStringLiteral("enlargeImage")), "clicked"));
        QTRY_VERIFY(viewer->property("opened").toBool());
        QCOMPARE(viewer->property("image").toMap().value("url").toString(), image.value("url").toString());
        if (!folder.isEmpty()) {
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_visor_imagen.png")));
        }
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!viewer->property("visible").toBool());

        // Mientras el de texto vuelve y contesta, el logo de Hex pequeño, girando.
        chat.messages()->setActivity(1, QStringLiteral("Escribiendo la respuesta…"), QStringLiteral("image"));
        QTRY_VERIFY(shown(window->contentItem(), QStringLiteral("imageIcon")));
        QVERIFY(!shown(window->contentItem(), QStringLiteral("webIcon")));
        if (!folder.isEmpty()) {
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_creando_imagen.png")));
        }
        chat.messages()->setActivity(1, {});
    }

    // Una imagen con fondo transparente se ve sobre cuadros, como en los editores.
    void laImagenTransparenteSobreCuadros() {
        hexui::installTranslation(QLocale("es"));
        QTemporaryDir dir;
        const QString model = dir.filePath(QStringLiteral("hex-image-prueba.hnf"));
        {
            QFile file(model);
            QVERIFY(file.open(QIODevice::WriteOnly) && file.write("x") == 1);
        }
        m_settings.setImageModelPath(model);
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"),
                   {"--bos", "<bos>", "--ctx", "30000", "--reply", "Aquí tienes el logo.", "--tools", "--calls",
                    "[{\"name\":\"create_image\",\"arguments\":{\"prompt\":\"a fox logo isolated on a transparent "
                    "background\",\"transparent\":true}}]"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        window->findChild<QObject*>("input")->setProperty("text", QStringLiteral("un logo de un zorro sin fondo"));
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("send"), "clicked"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        QTRY_VERIFY_WITH_TIMEOUT(shown(window->contentItem(), QStringLiteral("generatedPicture")), 5000);
        QVERIFY(chat.messages()->data(chat.messages()->index(1), hexcore::MessageModel::GeneratedRole)
                    .toList().value(0).toMap().value("transparent").toBool());
        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_imagen_transparente.png")));
        }
        m_settings.setImageModelPath({});
    }

    // Mientras se crea la imagen, un recuadro de su tamaño con el logo de Hex,
    // lo que se está haciendo y los pasos; la línea de actividad no se repite.
    void elRecuadroMientrasSeCreaLaImagen() {
        hexui::installTranslation(QLocale("es"));
        QTemporaryDir dir;
        const QString flux = dir.filePath(QStringLiteral("flux2-prueba.hnf"));
        {
            QFile model(flux);
            QVERIFY(model.open(QIODevice::WriteOnly) && model.write("x") == 1);
        }
        m_settings.setImageModelPath(flux);
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"),
                   {"--bos", "<bos>", "--ctx", "30000", "--tools", "--calls",
                    "[{\"name\":\"create_image\",\"arguments\":{\"prompt\":\"a lento forest at sunset\","
                    "\"aspect\":\"landscape\"}}]"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        window->findChild<QObject*>("input")->setProperty("text", QStringLiteral("dibuja un bosque al atardecer"));
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("send"), "clicked"));
        QTRY_VERIFY_WITH_TIMEOUT(shown(window->contentItem(), QStringLiteral("imageInProgress")), 10000);
        QTRY_VERIFY(paintsIn(window->contentItem(), QStringLiteral("imageInProgressText"),
                             QStringLiteral("Creando la imagen")));
        QVERIFY(!shown(window->contentItem(), QStringLiteral("generatedPicture")));
        QVERIFY(!shown(window->contentItem(), QStringLiteral("sourcesToggle")));
        QQuickItem* box = shown(window->contentItem(), QStringLiteral("imageInProgress"));
        QVERIFY2(box && box->width() > box->height(), qPrintable(QStringLiteral("%1x%2").arg(box ? box->width() : -1).arg(box ? box->height() : -1)));
        // Va por la mitad, para la captura.
        chat.messages()->setActivity(1, QStringLiteral("Creando la imagen… 2 de 4"), QStringLiteral("image"));
        QVariantMap half{{"pending", true}, {"width", 1344}, {"height", 768}, {"step", 2}, {"steps", 4}};
        chat.messages()->setGenerated(1, {half});
        // El mismo recuadro: el progreso no lo rehace (y el logo no vuelve a empezar).
        QCOMPARE(shown(window->contentItem(), QStringLiteral("imageInProgress")), box);
        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(700);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_recuadro_imagen.png")));
        }
        QObject* percent = box->findChild<QObject*>(QStringLiteral("imageProgress"));
        QVERIFY(percent);
        QTRY_COMPARE(percent->property("text").toString(), QStringLiteral("50 %"));
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("imageInProgressText"), QStringLiteral("Creando la imagen")));
        chat.stop();
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        QTRY_VERIFY(!shown(window->contentItem(), QStringLiteral("imageInProgress")));
    }

    // Un archivo que el modelo ofrece sale debajo de su respuesta: tipo, nombre,
    // tamaño y sitio, y el botón para descargarlo.
    void conWebSeOfreceUnArchivo() {
        hexui::installTranslation(QLocale("es"));
        CannedWeb web;
        hexcore::WebPage page{"https://archivo.org/details/manual", "Manual del Apple I", "El manual de 1976.", false, {}};
        page.files = {{"Apple I manual.pdf", "https://archivo.org/download/manual/Apple%20I%20manual.pdf"}};
        web.pages["https://archivo.org/details/manual"] = {page, {}};
        web.files["https://archivo.org/download/manual/Apple%20I%20manual.pdf"] =
            {{"https://archivo.org/download/manual/Apple%20I%20manual.pdf", "Apple I manual.pdf", 2516582,
              "application/pdf"}, {}};
        ChatSession chat;
        chat.setWeb(&web);
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"),
                   {"--bos", "<bos>", "--ctx", "30000", "--reply", "Aquí tienes el manual.", "--tools", "--calls",
                    "[{\"name\":\"web_read\",\"arguments\":{\"url\":\"https://archivo.org/details/manual\"}},"
                    "{\"name\":\"web_download\",\"arguments\":{\"url\":\"https://archivo.org/download/manual/Apple%20I%20manual.pdf\"}}]"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        window->findChild<QObject*>("input")->setProperty("text", QStringLiteral("consígueme el manual del Apple I"));
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("send"), "clicked"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(paintsIn(window->contentItem(), QStringLiteral("fileName"),
                                          QStringLiteral("Apple I manual.pdf")), 5000);
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("fileDetails"), QStringLiteral("2,4 MB  ·  archivo.org")));
        QQuickItem* save = paintedWith(window->contentItem(), QStringLiteral("saveFile"), QStringLiteral("Descargar…"));
        QVERIFY(save && save->isVisible());
        // Debajo de la respuesta.
        QQuickItem* answer = paintedWith(window->contentItem(), QStringLiteral("modelMessage"), QStringLiteral("Aquí tienes"));
        QVERIFY(answer);
        QVERIFY(save->mapToScene({0, 0}).y() > answer->mapToScene({0, 0}).y());
        // Nada se ha bajado todavía, y no hay nada que abrir.
        QVERIFY(web.downloads.isEmpty());
        QQuickItem* open = paintedWith(window->contentItem(), QStringLiteral("openFile"), QStringLiteral("Abrir"));
        QVERIFY(open && !open->isVisible());
        // Descargado, se puede abrir desde la misma ficha.
        const QString manual = absolute("tmp/Apple I manual.pdf");
        chat.saveSource(QStringLiteral("https://archivo.org/download/manual/Apple%20I%20manual.pdf"),
                        QUrl::fromLocalFile(manual));
        QCOMPARE(web.downloads.size(), 1);
        QTRY_VERIFY(open->isVisible());
        // Cómo acabó, debajo de la ficha y no en la caja de escritura.
        QQuickItem* note = paintedWith(window->contentItem(), QStringLiteral("downloadNote"), "Guardado en " + manual);
        QVERIFY(note && note->isVisible());
        QTRY_VERIFY(note->mapToScene({0, 0}).y() > save->mapToScene({0, 0}).y() + save->height());
        QVERIFY(note->mapToScene({0, 0}).y() < window->findChild<QQuickItem*>("input")->mapToScene({0, 0}).y());
        QCOMPARE(open->property("hint").toString(), manual);
        QVERIFY(!open->property("runnable").toBool());
        // La dirección de un fichero, con ruta de Windows o de Linux.
        QVariant address;
        QVERIFY(QMetaObject::invokeMethod(window, "localFile", Q_RETURN_ARG(QVariant, address),
                                          Q_ARG(QVariant, QStringLiteral("C:\\tmp\\a b#1.pdf"))));
        QCOMPARE(address.toString(), QStringLiteral("file:///C:/tmp/a%20b%231.pdf"));
#ifdef Q_OS_WIN
        QCOMPARE(QUrl(address.toString()).toLocalFile(), QStringLiteral("C:/tmp/a b#1.pdf"));
#endif
        QVERIFY(QMetaObject::invokeMethod(window, "localFile", Q_RETURN_ARG(QVariant, address),
                                          Q_ARG(QVariant, QStringLiteral("/tmp/a b#1.pdf"))));
        QCOMPARE(address.toString(), QStringLiteral("file:///tmp/a%20b%231.pdf"));
#ifndef Q_OS_WIN
        QCOMPARE(QUrl(address.toString()).toLocalFile(), QStringLiteral("/tmp/a b#1.pdf"));
#endif

        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_archivo.png")));
        }
    }

    // Adjuntar documentos: se ven con su nombre en la caja y en el mensaje, y su
    // texto le llega al modelo.
    void unMensajeConDocumentos() {
        hexui::installTranslation(QLocale("es"));
        QTemporaryDir dir;
        const auto write = [&](const QString& name, const QByteArray& bytes) {
            QFile file(dir.filePath(name));
            return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size()
                       ? QUrl::fromLocalFile(file.fileName()).toString() : QString();
        };
        const QString pdf = write("informe anual.pdf", pdfWithPages({"Ventas: 42"}));
        const QString notes = write("notas.md", "# Apuntes");
        QImage picture(40, 30, QImage::Format_RGB888);
        picture.fill(QColor(200, 60, 40));
        QVERIFY(picture.save(dir.filePath("foto.png")));
        const QString photo = QUrl::fromLocalFile(dir.filePath("foto.png")).toString();

        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        QCOMPARE(engine.rootObjects().size(), 1);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"), {"--bos", "<bos>"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QObject* sendButton = window->findChild<QObject*>("send");
        QVERIFY(!sendButton->property("enabled").toBool());

        // Cada fichero va a su sitio: la imagen con las imágenes, lo demás como documento.
        QVERIFY(QMetaObject::invokeMethod(window, "attach", Q_ARG(QVariant, (QStringList{pdf, photo, notes, pdf}))));
        QCOMPARE(window->property("attachedImages").toStringList(), QStringList{photo});
        QCOMPARE(window->property("attachedDocuments").toStringList(), (QStringList{pdf, notes}));
        QVERIFY(paints(window->contentItem(), QStringLiteral("informe anual.pdf")));
        QVERIFY(paints(window->contentItem(), QStringLiteral("PDF")));
        QVERIFY(paints(window->contentItem(), QStringLiteral("notas.md")));
        QVERIFY(sendButton->property("enabled").toBool());
        // Quitar uno deja el otro.
        QQuickItem* remove = painted(window->contentItem(), "removeDocument");
        QVERIFY(remove);
        QVERIFY(QMetaObject::invokeMethod(remove, "clicked"));
        QCOMPARE(window->property("attachedDocuments").toStringList(), QStringList{notes});
        QVERIFY(QMetaObject::invokeMethod(window, "detach", Q_ARG(QVariant, 0)));
        QVERIFY(QMetaObject::invokeMethod(window, "attach", Q_ARG(QVariant, QStringList{pdf})));

        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        window->findChild<QObject*>("input")->setProperty("text", QStringLiteral("¿cuánto se vendió?"));
        if (!folder.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_documentos_caja.png")));
        }
        QVERIFY(QMetaObject::invokeMethod(sendButton, "clicked"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY(window->property("attachedDocuments").toStringList().isEmpty());
        QCOMPARE(chat.messages()->data(chat.messages()->index(1), hexcore::MessageModel::TextRole).toString(),
                 QStringLiteral("pre: <bos><user><document name=\"notas.md\">\n# Apuntes\n</document>\n\n"
                                "<document name=\"informe anual.pdf\">\nVentas: 42\n</document>\n\n"
                                "¿cuánto se vendió?\nñ"));
        // En el mensaje se ven los nombres, no el texto de los documentos.
        QQuickItem* shown = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT((shown = painted(window->contentItem(), "messageDocument")), 5000);
        QVERIFY(paints(window->contentItem(), QStringLiteral("informe anual.pdf")));
        QVERIFY(paints(window->contentItem(), QStringLiteral("¿cuánto se vendió?")));
        if (!folder.isEmpty()) {
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_documentos.png")));
        }
    }

    void siNoSePuedeGuardarLoDice() {
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings, QStringLiteral("disco lleno"));
        QCOMPARE(engine.rootObjects().size(), 1);
        QCOMPARE(textOf(engine.rootObjects().first(), "storageError"),
                 QStringLiteral("Las conversaciones no se están guardando: disco lleno"));
    }

    // La pantalla de ajustes: enseña lo que hay, y al guardar recarga el modelo
    // con lo nuevo sin perder la conversación.
    void losAjustesCambianElModelo() {
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        QCOMPARE(engine.rootObjects().size(), 1);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.start(m_settings.runtimePath(), m_settings.modelPath(), m_settings.engineArguments());
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);

        QCOMPARE(textOf(window, "openSettings"), QStringLiteral("Configuración"));
        auto* gear = window->findChild<QQuickItem*>("settingsGear");
        QVERIFY(gear && gear->isVisible() && gear->width() > 0);
        QObject* model = window->findChild<QObject*>("settingsModel");
        QObject* contextAuto = window->findChild<QObject*>("settingsContextAuto");
        QObject* contextFixed = window->findChild<QObject*>("settingsContextFixed");
        QObject* context = window->findChild<QObject*>("settingsContext");
        QObject* temperatureDefault = window->findChild<QObject*>("settingsTemperatureDefault");
        QObject* temperatureCustom = window->findChild<QObject*>("settingsTemperatureCustom");
        QObject* temperature = window->findChild<QObject*>("settingsTemperature");
        QObject* save = window->findChild<QObject*>("settingsSave");
        QVERIFY(model && contextAuto && contextFixed && context && temperatureDefault && temperatureCustom
                && temperature && save);
        QVERIFY(!window->property("showSettings").toBool());
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("openSettings"), "clicked"));
        // Los ajustes ocupan el sitio de la conversación, con lo que hay.
        QVERIFY(window->property("showSettings").toBool());
        QVERIFY(paints(window->contentItem(), QStringLiteral("Motor y modelo")));
        QCOMPARE(textOf(window, "settingsRuntime"), m_settings.runtimePath());
        QCOMPARE(model->property("text").toString(), QStringLiteral("modelo.hnf"));
        QVERIFY(contextAuto->property("checked").toBool());
        QVERIFY(temperatureDefault->property("checked").toBool());

        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(400);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_ajustes.png")));
        }

        // Sin cambios no hay nada que avisar.
        QVERIFY(!textOf(window, "settingsUnsaved").contains(QStringLiteral("sin guardar")));
        // Solo con cambiar el contexto ya se avisa de que falta guardar.
        QVERIFY(QMetaObject::invokeMethod(contextFixed, "clicked"));
        QTRY_VERIFY(textOf(window, "settingsUnsaved").startsWith(QStringLiteral("Aún sin guardar")));
        QVERIFY(QMetaObject::invokeMethod(contextAuto, "clicked"));
        QTRY_VERIFY(!textOf(window, "settingsUnsaved").contains(QStringLiteral("sin guardar")));
        model->setProperty("text", QStringLiteral("otro.hnf"));
        QVERIFY(QMetaObject::invokeMethod(contextFixed, "clicked"));
        context->setProperty("value", 2048);
        // El motor no cambia hasta pulsar su botón.
        QCOMPARE(m_settings.modelPath(), QStringLiteral("modelo.hnf"));
        QVERIFY(QMetaObject::invokeMethod(save, "clicked"));
        QTRY_VERIFY(!textOf(window, "settingsUnsaved").contains(QStringLiteral("sin guardar")));
        // La temperatura se aplica según se escribe; lo que no vale se ignora.
        QVERIFY(QMetaObject::invokeMethod(temperatureCustom, "clicked"));
        QCOMPARE(chat.temperature(), 0.7);
        temperature->setProperty("text", QStringLiteral("0,2"));
        QCOMPARE(chat.temperature(), 0.2);
        temperature->setProperty("text", QStringLiteral("abc"));
        temperature->setProperty("text", QStringLiteral("7"));
        QCOMPARE(chat.temperature(), 0.2);
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("closeSettings"), "clicked"));
        QVERIFY(!window->property("showSettings").toBool());

        QCOMPARE(m_settings.modelPath(), QStringLiteral("otro.hnf"));
        QCOMPARE(m_settings.contextTokens(), 2048);
        QCOMPARE(chat.temperature(), 0.2);
        // El modelo se recarga con el contexto nuevo y la conversación sigue ahí.
        QTRY_COMPARE_WITH_TIMEOUT(chat.contextLength(), 2048, 5000);
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(chat.messages()->rowCount(), 2);
    }

    // Cambiar el idioma se ve al momento y no recarga nada.
    void cambiarElIdiomaNoRecargaElModelo() {
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.start(m_settings.runtimePath(), m_settings.modelPath(), m_settings.engineArguments());
        QTRY_COMPARE_WITH_TIMEOUT(textOf(window, "status"), QStringLiteral("Listo"), 5000);
        QSignalSpy states(&chat, &ChatSession::stateChanged);

        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("openSettings"), "clicked"));
        QVERIFY(window->property("showSettings").toBool());
        QObject* system = window->findChild<QObject*>("settingsLanguageSystem");
        QObject* english = window->findChild<QObject*>("settingsLanguageEn");
        QVERIFY(system && english);
        QVERIFY(system->property("checked").toBool());
        QVERIFY(QMetaObject::invokeMethod(english, "clicked"));
        QVERIFY(english->property("checked").toBool());
        QVERIFY(paints(window->contentItem(), QStringLiteral("Engine and model")));
        QTRY_COMPARE(textOf(window, "status"), QStringLiteral("Ready"));
        QCOMPARE(textOf(window, "openSettings"), QStringLiteral("Settings"));
        QCOMPARE(m_settings.language(), QStringLiteral("en"));
        QCOMPARE(states.count(), 0);
    }

    // En Ajustes › Web se elige el buscador y se guarda su clave: la que no
    // tiene forma se rechaza diciendo por qué, la buena se enseña solo por su
    // final y se puede probar y quitar.
    void enAjustesSeEligeElBuscador() {
        hexui::installTranslation(QLocale("es"));
        hexcore::Settings settings;
        QObject::connect(&settings, &hexcore::Settings::searchTestRequested, &settings,
                         [&settings](const QString& engine) { settings.reportSearchTest(engine, 3, {}); });
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("openSettings"), "clicked"));
        window->setProperty("settingsSection", 3);
        QTRY_VERIFY(painted(window->contentItem(), QStringLiteral("settingsSearch_tavily")));
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("settingsSearchActive"), QStringLiteral("DuckDuckGo")));
        // La web, permitida de entrada; se puede quitar del todo.
        QVERIFY(settings.webAllowed());
        QVERIFY(QMetaObject::invokeMethod(painted(window->contentItem(), QStringLiteral("settingsWebOff")), "clicked"));
        QVERIFY(!settings.webAllowed());
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("settingsSearchActive"), QStringLiteral("no usa la web")));
        QVERIFY(QMetaObject::invokeMethod(painted(window->contentItem(), QStringLiteral("settingsWebOn")), "clicked"));
        QVERIFY(settings.webAllowed());

        QVERIFY(QMetaObject::invokeMethod(painted(window->contentItem(), QStringLiteral("settingsSearch_tavily")), "clicked"));
        QCOMPARE(settings.searchEngine(), QStringLiteral("tavily"));
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("settingsSearchActive"), QStringLiteral("hasta que")));
        QObject* field = window->findChild<QObject*>("settingsSearchCredential");
        QVERIFY(field && field->property("visible").toBool());
        field->setProperty("text", QStringLiteral("no-es-de-tavily"));
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("settingsSearchSave"), "clicked"));
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("settingsSearchNote"), QStringLiteral("tvly-")));
        QVERIFY(!settings.hasSearchCredential("tavily"));

        field->setProperty("text", QStringLiteral("tvly-de-prueba-9876"));
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("settingsSearchSave"), "clicked"));
        QCOMPARE(settings.activeSearchEngine(), QStringLiteral("tavily"));
        QTRY_VERIFY(paintsIn(window->contentItem(), QStringLiteral("settingsSearchSaved"), QStringLiteral("…9876")));
        QVERIFY(!field->property("visible").toBool());
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("settingsSearchActive"), QStringLiteral("Tavily")));
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("settingsSearchTest"), "clicked"));
        QTRY_VERIFY(paintsIn(window->contentItem(), QStringLiteral("settingsSearchNote"), QStringLiteral("3")));

        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_ajustes_web.png")));
        }

        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("settingsSearchRemove"), "clicked"));
        QCOMPARE(settings.activeSearchEngine(), QStringLiteral("duckduckgo"));
        QTRY_VERIFY(field->property("visible").toBool());
    }

    // Sin motor ni modelo, la ventana lo dice y desde ajustes se arregla.
    void sinMotorNiModeloSeEligenEnAjustes() {
        hexui::installTranslation(QLocale("es"));
        hexcore::Settings empty;
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, empty);
        QCOMPARE(engine.rootObjects().size(), 1);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(textOf(window, "status").contains(QStringLiteral("configuración")));
        QCOMPARE(chat.state(), ChatSession::State::Idle);

        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("openSettings"), "clicked"));
        QVERIFY(window->property("showSettings").toBool());
        window->findChild<QObject*>("settingsRuntime")->setProperty("text", QStringLiteral(FAKE_RUNTIME));
        window->findChild<QObject*>("settingsModel")->setProperty("text", QStringLiteral("modelo.hnf"));
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("settingsSave"), "clicked"));
        QTRY_COMPARE_WITH_TIMEOUT(textOf(window, "status"), QStringLiteral("Listo"), 5000);
    }

    // La respuesta se pinta como Markdown, pero una imagen enlazada en ella no
    // hace que la ventana salga a la red.
    void elTextoDelModeloNoSaleALaRed() {
        hexui::installTranslation(QLocale("es"));
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.start(m_settings.runtimePath(), m_settings.modelPath(), m_settings.engineArguments());
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        chat.send(QStringLiteral("**hola** ![x](http://127.0.0.1:%1/a.png)\n\nUn párrafo largo para ver cómo "
                                 "parte la línea cuando no cabe en la columna de lectura y hay que seguir abajo, "
                                 "con *cursiva* y `código` y un <b>ángulo</b> que no es formato.\n\n"
                                 "**Tres cosas:**\n\n1. **Primera** cosa\n2. Segunda cosa\n3. Tercera\n\n"
                                 "Y sueltas:\n\n* **Una** con asterisco\n* Otra\n  - Dentro de otra\n\n"
                                 "```\nint x = 1;\nreturn x;\n```\n\nFin.")
                      .arg(server.serverPort()));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(painted(window->contentItem(), QStringLiteral("modelMessage")), 5000);
        QVERIFY(!server.waitForNewConnection(700));
        // Lo que va entre ángulos se ve, no se interpreta.
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("modelMessage"), QStringLiteral("&lt;b&gt;")));
        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("messages"), "positionViewAtEnd"));
            QTest::qWait(200);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_markdown.png")));
        }
    }

    // La caja es una fila mientras lo escrito quepa; con más texto o un salto
    // de línea, el texto arriba y los botones abajo. El + lleva adjuntar y la
    // web, y la web encendida se ve al lado. El pensamiento se elige en su tarjeta.
    void laCajaCreceCuandoHaceFalta() {
        hexui::installTranslation(QLocale("es"));
        CannedWeb web;
        ChatSession chat;
        chat.setWeb(&web);
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.start(m_settings.runtimePath(), m_settings.modelPath(),
                   {"--bos", "<bos>", "--think", "--tools", "--ctx", "30000"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QObject* grid = window->findChild<QObject*>("composerGrid");
        QObject* input = window->findChild<QObject*>("input");
        auto* plus = window->findChild<QQuickItem*>("attach");
        auto* send = window->findChild<QQuickItem*>("send");
        auto* inputItem = qobject_cast<QQuickItem*>(input);
        QVERIFY(grid && input && plus && send);
        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        auto shot = [&](const char* name) {
            if (folder.isEmpty())
                return;
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(250);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath(QString::fromLatin1(name))));
        };

        // Vacía, una fila del alto justo: el texto de ayuda no la hace crecer.
        auto* box = inputItem->parentItem();
        while (box && box->objectName() != QLatin1String("composerBox"))
            box = box->parentItem();
        QVERIFY(box);
        const qreal oneRow = box->height();
        QVERIFY(oneRow < 70);
        input->setProperty("text", QStringLiteral("hola"));
        QTRY_VERIFY(!grid->property("expanded").toBool());
        // En una fila: el +, el texto y Enviar a la misma altura.
        QTRY_VERIFY(qAbs(plus->mapToScene({0, plus->height() / 2}).y()
                         - send->mapToScene({0, send->height() / 2}).y()) < 2);

        QCOMPARE(box->height(), oneRow);
        shot("hex-core_caja_una_fila.png");

        input->setProperty("text", QStringLiteral("Una pregunta bastante más larga, de las que ya no caben en una sola "
                                                  "línea de la caja de escritura y que obligan a partirla en dos."));
        QTRY_VERIFY(grid->property("expanded").toBool());
        QTRY_VERIFY(send->mapToScene({0, 0}).y() > inputItem->mapToScene({0, 0}).y() + 20);
        shot("hex-core_caja_doble.png");
        input->setProperty("text", QStringLiteral("dos\nlíneas"));
        QTRY_VERIFY(grid->property("expanded").toBool());
        input->setProperty("text", QString());
        QTRY_VERIFY(!grid->property("expanded").toBool());


        // El pensamiento, en su tarjeta: cada nivel con lo que supone.
        QObject* thinkingMenu = window->findChild<QObject*>("thinkingMenu");
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("thinking"), "clicked"));
        QTRY_VERIFY(thinkingMenu->property("opened").toBool());
        QQuickItem* moderate = paintedWith(window->contentItem(), QStringLiteral("thinkingChoice"), QStringLiteral("Moderado"));
        if (!moderate)
            moderate = paintedWith(qobject_cast<QQuickItem*>(thinkingMenu->property("contentItem").value<QObject*>()),
                                   QStringLiteral("thinkingChoice"), QStringLiteral("Moderado"));
        QVERIFY(moderate);
        QVERIFY(moderate->property("detail").toString().contains(QStringLiteral("calma")));
        QVERIFY(QMetaObject::invokeMethod(moderate, "clicked"));
        QCOMPARE(m_settings.thinking(), 2);
        QTRY_VERIFY(!thinkingMenu->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("thinking"), "clicked"));
        QTRY_VERIFY(thinkingMenu->property("opened").toBool());
        QTest::qWait(300);
        shot("hex-core_pensamiento.png");
    }

    // El tema se elige en Ajustes › Interfaz y cambia los colores al momento,
    // también los del código.
    // Las tarjetas de los ajustes se ensanchan con la ventana, hasta un tope,
    // en vez de quedarse en una columna estrecha; la letra no cambia.
    void losAjustesCrecenConLaVentana() {
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        window->setProperty("showSettings", true);
        window->setProperty("settingsSection", 4);
        QObject* view = window->findChild<QObject*>("settingsView");
        QVERIFY(view);
        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        auto shot = [&](const QString& name) {
            if (folder.isEmpty())
                return;
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath(name)));
        };
        window->resize(1100, 760);
        QQuickItem* column = nullptr;
        QTRY_VERIFY((column = shown(window->contentItem(), QStringLiteral("settingsColumn"))));
        QTRY_VERIFY(column->width() > 600);
        const qreal small = column->width();
        const int font = view->property("fontSize").toInt();
        shot(QStringLiteral("hex-core_ajustes_1100.png"));
        window->resize(1700, 1000);
        QTRY_COMPARE(column->width(), 960.0);
        QVERIFY(column->width() > small);
        QCOMPARE(view->property("fontSize").toInt(), font);
        shot(QStringLiteral("hex-core_ajustes_1700.png"));
    }

    // Ajustes › Personalidad y › Memoria (cada una en su fichero): el tono se
    // elige con su píldora; un recuerdo se añade a mano, sale en la lista y
    // «Olvidarlo todo» lo borra tras confirmarlo.
    void personalidadYMemoriaEnAjustes() {
        hexui::installTranslation(QLocale("es"));
        hexcore::memory::MemoryStore store;
        QVERIFY(store.open(QStringLiteral(":memory:")));
        hexcore::memory::MemoryService memory(&store);
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings, {}, &memory);
        QObject* root = engine.rootObjects().first();
        auto* window = qobject_cast<QQuickWindow*>(root);
        QVERIFY(window);
        const QString tone = m_settings.assistantTone();
        window->setProperty("showSettings", true);
        window->setProperty("settingsSection", 9);
        QQuickItem* warm = nullptr;
        QTRY_VERIFY((warm = shown(window->contentItem(), QStringLiteral("settingsTone_warm"))));
        QVERIFY(QMetaObject::invokeMethod(warm, "clicked"));
        QCOMPARE(m_settings.assistantTone(), QStringLiteral("warm"));
        m_settings.setAssistantTone(tone);

        window->setProperty("settingsSection", 10);
        QQuickItem* field = nullptr;
        QTRY_VERIFY((field = shown(window->contentItem(), QStringLiteral("settingsMemoryNew"))));
        QVERIFY(shown(window->contentItem(), QStringLiteral("settingsMemoryEmpty")));
        field->setProperty("text", QStringLiteral("Soy vegetariano"));
        QVERIFY(QMetaObject::invokeMethod(shown(window->contentItem(), QStringLiteral("settingsMemoryAdd")), "clicked"));
        QCOMPARE(store.facts(hexcore::memory::FactState::Confirmed).size(), 1);
        const qint64 id = store.facts(hexcore::memory::FactState::Confirmed).first().id;
        QTRY_VERIFY(shown(window->contentItem(), QStringLiteral("settingsFact_%1").arg(id)));
        QVERIFY(field->property("text").toString().isEmpty());

        QQuickItem* forgetAll = nullptr;
        QTRY_VERIFY((forgetAll = shown(window->contentItem(), QStringLiteral("settingsMemoryForgetAll"))));
        QVERIFY(QMetaObject::invokeMethod(forgetAll, "clicked"));
        QObject* dialog = root->findChild<QObject*>(QStringLiteral("confirmForgetAll"));
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("opened").toBool());
        QObject* confirm = root->findChild<QObject*>(QStringLiteral("confirmForgetAllButton"));
        QVERIFY(confirm);
        QVERIFY(QMetaObject::invokeMethod(confirm, "clicked"));
        QVERIFY(store.facts(hexcore::memory::FactState::Confirmed).isEmpty());
        QTRY_VERIFY(shown(window->contentItem(), QStringLiteral("settingsMemoryEmpty")));
    }

    // En Ajustes › Modelos se ve el catálogo, se baja un modelo y se usa.
    void elCatalogoDeModelos() {
        hexui::installTranslation(QLocale("es"));
        QTemporaryDir dir;
        const QByteArray model(200000, 'h');
        ModelSite site;
        site.files.insert("/c/catalog.json",
                          "{\"format\": \"hex-catalog\", \"version\": 1, \"models\": [{\"id\": \"mini\", "
                          "\"name\": \"Mini 1B\", \"parameters\": \"1B\", \"quantization\": \"hq4\", "
                          "\"vision\": true, \"tools\": true, \"memory_gb\": 2, "
                          "\"about\": {\"en\": \"A small one for testing.\", \"es\": \"Uno pequeño para probar.\"}, "
                          "\"file\": \"mini.hnf\", \"size\": " + QByteArray::number(model.size()) +
                          ", \"sha256\": \"" + QCryptographicHash::hash(model, QCryptographicHash::Sha256).toHex() +
                          "\"}]}");
        site.files.insert("/c/mini.hnf", model);
        m_settings.setModelsFolder(dir.filePath(QStringLiteral("modelos")));
        m_settings.setCatalogUrl(site.url(QStringLiteral("/c/catalog.json")));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.start(m_settings.runtimePath(), m_settings.modelPath(), m_settings.engineArguments());
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        auto shownText = [&](const QString& name) {
            QQuickItem* item = painted(window->contentItem(), name);
            return item ? item->property("text").toString() : QStringLiteral("<no se ve>");
        };
        window->setProperty("showSettings", true);
        window->setProperty("settingsSection", 1);
        QTRY_VERIFY(painted(window->contentItem(), QStringLiteral("catalogModel")));
        QTRY_COMPARE(shownText(QStringLiteral("catalogAction")), QStringLiteral("Descargar"));
        QVERIFY(painted(window->contentItem(), QStringLiteral("catalogModel"))->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(painted(window->contentItem(), QStringLiteral("catalogAction")), "clicked"));
        QTRY_VERIFY_WITH_TIMEOUT(painted(window->contentItem(), QStringLiteral("installedModel")), 5000);
        QTRY_COMPARE(shownText(QStringLiteral("catalogProgress")), QStringLiteral("Descargado."));
        const QString path = dir.filePath(QStringLiteral("modelos/mini.hnf"));
        QVERIFY(QFile::exists(path));
        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            window->resize(1280, 800);
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_modelos.png")));
        }
        // En el catálogo no se usa: lleva a Motor y modelo, donde se elige.
        QVERIFY(!painted(window->contentItem(), QStringLiteral("catalogUse")));
        QCOMPARE(shownText(QStringLiteral("catalogChoose")), QStringLiteral("Elegir en Motor y modelo"));
        QVERIFY(QMetaObject::invokeMethod(painted(window->contentItem(), QStringLiteral("catalogChoose")), "clicked"));
        QTRY_COMPARE(window->property("settingsSection").toInt(), 0);
        QQuickItem* installed = painted(window->contentItem(), QStringLiteral("installedModel"), QStringLiteral("Mini 1B"));
        QVERIFY(installed);
        QVERIFY(QMetaObject::invokeMethod(painted(installed, QStringLiteral("useModel")), "clicked"));
        QTRY_COMPARE(m_settings.modelPath(), QDir::fromNativeSeparators(path));
        QTRY_COMPARE(painted(installed, QStringLiteral("useModel"))->property("text").toString(), QStringLiteral("En uso"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
    }

    // Soltar el modelo: se elige en Ajustes › Motor y modelo, y arriba se dice
    // cuándo está soltado.
    void soltarElModeloDesdeAjustes() {
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        QQuickItem* root = window->contentItem();
        chat.start(m_settings.runtimePath(), m_settings.modelPath(), m_settings.engineArguments());
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        window->setProperty("showSettings", true);
        window->setProperty("settingsSection", 0);
        QTRY_VERIFY(painted(root, QStringLiteral("unloadAfter30")));
        QVERIFY(painted(root, QStringLiteral("unloadAfter10"))->property("checked").toBool());
        QCOMPARE(painted(root, QStringLiteral("unloadAfter0"))->property("text").toString(), QStringLiteral("Nunca"));
        QVERIFY(QMetaObject::invokeMethod(painted(root, QStringLiteral("unloadAfter30")), "clicked"));
        QCOMPARE(m_settings.unloadMinutes(), 30);
        QTRY_VERIFY(painted(root, QStringLiteral("unloadAfter30"))->property("checked").toBool());
        // Soltado: la barra de arriba lo dice.
        window->setProperty("showSettings", false);
        chat.setUnloadAfterMs(100);
        QTRY_VERIFY_WITH_TIMEOUT(chat.asleep(), 5000);
        QTRY_VERIFY(paintsIn(root, QStringLiteral("status"), QStringLiteral("liberar memoria")));
        QVERIFY(painted(root, QStringLiteral("status"))->isVisible());
    }

    // Un modelo con variantes: se recomienda la que cabe en la tarjeta, se puede
    // elegir otra y se baja la elegida.
    void lasVariantesDelCatalogo() {
        hexui::installTranslation(QLocale("es"));
        QTemporaryDir dir;
        const QByteArray small(100000, 's');
        const QByteArray big(150000, 'b');
        auto fields = [](const QByteArray& file, const QByteArray& data) {
            return "\"file\": \"" + file + "\", \"size\": " + QByteArray::number(data.size()) + ", \"sha256\": \""
                   + QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex() + "\"";
        };
        ModelSite site;
        site.files.insert("/c/catalog.json",
                          "{\"format\": \"hex-catalog\", \"version\": 1, \"models\": [{\"id\": \"q9\", "
                          "\"name\": \"Qwen 3.5 9B\", \"parameters\": \"9B\", \"vision\": true, \"thinking\": true, \"variants\": ["
                          "{\"id\": \"8gb\", \"name\": {\"en\": \"For 8 GB\", \"es\": \"Para 8 GB\"}, \"vram_gb\": 8, "
                          "\"quantization\": \"hq44\", \"recipe\": \"todo=hq44\", " + fields("q9-8.hnf", small) + "}, "
                          "{\"id\": \"12gb\", \"name\": {\"en\": \"For 12 GB\", \"es\": \"Para 12 GB\"}, \"vram_gb\": 12, "
                          "\"quantization\": \"hq8k\", \"recipe\": \"todo=hq8k\", " + fields("q9-12.hnf", big) + "}]}]}");
        site.files.insert("/c/q9-8.hnf", small);
        site.files.insert("/c/q9-12.hnf", big);
        m_settings.setModelsFolder(dir.filePath(QStringLiteral("modelos")));
        m_settings.setCatalogUrl(site.url(QStringLiteral("/c/catalog.json")));
        qputenv("HEXCORE_VRAM_GB", "12");
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        qunsetenv("HEXCORE_VRAM_GB");
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        QQuickItem* root = window->contentItem();
        window->setProperty("showSettings", true);
        window->setProperty("settingsSection", 1);
        QTRY_VERIFY(painted(root, QStringLiteral("catalogModel")));
        QTRY_VERIFY(paintsIn(root, QStringLiteral("gpuNote"), QStringLiteral("12 GB de VRAM")));
        // La de 12 GB sale recomendada y elegida.
        QQuickItem* twelve = paintedWith(root, QStringLiteral("catalogVariant"), QStringLiteral("Para 12 GB"));
        QQuickItem* eight = paintedWith(root, QStringLiteral("catalogVariant"), QStringLiteral("Para 8 GB"));
        QVERIFY(twelve && eight);
        QVERIFY(twelve->property("text").toString().contains(QStringLiteral("recomendada")));
        QVERIFY(twelve->property("checked").toBool());
        QVERIFY(!eight->property("checked").toBool());
        QVERIFY(paintsIn(root, QStringLiteral("catalogFit"), QStringLiteral("Recomendada para tu tarjeta (12 GB): Para 12 GB.")));
        QQuickItem* card = painted(root, QStringLiteral("catalogModel"));
        QVERIFY(card->property("description").toString().contains(QStringLiteral("hq8")));
        QVERIFY(card->property("description").toString().contains(QStringLiteral("12 GB de VRAM")));
        // Visión y pensar van como iconos, no en el texto; sin herramientas, sin su icono.
        QVERIFY(!card->property("description").toString().contains(QStringLiteral("visión")));
        QVERIFY(painted(card, QStringLiteral("abilityVision"))->isVisible());
        QVERIFY(painted(card, QStringLiteral("abilityThinking"))->isVisible());
        QVERIFY(!painted(card, QStringLiteral("abilityTools"))->isVisible());
        QCOMPARE(painted(card, QStringLiteral("abilityThinking"))->property("tip").toString(), QStringLiteral("Piensa antes de responder"));
        // Se elige la de 8 GB y se baja esa.
        QVERIFY(QMetaObject::invokeMethod(eight, "clicked"));
        QTRY_VERIFY(painted(root, QStringLiteral("catalogModel"))->property("description").toString().contains(QStringLiteral("hq4")));
        QVERIFY(QMetaObject::invokeMethod(painted(root, QStringLiteral("catalogAction")), "clicked"));
        QTRY_VERIFY_WITH_TIMEOUT(painted(root, QStringLiteral("installedModel"), QStringLiteral("Qwen 3.5 9B · Para 8 GB")), 5000);
        QVERIFY(QFile::exists(dir.filePath(QStringLiteral("modelos/q9-8.hnf"))));
        QVERIFY(!QFile::exists(dir.filePath(QStringLiteral("modelos/q9-12.hnf"))));
        // Sigue elegida la bajada aunque la lista se rehaga.
        QTRY_VERIFY(paintedWith(root, QStringLiteral("catalogVariant"), QStringLiteral("Para 8 GB"))->property("checked").toBool());
        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        // Con la variante cargada, la cabecera dice su nombre del catálogo.
        chat.start(QStringLiteral(FAKE_RUNTIME), dir.filePath(QStringLiteral("modelos/q9-8.hnf")));
        QTRY_COMPARE_WITH_TIMEOUT(textOf(window, "modelInfo"), QStringLiteral("Qwen 3.5 9B · Para 8 GB · visión"), 5000);
        if (!folder.isEmpty()) {
            window->resize(1280, 800);
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_variantes.png")));
        }
    }

    // La biblioteca separa los modelos de texto y los de imagen; uno de imagen se
    // elige como modelo de imagen (en Ajustes y en la cabecera), nunca como el de chat.
    void bibliotecaDeTextoEImagen() {
        hexui::installTranslation(QLocale("es"));
        QTemporaryDir dir;
        const QByteArray mini(100000, 'm');
        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        // FLUX con su tamaño de verdad (7,6 GB). Solo para las capturas se pone un
        // fichero de ese tamaño, para que salga descargado; si no, uno pequeño, que
        // la carpeta reconoce igual por su nombre.
        const qint64 fluxSize = 8160437862LL;
        ModelSite site;
        site.files.insert("/c/catalog.json",
                          "{\"format\": \"hex-catalog\", \"version\": 1, \"models\": [{\"id\": \"mini\", "
                          "\"name\": \"Mini 1B\", \"parameters\": \"1B\", \"quantization\": \"hq4\", \"vision\": true, "
                          "\"about\": {\"en\": \"A small one to chat.\", \"es\": \"Uno pequeño para conversar.\"}, "
                          "\"file\": \"mini.hnf\", \"size\": " + QByteArray::number(mini.size()) + ", \"sha256\": \""
                          + QCryptographicHash::hash(mini, QCryptographicHash::Sha256).toHex() + "\"}], "
                          "\"image_models\": [{\"id\": \"flux2-klein-4b\", \"name\": \"FLUX.2 [klein] 4B\", \"parameters\": \"4B\", "
                          "\"vision\": true, \"about\": {\"en\": \"Creates images from what you ask in the chat.\", "
                          "\"es\": \"Crea imágenes a partir de lo que pides en el chat.\"}, \"variants\": [{\"id\": \"hq8\", "
                          "\"name\": {\"en\": \"HQ8\", \"es\": \"HQ8\"}, \"quantization\": \"hq8\", \"vram_gb\": 12, "
                          "\"file\": \"flux2-klein-4b-hq8.hnf\", \"size\": " + QByteArray::number(fluxSize) + ", \"sha256\": \""
                          + QByteArray(64, 'f') + "\"}]}]}");
        QDir().mkpath(dir.filePath(QStringLiteral("modelos")));
        {
            QFile file(dir.filePath(QStringLiteral("modelos/mini.hnf")));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(mini);
        }
        const QString flux = dir.filePath(QStringLiteral("modelos/flux2-klein-4b-hq8.hnf"));
        {
            QFile file(flux);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("flux");
            if (!folder.isEmpty())
                QVERIFY(file.resize(fluxSize));
        }
        m_settings.setModelsFolder(dir.filePath(QStringLiteral("modelos")));
        m_settings.setCatalogUrl(site.url(QStringLiteral("/c/catalog.json")));
        qputenv("HEXCORE_VRAM_GB", "12");
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        qunsetenv("HEXCORE_VRAM_GB");
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        QQuickItem* root = window->contentItem();
        chat.start(m_settings.runtimePath(), m_settings.modelPath(), m_settings.engineArguments());
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        auto capture = [&](const char* name) {
            if (folder.isEmpty())
                return;
            window->resize(1280, 800);
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath(QLatin1String(name))));
        };

        // Modelos es solo el catálogo. Pestaña Texto, la de entrada: solo los de chat.
        window->setProperty("showSettings", true);
        window->setProperty("settingsSection", 1);
        QTRY_VERIFY(painted(root, QStringLiteral("catalogModel"), QStringLiteral("Mini 1B")));
        QVERIFY(painted(root, QStringLiteral("libraryText"))->property("checked").toBool());
        QCOMPARE(painted(root, QStringLiteral("libraryImage"))->property("text").toString(), QStringLiteral("Imagen"));
        QVERIFY(!painted(root, QStringLiteral("catalogModel"), QStringLiteral("FLUX.2 [klein] 4B")));
        QVERIFY(!painted(root, QStringLiteral("catalogUse")));
        capture("hex-core_biblioteca_texto.png");

        // Pestaña Imagen: solo FLUX, sin iconos de chat aunque el catálogo diga visión.
        QVERIFY(QMetaObject::invokeMethod(painted(root, QStringLiteral("libraryImage")), "clicked"));
        QTRY_VERIFY(painted(root, QStringLiteral("catalogModel"), QStringLiteral("FLUX.2 [klein] 4B")));
        QVERIFY(!painted(root, QStringLiteral("catalogModel"), QStringLiteral("Mini 1B")));
        QQuickItem* card = painted(root, QStringLiteral("catalogModel"), QStringLiteral("FLUX.2 [klein] 4B"));
        QVERIFY(card->property("description").toString().contains(QStringLiteral("crea imágenes")));
        QVERIFY(card->property("description").toString().contains(QStringLiteral("7,6 GB")));
        QVERIFY(!painted(card, QStringLiteral("abilityVision"))->isVisible());
        // Cada modelo es una fila cerrada que dice cómo está; al abrirla salen los botones.
        // (Sin capturas el fichero de FLUX es pequeño y no cuenta como bajado: dice su tamaño.)
        const QString state = painted(card, QStringLiteral("catalogState"))->property("text").toString();
        QVERIFY2(state == QStringLiteral("Descargado") || state == QStringLiteral("7,6 GB"), qPrintable(state));
        auto buttonShown = [&] {
            return painted(card, QStringLiteral("catalogChoose"))->isVisible()
                   || painted(card, QStringLiteral("catalogAction"))->isVisible();
        };
        QVERIFY(!buttonShown());
        QQuickItem* settingsView = painted(root, QStringLiteral("settingsView"));
        settingsView->setProperty("openModel", QStringLiteral("flux2-klein-4b"));
        QTRY_VERIFY(buttonShown());
        capture("hex-core_biblioteca_imagen.png");
        settingsView->setProperty("openModel", QString());

        // Los bajados se eligen en Motor y modelo, también separados en Texto / Imagen.
        window->setProperty("settingsSection", 0);
        QTRY_VERIFY(painted(root, QStringLiteral("installedModel"), QStringLiteral("Mini 1B")));
        QVERIFY(painted(root, QStringLiteral("installedText"))->property("checked").toBool());
        QVERIFY(!painted(root, QStringLiteral("installedModel"), QStringLiteral("FLUX.2 [klein] 4B")));
        QVERIFY(QMetaObject::invokeMethod(painted(root, QStringLiteral("installedImage")), "clicked"));
        QTRY_VERIFY(painted(root, QStringLiteral("installedModel"), QStringLiteral("FLUX.2 [klein] 4B")));
        QVERIFY(!painted(root, QStringLiteral("installedModel"), QStringLiteral("Mini 1B")));
        QQuickItem* row = painted(root, QStringLiteral("installedModel"), QStringLiteral("FLUX.2 [klein] 4B"));
        // «Usar» lo elige como modelo de imagen; el de chat no cambia.
        QVERIFY(QMetaObject::invokeMethod(painted(row, QStringLiteral("useModel")), "clicked"));
        QTRY_COMPARE(m_settings.imageModelPath(), QDir::fromNativeSeparators(QDir::toNativeSeparators(flux)));
        QCOMPARE(m_settings.modelPath(), QStringLiteral("modelo.hnf"));
        QTRY_COMPARE(painted(row, QStringLiteral("useModel"))->property("text").toString(), QStringLiteral("En uso"));
        // La página de Motor y modelo, desplazada hasta abajo para ver los bajados.
        QQuickItem* scroll = row;
        while (scroll && !scroll->inherits("QQuickScrollView"))
            scroll = scroll->parentItem();
        QVERIFY(scroll);
        QObject* flick = scroll->property("contentItem").value<QObject*>();
        QVERIFY(flick);
        if (!folder.isEmpty()) {
            window->resize(1280, 800);
            QTest::qWait(200);
            flick->setProperty("contentY", qMax(0.0, flick->property("contentHeight").toDouble()
                                                     - flick->property("height").toDouble()));
            capture("hex-core_motor_bajados.png");
            flick->setProperty("contentY", 0);
        }

        // Motor y modelo: el de chat y el de imagen, cada uno en su sitio.
        window->setProperty("settingsSection", 0);
        QTRY_VERIFY(painted(root, QStringLiteral("settingsImageModel")));
        QQuickItem* box = painted(root, QStringLiteral("settingsImageModel"));
        QTRY_COMPARE(box->property("currentText").toString(), QStringLiteral("FLUX.2 [klein] 4B"));
        // El de chat también se elige por su nombre, con el que hay ahora aunque no esté en la carpeta.
        QQuickItem* chatBox = painted(root, QStringLiteral("settingsChatModel"));
        QTRY_COMPARE(chatBox->property("currentText").toString(), QStringLiteral("modelo.hnf"));
        // Un modelo de imagen no se guarda como modelo de chat.
        QQuickItem* model = painted(root, QStringLiteral("settingsModel"));
        model->setProperty("text", flux);
        QVERIFY(QMetaObject::invokeMethod(painted(root, QStringLiteral("settingsSave")), "clicked"));
        QCOMPARE(m_settings.modelPath(), QStringLiteral("modelo.hnf"));
        QTRY_VERIFY(paintsIn(root, QStringLiteral("chatModelNote"), QStringLiteral("modelo de imagen")));
        model->setProperty("text", m_settings.modelPath());
        QTRY_VERIFY(!paintsIn(root, QStringLiteral("chatModelNote"), QStringLiteral("modelo de imagen")));
        capture("hex-core_ajustes_modelos.png");

        // En la cabecera, discreto.
        window->setProperty("showSettings", false);
        QTRY_VERIFY(painted(root, QStringLiteral("imageModelInfo"))->isVisible());
        QCOMPARE(textOf(window, "imageModelName"), QStringLiteral("FLUX.2 [klein] 4B"));
        capture("hex-core_cabecera_imagen.png");
        // «Ninguno» lo quita.
        window->setProperty("showSettings", true);
        QVERIFY(QMetaObject::invokeMethod(box, "activated", Q_ARG(int, 0)));
        QTRY_COMPARE(m_settings.imageModelPath(), QString());
        QCOMPARE(box->property("currentText").toString(), QStringLiteral("Ninguno"));
        window->setProperty("showSettings", false);
        QTRY_VERIFY(!painted(root, QStringLiteral("imageModelInfo"))->isVisible());

        // Elegir el de chat en el desplegable y guardar: deja de decir «sin guardar»
        // aunque la carpeta dé la ruta con «\» y Settings la guarde con «/».
        window->setProperty("showSettings", true);
        settingsView = painted(root, QStringLiteral("settingsView"));
        // Primero otro modelo guardado, para que elegir «Mini 1B» sea un cambio.
        painted(root, QStringLiteral("settingsModel"))->setProperty("text", QStringLiteral("modelo.hnf"));
        QVERIFY(QMetaObject::invokeMethod(painted(root, QStringLiteral("settingsSave")), "clicked"));
        QTRY_COMPARE(m_settings.modelPath(), QStringLiteral("modelo.hnf"));
        QTRY_VERIFY(!settingsView->property("engineUnsaved").toBool());
        int miniIndex = -1;
        QVERIFY(QMetaObject::invokeMethod(chatBox, "find", Q_RETURN_ARG(int, miniIndex), Q_ARG(QString, QStringLiteral("Mini 1B"))));
        QVERIFY(miniIndex >= 0);
        QVERIFY(QMetaObject::invokeMethod(chatBox, "activated", Q_ARG(int, miniIndex)));
        QTRY_COMPARE(chatBox->property("currentText").toString(), QStringLiteral("Mini 1B"));
        QVERIFY(settingsView->property("engineUnsaved").toBool());
        QVERIFY(QMetaObject::invokeMethod(painted(root, QStringLiteral("settingsSave")), "clicked"));
        QTRY_VERIFY(m_settings.modelPath().endsWith(QStringLiteral("/mini.hnf")));
        QTRY_VERIFY(!settingsView->property("engineUnsaved").toBool());
        QCOMPARE(chatBox->property("currentText").toString(), QStringLiteral("Mini 1B"));
    }

    // Una versión nueva de Hex: se avisa en la barra lateral, lleva a Ajustes ›
    // Actualizaciones y desde ahí se baja y se abre el instalador.
    void hexSeActualizaDesdeAjustes() {
        hexui::installTranslation(QLocale("es"));
        QTemporaryDir dir;
        const QByteArray setup(120000, 'h');
        // En Linux, el AppImage; en Windows, el instalador.
        const bool onLinux = hexcore::enginePlatform().startsWith(QLatin1String("linux"));
        const QByteArray name = onLinux ? "Hex-x86_64.AppImage" : "Hex-setup-x64.exe";
        ModelSite site;
        site.files.insert("/u/hex.json",
                          "{\"format\": \"hex-app\", \"version\": 1, \"app\": {\"version\": \"99.0.0\", \"platform\": \""
                          + hexcore::enginePlatform().toLatin1() + "\", \"notes\": {\"en\": \"New.\", \"es\": \"Nuevo.\"}, "
                          "\"installer\": {\"name\": \"" + name + "\", \"size\": " + QByteArray::number(setup.size())
                          + ", \"sha256\": \"" + QCryptographicHash::hash(setup, QCryptographicHash::Sha256).toHex() + "\"}}}");
        site.files.insert("/u/" + name, setup);
        qputenv("HEXCORE_UPDATE_MANIFEST", site.url(QStringLiteral("/u/hex.json")).toUtf8());
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        qputenv("HEXCORE_UPDATE_MANIFEST", "off");
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        auto* updater = window->property("updater").value<hexcore::AppUpdater*>();
        QVERIFY(updater);
        updater->setFolder(dir.filePath(QStringLiteral("updates")));
        updater->setProgressInterval(0);
        QStringList launched;
        updater->setLauncher([&launched](const QString& program, const QStringList& arguments) {
            launched = QStringList{program} + arguments;
            return true;
        });
        // Aquí no se cierra nada: solo se mira que lo pide.
        QObject::disconnect(updater, &hexcore::AppUpdater::quitRequested, qApp, nullptr);
        QSignalSpy quit(updater, &hexcore::AppUpdater::quitRequested);
        QQuickItem* root = window->contentItem();
        updater->check();
        QTRY_VERIFY(painted(root, QStringLiteral("updateNotice"))->isVisible());
        QCOMPARE(textOf(window, "updateNotice"), QStringLiteral("Hex 99.0.0 disponible"));
        // Y un cartel arriba del todo, en el chat, que lleva a Actualizaciones.
        QQuickItem* banner = shown(root, QStringLiteral("updateBanner"));
        QVERIFY(banner);
        QCOMPARE(painted(banner, QStringLiteral("updateBannerText"))->property("text").toString(),
                 QStringLiteral("Nueva versión de Hex: 99.0.0"));
        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            window->resize(1280, 800);
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_cartel_actualizacion.png")));
        }
        QVERIFY(QMetaObject::invokeMethod(painted(banner, QStringLiteral("updateBannerShow")), "clicked"));
        QVERIFY(window->property("showSettings").toBool());
        QCOMPARE(window->property("settingsSection").toInt(), 6);
        // En Ajustes sigue arriba; en Actualizaciones, sin el botón que lleva a ella.
        QQuickItem* settingsBanner = shown(root, QStringLiteral("updateBanner"));
        QVERIFY(settingsBanner && settingsBanner != banner);
        QVERIFY(!painted(settingsBanner, QStringLiteral("updateBannerShow"))->isVisible());
        // Se cierra hasta el próximo arranque.
        QVERIFY(QMetaObject::invokeMethod(painted(settingsBanner, QStringLiteral("updateBannerClose")), "clicked"));
        QVERIFY(!shown(root, QStringLiteral("updateBanner")));
        window->setProperty("showSettings", false);
        QVERIFY(!shown(root, QStringLiteral("updateBanner")));
        QVERIFY(painted(root, QStringLiteral("updateNotice"))->isVisible());
        QVERIFY(QMetaObject::invokeMethod(painted(root, QStringLiteral("updateNotice")), "clicked"));
        QVERIFY(window->property("showSettings").toBool());
        QCOMPARE(window->property("settingsSection").toInt(), 6);
        QTRY_VERIFY(paintsIn(root, QStringLiteral("appAvailable"), QStringLiteral("Está disponible la versión 99.0.0")));
        QVERIFY(paintsIn(root, QStringLiteral("appAvailable"), QStringLiteral("Nuevo.")));
        QQuickItem* action = painted(root, QStringLiteral("appAction"));
        QCOMPARE(action->property("text").toString(), QStringLiteral("Descargar actualización"));
        QVERIFY(QMetaObject::invokeMethod(action, "clicked"));
        QTRY_COMPARE(updater->state(), QStringLiteral("ready"));
        QTRY_COMPARE(painted(root, QStringLiteral("appAction"))->property("text").toString(),
                     updater->installed() ? QStringLiteral("Reiniciar y actualizar")
                     : onLinux            ? QStringLiteral("Abrir la versión nueva")
                                          : QStringLiteral("Abrir el instalador"));
        QVERIFY(QMetaObject::invokeMethod(painted(root, QStringLiteral("appAction")), "clicked"));
        QCOMPARE(quit.count(), 1);
        // En Linux se abre con un sh que espera a que Hex se cierre: el AppImage va al final.
        QVERIFY(launched.value(onLinux ? launched.size() - 1 : 0)
                    .endsWith(onLinux ? QStringLiteral("Hex-x86_64-99.0.0.AppImage") : QStringLiteral("Hex-setup-x64-99.0.0.exe")));
    }

    // El motor se baja e instala desde Ajustes › Motor y modelo.
    void elMotorSeInstalaDesdeAjustes() {
        hexui::installTranslation(QLocale("es"));
        QTemporaryDir dir;
        const QByteArray exe(150000, 'e'), dll(90000, 'd');
        const auto sum = [](const QByteArray& data) {
            return QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex();
        };
        ModelSite site;
        site.files.insert("/r/engine.json",
                          "{\"format\": \"hex-engine\", \"version\": 1, \"engine\": {\"version\": \"2026.12.05\", "
                          "\"platform\": \"" + hexcore::enginePlatform().toLatin1() + "\", \"runtime\": \"helios_runtime.exe\", "
                          "\"notes\": {\"en\": \"For testing.\", \"es\": \"Para probar.\"}, \"files\": ["
                          "{\"name\": \"helios_runtime.exe\", \"size\": " + QByteArray::number(exe.size()) + ", \"sha256\": \"" + sum(exe) + "\"}, "
                          "{\"name\": \"cublas64_13.dll\", \"size\": " + QByteArray::number(dll.size()) + ", \"sha256\": \"" + sum(dll) + "\"}]}}");
        site.files.insert("/r/helios_runtime.exe", exe);
        site.files.insert("/r/cublas64_13.dll", dll);
        hexcore::Settings settings;
        settings.open(dir.filePath(QStringLiteral("settings.ini")));
        settings.overrideEngine(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"), 0);
        settings.setEngineManifest(site.url(QStringLiteral("/r/engine.json")));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        auto shownText = [&](const QString& name) {
            QQuickItem* item = painted(window->contentItem(), name);
            return item ? item->property("text").toString() : QStringLiteral("<no se ve>");
        };
        window->setProperty("showSettings", true);
        window->setProperty("settingsSection", 0);
        QTRY_VERIFY(painted(window->contentItem(), QStringLiteral("engineCard")));
        QTRY_COMPARE(shownText(QStringLiteral("engineInstalled")), QStringLiteral("No está instalado en este equipo."));
        QTRY_VERIFY(shownText(QStringLiteral("engineAvailable")).contains(QStringLiteral("2026.12.05")));
        QVERIFY(shownText(QStringLiteral("engineAvailable")).contains(QStringLiteral("Para probar.")));
        QCOMPARE(shownText(QStringLiteral("engineAction")), QStringLiteral("Descargar e instalar"));
        QVERIFY(QMetaObject::invokeMethod(painted(window->contentItem(), QStringLiteral("engineAction")), "clicked"));
        QTRY_COMPARE_WITH_TIMEOUT(shownText(QStringLiteral("engineInstalled")), QStringLiteral("Instalado: versión 2026.12.05"), 5000);
        QVERIFY(QFile::exists(dir.filePath(QStringLiteral("engine/2026.12.05/helios_runtime.exe"))));
        // Había un motor elegido a mano: no se cambia solo, se ofrece.
        QCOMPARE(settings.runtimePath(), QStringLiteral(FAKE_RUNTIME));
        QTRY_COMPARE(shownText(QStringLiteral("engineUse")), QStringLiteral("Usar este motor"));
        QCOMPARE(shownText(QStringLiteral("engineAvailable")), QStringLiteral("Es la última versión."));
        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            window->resize(1280, 800);
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_motor.png")));
        }

        // Ya instalado y en uso, en Motor y modelo no queda nada del motor: sus
        // actualizaciones van en Actualizaciones, y un motor nuevo da el aviso.
        QVERIFY(QMetaObject::invokeMethod(painted(window->contentItem(), QStringLiteral("engineUse")), "clicked"));
        QTRY_VERIFY(!painted(window->contentItem(), QStringLiteral("engineInstall"))->isVisible());
        const QByteArray exe2(160000, 'f');
        site.files.insert("/r/engine.json",
                          "{\"format\": \"hex-engine\", \"version\": 1, \"engine\": {\"version\": \"2026.12.06\", "
                          "\"platform\": \"" + hexcore::enginePlatform().toLatin1() + "\", \"runtime\": \"helios_runtime.exe\", "
                          "\"files\": [{\"name\": \"helios_runtime.exe\", \"size\": " + QByteArray::number(exe2.size()) +
                          ", \"sha256\": \"" + sum(exe2) + "\"}]}}");
        site.files.insert("/r/helios_runtime.exe", exe2);
        auto* engines = window->property("engines").value<QObject*>();
        QVERIFY(engines);
        QVERIFY(QMetaObject::invokeMethod(engines, "check"));
        window->setProperty("showSettings", false);
        QTRY_VERIFY(shown(window->contentItem(), QStringLiteral("updateBanner")));
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("updateBannerText"),
                         QStringLiteral("Versión nueva del motor Héctor: 2026.12.06")));
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("updateNotice"), QStringLiteral("Motor 2026.12.06 disponible")));
        QVERIFY(QMetaObject::invokeMethod(painted(window->contentItem(), QStringLiteral("updateBannerShow")), "clicked"));
        QCOMPARE(window->property("settingsSection").toInt(), 6);
        QQuickItem* updates = painted(window->contentItem(), QStringLiteral("engineUpdates"));
        QVERIFY(updates && updates->isVisible());
        QQuickItem* update = painted(updates, QStringLiteral("engineAction"));
        QTRY_COMPARE(update->property("text").toString(), QStringLiteral("Actualizar"));
        QVERIFY(QMetaObject::invokeMethod(update, "clicked"));
        QTRY_COMPARE_WITH_TIMEOUT(painted(updates, QStringLiteral("engineInstalled"))->property("text").toString(),
                                  QStringLiteral("Instalado: versión 2026.12.06 · en uso"), 5000);
        QTRY_VERIFY(!shown(window->contentItem(), QStringLiteral("updateBanner")));
        if (!folder.isEmpty()) {
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_actualizaciones_motor.png")));
        }
    }

    void losTemasCambianLosColores() {
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.start(m_settings.runtimePath(), m_settings.modelPath(), {"--bos", "<bos>", "--think", "--ctx", "30000"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        chat.send(QStringLiteral("Mira el [manual](https://example.org/m) y esto:\n\n```python\ndef hola():\n"
                                 "    return \"hola\"  # saluda\n```"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QQuickItem* code = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT((code = paintedWith(window->contentItem(), QStringLiteral("codeText"), QStringLiteral("hola"))), 5000);
        QCOMPARE(window->color(), QColor("#17181b"));
        QVERIFY(code->property("text").toString().contains(QStringLiteral("#c3a6e0")));
        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        auto shot = [&](const QString& name) {
            if (folder.isEmpty())
                return;
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(250);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath(name)));
        };
        shot(QStringLiteral("hex-core_tema_grafito.png"));

        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("openSettings"), "clicked"));
        window->setProperty("settingsSection", 4);
        QQuickItem* light = nullptr;
        QTRY_VERIFY((light = painted(window->contentItem(), QStringLiteral("settingsTheme_light"))));
        QVERIFY(QMetaObject::invokeMethod(light, "clicked"));
        QCOMPARE(m_settings.theme(), QStringLiteral("light"));
        QTRY_COMPARE(window->color(), QColor("#fafaf9"));
        shot(QStringLiteral("hex-core_tema_ajustes_claro.png"));
        window->setProperty("showSettings", false);
        QTRY_VERIFY((code = paintedWith(window->contentItem(), QStringLiteral("codeText"), QStringLiteral("hola"))));
        QTRY_VERIFY(code->property("text").toString().contains(QStringLiteral("#8a4fb8")));
        shot(QStringLiteral("hex-core_tema_claro.png"));

        m_settings.setTheme(QStringLiteral("black"));
        QTRY_COMPARE(window->color(), QColor("#0b0b0b"));
        QTRY_VERIFY(code->property("text").toString().contains(QStringLiteral("#c3a6e0")));
        shot(QStringLiteral("hex-core_tema_negro.png"));

        // El acento va aparte del tema: en negro, violeta claro; en claro, el
        // violeta hondo. Los enlaces lo siguen.
        QQuickItem* message = paintedWith(window->contentItem(), QStringLiteral("modelMessage"), QStringLiteral("manual"));
        QVERIFY(message);
        QVERIFY(message->property("text").toString().contains(QStringLiteral("#7fd1b9")));
        window->setProperty("showSettings", true);
        QQuickItem* violet = nullptr;
        QTRY_VERIFY((violet = painted(window->contentItem(), QStringLiteral("settingsAccent_violet"))));
        QVERIFY(QMetaObject::invokeMethod(violet, "clicked"));
        QCOMPARE(m_settings.accent(), QStringLiteral("violet"));
        shot(QStringLiteral("hex-core_acento_ajustes_negro.png"));
        window->setProperty("showSettings", false);
        QTRY_VERIFY((message = paintedWith(window->contentItem(), QStringLiteral("modelMessage"), QStringLiteral("manual"))));
        QTRY_VERIFY(message->property("text").toString().contains(QStringLiteral("#b9a3ec")));
        shot(QStringLiteral("hex-core_acento_violeta_negro.png"));
        m_settings.setTheme(QStringLiteral("light"));
        QTRY_VERIFY(message->property("text").toString().contains(QStringLiteral("#7350c8")));
        shot(QStringLiteral("hex-core_acento_violeta_claro.png"));
    }

    // Un enlace de la respuesta se abre en el navegador; uno a un fichero del
    // equipo, no.
    void losEnlacesSeAbren() {
        hexui::installTranslation(QLocale("es"));
        UrlCatcher catcher;
        QDesktopServices::setUrlHandler(QStringLiteral("https"), &catcher, "open");
        QDesktopServices::setUrlHandler(QStringLiteral("file"), &catcher, "open");
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.start(m_settings.runtimePath(), m_settings.modelPath(), m_settings.engineArguments());
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        chat.send(QStringLiteral("El [manual](https://archive.org/details/applei_manual)."));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QQuickItem* answer = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT((answer = paintedWith(window->contentItem(), QStringLiteral("modelMessage"),
                                                       QStringLiteral("applei_manual"))), 5000);
        QVERIFY(QMetaObject::invokeMethod(answer, "linkActivated",
                                          Q_ARG(QString, QStringLiteral("https://archive.org/details/applei_manual"))));
        QVERIFY(QMetaObject::invokeMethod(answer, "linkActivated", Q_ARG(QString, QStringLiteral("file:///C:/Windows"))));
        QDesktopServices::unsetUrlHandler(QStringLiteral("https"));
        QDesktopServices::unsetUrlHandler(QStringLiteral("file"));
        QCOMPARE(catcher.urls, QList<QUrl>{QUrl(QStringLiteral("https://archive.org/details/applei_manual"))});
    }

    // El código va en su recuadro, con el lenguaje, sus colores y para copiarlo;
    // el texto de alrededor, aparte.
    void elCodigoVaEnSuRecuadro() {
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.start(m_settings.runtimePath(), m_settings.modelPath(), m_settings.engineArguments());
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        chat.send(QStringLiteral("Un ejemplo:\n\n```python\n# Saluda\ndef saluda(nombre):\n    return f\"Hola, {nombre}\" * 2\n"
                                 "```\n\nY en C:\n\n```c\n#include <stdio.h>\nint main(void) {\n    printf(\"%d\\n\", 42);\n"
                                 "    return 0;\n}\n```\n\nEso es todo."));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(painted(window->contentItem(), QStringLiteral("codeBlock")), 5000);
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("modelMessage"), QStringLiteral("Un ejemplo:")));
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("modelMessage"), QStringLiteral("Eso es todo.")));
        QVERIFY(!paintsIn(window->contentItem(), QStringLiteral("modelMessage"), QStringLiteral("saluda")));
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("codeLanguage"), QStringLiteral("python")));
        QQuickItem* code = paintedWith(window->contentItem(), QStringLiteral("codeText"), QStringLiteral("saluda"));
        QVERIFY(code);
        QVERIFY(code->property("text").toString().contains(QStringLiteral("color:#c3a6e0;\">def</span>")));

        QQuickItem* block = code->parentItem()->parentItem();
        QQuickItem* copy = painted(block, QStringLiteral("copyCode"));
        QVERIFY(copy);
        QVERIFY(QMetaObject::invokeMethod(copy, "clicked"));
        QCOMPARE(QGuiApplication::clipboard()->text(),
                 QStringLiteral("# Saluda\ndef saluda(nombre):\n    return f\"Hola, {nombre}\" * 2"));
        QVERIFY(paintsIn(block, QStringLiteral("codeNote"), QStringLiteral("Copiado")));

        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("messages"), "positionViewAtEnd"));
            QTest::qWait(200);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_codigo.png")));
        }
    }

    // Con un modelo que piensa aparece el selector junto a Enviar, y el
    // razonamiento sale plegado encima de la respuesta.
    void elPensamientoSeEligeYSeVeAparte() {
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        QObject* selector = window->findChild<QObject*>("thinking");
        QVERIFY(selector && !selector->property("visible").toBool());
        chat.start(m_settings.runtimePath(), m_settings.modelPath(), {"--bos", "<bos>", "--think", "--ctx", "30000"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY(selector->property("visible").toBool());
        // Apagado, el cerebro solo; elegido un nivel, su inicial al lado.
        QCOMPARE(selector->property("text").toString(), QString());
        QCOMPARE(selector->property("hint").toString(), QStringLiteral("Pensar: no"));
        const qreal round = selector->property("width").toReal();
        QCOMPARE(round, selector->property("height").toReal());
        m_settings.setThinking(1);
        QCOMPARE(selector->property("text").toString(), QStringLiteral("Ligero"));
        m_settings.setThinking(3);
        QCOMPARE(selector->property("text").toString(), QStringLiteral("Extremo"));
        m_settings.setThinking(2);
        QCOMPARE(selector->property("text").toString(), QStringLiteral("Moderado"));
        QCOMPARE(selector->property("hint").toString(), QStringLiteral("Pensar: moderado"));
        QVERIFY(selector->property("width").toReal() > round);
        QCOMPARE(chat.thinkingLevel(), 2);

        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(
            paintsIn(window->contentItem(), QStringLiteral("thinkingBlock"), QStringLiteral("cavilo{tope=2048")), 5000);
        QVERIFY(paints(window->contentItem(), QStringLiteral("▸  Razonamiento")));
        // La respuesta no lleva el razonamiento.
        QVERIFY(!paintsIn(window->contentItem(), QStringLiteral("modelMessage"), QStringLiteral("cavilo")));
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("modelMessage"), QStringLiteral("pre:")));

        // Se despliega al pulsarlo.
        QQuickItem* block =
            paintedWith(window->contentItem(), QStringLiteral("thinkingBlock"), QStringLiteral("cavilo"));
        QVERIFY(block && !block->property("open").toBool());
        QQuickItem* toggle = painted(block, QStringLiteral("thinkingToggle"));
        QVERIFY(toggle && QMetaObject::invokeMethod(toggle, "clicked"));
        QVERIFY(block->property("open").toBool());
        QVERIFY(paints(window->contentItem(), QStringLiteral("▾  Razonamiento")));
        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_pensamiento.png")));
        }
    }

    void siElMotorFallaSeVeElMotivo() {
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        QCOMPARE(engine.rootObjects().size(), 1);
        chat.start(QStringLiteral("no-existe-este-runtime"), QStringLiteral("modelo.hnf"));
        QTRY_VERIFY_WITH_TIMEOUT(textOf(engine.rootObjects().first(), "status").startsWith("Error: No se pudo lanzar"), 5000);
    }
};

QTEST_MAIN(MainWindowTest)
#include "test_main_window.moc"
