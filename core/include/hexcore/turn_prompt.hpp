#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QString>

#include "hexcore/chat_template.hpp"
#include "hexcore/runtime_client.hpp"

namespace hexcore {

// De qué se hace el prompt de un turno cuando formatea este cliente. Los
// mensajes van como los lleva `ChatSession` (texto en `content`, rutas en
// `images`, documentos en `documents`); aquí se pasan a la forma de la plantilla.
struct TurnPromptParts {
    // El mensaje de sistema ya compuesto (`systemPreamble`); vacío: no se pone.
    QString system;
    // Las herramientas que se declaran en este mensaje; vacío: sin herramientas.
    QJsonArray tools;
    // La conversación hasta ahora, sin el mensaje en curso.
    QJsonArray history;
    // La plantilla conserva lo razonado en los turnos anteriores
    // (`templateKeepsReasoning`): se le devuelve con cada uno.
    bool keepsReasoning = false;
    // El mensaje de la persona de este turno.
    QJsonObject user;
    // Una nota de la app que se añade al mensaje de la persona solo en este
    // prompt; no queda en la conversación.
    QString appNote;
    // Lo que la app pone con el mensaje de la persona en este turno (el índice
    // de la mesa de trabajo); tampoco queda en la conversación.
    QString context;
    // Las vueltas de herramientas de este mensaje que ya terminaron.
    QJsonArray toolMessages;
    // Lo que el modelo llevaba dicho de esta respuesta, si se está siguiendo.
    QString answerPrefix;
    // 0: que no piense. 1 a 3: cuánto puede razonar.
    int thinkingLevel = 0;
    // Lo que ya ha razonado este turno en vueltas anteriores, en tokens.
    int thinkingSpent = 0;
    // Tokens visibles que se piden de una vez.
    int blockTokens = 1024;
    // Negativa: la del motor.
    double temperature = -1;
};

// El prompt de un turno, listo para el motor.
struct TurnPrompt {
    // La conversación entera formateada, con `answerPrefix` detrás.
    QString text;
    // Las opciones de generación que acompañan a ese prompt.
    QJsonObject generation;
    // El prompt acaba dentro del razonamiento: lo que se genere empieza ahí.
    bool startsOpen = false;
};

// Las opciones de generación comunes a cualquier turno, formatee quien formatee:
// el tope de razonamiento según el nivel (sin comerse más de un tercio del
// contexto; con nivel 0, cero), los tokens visibles del tramo y la temperatura.
// El tope es del turno, no de cada petición: lo ya razonado antes de llamar a
// herramientas (`thinkingSpent`) se descuenta, sin bajar de un octavo del tope
// para que aún pueda ordenar lo que ha encontrado.
QJsonObject turnGeneration(int thinkingLevel, int contextLength, int blockTokens, double temperature,
                           int thinkingSpent = 0);

// Si la plantilla pone en el prompt lo que el modelo razonó en un turno anterior
// (`reasoning_content`). Se sabe probándola, no por el modelo: las del Qwen4 y
// MiniCPM5 lo conservan; la del Qwen 3.5 lo quita.
bool templateKeepsReasoning(const ChatTemplate& chatTemplate, const ModelInfo& model);

// Lo que se le dice a la plantilla sobre razonar: `enable_thinking` y, si razona, cuánto
// (`reasoning_effort`). Con nivel 0, una plantilla sin interruptor (Muse Glimmer) se
// quedaría con su esfuerzo de fábrica, que es el más alto: se le pide el más bajo. Se
// sabe probándola; a las demás no se les manda, que la del Qwen4 lo rechaza.
QJsonObject thinkingInputs(const ChatTemplate& chatTemplate, const ModelInfo& model, int thinkingLevel);

// Formatea el turno con la plantilla del modelo. No toca nada: de las mismas
// partes sale siempre el mismo prompt. Devuelve false, con el motivo, si la
// plantilla rechaza la conversación.
bool buildTurnPrompt(const ChatTemplate& chatTemplate, const ModelInfo& model, const TurnPromptParts& parts,
                     TurnPrompt* prompt, QString* error = nullptr);

}
