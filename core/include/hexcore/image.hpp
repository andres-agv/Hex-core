#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QSize>
#include <QString>

class QImage;

namespace hexcore {

// Una imagen lista para el motor: `height` filas de `stride` bytes, tres por
// píxel (rojo, verde, azul), o cuatro con `alpha` (y el alfa sin premultiplicar).
struct RgbImage {
    QByteArray pixels;
    int width = 0;
    int height = 0;
    int stride = 0;
    bool alpha = false;
};

// Lee un fichero de imagen (PNG, JPEG y lo que Qt sepa abrir), lo endereza según
// su orientación y lo deja en RGB8. El tamaño que el modelo necesita lo decide el
// motor; aquí solo se reduce lo que pase de 4096 píxeles de lado, para no mandar
// por la tubería decenas de megas que el motor va a encoger igual.
// Con `keepAlpha`, una imagen con transparencia queda en RGBA8; sin él, lo
// transparente se pinta sobre blanco (como hacen los modelos de visión).
bool loadRgbImage(const QString& path, RgbImage* image, QString* error = nullptr, bool keepAlpha = false);

// Lo que mide una imagen sin leerla entera, ya enderezada como la deja
// `loadRgbImage`: una foto de móvil en vertical suele venir tumbada y con el giro
// apuntado. Vacío si no se puede leer.
QSize pictureSize(const QString& path);

// La imagen que mandó el motor: la línea `image_result` y sus píxeles (rgb8, o
// rgba8 si se pidió alfa; con fondo transparente se queda con él). Nula si no
// están todos.
QImage imageFromEngine(const QJsonObject& event, const QByteArray& pixels);

}
