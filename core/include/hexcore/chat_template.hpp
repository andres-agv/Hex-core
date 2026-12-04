#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QString>

#include <memory>

namespace hexcore {

// La plantilla de chat de un modelo (Jinja, la que viaja en su HNF), lista para
// convertir una conversación en el prompt exacto que ese modelo espera.
//
// Se interpreta con las mismas opciones que usa `transformers` para las
// plantillas de chat (`trim_blocks` y `lstrip_blocks`).
class ChatTemplate {
public:
    struct Inputs {
        QJsonArray messages;                 // [{role, content}, ...]
        QJsonArray tools;                    // vacío: sin herramientas
        bool addGenerationPrompt = true;     // deja abierto el turno del modelo
        QString bosToken;
        QString eosToken;
        QJsonObject extra;                   // p. ej. {"enable_thinking": false}
    };

    ChatTemplate();
    ~ChatTemplate();
    ChatTemplate(ChatTemplate&&) noexcept;
    ChatTemplate& operator=(ChatTemplate&&) noexcept;

    // Compila la plantilla. Si no es válida devuelve false y deja el motivo.
    bool load(const QString& source, QString* error = nullptr);
    bool isValid() const;

    // Aplica la plantilla. Falla si no hay plantilla cargada, si ella misma
    // rechaza la conversación (`raise_exception`) o si usa algo no soportado.
    bool render(const Inputs& inputs, QString* prompt, QString* error = nullptr) const;

private:
    struct Private;
    std::unique_ptr<Private> d;
};

}
