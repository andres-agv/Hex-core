#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantList>

#include "hexcore/chat_tool.hpp"
#include "hexcore/tool_calls.hpp"

namespace hexcore {

// Todo lo que `ChatSession` lleva de un turno: desde que la persona envía un
// mensaje hasta que la respuesta queda en la conversación. Se empieza de cero
// con cada mensaje y se vuelve a dejar de cero al cerrar el turno
// (`m_turn = {}`): un campo nuevo no hay que acordarse de reiniciarlo, y nada
// de un turno llega al siguiente.
struct TurnState {
    // Por dónde va el turno. El bucle está en `ChatSession::blockCompleted`:
    //   Preparing ──dispatchTurn──▶ Generating ──el motor acaba un tramo──▶
    //     · trae llamadas a herramientas ─▶ RunningTools ─(todas hechas)─▶ Preparing
    //     · hay que avisarle o seguir una respuesta cortada ─▶ Preparing
    //     · es la respuesta ─▶ se cierra el turno (None)
    enum class Phase {
        None,          // no hay turno
        Preparing,     // hay turno y nada en marcha: se va a pedir (otro) tramo, o
                       // se espera a que el motor vuelva a cargarse
        Generating,    // el motor está generando un tramo
        RunningTools,  // se ejecutan las llamadas de una vuelta (también una imagen)
    };
    Phase phase = Phase::None;
    // El mensaje de la persona, como lo lleva la conversación.
    QJsonObject user;
    // Si la persona dejó usar la web en este mensaje.
    bool web = false;
    // El id de la petición en curso en el motor.
    QString id;
    // Lo último que se contó de la respuesta (ver ChatEvent), para no
    // repetirlo si no ha cambiado.
    QString shownText, shownThinking, shownActivity;
    QString shownActivityKind = QStringLiteral("web");
    // Las filas del turno en el almacén; 0: no se guarda (o ya se cerró).
    qint64 userMessage = 0;
    qint64 answerMessage = 0;
    // La persona pidió parar.
    bool stopRequested = false;
    // La cuenta de imágenes del motor falló y ya se rehízo una vez.
    bool imagesRetried = false;

    // Con qué nivel de razonamiento se pidió y si el prompt dejó el
    // pensamiento abierto.
    int level = 0;
    bool startsOpen = false;
    // Lo que el motor lleva generado en este tramo, tal cual llega
    // (razonamiento y marcas incluidos).
    QString rawBlock;
    // La respuesta cuando va por tramos: lo dicho en los anteriores, cuántos
    // van y si ya se recortó la conversación para hacerle sitio.
    QString answerPrefix;
    int blocks = 1;
    bool rebuilt = false;
    // Ya se hizo sitio antes de enviarlo (ver dispatchTurn).
    bool roomMade = false;
    // Espera a que se compacte la conversación (chat_session_card.cpp); o ya se
    // intentó y no salió: no se suelta nada.
    bool needsCard = false;
    bool cardFailed = false;
    // Cuántas llamadas iban al hacer sitio para seguir leyendo un documento.
    int roomAskedAt = -1;

    // La nota de la app que se le añade al mensaje para la vuelta siguiente:
    // dijo que había hecho una imagen sin llamar a create_image, o acabó sin
    // contestar tras usar herramientas (cada aviso, una vez por turno).
    QString appNote;
    // Lo que la app pone con el mensaje de la persona en todo este turno (el
    // índice de la mesa de trabajo y, detrás, la nota de la memoria), fijo de principio a fin: si cambiara a
    // media vuelta, el motor tendría que reprocesar el turno entero.
    QString context;
    bool imageNudged = false;
    bool answerNudged = false;
    // Las veces que se le ha devuelto el turno por acabar con pasos del plan
    // sin hacer, y si la persona dijo que no a algún permiso en este mensaje
    // (entonces no se le empuja: tiene que preguntarle).
    int planNudges = 0;
    // Llamadas seguidas sin tocar el plan: a las kPlanStale se le recuerda.
    int callsSincePlan = 0;
    // Ya se le pidió un plan en este mensaje (una vez basta).
    bool planAsked = false;
    // Cuántas llamadas llevaba al recordarle el plan la última vez.
    int callsAtNudge = -1;
    // Lo que dio cada llamada exacta las veces que se hizo (resumido): si las
    // dos últimas dieron lo mismo, una tercera es un bucle.
    QHash<QString, QStringList> outcomes;
    // La llamada exacta en curso (vacía si se rechazó sin hacerla).
    QString running;
    // Las primeras vueltas de este mensaje que ya no se le dan al modelo
    // (no cabían ni recortadas); se guardan igual.
    qsizetype foldedRounds = 0;
    bool personDeclined = false;

    // Las vueltas de herramientas terminadas, como mensajes para la plantilla
    // (el del modelo con sus `tool_calls` y una respuesta `tool` por llamada)
    // y como se guardan.
    QJsonArray toolMessages;
    QJsonArray toolRounds;
    // Lo que razonó el modelo justo antes de las llamadas de la vuelta en
    // curso: se le devuelve con ellas mientras dure el mensaje.
    QString roundThinking;
    // Y lo que le escribió a la persona antes de esas llamadas (solo de esta vuelta).
    QString roundSaid;
    // Lo que contestó la persona al permiso que pidió la llamada en marcha
    // (`ChatSession::answerPermission`); va con su resultado y se guarda.
    QJsonObject permissionAnswer;
    // Las llamadas de la vuelta en curso y los resultados que ya han llegado.
    QList<ToolCall> calls;
    QList<ToolResult> results;
    int toolCallsMade = 0;
    // Las últimas que han fallado o se han rechazado, seguidas.
    int failedInARow = 0;
    // Hex cortó este tramo porque la respuesta ya había acabado (una marca de
    // cierre del razonamiento suelta): no es una cancelación de la persona.
    bool endedEarly = false;
    // Las llamadas ya hechas en este mensaje (nombre y argumentos), para no
    // repetirlas: MiniCPM5 hizo ocho veces seguidas la misma búsqueda.
    QStringList callsMade;
    // Desde cuál no ha cambiado nada: una lectura de antes se puede repetir.
    qsizetype unchangedFrom = 0;
    // Desde que empezó la herramienta en curso.
    QElapsedTimer toolClock;

    // Lo que se enseña con la respuesta: lo razonado en las vueltas
    // anteriores, lo que dijo antes de llamar a herramientas, las páginas
    // leídas, los archivos ofrecidos o creados y las imágenes creadas.
    QString thinking;
    // Lo razonado en las vueltas ya cerradas, en tokens (a ojo, por letras):
    // se descuenta del tope de razonamiento de las siguientes.
    int thinkingSpent = 0;
    QString said;
    QVariantList sources;
    QVariantList files;
    // Los comandos ejecutados en el turno (`run_command`), en orden.
    QVariantList commands;
    // Las tarjetas que han dejado las herramientas (el tiempo), en orden.
    QVariantList cards;
    QVariantList generated;
};

}
