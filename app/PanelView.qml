import QtQuick

// La base de todo lo que se enseña en el panel lateral. `SidePanel` crea una
// por pestaña, le da esto, y no sabe nada más de ninguna.
Item {
    // La ruta del fichero o la dirección de la página, y su clase (`PanelTabs`).
    // Es de dónde se parte: no cambia aunque la página vaya a otra dirección.
    property string location: ""
    property string kind: ""
    // Si un HTML del equipo puede pedir piezas a Internet.
    property bool network: false
    // Quien abre enlaces y guarda ficheros.
    property FileActions fileActions: null
    // Una página ha ido a otra dirección o ha cambiado de título.
    signal moved(url address, string title)
    // Volver a leer lo suyo; cada vista pone la suya.
    function reload() {}
}
