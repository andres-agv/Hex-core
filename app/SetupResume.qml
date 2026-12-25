import QtQuick
import HexCore.Backend

// Si Hex se cerró mientras bajaba el motor o el primer modelo (después de la
// bienvenida, que ya retoma lo suyo), al abrirlo otra vez se sigue solo: sin
// motor elegido se mira el publicado y se retoma lo bajado; sin modelo, el
// modelo de texto que quedó a medias. Cada cosa se retoma una vez por
// ejecución: si se vuelve a parar (sin red, o la persona lo para en Ajustes),
// se queda así.
QtObject {
    id: resume
    required property AppSettings settings
    required property ModelLibrary models
    required property EngineManager engines
    // Solo con la bienvenida hecha y sin abrir: mientras está, la lleva ella.
    property bool active: false

    property bool engineDone: false
    property var modelsDone: ({})

    function run() {
        if (!active || settings.configured)
            return
        if (settings.runtimePath === "" && !engineDone && engines.folder !== "") {
            if (engines.manifestState === "idle" && settings.engineManifest !== "") {
                engines.refreshInstalled()
                engines.check()
            } else if (engines.state === "paused") {
                engineDone = true
                engines.install()
            }
        }
        if (settings.modelPath === "") {
            for (const m of models.catalog) {
                if (!Helpers.converses(m.kind))
                    continue
                for (const v of m.variants) {
                    if (v.state !== "paused" || modelsDone[v.key])
                        continue
                    const done = modelsDone
                    done[v.key] = true
                    modelsDone = done
                    models.download(v.key)
                    return
                }
            }
        }
    }

    onActiveChanged: run()
    property Connections watchEngines: Connections {
        target: resume.engines
        function onChanged() { resume.run() }
    }
    property Connections watchModels: Connections {
        target: resume.models
        function onCatalogChanged() { resume.run() }
    }
}
