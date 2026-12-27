#pragma once

#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QSize>
#include <QString>

#include "hexcore/runtime_client.hpp"

// El Estudio: generar imágenes y videos con un formulario, fuera del chat. Aquí,
// lo que se pide y lo que sale, tal como se guarda (studio_store.hpp).
namespace hexcore::studio {

// Una LoRA de estilo, movimiento o personaje para un video: sus ficheros, donde
// los tenga la persona. Un modelo con dos mitades (Wan 2.2) las lleva por parejas:
// `high`, la del mucho ruido, y `low`, la del poco. Un fichero que trae las dos va
// solo, en `high`; «-» en una deja esa mitad sin LoRA. Como las pide el motor.
struct Lora {
    QString high;
    QString low;
    double strength = 1;
};

// Lo que la persona rellena. Va entero a disco: con ello se repite o se cambia
// un dato. Lo que no se toca (0, -1 o vacío) lo decide el modelo.
struct Form {
    QString prompt;
    QString negativePrompt;
    QString aspect;         // «16:9», «1:1»…; vacía: la de la imagen de partida o 16:9
    QString resolution;     // video: la del modelo («720p»); imagen: low, standard, high o max
    double seconds = 0;     // solo video
    int steps = 0;
    double guidance = -1;
    qint64 seed = -1;       // -1: la elige el motor
    bool transparent = false;   // solo imagen, si el modelo sabe
    // Imágenes de partida, por su nombre en la carpeta del Estudio.
    QString firstFrame;
    QString lastFrame;
    QStringList references;
    QList<Lora> loras;      // solo video, si el modelo las admite
    // Solo imagen: la escena de la que partirá un video. Lo que sale en la foto
    // (`references`) se lleva a donde dice `prompt`, sin cambiarlo. El resto del
    // formulario es el del video, para seguir con él al animarla.
    bool scene = false;

    QJsonObject toJson() const;
    static Form fromJson(const QJsonObject& json);
    // Lo que se le pide al motor: lo que escribió la persona y, en una escena, que
    // lo de la foto siga igual.
    QString enginePrompt() const;
    // Los ficheros de partida que usa.
    QStringList inputs() const;
};

// Un resultado de una petición: cada variante es uno.
struct Result {
    enum class State { Pending, Running, Done, Failed, Stopped };
    qint64 id = 0;
    qint64 requestId = 0;
    State state = State::Pending;
    qint64 seed = -1;       // la pedida; al acabar, la que usó el motor
    QString file;           // nombre en la carpeta del Estudio
    int width = 0, height = 0;
    int frames = 0, fps = 0;
    int steps = 0;
    qint64 bytes = 0;
    qint64 ms = 0;          // lo que tardó
    QString error;
};

struct Request {
    qint64 id = 0;
    QString kind;           // «image» o «video»
    QString model;          // la ruta, o el nombre del fichero si es de otro equipo
    Form form;
    QDateTime createdAt;
    QList<Result> results;  // en el orden en que se pidieron
};

QString stateName(Result::State state);
Result::State stateOf(const QString& name);

// Las LoRA que hay en esos ficheros: los que van por parejas se juntan por el
// nombre («…high_noise…» y «…low_noise…»), buscando el que falte en su carpeta.
QList<Lora> lorasIn(const QStringList& files);
QJsonArray lorasToJson(const QList<Lora>& loras);

// Ancho entre alto de «16:9»; 0 si no se entiende.
double ratioOf(const QString& aspect);
// El tamaño con esa forma más cercano a `pixels` sin pasarse, con los lados
// múltiplos de `multiple` y de al menos `least`.
QSize sizeFor(double ratio, qint64 pixels, int multiple, int least);
// Los de cada petición con lo que admite el modelo. `picture`: el tamaño de la
// imagen de partida, si la hay.
QSize imageSizeFor(const Form& form, const ImageInfo& caps, const QSize& picture);
QSize videoSizeFor(const Form& form, const VideoInfo& caps, const QSize& picture);

}
