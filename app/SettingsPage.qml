import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Una página de los ajustes: se desplaza si no cabe y centra su columna.
// `columnWidth`: lo que mide la columna de las tarjetas, todo el ancho que
// haya hasta `Theme.settingsWidth`.
ScrollView {
    id: page
    default property alias content: pageColumn.data
    readonly property int columnWidth: Math.min(Theme.settingsWidth, page.availableWidth - 64)
    contentWidth: availableWidth
    contentHeight: pageColumn.implicitHeight + 64
    clip: true
    ColumnLayout {
        id: pageColumn
        objectName: "settingsColumn"
        y: 8
        width: page.columnWidth
        x: Math.round((page.availableWidth - width) / 2)
        spacing: 12
    }
}
