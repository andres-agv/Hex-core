#pragma once

#include "hexcore/memory/memory_types.hpp"

#include <QString>
#include <QtGlobal>

// Todo lo que `ChatSession` sabe de la memoria. Es a propósito tan poco: la
// memoria vive en `core/memory/` y la conversación no depende de ella. Con
// `ChatSession::setMemoryHooks(nullptr)` (lo de entrada) Hex se comporta
// exactamente como sin memoria, y `ChatSessionMemoryTest` lo comprueba. Añadir otro
// punto de contacto se discute antes (informes/memoria/DISENO.md §3.3); el
// tercero, `closingNote`, entró en la fase 1 porque el Qwen 3.5 9B solo hacía
// caso de «no crees un documento para recordar» si iba después de las
// instrucciones de las herramientas. El cuarto, `keepsMessage`, porque aun así
// a veces lo creaba: ahora lo comprueba Hex y no lo crea. El quinto, `noteFor`,
// para que «olvida lo de mi perro» lo olvide de verdad y el modelo sepa qué se
// borró. Los últimos (`takesNotes`, `takeNote`, `fixNote` y `dropNote`), para que el
// modelo lleve la ficha de la persona con `remember`, `correct` y `forget`: la lista de
// frases con las que se pide recordar siempre se queda corta. Y `recall`, para que
// busque en las conversaciones anteriores, que no ve de otra manera. `matchingFor`
// le pone con el mensaje los recuerdos que vienen al caso, que en el bloque no van.
namespace hexcore::memory {

class MemoryHooks {
public:
    virtual ~MemoryHooks() = default;

    // El bloque de memoria para el mensaje de sistema de una conversación (0:
    // aún sin guardar). `ChatSession` lo pide una vez al empezar o reabrir la
    // conversación y lo congela hasta que acaba: así confirmar un recuerdo a
    // media conversación no cambia el prompt ni obliga al motor a reprocesarla.
    // Vacío: nada que decir.
    virtual QString contextFor(qint64 conversation, int contextTokens) = 0;

    // Un turno quedó guardado y el modelo lo procesó. Solo encola: tiene que
    // volver al momento, nunca hacer esperar a la persona.
    virtual void turnSaved(qint64 conversation, qint64 userMessage) = 0;

    // Lo que va al final del mensaje de sistema, detrás de las instrucciones
    // de las herramientas. Se congela con el bloque. Vacío: nada. `notes`: en
    // esta conversación el modelo tiene `remember` y `forget`.
    virtual QString closingNote(bool notes) {
        Q_UNUSED(notes);
        return {};
    }

    // La memoria se queda con este mensaje de la persona (pide recordar algo y
    // no pide un documento). Entonces `create_document` no se ejecuta: el
    // modelo recibe que no hace falta y contesta. Quitar la herramienta en ese
    // turno cambiaría el principio del prompt y el motor reprocesaría la
    // conversación entera.
    virtual bool keepsMessage(const QString& personMessage) {
        Q_UNUSED(personMessage);
        return false;
    }

    // La persona envía este mensaje. Si pide olvidar algo guardado, se olvida
    // aquí mismo. Devuelve lo que el modelo tiene que saber, que va con el
    // mensaje (no en el sistema, que se congela). Vacío: nada.
    virtual QString noteFor(const QString& personMessage) {
        Q_UNUSED(personMessage);
        return {};
    }

    // Los recuerdos que vienen claramente al caso de este mensaje y que el
    // modelo no tiene delante (`shown`: el bloque y la conversación), para
    // ponerlos con él: así no gasta otra pasada en buscarlos. Vacío: ninguno.
    virtual QString matchingFor(const QString& personMessage, const QString& shown) {
        Q_UNUSED(personMessage);
        Q_UNUSED(shown);
        return {};
    }

    // Si el modelo puede llevar la ficha de la persona. Con `takeNote` apunta
    // algo suyo, con `fixNote` corrige cómo está escrito (`fixed`, la frase
    // entera ya bien) y con `dropNote` lo olvida; `from` es el mensaje del turno.
    // Decide él si compensa, pero solo entran palabras de la persona y solo se
    // borra lo que ella deja atrás.
    virtual bool takesNotes() const { return false; }
    virtual NoteAnswer takeNote(const Note& note, const PersonMessage& from) {
        Q_UNUSED(note);
        Q_UNUSED(from);
        return {NoteAnswer::Outcome::Failed, {}};
    }
    virtual NoteAnswer fixNote(const QString& fixed, const PersonMessage& from) {
        Q_UNUSED(fixed);
        Q_UNUSED(from);
        return {NoteAnswer::Outcome::Failed, {}};
    }
    virtual NoteAnswer dropNote(const QString& what, const PersonMessage& from) {
        Q_UNUSED(what);
        Q_UNUSED(from);
        return {NoteAnswer::Outcome::Failed, {}};
    }

    // Lo que se dijo en otras conversaciones, en citas. Va donde `takesNotes`.
    virtual NoteAnswer recall(const RecallRequest& request) {
        Q_UNUSED(request);
        return {NoteAnswer::Outcome::Failed, {}};
    }
};

}
