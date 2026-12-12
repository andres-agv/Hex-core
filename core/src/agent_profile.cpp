#include "hexcore/agent_profile.hpp"

#include <QJsonArray>

namespace hexcore {

AgentProfile AgentProfile::fromJson(const QJsonValue& value) {
    return AgentProfile().overriddenBy(value.toObject());
}

AgentProfile AgentProfile::overriddenBy(const QJsonObject& object) const {
    AgentProfile profile = *this;
    const AgentProfile none;
    // Si la clave está: su valor si vale, lo de cualquier modelo si es null y,
    // si no vale, como estaba.
    const auto field = [&](const char* key, auto& target, auto noneValue, double low, double high) {
        const QJsonValue value = object.value(QLatin1String(key));
        if (value.isNull())
            target = noneValue;
        else if (value.isDouble() && value.toDouble() >= low && value.toDouble() <= high)
            target = decltype(noneValue)(value.toDouble());
    };
    field("min_thinking", profile.minThinking, none.minThinking, 0, 3);
    field("temperature", profile.temperature, none.temperature, 0, 2);
    // El motor recorta top_k a 64: es el tamaño de su lista de candidatos.
    field("top_k", profile.topK, none.topK, 1, 64);
    field("top_p", profile.topP, none.topP, 0.01, 1);
    field("repetition_penalty", profile.repetitionPenalty, none.repetitionPenalty, 1, 2);
    const QJsonValue tools = object.value(QLatin1String("tools"));
    if (tools.isNull()) {
        profile.limitsTools = false;
        profile.tools.clear();
    } else if (tools.isArray()) {
        profile.limitsTools = true;
        profile.tools.clear();
        for (const QJsonValue& tool : tools.toArray())
            if (tool.isString() && !tool.toString().isEmpty())
                profile.tools.append(tool.toString());
    }
    return profile;
}

QVariantMap AgentProfile::toVariantMap() const {
    QVariantMap out = sampling().toVariantMap();
    if (minThinking > 0)
        out.insert(QStringLiteral("min_thinking"), minThinking);
    if (temperature >= 0)
        out.insert(QStringLiteral("temperature"), temperature);
    if (limitsTools)
        out.insert(QStringLiteral("tools"), tools);
    return out;
}

int AgentProfile::thinkingLevel(int chosen) const { return qMax(chosen, minThinking); }

double AgentProfile::turnTemperature(double app) const { return temperature >= 0 ? temperature : app; }

QJsonObject AgentProfile::sampling() const {
    QJsonObject out;
    if (topK > 0)
        out.insert(QStringLiteral("top_k"), topK);
    if (topP > 0)
        out.insert(QStringLiteral("top_p"), topP);
    if (repetitionPenalty > 0)
        out.insert(QStringLiteral("repetition_penalty"), repetitionPenalty);
    return out;
}

bool AgentProfile::allows(const QString& id, const QString& within) const {
    return !limitsTools || tools.contains(id) || (!within.isEmpty() && tools.contains(within));
}

}
