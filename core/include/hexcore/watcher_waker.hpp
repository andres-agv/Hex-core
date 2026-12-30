#pragma once

// Cuando un observador ve algo y la persona pidió que entonces se hiciera otra
// cosa («y si se cae, reiníciala»), aquí se pone al agente a ello: abre la
// conversación de ese observador y le manda el aviso (`ChatSession::sendNotice`).
//
// Con cuidado: espera a que el motor esté libre; si la persona está usando Hex
// en otra conversación, o tiene un mensaje a medias, no se la cambia; deja un
// rato entre una vez y otra; y tras unas cuantas seguidas sin que la persona
// escriba, lo deja y lo dice. Lo que haya que cambiar pide permiso como siempre.

#include <QDateTime>
#include <QHash>
#include <QList>
#include <QObject>
#include <QStringList>
#include <QTimer>

#include <functional>

namespace hexcore {

class ChatSession;
class Watchers;

class WatcherWaker : public QObject {
    Q_OBJECT
public:
    // Las veces seguidas que se despierta por un observador sin que la persona
    // escriba en su conversación.
    static constexpr int kMaxAlone = 10;

    WatcherWaker(ChatSession* chat, Watchers* watchers, QObject* parent = nullptr);

    // La tarjeta es de otro ahora mismo (prestada): se espera.
    void setTaken(std::function<bool()> taken) { m_taken = std::move(taken); }
    // La persona tiene algo escrito sin mandar: no se le cambia la pantalla.
    void setDrafting(std::function<bool()> drafting) { m_drafting = std::move(drafting); }
    // La persona acaba de usar Hex (aquí o desde el móvil).
    void personHere();
    // Vuelve a mirar si ya se puede.
    void tryAgain();

    int waitingForTests() const { return int(m_pending.size()); }
    // Cuánto sin usarse para cambiarle de conversación, y lo que se deja entre
    // una vez y otra.
    void setTimesForTests(int idleMs, int gapMs) { m_idleMs = idleMs; m_gapMs = gapMs; }

signals:
    // Ya son muchas seguidas: no se le vuelve a despertar por ese observador
    // hasta que la persona escriba en su conversación.
    void tired(qint64 watcher);

private:
    struct Pending {
        qint64 watcher = 0;
        QStringList said;
        int more = 0;   // los que no caben
    };
    void note(qint64 id, const QString& what, const QString& text);
    void look();
    bool free() const;

    ChatSession* m_chat;
    Watchers* m_watchers;
    std::function<bool()> m_taken, m_drafting;
    QList<Pending> m_pending;
    QHash<qint64, QDateTime> m_last;
    QHash<qint64, int> m_alone;
    QDateTime m_used;
    QTimer m_timer;
    bool m_moving = false;   // el cambio de conversación es cosa de aquí
    int m_idleMs = 5 * 60 * 1000;
    int m_gapMs = 5 * 60 * 1000;
};

}
