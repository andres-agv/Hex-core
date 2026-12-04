#pragma once

#include <QAbstractListModel>
#include <QJsonArray>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

#include "hexcore/chat_template.hpp"
#include "hexcore/runtime_client.hpp"

namespace hexcore {

// Los mensajes de la conversación, en orden, para que una vista los pinte.
class MessageModel : public QAbstractListModel {
    Q_OBJECT
public:
    enum Roles { RoleRole = Qt::UserRole + 1, TextRole, NoteRole };

    using QAbstractListModel::QAbstractListModel;

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int append(const QString& role, const QString& text);
    void appendText(int row, const QString& text);
    // Cómo acabó un mensaje cuando no fue de la forma normal: "cancelled",
    // "max_tokens", "context_full" o el texto de un error.
    void setNote(int row, const QString& note);
    void clear();

private:
    struct Message {
        QString role;
        QString text;
        QString note;
    };
    QList<Message> m_messages;
};

// Una conversación con el modelo cargado. Es lo que la interfaz ve del núcleo:
// arranca el motor, manda los mensajes y va publicando la respuesta.
//
// Si el HNF trae plantilla de chat y el motor anuncia los tokens que esa
// plantilla necesita, el prompt lo formatea este cliente con ella: en cada turno se envía la
// conversación entera ya formateada y el motor reutiliza del KV la parte que
// coincide. Si no, se envía solo el mensaje nuevo y formatea el motor.
class ChatSession : public QObject {
    Q_OBJECT
    Q_PROPERTY(State state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString error READ error NOTIFY stateChanged)
    Q_PROPERTY(QString architecture READ architecture NOTIFY modelChanged)
    Q_PROPERTY(int contextLength READ contextLength NOTIFY modelChanged)
    Q_PROPERTY(bool vision READ vision NOTIFY modelChanged)
    Q_PROPERTY(bool usesModelTemplate READ usesModelTemplate NOTIFY modelChanged)
    Q_PROPERTY(int contextUsed READ contextUsed NOTIFY statsChanged)
    Q_PROPERTY(double tokensPerSecond READ tokensPerSecond NOTIFY statsChanged)
    Q_PROPERTY(int trimmedMessages READ trimmedMessages NOTIFY statsChanged)
    Q_PROPERTY(QAbstractItemModel* messages READ messages CONSTANT)
public:
    enum class State { Idle, Loading, Ready, Generating, Failed };
    Q_ENUM(State)

    explicit ChatSession(QObject* parent = nullptr);

    State state() const { return m_state; }
    QString error() const { return m_error; }
    QString architecture() const { return m_runtime.model().architecture; }
    int contextLength() const { return m_runtime.model().maxSeqLen; }
    bool vision() const { return m_runtime.model().multimodal; }
    // true: formatea este cliente con la plantilla del HNF. false: formatea el motor.
    bool usesModelTemplate() const { return m_useTemplate; }
    // Por qué no se usa la plantilla del modelo, si no se usa. Para diagnóstico.
    QString templateNote() const { return m_templateNote; }
    int contextUsed() const { return m_contextUsed; }
    double tokensPerSecond() const { return m_tokensPerSecond; }
    // Mensajes antiguos que siguen en pantalla pero ya no se envían al modelo:
    // se recortan cuando la conversación no cabe en el contexto.
    int trimmedMessages() const { return m_trimmed; }
    // Tokens del último turno que el motor no tuvo que volver a procesar.
    int lastPrefillReused() const { return m_lastPrefillReused; }
    MessageModel* messages() { return &m_messages; }
    RuntimeClient& runtime() { return m_runtime; }

    // Lanza `runtimePath --model modelPath` más los argumentos extra.
    Q_INVOKABLE void start(const QString& runtimePath, const QString& modelPath,
                           const QStringList& extraArguments = {});
    // Envía un mensaje de la persona. No hace nada si el modelo no está libre.
    Q_INVOKABLE void send(const QString& text);
    // Corta la respuesta en curso; lo ya generado se conserva.
    Q_INVOKABLE void stop();
    // Vacía la conversación y el KV del motor.
    Q_INVOKABLE void newConversation();

signals:
    void stateChanged();
    void modelChanged();
    void statsChanged();

private:
    void setState(State state, const QString& error = {});
    void becomeReady(bool useTemplate, const QString& note);
    void finishTurn(const QString& note, const QString& answer, bool failed);
    void dispatchTurn();
    bool dropOldest();

    RuntimeClient m_runtime;
    MessageModel m_messages;
    State m_state = State::Idle;
    QString m_error;

    ChatTemplate m_template;
    bool m_useTemplate = false;
    QString m_templateNote;
    QString m_templateRequest;
    // Lo que se envía al modelo: los turnos terminados que aún caben. Solo se
    // lleva cuando formatea este cliente.
    QJsonArray m_history;
    QJsonObject m_pendingUser;   // el mensaje del turno en curso
    int m_trimmed = 0;

    QString m_turnId;
    int m_answerRow = -1;
    bool m_stopRequested = false;
    int m_contextUsed = 0;
    int m_lastPrefillReused = 0;
    double m_tokensPerSecond = 0;
};

}
