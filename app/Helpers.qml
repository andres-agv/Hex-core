pragma Singleton
import QtQuick

// Cuentas pequeñas que usan varias pantallas: tamaños, números, rutas y el
// idioma. Funciones puras: lo que necesitan les llega como argumento.
QtObject {
    // Lo que lleva bajado una variante del catálogo: mientras baja, lo que
    // dice `progress` (ModelLibrary.progress); si no, lo del catálogo.
    function received(progress, variant) {
        const now = progress[variant.key]
        return now === undefined ? variant.received : now
    }
    // Un tamaño en GB con un decimal: «4,2 GB».
    function gigabytes(bytes) {
        return qsTr("%1 GB").arg((bytes / 1073741824).toLocaleString(Qt.locale(), "f", 1))
    }
    // Un tamaño en MB redondeado, nunca 0: «12 MB».
    function megabytes(bytes) {
        return qsTr("%1 MB").arg(Math.max(1, Math.round(bytes / 1048576)).toLocaleString(Qt.locale(), "f", 0))
    }
    // Un número sin decimales si es entero y con uno si no.
    function number(x) {
        return Number.isInteger(x) ? x.toLocaleString(Qt.locale(), "f", 0) : x.toLocaleString(Qt.locale(), "f", 1)
    }
    // Dos rutas del equipo son la misma aunque una lleve «\» y otra «/».
    function samePath(a, b) {
        const clean = p => String(p).replace(/\\/g, "/").toLowerCase()
        return a !== "" && b !== "" && clean(a) === clean(b)
    }
    // La interfaz está en español: lo eligió la persona o, si no eligió, el sistema.
    // `language` es el de los ajustes ("" = el del sistema).
    function spanish(language) {
        return language === "es" || (language === "" && Qt.locale().name.startsWith("es"))
    }
    // El nombre del fichero de una dirección.
    function fileName(url) {
        return decodeURIComponent(url.split("/").pop())
    }
    // La dirección `file:` de una ruta del equipo.
    function localFile(path) {
        const slashed = path.replace(/\\/g, "/")
        const encoded = slashed.split("/").map(encodeURIComponent).join("/").replace(/^([A-Za-z])%3A/, "$1:")
        return "file://" + (slashed.startsWith("/") ? "" : "/") + encoded
    }
}
