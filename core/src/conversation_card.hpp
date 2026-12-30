#pragma once

// La ficha de una conversación: el resumen que escribe el propio modelo cuando el
// contexto se llena, para seguir con él cuando los mensajes antiguos dejan de
// mandársele. Aquí, lo que se le pide, cómo se le devuelve y el turno en el que
// la escribe. Cuándo se pide y qué se suelta lo decide `ChatSession`
// (chat_session_card.cpp).

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringList>

#include "hexcore/runtime_client.hpp"

namespace hexcore::detail {

// Lo que se le pide, como un mensaje más al final de la conversación: la primera
// ficha o, con `update`, poner al día la que ya tiene en el mensaje de sistema.
// `shorter`: la anterior salió cortada o no valía.
QString cardRequest(bool spanish, bool update, bool shorter);

// Si la persona escribe en español, por sus palabras más corrientes. Si no está
// claro, no: la petición general vale para cualquier idioma.
bool writesSpanish(const QJsonArray& history);

// La ficha como va en el mensaje de sistema, detrás de las instrucciones.
QString cardNote(const QString& card);

// Los mismos mensajes, con los textos más largos cortados hasta que entre todos no
// pasen de `chars`: para resumir un turno que ni él solo cabe con lo que se pide.
QJsonArray shortenedTo(QJsonArray messages, qsizetype chars);

// Sin sus imágenes (queda dicho que había una): cuando el motor no las tiene ya.
QJsonArray withoutImages(QJsonArray messages);

// El turno en el que el modelo escribe la ficha. Va en la sesión de la
// conversación, no en la auxiliar: así el motor aprovecha todo lo que ya tiene
// leído y solo procesa la petición. Uno a la vez.
class CardTurn : public QObject {
    Q_OBJECT
public:
    explicit CardTurn(RuntimeClient& runtime, QObject* parent = nullptr);

    bool running() const { return !m_id.isEmpty(); }
    // `prompt`, ya formateado. `startsOpen`: lo que escriba empieza razonando.
    void run(const QString& prompt, const QJsonObject& generation, bool startsOpen);
    // Lo deja, sin avisar. `cancelInEngine`: y se cancela en el motor, que sigue ahí.
    void drop(bool cancelInEngine);

signals:
    // `card`: la ficha entera; vacía si falló, salió cortada o no es una ficha.
    void finished(const QString& card);

private:
    RuntimeClient& m_runtime;
    QString m_id;
    bool m_startsOpen = false;
    QStringList m_cancelled;   // cancelados antes de que el motor los activara
};

}
