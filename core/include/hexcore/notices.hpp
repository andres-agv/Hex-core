#pragma once

// Los avisos de Hex: lo que conviene saber sin estar mirando (que acabó una
// respuesta larga, que se espera un permiso, que el Estudio terminó, que un
// observador ha visto algo). Aquí se decide qué se avisa y con qué freno; quien
// lo enseña (la bandeja del sistema, la página del móvil) solo lo pinta.

#include <QDateTime>
#include <QElapsedTimer>
#include <QHash>
#include <QMetaType>
#include <QObject>
#include <QString>
#include <QTimer>

namespace hexcore {

class ChatSession;
class Watchers;
struct ChatEvent;
namespace studio {
class Studio;
}

struct Notice {
    // answer, permission, studio o watcher.
    QString kind;
    QString title;
    QString text;
    // La conversación que hay que abrir para verlo; 0, ninguna.
    qint64 conversation = 0;
};

class Notices : public QObject {
    Q_OBJECT
public:
    Notices(ChatSession* chat, Watchers* watchers, studio::Studio* studio, QObject* parent = nullptr);

    // El interruptor de Ajustes. Apagado, no avisa de nada.
    void setEnabled(bool on) { m_enabled = on; }
    // Uno que decide otro (el agente deja de responder a un observador).
    void tell(const Notice& notice);

    // Solo para pruebas: desde cuándo una respuesta es larga y cada cuánto avisa
    // un mismo observador.
    void setTimesForTests(int slowMs, int gapMs) { m_slowMs = slowMs; m_gapMs = gapMs; }

signals:
    void noticed(const hexcore::Notice& notice);

private:
    void follow(const ChatEvent& event);
    void askedPermission();
    void watcherSaid(qint64 id, const QString& what, const QString& text);
    void tellHeld();

    // Lo que un observador ha dicho dentro del freno: sale junto al acabar.
    struct Held {
        QString title, last;
        qint64 conversation = 0;
        int count = 0;
    };

    ChatSession* m_chat;
    Watchers* m_watchers;
    bool m_enabled = true;
    int m_slowMs = 15000;
    int m_gapMs = 60000;
    QElapsedTimer m_answering;
    bool m_awaited = false;       // la respuesta es a un observador: avisa siempre
    QString m_answer;
    QString m_permission;         // la pregunta de la que ya se avisó
    QHash<qint64, QDateTime> m_told;
    QHash<qint64, Held> m_held;
    QTimer m_heldTimer;
    int m_made = 0, m_failed = 0; // lo que lleva el Estudio desde que empezó
};

}

Q_DECLARE_METATYPE(hexcore::Notice)
