#include "hexcore/image.hpp"

#include <QCoreApplication>
#include <QImage>
#include <QImageReader>
#include <QPainter>

namespace hexcore {

namespace {
const int kMaxSide = 4096;
}

bool loadRgbImage(const QString& path, RgbImage* image, QString* error, bool keepAlpha) {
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
    image->alpha = keepAlpha && read.hasAlphaChannel();
    if (!image->alpha && read.hasAlphaChannel()) {
        QImage white(read.size(), QImage::Format_RGB888);
        white.fill(Qt::white);
        QPainter painter(&white);
        painter.drawImage(0, 0, read);
        painter.end();
        read = white;
    }
    const QImage rgb = read.convertToFormat(image->alpha ? QImage::Format_RGBA8888 : QImage::Format_RGB888);
    image->pixels = QByteArray(reinterpret_cast<const char*>(rgb.constBits()), rgb.sizeInBytes());
    image->width = rgb.width();
    image->height = rgb.height();
    image->stride = int(rgb.bytesPerLine());
    return true;
}

QSize pictureSize(const QString& path) {
    const QImageReader reader(path);
    return reader.transformation() & QImageIOHandler::TransformationRotate90 ? reader.size().transposed() : reader.size();
}

QImage imageFromEngine(const QJsonObject& event, const QByteArray& pixels) {
    const int width = event.value(QStringLiteral("width")).toInt();
    const int height = event.value(QStringLiteral("height")).toInt();
    const int channels = event.value(QStringLiteral("kind")).toString() == QLatin1String("rgba8") ? 4 : 3;
    const bool transparent = channels == 4 && event.value(QStringLiteral("transparent")).toBool();
    const qint64 stride = event.value(QStringLiteral("stride")).toInteger(qint64(width) * channels);
    if (width <= 0 || height <= 0 || stride < qint64(width) * channels || stride > (1 << 30) ||
        pixels.size() < stride * height)
        return {};
    const QImage view(reinterpret_cast<const uchar*>(pixels.constData()), width, height, qsizetype(stride),
                      channels == 4 ? QImage::Format_RGBA8888 : QImage::Format_RGB888);
    // Una copia: los píxeles son de quien llama.
    return channels == 4 && !transparent ? view.convertToFormat(QImage::Format_RGB888) : view.copy();
}

}
