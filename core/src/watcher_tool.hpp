#pragma once

// `watchers`: con lo que el modelo crea, mira, repite, para y borra los
// observadores que lleva Hex (`hexcore::Watchers`). Crear pregunta siempre; lo
// demás, solo si vuelve a arrancar algo que la persona no aprobó para eso.
// Mirar puede esperar un rato, para que investigue en la misma respuesta.

#include <QPointer>
#include <QTimer>

#include "hexcore/chat_tool.hpp"
#include "hexcore/watchers.hpp"

namespace hexcore::detail {

class WatcherTool : public ChatTool {
    Q_OBJECT
public:
    explicit WatcherTool(Watchers* watchers, QObject* parent = nullptr);

    ToolInfo info() const override;
    QJsonArray declarations() const override;
    QString instructions() const override;
    QStringList rules() const override;
    ToolActivity writing() const override;
    ToolActivity running(const ToolCall& call) const override;
    ToolActivity afterwards() const override;
    QString unavailable() const override;
    bool repeatable(const ToolCall&) const override { return true; }

    void beginMessage() override { m_warned = 0; }
    void run(const ToolCall& call, const ToolContext& context) override;
    void permit(bool allowed) override;
    void cancel() override;
    // Lo lanzado se queda en marcha aunque se pare el turno: se deja de esperar
    // y el resultado dice cómo está.
    bool performing() const override { return m_ending != 0 || (m_watching != 0 && m_changed); }
    void wrapUp() override;

private:
    void create(const ToolContext& context);
    void resume(const Watcher& watcher);
    void ask(const Watcher& watcher);
    // Hace lo que se preguntó (o lo que no hacía falta preguntar).
    void act();
    QString list(qint64 conversation) const;
    // Espera `seconds`, o menos si antes acaba, y cuenta cómo está.
    void watch(qint64 id, int seconds, bool changed);
    void report();
    // Contesta a stop o delete cuando ya no queda nada suyo, o si se cansa de esperar.
    void ended(bool giveUp);
    void answer(const QString& text, bool failed = false, bool made = false);

    QPointer<Watchers> m_watchers;
    ToolCall m_call;
    int m_room = 0;
    // Lo que espera permiso: con `id`, volver a arrancar ese; sin él, uno nuevo.
    Watcher m_wanted;
    bool m_asking = false;
    // El que se está mirando; 0, ninguno.
    qint64 m_watching = 0;
    bool m_changed = false;
    // El que se está parando o borrando; 0, ninguno.
    qint64 m_ending = 0;
    bool m_wasActive = false;
    // Las veces que se le ha dicho en este mensaje que el script hace el trabajo él solo.
    int m_warned = 0;
    QTimer m_wait;
};

}
