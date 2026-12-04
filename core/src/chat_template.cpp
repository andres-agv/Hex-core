#include "hexcore/chat_template.hpp"

#include <QJsonDocument>

#include <minja/minja.hpp>

namespace hexcore {

namespace {

nlohmann::ordered_json toJson(const QJsonValue& value) {
    // Un viaje por texto: es pequeño frente a generar, y evita mantener a mano
    // la correspondencia entre los dos tipos de JSON.
    const QByteArray text = value.isArray() ? QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact)
                                            : QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact);
    return nlohmann::ordered_json::parse(text.constData(), text.constData() + text.size());
}

void setError(QString* error, const char* what) {
    if (error)
        *error = QString::fromUtf8(what);
}

}

struct ChatTemplate::Private {
    std::shared_ptr<minja::TemplateNode> root;
};

ChatTemplate::ChatTemplate() : d(std::make_unique<Private>()) {}
ChatTemplate::~ChatTemplate() = default;
ChatTemplate::ChatTemplate(ChatTemplate&&) noexcept = default;
ChatTemplate& ChatTemplate::operator=(ChatTemplate&&) noexcept = default;

bool ChatTemplate::load(const QString& source, QString* error) {
    d->root.reset();
    try {
        minja::Options options;
        options.trim_blocks = true;
        options.lstrip_blocks = true;
        options.keep_trailing_newline = false;
        d->root = minja::Parser::parse(source.toStdString(), options);
    } catch (const std::exception& e) {
        setError(error, e.what());
        return false;
    }
    return d->root != nullptr;
}

bool ChatTemplate::isValid() const {
    return d->root != nullptr;
}

bool ChatTemplate::render(const Inputs& inputs, QString* prompt, QString* error) const {
    if (!d->root) {
        setError(error, "no hay plantilla cargada");
        return false;
    }
    try {
        nlohmann::ordered_json values = inputs.extra.isEmpty() ? nlohmann::ordered_json::object()
                                                               : toJson(inputs.extra);
        values["messages"] = toJson(inputs.messages);
        if (!inputs.tools.isEmpty())
            values["tools"] = toJson(inputs.tools);
        values["add_generation_prompt"] = inputs.addGenerationPrompt;
        values["bos_token"] = inputs.bosToken.toStdString();
        values["eos_token"] = inputs.eosToken.toStdString();

        auto context = minja::Context::make(minja::Value(values));
        // Las plantillas la usan para rechazar conversaciones que no admiten.
        context->set("raise_exception", minja::Value::callable(
            [](const std::shared_ptr<minja::Context>&, minja::ArgumentsValue& args) -> minja::Value {
                throw std::runtime_error(args.args.empty() ? std::string("raise_exception")
                                                           : args.args[0].get<std::string>());
            }));
        *prompt = QString::fromStdString(d->root->render(context));
    } catch (const std::exception& e) {
        setError(error, e.what());
        return false;
    }
    return true;
}

}
