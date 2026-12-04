#include "hexcore/model_family.hpp"

namespace hexcore {

ModelFamily modelFamily(const QString& architecture) {
    // Comprobado contra el formato del propio motor con el Gemma 4 E4B:
    // mismos tokens de entrada y misma respuesta (tests/test_runtime_real.cpp).
    if (architecture == QLatin1String("gemma4"))
        return {true, QStringLiteral("<bos>")};
    // Una familia sin comprobar no se adivina.
    return {};
}

}
