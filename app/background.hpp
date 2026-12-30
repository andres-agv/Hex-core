#pragma once

#include <QDir>
#include <QLocalServer>
#include <QObject>
#include <QPointer>
#include <QQuickWindow>
#include <QTimer>

#include "hexcore/notices.hpp"
#include "hexcore/settings.hpp"

class QAction;
class QMenu;
class QSystemTrayIcon;

namespace hexui {

// Hex en segundo plano. Si los ajustes lo dicen (`keepInBackground`), cerrar
// la ventana la esconde y Hex sigue (el móvil, el motor prestado, el modelo
// cargado); su icono junto al reloj la vuelve a abrir o sale de Hex. Sin
// bandeja del sistema (GNOME sin extensión), la ventana se minimiza. Otro Hex
// abierto con la misma carpeta de datos le pide que enseñe la ventana
// (`askToShow`) y se va.
//
// También enseña los avisos de Hex (`notify`) y dice cuándo se usa la ventana.
class Background : public QObject {
    Q_OBJECT

public:
    Background(QQuickWindow* window, hexcore::Settings& settings, const QString& serverName,
               QObject* parent = nullptr);
    ~Background() override;

    // El nombre del canal entre dos Hex de la misma carpeta de datos.
    static QString serverName(const QDir& data);
    // Desde el segundo Hex: pide al primero que enseñe su ventana. Devuelve si
    // lo recibió.
    static bool askToShow(const QString& serverName);

    // La ventana, delante y con el foco.
    void show();
    // Si hay icono junto al reloj.
    bool hasTray() const { return m_tray != nullptr; }
    // Un aviso por el sistema. Con la ventana delante, solo los de los
    // observadores: lo demás ya se está viendo. Pulsarlo la abre por donde toca
    // (`openNotice` de Main.qml). Devuelve si lo enseñó.
    bool notify(const hexcore::Notice& notice);

signals:
    // La persona ha tocado la ventana (el teclado, el ratón, la rueda).
    void used();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void retranslate();
    // Abre la ventana por lo que decía el último aviso.
    void openNotice();

    QPointer<QQuickWindow> m_window;
    hexcore::Settings& m_settings;
    QLocalServer m_server;
    QSystemTrayIcon* m_tray = nullptr;
    QMenu* m_menu = nullptr;
    QAction* m_open = nullptr;
    hexcore::Notice m_notice;      // el último que se enseñó
    QTimer m_hideTray;             // el icono que solo salió para avisar
    QAction* m_quit = nullptr;
    // Al salir de verdad (el menú del icono, apagar el equipo) la ventana se
    // cierra sin esconderse.
    bool m_leaving = false;
};

}
