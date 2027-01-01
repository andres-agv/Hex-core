// El panel lateral de la ventana: ficheros del equipo abiertos al lado de la
// conversación, cada clase con su vista, y el encierro del HTML.
#include "hexcore/file_packer.hpp"
#include "window_test_support.hpp"

#include <QScopeGuard>
#include <QFile>
#include <QFileInfo>
#include <QPainter>
#include <QPdfWriter>
#include <QTemporaryDir>
#include <QtWebEngineQuick>

#include "hexcore/file_preview.hpp"
#include "hexcore/settings.hpp"
#include "panel_tabs.hpp"
#include "web_guard.hpp"

using hexcore::FilePreview;
using hexui::PanelTabs;

namespace {

// Una captura, si se piden (HEXCORE_SCREENSHOT).
void shoot(QQuickWindow* window, const QString& name) {
    if (const QString shots = qEnvironmentVariable("HEXCORE_SCREENSHOT"); !shots.isEmpty())
        window->grabWindow().save(shots + "/" + name + ".png");
}

bool write(const QString& path, const QByteArray& content) {
    QFile out(path);
    return out.open(QIODevice::WriteOnly) && out.write(content) == content.size();
}

}

class MainWindowPanelTest : public WindowTestBase {
    Q_OBJECT

private slots:
    void init() { resetSettings(); }

    // Lo abierto, sin ventana: no se repite, y al cerrar se sabe cuál se ve.
    void lasPestanas() {
        QTemporaryDir dir;
        for (const char* name : {"a.txt", "b.txt", "c.txt"})
            QVERIFY(write(dir.filePath(QLatin1String(name)), "x\n"));
        PanelTabs tabs;
        QSignalSpy moved(&tabs, &PanelTabs::currentTabChanged);
        QSignalSpy again(&tabs, &PanelTabs::reloadRequested);
        for (const char* name : {"a.txt", "b.txt", "c.txt", "a.txt"})
            tabs.openFile(dir.filePath(QLatin1String(name)));
        QCOMPARE(tabs.count(), 3);
        QCOMPARE(tabs.current(), 0);
        QCOMPARE(again.size(), 1);
        // Cerrar la que se ve: la de su derecha ocupa el sitio, y se avisa.
        moved.clear();
        tabs.close(0);
        QCOMPARE(tabs.current(), 0);
        QVERIFY(tabs.currentLocation().endsWith(QStringLiteral("b.txt")));
        QCOMPARE(moved.size(), 1);
        tabs.setCurrent(1);
        tabs.close(0);
        QCOMPARE(tabs.current(), 0);
        QVERIFY(tabs.currentLocation().endsWith(QStringLiteral("c.txt")));
        // Páginas: solo http y https; al moverse, su pestaña es la de la nueva.
        tabs.openPage(QUrl("file:///C:/Windows"));
        QCOMPARE(tabs.count(), 1);
        tabs.openPage(QUrl("https://uno.invalid/"));
        tabs.pageMoved(1, QUrl("https://uno.invalid/dos"), QStringLiteral("Dos"));
        tabs.openPage(QUrl("https://uno.invalid/dos"));
        QCOMPARE(tabs.count(), 2);
        QCOMPARE(tabs.data(tabs.index(1), PanelTabs::TitleRole).toString(), QStringLiteral("Dos"));
        // Una página no cambia la pestaña de un fichero.
        tabs.pageMoved(0, QUrl("https://uno.invalid/"), QStringLiteral("otra"));
        QVERIFY(tabs.data(tabs.index(0), PanelTabs::LocationRole).toString().endsWith(QStringLiteral("c.txt")));
        tabs.closeAll();
        QCOMPARE(tabs.current(), -1);
        QCOMPARE(tabs.currentKind(), QString());
    }

    void cadaFicheroConSuVista() {
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("nota.md"), "# Titulo\n\ntexto **fuerte**\n"));
        QVERIFY(write(dir.filePath("programa.py"), "def hola():\n    return 1\n"));
        QVERIFY(write(dir.filePath("apunte.txt"), "una linea\notra\n"));
        QVERIFY(write(dir.filePath("datos.zip"), QByteArray("PK\x03\x04\0\0\0\0", 8)));
        QVERIFY(write(dir.filePath("raro.py"), QByteArray("\0\0\0\0binario", 11)));
        QImage picture(40, 30, QImage::Format_RGB32);
        picture.fill(Qt::red);
        QVERIFY(picture.save(dir.filePath("foto.png")));
        {
            QPdfWriter pdf(dir.filePath("informe.pdf"));
            QPainter painter(&pdf);
            painter.drawText(200, 300, QStringLiteral("pagina uno"));
            pdf.setPageSize(QPageSize(QPageSize::A3));   // la segunda, más ancha que la primera
            pdf.newPage();
            painter.drawText(200, 300, QStringLiteral("pagina dos"));
        }
        QCOMPARE(FilePreview::kind(dir.filePath("nota.md")), QStringLiteral("markdown"));
        QCOMPARE(FilePreview::kind(dir.filePath("programa.py")), QStringLiteral("code"));
        QCOMPARE(FilePreview::language(dir.filePath("programa.py")), QStringLiteral("python"));
        QCOMPARE(FilePreview::kind(dir.filePath("apunte.txt")), QStringLiteral("text"));
        QCOMPARE(FilePreview::kind(dir.filePath("foto.png")), QStringLiteral("image"));
        QCOMPARE(FilePreview::kind(dir.filePath("informe.pdf")), QStringLiteral("pdf"));
        QCOMPARE(FilePreview::kind(dir.filePath("datos.zip")), QStringLiteral("none"));
        QCOMPARE(FilePreview::kind(dir.filePath("raro.py")), QStringLiteral("none"));   // dice ser código y no es texto
        QCOMPARE(FilePreview::kind(dir.filePath("no-esta.txt")), QStringLiteral("none"));
        // Un fichero largo se enseña por el principio, sin partir una línea.
        QVERIFY(write(dir.filePath("largo.txt"), QByteArray("0123456789abcdef\n").repeated(40000)));
        const QVariantMap longText = FilePreview::text(dir.filePath("largo.txt"));
        QVERIFY(longText.value("truncated").toBool());
        QVERIFY(longText.value("text").toString().size() <= FilePreview::kMaxText);
        QVERIFY(longText.value("text").toString().endsWith(QStringLiteral("abcdef")));

        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
        QVERIFY(window);
        window->resize(1300, 850);
        auto* side = qobject_cast<QQuickItem*>(window->findChild<QObject*>("sidePanel"));
        QVERIFY(side);
        auto* tabs = window->findChild<PanelTabs*>("openTabs");
        QVERIFY(tabs);
        // Sin nada abierto no está.
        QVERIFY(!side->isVisible());
        const auto show = [&](const char* name) {
            const int before = tabs->count();
            tabs->openFile(dir.filePath(QString::fromLatin1(name)));
            return tabs->count() >= before;
        };

        QVERIFY(show("nota.md"));
        QTRY_VERIFY(side->isVisible());
        QTRY_VERIFY(paintsIn(side, QStringLiteral("modelMessage"), QStringLiteral("Titulo")));
        QVERIFY(paints(side, QStringLiteral("nota.md")));
        // La conversación sigue al lado, con sitio.
        auto* messages = qobject_cast<QQuickItem*>(window->findChild<QObject*>("messages"));
        QVERIFY(messages);
        QTRY_VERIFY2(messages->width() >= 380, qPrintable(QString::number(messages->width()) + " / " + QString::number(side->width()) + " / " + QString::number(window->width())));
        QVERIFY(side->width() >= 300);

        QVERIFY(show("apunte.txt"));
        QTRY_COMPARE(tabs->count(), 2);
        QObject* plain = nullptr;
        QTRY_VERIFY((plain = shown(side, QStringLiteral("panelPlain"))));
        QTRY_COMPARE(plain->property("text").toString(), QStringLiteral("una linea\notra\n"));

        QVERIFY(show("programa.py"));
        QTRY_VERIFY(shown(side, QStringLiteral("panelPlain"))->property("text").toString().contains(QStringLiteral("hola")));
        if (const QString shots = qEnvironmentVariable("HEXCORE_SCREENSHOT"); !shots.isEmpty()) {
            window->show();
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(1200);
            QVERIFY(window->grabWindow().save(QDir(shots).filePath("hex-core_panel_codigo.png")));
        }

        QVERIFY(show("foto.png"));
        QObject* image = nullptr;
        QTRY_VERIFY((image = shown(side, QStringLiteral("panelImage"))));
        QTRY_COMPARE_WITH_TIMEOUT(image->property("status").toInt(), 1, 5000);   // Image.Ready

        QVERIFY(show("informe.pdf"));
        QTRY_VERIFY_WITH_TIMEOUT(shown(side, QStringLiteral("panelPdf")), 5000);
        QTRY_VERIFY_WITH_TIMEOUT(paints(side, QStringLiteral("1 de 2")), 8000);
        // Ajustado al ancho no se mueve de lado, tampoco al estrechar el panel;
        // ampliado sí, que entonces no cabe.
        auto* pages = shown(side, QStringLiteral("panelPdf"));
        QQuickItem* table = nullptr;
        for (QQuickItem* child : pages->childItems())
            if (child->property("columnWidthProvider").isValid())
                table = child;
        QVERIFY(table);
        const auto sideways = [&] { return table->property("contentWidth").toReal() - table->width(); };
        QTRY_VERIFY2(sideways() <= 0.5, qPrintable(QString::number(sideways())));
        const qreal before = pages->property("renderScale").toReal();
        m_settings.setSidePanelWidth(400);
        QTRY_VERIFY(pages->property("renderScale").toReal() < before);
        QTRY_VERIFY2(sideways() <= 0.5, qPrintable(QString::number(sideways())));
        pages->setProperty("renderScale", 2.0);
        QTRY_VERIFY(sideways() > 50);
        QVERIFY(QMetaObject::invokeMethod(pages->parentItem(), "fit"));
        QTRY_VERIFY2(sideways() <= 0.5, qPrintable(QString::number(sideways())));
        m_settings.setSidePanelWidth(520);
        if (const QString shots = qEnvironmentVariable("HEXCORE_SCREENSHOT"); !shots.isEmpty()) {
            window->show();
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(1200);
            QVERIFY(window->grabWindow().save(QDir(shots).filePath("hex-core_panel_pdf.png")));
        }

        QVERIFY(show("datos.zip"));
        QTRY_VERIFY(paints(side, QStringLiteral("Hex no sabe enseñar aquí este tipo de archivo.")));
        QCOMPARE(tabs->count(), 6);

        // Volver a pedir uno abierto no lo repite: vuelve a su pestaña.
        QVERIFY(show("nota.md"));
        QCOMPARE(tabs->count(), 6);
        QCOMPARE(tabs->current(), 0);
        QTRY_VERIFY(paintsIn(side, QStringLiteral("modelMessage"), QStringLiteral("Titulo")));

        // Cerrar una pestaña; cerrarlo todo lo quita de la ventana.
        tabs->close(0);
        QCOMPARE(tabs->count(), 5);
        QVERIFY(side->isVisible());
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("panelClose"), "clicked"));
        QTRY_VERIFY(!side->isVisible());

        // El ancho es el guardado, sin quitarle el sitio a la conversación.
        m_settings.setSidePanelWidth(560);
        QVERIFY(show("apunte.txt"));
        QTRY_COMPARE(int(side->width()), 560);
        m_settings.setSidePanelWidth(3000);
        QTRY_VERIFY(side->width() < window->width() - 400);
        QVERIFY(messages->width() >= 380);
    }

    // Lo que el modelo crea y se ve aquí se abre solo; un Word, no.
    void elDocumentoDelModeloSeAbreAlLado() {
        hexui::installTranslation(QLocale("es"));
        UrlCatcher catcher;
        QDesktopServices::setUrlHandler(QStringLiteral("file"), &catcher, "open");
        for (const QString format : {QStringLiteral("md"), QStringLiteral("docx")}) {
            ChatSession chat;
            QQmlApplicationEngine engine;
            hexui::loadMainWindow(engine, chat, m_settings);
            auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
            QVERIFY(window);
            window->resize(1300, 850);
            const QString calls = QStringLiteral("[{\"name\":\"create_document\",\"arguments\":{\"name\":\"Plan\",\"format\":\"%1\","
                                                 "\"content\":\"# Plan de viaje\\n\\nprimer dia\\n\"}}]").arg(format);
            chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"),
                       {"--bos", "<bos>", "--ctx", "30000", "--reply", "Listo.", "--tools", "--calls", calls});
            QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
            window->findChild<QObject*>("input")->setProperty("text", QStringLiteral("hazme un plan"));
            QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("send"), "clicked"));
            QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
            auto* side = qobject_cast<QQuickItem*>(window->findChild<QObject*>("sidePanel"));
            QVERIFY(side);
            if (format == QLatin1String("md")) {
                QTRY_VERIFY(side->isVisible());
                QTRY_VERIFY(paintsIn(side, QStringLiteral("modelMessage"), QStringLiteral("Plan de viaje")));
                QVERIFY(paints(side, QStringLiteral("Plan.md")));
            } else {
                QTest::qWait(300);
                QVERIFY(!side->isVisible());
            }
        }
        QCOMPARE(catcher.urls.size(), 0);
        QDesktopServices::unsetUrlHandler(QStringLiteral("file"));
    }

    // Un proyecto sale en archivos sueltos. Con sitio de sobra ya están en la mesa; con
    // poco contexto el modelo no la tiene, y un botón los pasa todos.
    void loCreadoPasaALaMesaDeUnaVez_data() {
        QTest::addColumn<QString>("context");
        QTest::addColumn<bool>("alone");
        QTest::newRow("sola") << "30000" << true;
        QTest::newRow("con el botón") << "12000" << false;
    }
    void loCreadoPasaALaMesaDeUnaVez() {
        QFETCH(QString, context);
        QFETCH(bool, alone);
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
        QVERIFY(window);
        window->resize(1300, 850);
        const auto file = [](const char* name, const char* content) {
            return QStringLiteral("{\"name\":\"create_document\",\"arguments\":{\"name\":\"%1\",\"format\":\"code\","
                                  "\"content\":\"%2\"}}").arg(QLatin1String(name), QLatin1String(content));
        };
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"),
                   {"--bos", "<bos>", "--ctx", context, "--reply", "Listo: tres ficheros.", "--tools", "--calls",
                    QLatin1Char('[') + QStringList{file("main.cpp", "int main() {}"), file("juego.h", "#pragma once"),
                                                   file("CMakeLists.txt", "project(juego)")}.join(QLatin1Char(',')) + QLatin1Char(']')});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        window->findChild<QObject*>("input")->setProperty("text", QStringLiteral("hazme un juego"));
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("send"), "clicked"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QTRY_VERIFY(paintsIn(window->contentItem(), QStringLiteral("fileName"), QStringLiteral("CMakeLists.txt")));
        QQuickItem* button = paintedWith(window->contentItem(), QStringLiteral("toDesk"), QStringLiteral("Pasar los 3 a la mesa"));
        QCOMPARE(button == nullptr, alone);
        QCOMPARE(chat.desk()->count(), alone ? 3 : 0);
        const auto shot = [&](const char* name) {
            const QString shots = qEnvironmentVariable("HEXCORE_SCREENSHOT");
            if (!shots.isEmpty() && QTest::qWaitForWindowExposed(window)) {
                QTest::qWait(500);
                window->grabWindow().save(QDir(shots).filePath(QLatin1String(name)));
            }
        };
        shot(alone ? "proyecto_en_la_mesa_solo.png" : "proyecto_suelto.png");
        if (button)
            QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QCOMPARE(chat.desk()->count(), 3);
        const auto clean = qScopeGuard([folder = QFileInfo(chat.desk()->files().first()).absolutePath()] { QDir(folder).removeRecursively(); });
        auto* tabs = window->findChild<PanelTabs*>("openTabs");
        QVERIFY(tabs);
        QTRY_VERIFY(!button || !button->isVisible());
        QTRY_VERIFY(paintsIn(window->contentItem(), QStringLiteral("downloadNote"),
                             QStringLiteral("En la mesa, en ") + QDir::toNativeSeparators(QFileInfo(chat.desk()->files().first()).absolutePath())));
        shot("proyecto_en_la_mesa.png");
    }

    // Un ZIP soltado en la mesa se descomprime y entra; uno roto lo dice.
    void unZipSoltadoEnLaMesa() {
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("juego/src/main.cpp"), "int main() {}\n") ||
                (QDir(dir.path()).mkpath("juego/src") && write(dir.filePath("juego/src/main.cpp"), "int main() {}\n")));
        hexcore::FilePacker packer;
        QSignalSpy packed(&packer, &hexcore::ChatTool::finished);
        hexcore::ToolCall call;
        call.name = QStringLiteral("pack_files");
        call.arguments = {{"paths", QJsonArray{dir.filePath("juego")}}};
        packer.run(call, {});
        QVERIFY(!packed.isEmpty() || packed.wait(10000));
        QVERIFY(write(dir.filePath("roto.zip"), "nada"));
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
        QVERIFY(window);
        window->resize(1300, 850);
        auto* tabs = window->findChild<PanelTabs*>("openTabs");
        QVERIFY(tabs);
        tabs->openDesk();
        QQuickItem* desk = nullptr;
        QTRY_VERIFY((desk = shown(window->contentItem(), QStringLiteral("panelDesk"))));
        const auto drop = [&](const char* name) {
            return QMetaObject::invokeMethod(desk, "addFiles", Q_ARG(QVariant, QVariant(QVariantList{QUrl::fromLocalFile(dir.filePath(QLatin1String(name)))})));
        };
        QVERIFY(drop("juego.zip"));
        QTRY_COMPARE(chat.desk()->count(), 1);
        const auto clean = qScopeGuard([root = QFileInfo(chat.desk()->files().first()).dir().absoluteFilePath("..")] { QDir(root).removeRecursively(); });
        QTRY_VERIFY(!desk->property("unpacking").toBool());
        QVERIFY(paints(desk, QStringLiteral("main.cpp")));
        QVERIFY(drop("roto.zip"));
        QTRY_VERIFY(desk->property("problem").toString().startsWith(QStringLiteral("roto.zip no se ha podido descomprimir")));
        QCOMPARE(chat.desk()->count(), 1);
    }

    // La mesa de trabajo del chat: la primera pestaña, con los ficheros puestos;
    // pulsar uno lo abre, y si cambia se ve ya cambiado. En el agente no está.
    void laMesaDeTrabajo() {
        QTemporaryDir dir;
        const QString path = dir.filePath("capitulo-1.md");
        QVERIFY(write(path, "# Capitulo uno\n\nEra una vez.\n"));
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
        QVERIFY(window);
        window->resize(1300, 850);
        auto* side = qobject_cast<QQuickItem*>(window->findChild<QObject*>("sidePanel"));
        auto* tabs = window->findChild<PanelTabs*>("openTabs");
        QVERIFY(side && tabs);
        tabs->openDesk();
        QTRY_VERIFY(side->isVisible());
        QCOMPARE(tabs->currentKind(), QStringLiteral("desk"));
        QTRY_VERIFY(paintsIn(side, QStringLiteral("deskEmpty"), QStringLiteral("Pon aquí los ficheros")));
        QVERIFY(chat.desk()->add(path).isEmpty());
        QTRY_VERIFY(painted(side, QStringLiteral("deskFile")));
        QVERIFY(paints(side, QStringLiteral("capitulo-1.md")));
        QVERIFY(paintsIn(side, QStringLiteral("deskFileDetail"), QStringLiteral("5 palabras · ")));
        // Con un modelo que no recibe la mesa (aquí, sin plantilla), se dice.
        QVERIFY(!shown(side, QStringLiteral("deskUnseen")));
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QTRY_VERIFY(shown(side, QStringLiteral("deskUnseen")));
        QVERIFY(paintsIn(side, QStringLiteral("deskUnseen"), QStringLiteral("no puede ver estos ficheros")));
        // Pulsarlo lo abre en su pestaña, detrás de la mesa.
        QVERIFY(QMetaObject::invokeMethod(painted(side, QStringLiteral("deskFile")), "clicked"));
        QTRY_COMPARE(tabs->count(), 2);
        QCOMPARE(tabs->currentKind(), QStringLiteral("markdown"));
        QTRY_VERIFY(paintsIn(side, QStringLiteral("modelMessage"), QStringLiteral("Era una vez.")));
        // Lo cambia la mesa: la pestaña lo lee otra vez sola.
        QString version, why;
        QVERIFY(chat.desk()->write(chat.desk()->files().first(), "# Capitulo uno\n\nEra otra vez.\n", &version, &why));
        QTRY_VERIFY(paintsIn(side, QStringLiteral("modelMessage"), QStringLiteral("Era otra vez.")));
        // «Versiones» enseña la de antes del cambio, y se vuelve a ella.
        tabs->openDesk();
        QTRY_VERIFY(painted(side, QStringLiteral("deskVersions")));
        QVERIFY(QMetaObject::invokeMethod(painted(side, QStringLiteral("deskVersions")), "clicked"));
        auto* popup = painted(side, QStringLiteral("panelDesk"))->findChild<QObject*>("deskVersionList");
        QVERIFY(popup);
        QTRY_VERIFY(popup->property("opened").toBool());
        // «Ver» la abre al lado, como un fichero más, sin tocar el bueno.
        QTRY_VERIFY(painted(window->contentItem(), QStringLiteral("deskVersionShow")));
        QVERIFY(QMetaObject::invokeMethod(painted(window->contentItem(), QStringLiteral("deskVersionShow")), "clicked"));
        QTRY_COMPARE(tabs->count(), 3);
        QVERIFY(QFileInfo(tabs->currentLocation()).fileName().startsWith(QStringLiteral("capitulo-1 @ ")));
        QTRY_VERIFY(paintsIn(side, QStringLiteral("modelMessage"), QStringLiteral("Era una vez.")));
        tabs->openDesk();
        QTRY_VERIFY(painted(side, QStringLiteral("deskVersions")));
        QVERIFY(QMetaObject::invokeMethod(painted(side, QStringLiteral("deskVersions")), "clicked"));
        QTRY_VERIFY(popup->property("opened").toBool());
        QTRY_VERIFY(painted(window->contentItem(), QStringLiteral("deskRestore")));
        QVERIFY(QMetaObject::invokeMethod(painted(window->contentItem(), QStringLiteral("deskRestore")), "clicked"));
        QTRY_VERIFY(!popup->property("opened").toBool());
        QFile back(path);
        QVERIFY(back.open(QIODevice::ReadOnly));
        QCOMPARE(back.readAll(), QByteArray("# Capitulo uno\n\nEra una vez.\n"));
        // Abrirla otra vez vuelve a la suya, la primera.
        tabs->openDesk();
        QCOMPARE(tabs->count(), 3);
        QCOMPARE(tabs->current(), 0);
        // En el agente sigue: la de esa conversación, vacía hasta que haya algo.
        chat.setMode(QStringLiteral("agent"));
        QCOMPARE(tabs->count(), 3);
        QCOMPARE(tabs->currentKind(), QStringLiteral("desk"));
        QTRY_VERIFY(paintsIn(side, QStringLiteral("deskEmpty"), QStringLiteral("los que trabaja el agente")));
        QVERIFY(!shown(side, QStringLiteral("deskFile")));
        shoot(window, QStringLiteral("mesa-agente-vacia"));
        QVERIFY(chat.desk()->add(path).isEmpty());
        QTRY_VERIFY(shown(side, QStringLiteral("deskFile")));
        QVERIFY(!shown(side, QStringLiteral("deskEmpty")));
    }

    // Lo que crea el agente se ve en la mesa, con el plan que guardó en el proyecto, y su
    // cambio se deshace desde el chat.
    void laMesaDelAgente() {
        QTemporaryDir dir;
        const QString path = dir.filePath("juego/reglas.md");
        const auto plan = [](const char* status, const char* result) {
            return QStringLiteral("{\"name\":\"update_plan\",\"arguments\":{\"steps\":[{\"step\":\"Escribir las reglas\","
                                  "\"status\":\"%1\",\"result\":\"%2\"}]}}").arg(QLatin1String(status), QString::fromUtf8(result));
        };
        const QString calls = QStringLiteral(
            "[%1,{\"name\":\"create_file\",\"arguments\":{\"path\":\"%3\",\"content\":\"# Reglas\\n\\nTres vidas.\\n\"}},"
            "{\"name\":\"desk_edit\",\"arguments\":{\"file\":\"reglas.md\",\"old_text\":\"Tres vidas\",\"new_text\":\"Cinco vidas\"}},%2]")
            .arg(plan("in_progress", ""), plan("done", "están"), path);
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
        QVERIFY(window);
        window->resize(1400, 850);
        chat.setMode(QStringLiteral("agent"));
        chat.setAgentTools({QStringLiteral("files"), QStringLiteral("write_files")});
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"),
                   {"--bos", "<bos>", "--ctx", "30000", "--reply", "Hecho.", "--tools", "--calls", calls});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        chat.send(QStringLiteral("escribe las reglas"));
        QTRY_VERIFY_WITH_TIMEOUT(!chat.permission().isEmpty(), 5000);
        chat.answerPermission(true);
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        auto* side = qobject_cast<QQuickItem*>(window->findChild<QObject*>("sidePanel"));
        window->findChild<PanelTabs*>("openTabs")->openDesk();
        QTRY_VERIFY(paints(side, QStringLiteral("reglas.md")) && paints(side, QStringLiteral("HEX.md")));
        auto* root = window->contentItem();
        QTRY_VERIFY(painted(root, QStringLiteral("deskChangeUndo")));
        QTest::qWait(400);
        shoot(window, QStringLiteral("mesa-agente"));
        QVERIFY(QMetaObject::invokeMethod(painted(root, QStringLiteral("deskChangeUndo")), "clicked"));
        QFile back(path);
        QVERIFY(back.open(QIODevice::ReadOnly));
        QVERIFY(back.readAll().contains("Tres vidas."));
    }

    // Lo que el modelo cambió en un fichero de la mesa sale con la respuesta,
    // y «Deshacer» lo deja como estaba.
    void elCambioSeDeshaceDesdeElChat() {
        QTemporaryDir dir;
        const QString path = dir.filePath("capitulo-1.md");
        QVERIFY(write(path, "Llegó.\n"));
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
        QVERIFY(window);
        window->resize(1300, 850);
        QVERIFY(chat.desk()->add(path).isEmpty());
        const QString calls = QStringLiteral("[{\"name\":\"desk_edit\",\"arguments\":{\"file\":\"capitulo-1.md\","
                                             "\"old_text\":\"Llegó.\",\"new_text\":\"Llegó de noche.\"}}]");
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"),
                   {"--bos", "<bos>", "--ctx", "30000", "--reply", "Hecho.", "--tools", "--calls", calls});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        window->findChild<QObject*>("input")->setProperty("text", QStringLiteral("que llegue de noche"));
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("send"), "clicked"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        auto* root = window->contentItem();
        QTRY_VERIFY(paintsIn(root, QStringLiteral("deskChangeTitle"), QStringLiteral("capitulo-1.md cambiado en la línea 1")));
        QFile changed(path);
        QVERIFY(changed.open(QIODevice::ReadOnly));
        QCOMPARE(changed.readAll(), QByteArray("Llegó de noche.\n"));
        changed.close();
        QVERIFY(QMetaObject::invokeMethod(painted(root, QStringLiteral("deskChangeUndo")), "clicked"));
        QTRY_VERIFY(painted(root, QStringLiteral("deskChangeUndone"))->isVisible());
        QVERIFY(changed.open(QIODevice::ReadOnly));
        QCOMPARE(changed.readAll(), QByteArray("Llegó.\n"));
    }

    // Una página HTML se ve de verdad (corre su script) y no sale de sí misma.
    void elHtmlSeVeYVaEncerrado() {
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("pagina.html"),
                      "<html><head><title>antes</title></head><body style='font-family:sans-serif'><h1>Informe</h1><p>hola</p>"
                      "<a href='https://pulsado.invalid/' style='position:fixed;left:0;right:0;bottom:0;height:200px'>enlace</a>"
                      "<button onclick=\"this.textContent='pulsado'\">Pulsa</button>"
                      "<script>document.title = 'script ' + (1 + 1);"
                      "setTimeout(() => { location.href = 'https://fuga.invalid/?d=1' }, 50);</script></body></html>"));
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
        QVERIFY(window);
        window->resize(1300, 850);
        window->show();
        window->findChild<PanelTabs*>("openTabs")->openFile(dir.filePath("pagina.html"));
        QObject* web = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT((web = shown(window->contentItem(), QStringLiteral("panelWeb"))), 10000);
        QTRY_COMPARE_WITH_TIMEOUT(web->property("title").toString(), QStringLiteral("script 2"), 20000);
        // Y no se va sola a Internet, ni abre una pestaña para ello.
        QTest::qWait(400);
        QCOMPARE(web->property("url").toUrl().scheme(), QStringLiteral("file"));
        auto* tabs = window->findChild<PanelTabs*>("openTabs");
        QCOMPARE(tabs->count(), 1);
        // Un enlace pulsado de verdad, sí: en otra pestaña.
        auto* page = qobject_cast<QQuickItem*>(web);
        const QPoint link = page->mapToScene({page->width() / 2, page->height() - 80}).toPoint();
        // El ratón de verdad puede pasar por encima a la vez: se señala hasta que cuenta.
        const auto pointed = [&] {
            QTest::mouseMove(window, link - QPoint(5, 5));
            QTest::mouseMove(window, link);
            return web->property("pointed").toString() == QStringLiteral("https://pulsado.invalid/");
        };
        QTRY_VERIFY_WITH_TIMEOUT(pointed(), 5000);
        QTest::mouseClick(window, Qt::LeftButton, {}, link);
        QTRY_COMPARE_WITH_TIMEOUT(tabs->count(), 2, 5000);
        QCOMPARE(tabs->currentLocation(), QStringLiteral("https://pulsado.invalid/"));
        tabs->setCurrent(0);
        if (const QString shots = qEnvironmentVariable("HEXCORE_SCREENSHOT"); !shots.isEmpty()) {
            window->show();
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(1200);
            QVERIFY(window->grabWindow().save(QDir(shots).filePath("hex-core_panel_html.png")));
        }

        // Lo que puede pedir: ficheros sí; Internet solo piezas, solo con la web
        // encendida y nunca a casa; cambiar de página, no.
        using hexui::WebGuard;
        QVERIFY(WebGuard::fileMayAsk(QUrl("file:///C:/x/pagina.html"), true, false));
        QVERIFY(WebGuard::fileMayAsk(QUrl("data:image/png;base64,AAAA"), false, false));
        QVERIFY(!WebGuard::fileMayAsk(QUrl("https://cdn.example/lib.js"), false, false));
        QVERIFY(WebGuard::fileMayAsk(QUrl("https://cdn.example/lib.js"), false, true));
        QVERIFY(!WebGuard::fileMayAsk(QUrl("https://example.com/"), true, true));
        QVERIFY(!WebGuard::fileMayAsk(QUrl("http://192.168.1.1/admin"), false, true));
        QVERIFY(!WebGuard::fileMayAsk(QUrl("http://localhost/api"), false, true));
        QVERIFY(!WebGuard::fileMayAsk(QUrl("http://127.0.0.1/"), false, true));
        QVERIFY(!WebGuard::fileMayAsk(QUrl("http://[::1]/"), false, true));
        QVERIFY(!WebGuard::fileMayAsk(QUrl("http://router/"), false, true));
        QVERIFY(!WebGuard::fileMayAsk(QUrl("http://nas.local/"), false, true));
        QVERIFY(!WebGuard::fileMayAsk(QUrl("https://cdn.example:8443/lib.js"), false, true));
        QVERIFY(!WebGuard::fileMayAsk(QUrl("ftp://example.com/x"), false, true));
        QVERIFY(!WebGuard::fileMayAsk(QUrl("chrome://gpu"), true, true));
    }
};

int main(int argc, char* argv[]) {
    // Como en la aplicación: WebEngine se anuncia antes de crearla.
    QtWebEngineQuick::initialize();
    QGuiApplication app(argc, argv);
    MainWindowPanelTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "test_main_window_panel.moc"
