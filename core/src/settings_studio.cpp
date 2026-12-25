// Los ajustes del Estudio: con qué modelos se hizo lo último, para volver a
// proponerlos. No recargan nada: el modelo se carga al generar.
#include "hexcore/settings.hpp"

#include <QDir>
#include <QSettings>

namespace hexcore {

namespace {
const QLatin1String kStudioImage("studio/image_model");
const QLatin1String kStudioVideo("studio/video_model");
}

void Settings::openStudio() {
    m_studioImageModel = m_file->value(kStudioImage).toString();
    m_studioVideoModel = m_file->value(kStudioVideo).toString();
}

void Settings::setStudioImageModel(const QString& model) {
    const QString value = QDir::fromNativeSeparators(model.trimmed());
    if (value == m_studioImageModel)
        return;
    m_studioImageModel = value;
    store(kStudioImage, value);
    emit studioChanged();
}

void Settings::setStudioVideoModel(const QString& model) {
    const QString value = QDir::fromNativeSeparators(model.trimmed());
    if (value == m_studioVideoModel)
        return;
    m_studioVideoModel = value;
    store(kStudioVideo, value);
    emit studioChanged();
}

}
