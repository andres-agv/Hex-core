#pragma once

#include <QString>

namespace hexcore {

// Lo que hay que saber de una familia de modelos para aplicar su plantilla y
// que el HNF todavía no cuenta por el protocolo. ES EL ÚNICO SITIO del cliente
// donde se escribe algo por familia: cuando el motor anuncie estos datos en
// `ready`, este fichero desaparece.
struct ModelFamily {
    bool known = false;   // false: no se aplica la plantilla, formatea el motor
    QString bosToken;     // valor de `bos_token` para la plantilla
};

// `architecture` es el que anuncia el motor en `ready.model.architecture`.
ModelFamily modelFamily(const QString& architecture);

}
