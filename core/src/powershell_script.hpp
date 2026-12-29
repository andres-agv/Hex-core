#pragma once

// El script con el que `run_command` corre un comando en PowerShell 5.1: que los
// errores salgan como texto, que `curl` sea el programa y que los archivos se
// lean y se guarden sin estropear los acentos. Interno de CommandRunner.

#include <QString>

namespace hexcore::detail {

// `sink`: adónde va cada línea; vacío, a la salida del proceso. `exitFile`: dónde
// deja su código de salida al acabar (lo que corre suelto no lo devuelve).
QString powershellScript(const QString& command, const QString& sink = {}, const QString& exitFile = {});
// Como lo quiere `-EncodedCommand`.
QString encodedPowershell(const QString& script);

}
