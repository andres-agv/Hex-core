import QtQuick
import QtQuick.Controls

// El tiempo de un sitio, encima de la respuesta: lo deja la herramienta
// `weather` como datos (`card`) y aquí se le ponen las palabras. Sin fondo
// propio: un borde fino sobre la conversación, con los colores del tema.
Rectangle {
    id: card
    property var weather: ({})
    // El idioma de la ventana, para los nombres de los días: lo dice la
    // traducción ("es"), que es la que cambia con el ajuste de idioma.
    readonly property var locale: Qt.locale(qsTr("en"))
    // Lo de ahora mismo solo viene con el día de hoy; de otro día, la máxima.
    readonly property bool now: weather.temp !== undefined
    readonly property var days: weather.days || []

    function dayOf(iso) {
        const p = String(iso || "").split("-").map(Number)
        return new Date(p[0] || 1970, (p[1] || 1) - 1, p[2] || 1)
    }
    function daysAway(date) {
        const t = new Date()
        return Math.round((date - new Date(t.getFullYear(), t.getMonth(), t.getDate())) / 86400000)
    }
    function capital(s) {
        return s.charAt(0).toUpperCase() + s.slice(1)
    }
    // «Hoy, martes 15», «Mañana, miércoles 16» o, si ya no lo es, la fecha.
    function dayTitle(iso) {
        const date = dayOf(iso), away = daysAway(date)
        if (away === 0)
            return qsTr("Today, %1").arg(date.toLocaleDateString(locale, "dddd d"))
        if (away === 1)
            return qsTr("Tomorrow, %1").arg(date.toLocaleDateString(locale, "dddd d"))
        return capital(date.toLocaleDateString(locale, qsTr("dddd, MMMM d")))
    }
    function skyText(sky) {
        const words = {
            "clear": qsTr("Clear"), "partly": qsTr("Partly cloudy"), "cloudy": qsTr("Overcast"), "fog": qsTr("Fog"),
            "drizzle": qsTr("Drizzle"), "rain": qsTr("Rain"), "snow": qsTr("Snow"), "storm": qsTr("Thunderstorm")
        }
        return words[sky] || ""
    }
    // De dónde sale y de cuándo es: una conversación de hace días no engaña.
    readonly property string fromText: {
        const asked = String(weather.asked || "").split("T")
        const when = dayOf(asked[0]), hour = asked[1] || ""
        const told = daysAway(when) === 0 ? qsTr("checked today at %1").arg(hour)
            : qsTr("checked on %1 at %2").arg(when.toLocaleDateString(locale, qsTr("MMM d"))).arg(hour)
        return (weather.source || "") + " · " + told
    }

    objectName: "weatherCard"
    implicitWidth: 380
    implicitHeight: content.implicitHeight + 26
    radius: 12
    color: "transparent"
    border.color: Theme.surfaceHover

    component Fact: Row {
        property string icon: ""
        property string text: ""
        spacing: 4
        HxIcon { anchors.verticalCenter: parent.verticalCenter; name: parent.icon; size: 13; tone: Theme.textSoft }
        Label { text: parent.text; font.pixelSize: Theme.fontSmall + 1; color: Theme.textSoft }
    }

    Column {
        id: content
        x: 14
        y: 13
        width: parent.width - 28
        spacing: 8
        Item {
            width: parent.width
            height: Math.max(info.implicitHeight, 64)
            Column {
                id: info
                width: parent.width - 76
                Label { text: card.dayTitle(card.weather.date); font.pixelSize: Theme.fontSmall + 1; color: Theme.textSoft }
                Label {
                    objectName: "weatherTemp"
                    text: (card.now ? card.weather.temp : card.weather.max) + "°"
                    font.pixelSize: 34
                    font.weight: Font.DemiBold
                    color: Theme.text
                }
                Label {
                    objectName: "weatherSky"
                    text: card.skyText(card.weather.sky)
                    font.pixelSize: Theme.fontSize + 1
                    font.weight: Font.DemiBold
                    color: Theme.text
                }
                Label {
                    objectName: "weatherPlace"
                    width: parent.width
                    elide: Text.ElideRight
                    text: card.weather.region ? card.weather.place + " · " + card.weather.region : (card.weather.place || "")
                    font.pixelSize: Theme.fontSmall + 1
                    color: Theme.textSoft
                }
            }
            SkyIcon {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                name: card.weather.night && card.weather.sky === "clear" ? "night" : (card.weather.sky || "cloudy")
                size: 70
            }
        }
        Flow {
            width: parent.width
            spacing: 14
            Fact { visible: card.now; icon: "arrow-up"; text: card.weather.max + "°" }
            Fact { icon: "arrow-down"; text: card.weather.min + "°" }
            Fact { visible: card.weather.rain !== undefined; icon: "droplet"; text: card.weather.rain + " %" }
            Fact { visible: card.weather.wind !== undefined; icon: "wind"; text: card.weather.wind + " km/h" }
        }
        Rectangle { visible: card.days.length > 0; width: parent.width; height: 1; color: Theme.surfaceHover }
        Row {
            visible: card.days.length > 0
            width: parent.width
            Repeater {
                model: card.days
                Column {
                    required property var modelData
                    width: content.width / Math.max(1, card.days.length)
                    spacing: 2
                    Label {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: card.capital(card.dayOf(modelData.date).toLocaleDateString(card.locale, "ddd").replace(".", ""))
                        font.pixelSize: Theme.fontSmall + 1
                        color: Theme.textSoft
                    }
                    SkyIcon { anchors.horizontalCenter: parent.horizontalCenter; name: modelData.sky; size: 24 }
                    Label {
                        anchors.horizontalCenter: parent.horizontalCenter
                        textFormat: Text.StyledText
                        text: modelData.max + "° <font color=\"" + Theme.textSoft + "\">" + modelData.min + "°</font>"
                        font.pixelSize: Theme.fontSmall + 1
                        color: Theme.text
                    }
                }
            }
        }
        Label {
            width: parent.width
            elide: Text.ElideRight
            text: card.fromText
            font.pixelSize: Theme.fontSmall
            color: Theme.textMuted
        }
    }
}
