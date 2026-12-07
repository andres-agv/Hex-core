import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HexCore.Backend

// Configuración › Interfaz: tema, color de acento e idioma. Todo se aplica al
// momento.
SettingsPage {
    id: page
    required property AppSettings settings

    SettingsGroup {
        title: qsTr("Appearance")
        SettingRow {
            title: qsTr("Theme")
            description: qsTr("The colours of the whole window.")
            // Cada tema, en pequeño: su ventana con la barra, una burbuja y
            // el acento, y su nombre debajo.
            below: Flow {
                Layout.fillWidth: true
                spacing: 14
                Repeater {
                    model: [
                        { id: "graphite", name: qsTr("Graphite") },
                        { id: "black", name: qsTr("Black") },
                        { id: "light", name: qsTr("Light", "theme") }
                    ]
                    AbstractButton {
                        id: themeCard
                        required property var modelData
                        readonly property var colors: Theme.palettes[modelData.id]
                        readonly property bool chosen: page.settings.theme === modelData.id
                        objectName: "settingsTheme_" + modelData.id
                        text: modelData.name
                        implicitWidth: 132
                        implicitHeight: 80 + 8 + Theme.fontSettings + 6
                        Accessible.name: text
                        onClicked: page.settings.theme = modelData.id
                        contentItem: Column {
                            spacing: 8
                            Rectangle {
                                width: 132
                                height: 80
                                radius: 10
                                color: themeCard.colors.window
                                border.width: themeCard.chosen ? 2 : 1
                                border.color: themeCard.chosen ? Theme.accent
                                              : themeCard.hovered ? Theme.textDim : Theme.hairline
                                clip: true
                                Rectangle {
                                    x: 2
                                    y: 2
                                    width: 34
                                    height: parent.height - 4
                                    radius: 8
                                    color: themeCard.colors.sidebar
                                }
                                Rectangle {
                                    x: 74
                                    y: 14
                                    width: 46
                                    height: 12
                                    radius: 6
                                    color: themeCard.colors.surface
                                }
                                Rectangle {
                                    x: 46
                                    y: 34
                                    width: 60
                                    height: 5
                                    radius: 2
                                    color: themeCard.colors.textSoft
                                }
                                Rectangle {
                                    x: 46
                                    y: 44
                                    width: 42
                                    height: 5
                                    radius: 2
                                    color: themeCard.colors.textDim
                                }
                                Rectangle {
                                    x: 46
                                    y: 60
                                    width: 74
                                    height: 12
                                    radius: 6
                                    color: themeCard.colors.surface
                                    Rectangle {
                                        anchors.right: parent.right
                                        anchors.rightMargin: 2
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 16
                                        height: 8
                                        radius: 4
                                        color: Theme.accentIn(themeCard.modelData.id, page.settings.accent)
                                    }
                                }
                            }
                            Label {
                                width: 132
                                horizontalAlignment: Text.AlignHCenter
                                text: themeCard.text
                                font.pixelSize: Theme.fontSettings
                                color: themeCard.chosen ? Theme.accent : Theme.textMuted
                            }
                        }
                        background: null
                    }
                }
            }
        }
        SettingRow {
            title: qsTr("Accent colour")
            description: qsTr("For the selection, the main buttons and the links.")
            // Cada acento, un círculo de su color (el tono del tema puesto)
            // con su nombre debajo.
            below: Flow {
                Layout.fillWidth: true
                spacing: 4
                Repeater {
                    model: [
                        { id: "mint", name: qsTr("Mint") },
                        { id: "blue", name: qsTr("Blue") },
                        { id: "violet", name: qsTr("Violet") },
                        { id: "amber", name: qsTr("Amber") },
                        { id: "rose", name: qsTr("Rose") },
                        { id: "neutral", name: qsTr("Neutral", "accent") }
                    ]
                    AbstractButton {
                        id: accentChip
                        required property var modelData
                        readonly property bool chosen: page.settings.accent === modelData.id
                        readonly property color swatch: Theme.accentIn(Theme.name, modelData.id)
                        objectName: "settingsAccent_" + modelData.id
                        text: modelData.name
                        implicitWidth: 64
                        implicitHeight: 34 + 6 + Theme.fontSettings + 6
                        Accessible.name: text
                        onClicked: page.settings.accent = modelData.id
                        contentItem: Column {
                            spacing: 6
                            Rectangle {
                                anchors.horizontalCenter: parent.horizontalCenter
                                width: 34
                                height: width
                                radius: width / 2
                                color: "transparent"
                                border.width: 2
                                border.color: accentChip.chosen ? accentChip.swatch
                                              : accentChip.hovered ? Theme.hairline : "transparent"
                                Rectangle {
                                    anchors.centerIn: parent
                                    width: 24
                                    height: width
                                    radius: width / 2
                                    color: accentChip.swatch
                                }
                            }
                            Label {
                                width: 64
                                horizontalAlignment: Text.AlignHCenter
                                text: accentChip.text
                                font.pixelSize: Theme.fontSettings
                                color: accentChip.chosen ? Theme.text : Theme.textMuted
                            }
                        }
                        background: null
                    }
                }
            }
        }
        SettingRow {
            title: qsTr("Language")
            description: qsTr("It changes at once, without reloading anything.")
            SegmentBar {
                Segment {
                    objectName: "settingsLanguageSystem"
                    text: qsTr("System")
                    checked: page.settings.language === ""
                    onClicked: page.settings.language = ""
                }
                Segment {
                    objectName: "settingsLanguageEn"
                    text: "English"
                    checked: page.settings.language === "en"
                    onClicked: page.settings.language = "en"
                }
                Segment {
                    objectName: "settingsLanguageEs"
                    text: "Español"
                    checked: page.settings.language === "es"
                    onClicked: page.settings.language = "es"
                }
            }
        }
    }
}
