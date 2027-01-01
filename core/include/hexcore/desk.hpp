#pragma once

#include <QAbstractListModel>
#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantList>

#include <functional>

namespace hexcore {

class ConversationStore;

// La mesa de trabajo de una conversación del chat: los ficheros de texto que la
// persona le pasa para trabajar con ellos (un libro por capítulos, una
// documentación, unos apuntes). Siguen donde estén; la mesa solo apunta sus
// rutas, que se guardan con la conversación.
//
// El modelo no recibe su texto: con cada mensaje le llega el índice (`index`,
// nombres, palabras y títulos) y los lee y los cambia por tramos con las
// herramientas de la mesa (desk_tool.hpp). Todo lo que se escribe pasa por
// `write`, que antes guarda la versión anterior: cada cambio se puede deshacer
// (`versions`, `restore`).
//
// Es también la lista que enseña la ventana: una fila por fichero.
class Desk : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
public:
    enum Role {
        PathRole = Qt::UserRole + 1,
        NameRole,        // el nombre con el que lo ve el modelo (ver `label`)
        ExtensionRole,   // sin punto y en minúsculas
        WordsRole,
        ModifiedRole,
        EditableRole,    // false: solo se lee (un PDF)
    };

    explicit Desk(QObject* parent = nullptr);

    // Dónde se guarda la lista de cada conversación y, junto a ella, las
    // versiones anteriores. nullptr: no se guarda nada y las versiones van a
    // una carpeta temporal.
    void setStore(ConversationStore* store);
    // Pone la mesa de esa conversación; 0, una vacía. Lo que se añada a una
    // vacía se guarda cuando la conversación exista (`attach`).
    void open(qint64 conversation);
    // La conversación se acaba de crear: lo que ya había en la mesa es suyo.
    void attach(qint64 conversation);
    qint64 conversation() const { return m_conversation; }

    // Añade un fichero (ruta o dirección `file:`). Devuelve por qué no se
    // pudo, ya en el idioma de la persona, o vacío si está (también si ya estaba).
    Q_INVOKABLE QString add(const QString& pathOrUrl);
    // Varios de una vez (un proyecto). Devuelve los que han entrado; los que no
    // son texto ni PDF, no.
    QStringList addAll(const QStringList& paths);
    // Dónde se guarda lo que no tiene otro sitio: Documentos/Hex.
    static QString homeFolder();
    // Dentro, la carpeta de un proyecto con ese nombre, que aún no existe: la de otra
    // conversación que se llame igual es suya.
    static QString projectHome(const QString& project);
    // Cambia cada vez que se pone la mesa de otra conversación (`open`).
    quint64 opened() const { return m_opened; }
    // Lo quita de la mesa; el fichero no se toca.
    Q_INVOKABLE void remove(const QString& path);
    QStringList files() const;
    Q_INVOKABLE bool has(const QString& path) const { return !path.isEmpty() && rowOf(path) >= 0; }
    bool isEmpty() const { return m_files.isEmpty(); }
    int count() const { return int(m_files.size()); }

    // Vuelve a mirar los ficheros en el disco (palabras, títulos, fecha): la
    // persona puede haberlos cambiado fuera, o un comando del agente. Solo lee los que
    // han cambiado, y de esos avisa (`fileChanged`). `dropGone`: quita los que ya no
    // están, si su carpeta sí (sin ella puede ser un disco desconectado).
    Q_INVOKABLE void refresh(bool dropGone = false);
    // El índice que se le da al modelo con el mensaje, en inglés y sin pasar de
    // `maxChars`: cada fichero con sus palabras y sus títulos. Con `folder` (el agente,
    // que también trabaja con comandos), los nombres van desde esa carpeta.
    QString overview(int maxChars, const QString& folder = {}) const;
    // Cómo empieza ese índice, para encontrarlo en la conversación.
    static QString overviewStart() { return QStringLiteral("[The desk:"); }
    // El fichero al que se refiere el modelo con `name`: el nombre del índice,
    // el nombre a secas o la ruta. Vacío si ninguno de la mesa.
    QString find(const QString& name) const;
    // Cómo se llama en el índice: el nombre; con dos iguales, con las carpetas
    // que hagan falta para distinguirlos.
    QString label(const QString& path) const;
    bool editable(const QString& path) const;

    // Su texto, con los saltos de línea como «\n».
    bool read(const QString& path, QString* text, QString* why) const;
    // Lo sustituye entero por `text`, con los saltos de línea y la codificación
    // que tenía. Antes guarda la versión anterior y devuelve su id en `version`.
    bool write(const QString& path, const QString& text, QString* version, QString* why);
    // Deja ese texto en ese fichero, que puede no existir, y lo pone en la mesa.
    // `keep`: guarda antes la versión que había.
    bool put(const QString& path, const QString& text, bool keep, QString* why);
    // Un fichero nuevo con ese nombre (sin carpeta), en la carpeta del primero
    // de la mesa o, con la mesa vacía, en Documentos/Hex. No pisa a ninguno: si
    // el nombre está cogido lleva un número. Queda en la mesa. Con ella vacía va en
    // una carpeta propia, `project`, para que un proyecto no se mezcle con otro.
    bool create(const QString& name, const QString& text, const QString& project, QString* path, QString* why);
    // Uno que el modelo ya creó en el chat. Si en la mesa hay uno con ese nombre,
    // se pone al día (como `write`, guardando su versión), salvo que `mayReplace` diga
    // que no; si no, es un fichero nuevo como el de `create`.
    bool adopt(const QString& name, const QString& text, const QString& project, QString* path, QString* why,
               const std::function<bool(const QString&)>& mayReplace = {});
    // Uno que llega de fuera (subido desde el móvil), tal cual, en el mismo
    // sitio que `create`. Si la mesa no sabe trabajar con él no se queda: se
    // borra y `why` dice por qué, en el idioma de la persona.
    bool take(const QString& name, const QByteArray& bytes, QString* path, QString* why);

    // Las versiones anteriores de un fichero, la más nueva primero: `id`,
    // `when` (fecha) y `size` (bytes). Se guardan las últimas `kVersions`.
    Q_INVOKABLE QVariantList versions(const QString& path) const;
    // Lo deja como estaba en esa versión; la de ahora queda guardada también.
    Q_INVOKABLE bool restore(const QString& path, const QString& version);
    // Una copia de esa versión para leerla, con la extensión del fichero para
    // que se sepa enseñar ("capitulo @ 2026-12-20 22.04.53.md"); vacío si no
    // está. Se rehace cada vez: no es la versión guardada, que no se toca.
    Q_INVOKABLE QString versionCopy(const QString& path, const QString& version) const;
    static constexpr int kVersions = 50;

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

signals:
    void countChanged();
    // Cambió lo que hay en ese fichero (lo escribió la mesa).
    void fileChanged(const QString& path);

private:
    struct Entry {
        QString path;
        int words = 0;
        QDateTime modified;
        qint64 size = -1;       // -1: no está
        QStringList headings;   // «# Título», con su nivel
        bool editable = true;
    };
    void look(Entry& entry) const;
    // Lo escribe con la codificación que tenía y avisa.
    bool rewrite(const QString& path, const QString& text, QString* version, bool keep, QString* why);
    void save();
    QString historyFor(const QString& path) const;
    // Dónde iría un fichero nuevo con ese nombre (ver `create` y `adopt`); vacío si el
    // nombre no vale.
    QString freeName(const QString& name, QString* why, const QString& project = {}) const;
    bool keepVersion(const QString& path, QString* version, QString* why);
    qsizetype rowOf(const QString& path) const;

    ConversationStore* m_store = nullptr;
    qint64 m_conversation = 0;
    quint64 m_opened = 0;
    QList<Entry> m_files;
};

}
