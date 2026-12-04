#pragma once

#include <QByteArray>
#include <QString>

namespace hexcore {

// Una imagen lista para el motor: `height` filas de `stride` bytes, tres por
// píxel (rojo, verde, azul).
struct RgbImage {
    QByteArray pixels;
    int width = 0;
    int height = 0;
    int stride = 0;
};

// Lee un fichero de imagen (PNG, JPEG y lo que Qt sepa abrir), lo endereza según
// su orientación y lo deja en RGB8. El tamaño que el modelo necesita lo decide el
// motor; aquí solo se reduce lo que pase de 4096 píxeles de lado, para no mandar
// por la tubería decenas de megas que el motor va a encoger igual.
bool loadRgbImage(const QString& path, RgbImage* image, QString* error = nullptr);

}
