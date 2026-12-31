// Lo común a las pruebas de la ventana principal (test_main_window_*.cpp):
// buscar lo pintado por nombre, los ajustes de partida y los servidores de mentira.
#pragma once

#include <QClipboard>
#include <QColor>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDir>
#include <QGuiApplication>
#include <QImage>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

#include "backend.hpp"
#include "desk_home.hpp"
#include "desktop_entry.hpp"
#include "hexcore/app_updater.hpp"
#include "hexcore/chat_session.hpp"
#include "hexcore/conversation_store.hpp"
#include "hexcore/engine_manager.hpp"
#include "hexcore/memory/memory_service.hpp"
#include "hexcore/memory/memory_store.hpp"
#include "hexcore/remote/remote_server.hpp"

using hexcore::ChatSession;

// Una ruta absoluta en este sistema: las pruebas corren en Windows y en Linux.
QString absolute(const QString& rest);

// Un sitio de ficheros de mentira en este equipo, para el catálogo de modelos.
class ModelSite : public QTcpServer {
public:
    QHash<QByteArray, QByteArray> files;
    ModelSite();
    QString url(const QString& path) const;
};

// Recoge las direcciones que la ventana manda abrir fuera, en vez de abrirlas.
class UrlCatcher : public QObject {
    Q_OBJECT
public:
    QList<QUrl> urls;
    Q_INVOKABLE void open(const QUrl& url) { urls.append(url); }
};

// Base de cada clase de prueba: sus casos llaman a esto sin prefijo.
class WindowTestBase : public QObject {
    Q_OBJECT
protected:
    static QString textOf(QObject* root, const char* name);
    // Recorre lo que se pinta (el árbol visual): los elementos de una lista no
    // cuelgan de ella como objetos, solo como hijos visuales.
    static bool paints(QQuickItem* item, const QString& text);
    // Hay pintado un elemento con ese nombre cuyo texto contiene eso.
    static QQuickItem* paintedWith(QQuickItem* item, const QString& name, const QString& fragment);
    static bool paintsIn(QQuickItem* item, const QString& name, const QString& fragment);
    // Un elemento pintado con ese nombre y, si se pide, ese título.
    static QQuickItem* painted(QQuickItem* item, const QString& name, const QString& title = {});
    // Uno de los elementos con ese nombre que se ve (cada mensaje lleva los suyos).
    static QQuickItem* shown(QQuickItem* item, const QString& name);
    // Las páginas de Ajustes se crean al entrar en ellas: entra en esas (por
    // su número en `sections` de Main.qml) y deja la ventana como estaba,
    // para poder buscar después lo que tienen dentro.
    static void visitSettings(QQuickWindow* window, std::initializer_list<int> pages) {
        const bool open = window->property("showSettings").toBool();
        const int at = window->property("settingsSection").toInt();
        window->setProperty("showSettings", true);
        for (int page : pages)
            window->setProperty("settingsSection", page);
        window->setProperty("settingsSection", at);
        window->setProperty("showSettings", open);
    }

    // Lo que hacía el init() del fichero único: cada clase lo llama desde el suyo,
    // para que ningún caso herede los ajustes que tocó el anterior.
    void resetSettings();

    // Ajustes con motor y modelo elegidos, como tras configurar la aplicación.
    hexcore::Settings m_settings;
};
