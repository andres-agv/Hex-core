#pragma once

// Dos lecturas más del disco, para `DiskExplorer`: los ficheros repetidos de
// una carpeta y los sitios de siempre donde se acumula lo que se puede quitar.
// Solo leen. Interno.

#include <QJsonObject>
#include <QString>

#include "disk_walk.hpp"

namespace hexcore::detail {

// Los ficheros idénticos bajo `folder` (`min_size_mb`: de qué tamaño en
// adelante; 1 MB si no se dice), por grupos, primero los que más sobran. Dos
// ficheros son el mismo si miden igual y tienen los mismos bytes: se comparan
// enteros mientras dé tiempo, y de los que no dio se dice que no se comparó
// todo. Dos nombres del mismo fichero (enlaces duros) no cuentan como copia.
QString findDuplicates(const QString& folder, const QJsonObject& arguments, Budget& budget);

// Lo que ocupan los sitios de siempre: temporales, cachés de navegadores y de
// herramientas, volcados de fallos, instaladores en Descargas, la papelera y
// lo que es de Windows. De cada uno dice quién lo puede quitar y cómo.
QString cleanupCandidates(Budget& budget);

}
