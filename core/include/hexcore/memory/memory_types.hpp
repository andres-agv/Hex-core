#pragma once

#include <QDateTime>
#include <QString>

// Tipos de la memoria entre conversaciones. Sin dependencias: los usan el
// almacén, las reglas, el bloque de sistema y la interfaz.
//
// Diseño y motivos: informes/memoria/DISENO.md (fuera de Git).
namespace hexcore::memory {

// En qué punto está un hecho.
enum class FactState {
    Candidate,   // lo propuso el modelo; no se usa hasta que la persona diga que sí
    Confirmed,   // vigente: se le da al modelo
    Superseded,  // lo sustituyó una corrección; se guarda como historial
    Rejected,    // la persona lo descartó, o caducó sin respuesta
};

// De dónde salió.
enum class FactOrigin {
    Explicit,   // la persona pidió recordarlo («recuerda que…»)
    Extracted,  // lo dedujo el extractor de un mensaje suyo
    Manual,     // lo escribió o editó ella en Configuración
};

// Por qué se rechaza una propuesta. Se guarda para medir el extractor.
enum class Verdict {
    Accepted,
    NotLiteral,     // la cita no está tal cual en el mensaje de la persona
    ValueMissing,   // alguna palabra del valor no está en la frase citada
    ForeignSubject, // el sujeto no aparece en la frase citada
    Polarity,       // la frase niega y el hecho no, o al revés
    Duplicate,      // ya hay uno igual vigente o propuesto
    NoCurrent,      // es una corrección y no hay nada vigente que corregir
    Invalid,        // campos vacíos, demasiado largos o con forma mala
};

// El apartado de la ficha de la persona en el que va un recuerdo.
enum class Section {
    None,      // sin apartado claro
    About,     // quién es: nombre, familia, casa, trabajo, salud
    Habits,    // lo que suele hacer y cómo le gusta que se hagan las cosas
    Likes,
    Dislikes,
};

struct Fact {
    qint64 id = 0;
    QString subject;    // «yo», «perro», «hermana»… en minúsculas
    QString attribute;  // «nombre», «trabajo», «ciudad»…
    QString value;      // «Byte»
    QString sentence;   // en tercera persona: «Su perro se llama Byte»
    FactState state = FactState::Candidate;
    FactOrigin origin = FactOrigin::Extracted;
    QString quote;      // la frase literal de la persona; copiada, sobrevive a su conversación
    qint64 conversationId = 0;  // 0: sin conversación (manual, o se borró)
    qint64 messageId = 0;
    qint64 replaces = 0;        // el hecho al que sustituye, si es una corrección
    QDateTime createdAt;
    QDateTime confirmedAt;
    QDateTime supersededAt;
    QDateTime lastUsedAt;
    int uses = 0;
    Section section = Section::None;
    bool important = false;     // delicado, según el modelo al apuntarlo; no se enseña
    bool priority = false;      // lo marca la persona: si viene al caso, va antes que los demás
};

// Una nota que el modelo quiere apuntar en la ficha.
struct Note {
    QString quote;      // copiado de lo que escribió la persona
    Section section = Section::None;
    bool important = false;
    QString replaces;   // el recuerdo que queda viejo, si lo hay
};

// El mensaje de la persona del que sale, y dónde está guardado.
struct PersonMessage {
    QString text;
    qint64 conversation = 0;
    qint64 message = 0;
};

// Lo que el modelo busca en las conversaciones anteriores.
struct RecallRequest {
    QString query;
    QString others; // otras palabras para lo mismo, si con las primeras no salió
    QString from;   // «2026-12-24», o vacío
    QString to;     // ese día entra
    qint64 conversation = 0;  // la de ahora: esa ya la tiene delante
    int room = 0;   // los caracteres que caben
    bool last = false;  // si ya no puede buscar otra vez con este mensaje
};

// Lo que se le contesta al modelo.
struct NoteAnswer {
    enum class Outcome {
        Done,
        Skipped,  // no hacía falta, o le toca decirlo a la persona
        Failed,
    };
    Outcome outcome = Outcome::Done;
    QString text;
};

QString stateName(FactState state);
FactState stateFromName(const QString& name, bool* ok = nullptr);
QString originName(FactOrigin origin);
FactOrigin originFromName(const QString& name, bool* ok = nullptr);
QString verdictName(Verdict verdict);
QString sectionName(Section section);
// Se entiende también lo parecido («who», «routine», «preferences»).
Section sectionFromName(const QString& name);

}
