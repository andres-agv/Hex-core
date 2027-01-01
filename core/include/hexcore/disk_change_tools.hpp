#pragma once

#include <QList>
#include <QStringList>

#include <functional>

#include "hexcore/confirmed_tool.hpp"

namespace hexcore {

// Vaciar la papelera, para el modo agente: `empty_recycle_bin`. Lo que hay
// dentro se borra del todo, así que pregunta enseñando lo que ocupa la de
// cada disco. Es lo que de verdad libera el sitio de lo mandado a la
// papelera. Hoy solo en Windows; en los demás dice que no sabe.
class BinEmptier : public ConfirmedTool {
    Q_OBJECT
public:
    // La papelera de un disco: su raíz y lo que ocupa.
    struct Bin {
        QString root;
        qint64 used = 0;
    };
    explicit BinEmptier(QObject* parent = nullptr);
    ~BinEmptier() override { stopWork(); }

    ToolInfo info() const override;
    QJsonArray declarations() const override;
    QString instructions() const override;
    QStringList rules() const override;
    ToolActivity writing() const override;
    ToolActivity running(const ToolCall& call) const override;
    ToolActivity afterwards() const override;
    QString unavailable() const override;

    // Las pruebas ponen otras para no tocar la de verdad: qué papeleras hay
    // con algo dentro, y cómo se vacía la de un disco.
    void setBins(std::function<QList<Bin>()> bins) { m_bins = std::move(bins); }
    void setEmptier(std::function<bool(const QString& root, QString* why)> emptier) { m_emptier = std::move(emptier); }

protected:
    bool prepare(const ToolCall& call, const Work& work, ToolPermission* ask, QString* error) override;
    QString perform(const ToolCall& call, const Work& work, bool* failed) override;

private:
    std::function<QList<Bin>()> m_bins;
    std::function<bool(const QString&, QString*)> m_emptier;
    // Las que se preguntaron: las que se vacían.
    QList<Bin> m_asked;
};

// Mover ficheros y carpetas a otra carpeta y crear carpetas, para el modo
// agente: `move_items` y `create_folder`. Nunca pisa nada: si en el destino
// ya hay algo con ese nombre, no mueve. En el mismo disco es un cambio de
// sitio instantáneo; a otro disco copia, y solo con la copia entera quita el
// original (si se para a medias, deshace la copia y el original sigue). Con
// las mismas negativas que la papelera para lo que no se debe tocar.
class ItemMover : public ConfirmedTool {
    Q_OBJECT
public:
    explicit ItemMover(QObject* parent = nullptr);
    ~ItemMover() override { stopWork(); }

    ToolInfo info() const override;
    QJsonArray declarations() const override;
    QString instructions() const override;
    QStringList rules() const override;
    ToolActivity writing() const override;
    ToolActivity running(const ToolCall& call) const override;
    ToolActivity afterwards() const override;
    QString unavailable() const override;

    // Solo para las pruebas: mueve siempre copiando, como a otro disco, para
    // probar ese camino en un equipo con un disco solo.
    void setAlwaysCopy(bool always) { m_alwaysCopy = always; }

protected:
    bool prepare(const ToolCall& call, const Work& work, ToolPermission* ask, QString* error) override;
    QString perform(const ToolCall& call, const Work& work, bool* failed) override;

private:
    bool m_alwaysCopy = false;
    // Lo comprobado al preguntar: qué se mueve, adónde y cuánto es.
    QStringList m_paths;
    QString m_to;
    qint64 m_bytes = 0;
};

}
