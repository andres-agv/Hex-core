#pragma once

#include <QString>

// Configuración › Personalidad: lo que la persona escribe para el asistente.
// No es memoria (no se deduce de nada) pero va al mismo sitio del prompt, el
// primero del mensaje de sistema (ver `systemPreamble`, system_prompt.hpp).
//
// Sin ejemplos de voz ni identidad larga: en el experimento de memoria dentro
// del motor se repetían como eco. Solo lo que ella escribe, dicho como
// preferencias suyas.
namespace hexcore {

struct Personality {
    QString name;          // cómo se llama el asistente; vacío: no se dice
    QString userName;      // cómo llamar a la persona
    QString tone;          // "neutral" (o vacío), "warm", "formal" o "direct"
    QString instructions;  // texto libre, hasta kMaxInstructions caracteres
};

constexpr int kMaxPersonalityName = 40;
constexpr int kMaxInstructions = 1500;

// El texto para el mensaje de sistema; vacío si no hay nada puesto. En
// inglés, como las demás instrucciones; las de la persona van tal cual.
QString personalityBlock(const Personality& personality);

}
