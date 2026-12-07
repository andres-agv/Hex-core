// RuntimeRealTest: las ayudas que comparten las pruebas, init y main. Las
// pruebas van en test_runtime_real_<tema>.cpp.
#include "test_runtime_real.hpp"

// ¿Reescribe la plantilla el final de un turno ya contestado? La del Qwen 3.5 y 3.6
// quita del historial el bloque de pensamiento con el que se abrió la respuesta, así
// que el prompt siguiente solo coincide con el KV hasta esa marca; la de Gemma 4 lo
// deja como estaba.
bool rewritesAnsweredTurn(const QString& source, const hexcore::ModelInfo& model) {
    hexcore::ChatTemplate chatTemplate;
    if (!chatTemplate.load(source))
        return false;
    hexcore::ChatTemplate::Inputs inputs;
    inputs.messages = {QJsonObject{{"role", "user"}, {"content", "a"}}};
    inputs.bosToken = model.bosToken;
    inputs.eosToken = model.eosToken;
    inputs.extra = {{"enable_thinking", false}};
    QString open, answered;
    if (!chatTemplate.render(inputs, &open))
        return false;
    inputs.messages.append(QJsonObject{{"role", "assistant"}, {"content", "b"}});
    inputs.messages.append(QJsonObject{{"role", "user"}, {"content", "c"}});
    return chatTemplate.render(inputs, &answered) && !answered.startsWith(open);
}

// Lo que el turno siguiente a `previous` tiene que reaprovechar como poco. Si la
// plantilla no reescribe nada, todo lo que había en el KV salvo un par de tokens en
// la costura con el cierre del turno. Si lo reescribe, el prompt de `previous` menos
// su bloque de pensamiento final: el motor guarda copia justo antes de esa marca y
// admite detrás hasta 8 tokens de blanco y cierre (RUNTIME_PROTOCOL.md del motor).
int mustReuse(const QJsonObject& previous, bool rewrites) {
    const QJsonObject state = previous.value("model_state").toObject();
    if (!rewrites)
        return state.value("cache_position").toInt() - 2;
    return state.value("cache_position_before").toInt() +
           previous.value("usage").toObject().value("prefill_tokens").toInt() - 8;
}

// Los enteros que aparecen en un texto, en su orden.
QList<int> numbersIn(const QString& text) {
    QList<int> numbers;
    qsizetype i = 0;
    while (i < text.size()) {
        if (!text.at(i).isDigit()) {
            ++i;
            continue;
        }
        int value = 0;
        while (i < text.size() && text.at(i).isDigit())
            value = value * 10 + text.at(i++).digitValue();
        numbers.append(value);
    }
    return numbers;
}

void RuntimeRealTest::init() {
    if (qEnvironmentVariable("HEXCORE_MEMORY_ONLY") == QLatin1String("1") &&
        QLatin1String(QTest::currentTestFunction()) != QLatin1String("memoriaConElModeloDeVerdad"))
        QSKIP("HEXCORE_MEMORY_ONLY=1");
}

// Sin motor y modelo indicados no hay nada que probar: 77 le dice a CTest «saltada».
int main(int argc, char* argv[]) {
    if (qEnvironmentVariableIsEmpty("HEXCORE_RUNTIME") || qEnvironmentVariableIsEmpty("HEXCORE_MODEL"))
        return 77;
    QCoreApplication app(argc, argv);
    RuntimeRealTest test;
    return QTest::qExec(&test, argc, argv);
}
