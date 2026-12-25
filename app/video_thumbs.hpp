#pragma once

#include <QObject>
#include <QSet>
#include <QStringList>
#include <QTimer>

#include <memory>

class QMediaPlayer;
class QVideoSink;

namespace hexui {

// Las miniaturas de los videos del Estudio: su primer fotograma, guardado al
// lado como `<video>.jpg`. Se hacen de una en una y solo cuando alguien las
// pide; el reproductor no se crea hasta entonces.
class VideoThumbs : public QObject {
    Q_OBJECT
public:
    explicit VideoThumbs(QObject* parent = nullptr);
    ~VideoThumbs() override;

    // La ruta de la miniatura de ese video. Vacía si aún no está: se pone a
    // hacerla y avisa con `made`.
    Q_INVOKABLE QString of(const QString& video);
    // El video se va a borrar: que no quede abierto.
    Q_INVOKABLE void forget(const QString& video);

signals:
    void made(const QString& video);

private:
    void next();
    void finish();

    std::unique_ptr<QMediaPlayer> m_player;
    std::unique_ptr<QVideoSink> m_sink;
    QTimer m_patience;
    QStringList m_queue;
    QString m_current;
    QSet<QString> m_failed;   // no se abrieron: no se insiste
};

}
