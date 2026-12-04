#include "hexcore/image.hpp"

#include <QCoreApplication>
#include <QImage>
#include <QImageReader>

namespace hexcore {

namespace {
const int kMaxSide = 4096;
}

bool loadRgbImage(const QString& path, RgbImage* image, QString* error) {
    QImageReader reader(path);
    reader.setAutoTransform(true);
    QImage read = reader.read();
    if (read.isNull()) {
        if (error)
            *error = QCoreApplication::translate("hexcore", "Could not read the image: %1").arg(reader.errorString());
        return false;
    }
    if (read.width() > kMaxSide || read.height() > kMaxSide)
        read = read.scaled(kMaxSide, kMaxSide, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    const QImage rgb = read.convertToFormat(QImage::Format_RGB888);
    image->pixels = QByteArray(reinterpret_cast<const char*>(rgb.constBits()), rgb.sizeInBytes());
    image->width = rgb.width();
    image->height = rgb.height();
    image->stride = int(rgb.bytesPerLine());
    return true;
}

}
