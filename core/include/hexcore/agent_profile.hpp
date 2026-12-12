#pragma once

#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace hexcore {

// Lo que un modelo pide para trabajar en el modo agente: el bloque `agent` de su
// entrada en el catálogo. Lo que no diga queda como con cualquier modelo, y un
// modelo que no está en el catálogo no tiene perfil. Solo vale en el modo agente:
// el chat no cambia.
//
//   "agent": {"min_thinking": 2, "temperature": 0.6, "top_k": 20, "top_p": 0.95,
//             "repetition_penalty": 1.05, "tools": ["disk_explore", "files"]}
//
// Los valores se deciden midiendo cada modelo con el banco de tareas del motor
// (tools/ejecutor en Hector-engine-v1.1), no a ojo.
struct AgentProfile {
    // Razonamiento mínimo: 1 ligero, 2 moderado, 3 alto. Si la persona tiene
    // elegido menos, se sube; si el modelo no razona, no cuenta.
    int minThinking = 0;
    // Muestreo. Negativa la temperatura, o 0 lo demás: lo de siempre (la
    // temperatura de la app; top_k, top_p y la penalización, los del motor).
    double temperature = -1;
    int topK = 0;
    double topP = 0;
    double repetitionPenalty = 0;
    // Los temas del catálogo de herramientas que se le pueden cargar (ids de
    // ToolInfo). Sin `limitsTools`, todos.
    bool limitsTools = false;
    QStringList tools;

    // Del bloque del catálogo. Lo que no tiene el tipo o está fuera de rango se
    // ignora, como si no lo dijera.
    static AgentProfile fromJson(const QJsonValue& value);
    // Encima, lo que la persona cambió en su equipo (Settings::agentOverride),
    // con las mismas claves: la que no está sigue como venga; la que vale null
    // vuelve a lo de cualquier modelo (sin mínimo, la temperatura de la app,
    // todas las herramientas).
    AgentProfile overriddenBy(const QJsonObject& local) const;
    // Para la interfaz: las mismas claves del bloque, solo las que dicen algo.
    QVariantMap toVariantMap() const;

    // El nivel de razonamiento del turno, partiendo del que eligió la persona.
    int thinkingLevel(int chosen) const;
    // La temperatura del turno, partiendo de la de la app (negativa: la del motor).
    double turnTemperature(double app) const;
    // Lo que se añade a `generation`: top_k, top_p y repetition_penalty, los que diga.
    QJsonObject sampling() const;
    // Si se le puede ofrecer esa herramienta del catálogo: su id o, si cuelga de
    // otra, el de esa (`within`).
    bool allows(const QString& id, const QString& within) const;

    bool operator==(const AgentProfile& other) const = default;
};

}
