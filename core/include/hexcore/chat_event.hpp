#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVariantList>

namespace hexcore {

// Algo que ha pasado en la conversación, contado por `ChatSession` para quien
// quiera pintarlo o apuntarlo: la lista de mensajes de la ventana, otra
// pantalla, un registro. La sesión no escribe en ninguna lista: cuenta esto.
//
// Cada evento lleva el valor entero, no lo que ha crecido: `Text` trae todo lo
// escrito hasta ahora, `Sources` todas las fuentes. Así quien se pierde uno se
// pone al día con el siguiente. Los del turno se refieren siempre al turno en
// curso, que es el último mensaje de la conversación.
struct ChatEvent {
    enum class Type {
        // La conversación se vació.
        Cleared,
        // Un mensaje guardado vuelve a la conversación: `role`, `text`, `note`,
        // `images`, `documents`, `id`. Lo demás de una respuesta (fuentes,
        // archivos, imágenes creadas, herramientas) llega detrás con sus eventos.
        MessageRestored,
        // Empieza un turno con lo que mandó la persona: `text`, `images`,
        // `documents`. La respuesta empieza vacía. Con `note`, no lo dijo ella sino
        // la aplicación ("watcher": lo que avisa un observador).
        TurnStarted,
        // El mensaje de la persona quedó guardado con ese `id`.
        UserStored,
        // La respuesta que se ve (`text`) y el razonamiento (`text`), hasta ahora.
        Text,
        Thinking,
        // Qué se está haciendo antes de contestar: `text` y con qué (`kind`:
        // "web", "document", "image"). `text` vacío: ya nada.
        Activity,
        // Se llama a una herramienta (`name`, `arguments`) y lo que tardó y cómo
        // acabó (`name`, `ms`, `failed`).
        ToolStarted,
        ToolFinished,
        // Con qué se va contestando, cada lista entera en `items`: las páginas
        // leídas, los archivos ofrecidos, las imágenes creadas (y la que se está
        // creando), las herramientas usadas y las tarjetas (el tiempo).
        Sources,
        Files,
        Cards,
        Pictures,
        ToolsUsed,
        // Los comandos que ejecutó (`run_command`): cada uno con su salida.
        Commands,
        // La conversación se compactó: el modelo sigue con un resumen de lo de
        // antes. El aviso va tras el último mensaje o, con `beforeTurn`, tras el
        // último de antes del turno en curso.
        Compacted,
        // El turno acabó. `note`: por qué, si no fue de la forma normal.
        TurnFinished
    };

    Type type = Type::Cleared;
    QString role;
    QString text;
    QString kind;
    QString note;
    QString name;
    QJsonObject arguments;
    QStringList images;
    QVariantList documents;
    QVariantList items;
    qint64 id = 0;
    qint64 ms = 0;
    bool failed = false;
    bool beforeTurn = false;
};

}
