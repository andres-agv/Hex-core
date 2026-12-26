#pragma once

#include <QHash>
#include <QJsonObject>
#include <QString>

// Los modelos de imagen y de video del runtime de mentira.
//
// Imagen: si la ruta del modelo lleva «flux», anuncia `kind: image` y contesta
// peticiones `image` con progreso y un `image_result` de un solo color (sacado del prompt;
// con referencias, el rojo a 255) y semilla 42 si no se pide otra. Un prompt con «lento»
// espera la cancelación; con «sin vram» falla con `insufficient_vram`; con «derrame» avisa
// de `spilled_mib`; con «enorme» anuncia una imagen de 8 GiB que no manda. Un turno es
// `not_text_model`. Con «qwen-image» en la ruta, como Qwen-Image: sin referencias y con
// `native_pixels` de 1280x1280; con «alpha-image», con fondo transparente.
//
// Video: si la ruta lleva «wan2», anuncia `kind: video` (480p y 720p, 24 fps, de 17 a 121
// fotogramas de 4 en 4, primer fotograma sí y último no) y contesta peticiones `video` con
// progreso y un `video_result`. El fichero son unos bytes que empiezan como un MP4 y llevan
// detrás la petición en JSON, para ver en las pruebas qué llegó; con HEXCORE_FAKE_VIDEO, el
// fichero que diga, para verlo en la ventana. «lento», «sin vram» y «enorme», como en
// imagen; con «se rompe» falla con `video_failed`, y con «se muere» el motor se cierra.
//
// Con «t2v» además, como Wan 2.2 T2V-A14B en el motor de verdad: su anuncio, sus límites, el
// progreso con `fraction` y las LoRA; sin fotos de partida. «sin ram» y una LoRA «mala» fallan.
// Con «-i2v», como el I2V-A14B: lo mismo, pero siempre desde una foto, la única de
// `attachment_ids`.
class FakeMedia {
public:
    explicit FakeMedia(const QString& modelPath);
    // El modelo es de imagen o de video (si no, es de texto).
    bool loaded() const { return m_image || m_video; }
    // Lo que va en `ready.model`.
    QJsonObject announcement() const;
    // Contesta una petición `image` o `video`. False: el proceso tiene que acabar.
    bool answer(const QJsonObject& request) const;

private:
    bool image(const QJsonObject& request) const;
    bool video(const QJsonObject& request) const;
    bool textToVideo(const QJsonObject& request) const;

    bool m_alpha = false;
    bool m_qwen = false;
    bool m_image = false;
    bool m_video = false;
    bool m_photoToVideo = false;   // como Wan 2.2 I2V-A14B: siempre desde una foto
    bool m_textToVideo = false;
};

// Lo que comparten las dos partes del runtime de mentira (en fake_runtime.cpp).
void emitEvent(const QJsonObject& event);
bool readRequest(QJsonObject& request);
QJsonObject state();
extern QHash<QString, QString> g_attachments;   // id -> descripción de lo recibido
