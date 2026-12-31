#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QString>

// El modelo de mentira que contesta en varios mensajes, cada uno con su destinatario, como
// Muse Glimmer (`--messages <guion en JSON>`). El guion son sus respuestas, tal como las
// escribiría, una por vuelta:
//
//     " to=self<|message|>pienso<|eom|><|start|>assistant to=user<|message|>hola<|eot|>"
//
// Como el motor de verdad, no manda las cabeceras: del razonamiento salen sus marcas y,
// entre dos mensajes entregados, una línea en blanco. Si el prompt acaba en una cabecera a
// medias, lo que escriba sigue siendo cabecera hasta `<|message|>`. `{esfuerzo}` en el
// guion es el que llegó en el prompt, y `{resultados}`, a nombre de qué herramienta venía
// cada resultado.
class FakeMessages {
public:
    explicit FakeMessages(const QJsonArray& script) : m_script(script) {}
    bool active() const { return !m_script.isEmpty(); }
    // Lo que se añade a `ready.model`.
    static void announce(QJsonObject* model);
    // Su plantilla: declara las herramientas y no admite más esfuerzos que los suyos; no
    // tiene interruptor para no razonar.
    static QString chatTemplate();
    // Contesta a `prompt`, que puede acabar con el principio de la respuesta. Con `block`,
    // hasta ese número de letras. `cut`: se quedó a medias.
    QString answer(const QString& prompt, int block, bool* cut) const;

private:
    QJsonArray m_script;
};
