#include "hexcore/agent_profile.hpp"

#include <QJsonArray>

namespace hexcore {

namespace {

// El número de `key` si lo es y está entre `low` y `high`; si no, `fallback`.
double number(const QJsonObject& object, const char* key, double low, double high, double fallback) {
    const QJsonValue value = object.value(QLatin1String(key));
    if (!value.isDouble())
        return fallback;
    const double n = value.toDouble();
    return n >= low && n <= high ? n : fallback;
}

}

AgentProfile AgentProfile::fromJson(const QJsonValue& value) {
    AgentProfile profile;
    const QJsonObject object = value.toObject();
    if (object.isEmpty())
        return profile;
    profile.minThinking = int(number(object, "min_thinking", 0, 3, 0));
    profile.temperature = number(object, "temperature", 0, 2, -1);
    // El motor recorta top_k a 64: es el tamaño de su lista de candidatos.
    profile.topK = int(number(object, "top_k", 1, 64, 0));
    profile.topP = number(object, "top_p", 0.01, 1, 0);
    profile.repetitionPenalty = number(object, "repetition_penalty", 1, 2, 0);
    const QJsonValue tools = object.value(QLatin1String("tools"));
    if (tools.isArray()) {
        profile.limitsTools = true;
        for (const QJsonValue& tool : tools.toArray())
            if (tool.isString() && !tool.toString().isEmpty())
                profile.tools.append(tool.toString());
    }
    return profile;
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
