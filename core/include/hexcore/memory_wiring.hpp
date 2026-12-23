#pragma once

#include "hexcore/chat_session.hpp"
#include "hexcore/conversation_store.hpp"
#include "hexcore/memory/memory_service.hpp"

// Monta la memoria sobre una sesión: el único sitio que conoce a las dos. La
// memoria lee los mensajes guardados por la API de lectura de `store` (nunca
// abre `conversations.db` por su cuenta) y trabaja con el modelo por los
// turnos de fondo de la sesión. Los avisos llegan en cola: la sesión puede
// estar a medias de lo suyo cuando avisa.
namespace hexcore {

inline void attachMemory(ChatSession& chat, memory::MemoryService& memory, ConversationStore* store) {
    chat.setMemoryHooks(&memory);
    memory.setRunner(
        [&chat](const QJsonArray& messages, int maxTokens, int thinking) {
            return chat.runBackground(messages, maxTokens, thinking);
        },
        [&chat] { return chat.backgroundReady(); });
    memory.setMessageReader([store](qint64 conversation, qint64 message) -> QString {
        if (!store || !store->isOpen())
            return {};
        for (const StoredMessage& stored : store->messages(conversation))
            if (stored.id == message && stored.role == QLatin1String("user"))
                return stored.text;
        return {};
    });
    QObject::connect(&chat, &ChatSession::backgroundFinished, &memory, &memory::MemoryService::backgroundFinished,
                     Qt::QueuedConnection);
    QObject::connect(&chat, &ChatSession::backgroundFailed, &memory, &memory::MemoryService::backgroundFailed,
                     Qt::QueuedConnection);
    QObject::connect(&chat, &ChatSession::backgroundAvailable, &memory,
                     &memory::MemoryService::backgroundAvailable, Qt::QueuedConnection);
    QObject::connect(&chat, &ChatSession::conversationRemoved, &memory,
                     &memory::MemoryService::conversationRemoved, Qt::QueuedConnection);
    // Cuántos recuerdos caben depende del contexto del modelo elegido.
    const auto fit = [&chat, &memory] { memory.setContextTokens(chat.contextLength()); };
    QObject::connect(&chat, &ChatSession::modelChanged, &memory, fit);
    fit();
    // El disquete junto a los mensajes de los que se guardó algo: al abrir una
    // conversación y cada vez que cambian los recuerdos (guardar, olvidar).
    const auto mark = [&chat, &memory] {
        chat.messages()->setRemembered(memory.rememberedMessages(chat.currentConversation()));
    };
    QObject::connect(&chat, &ChatSession::conversationChanged, &memory, mark);
    QObject::connect(&memory, &memory::MemoryService::factsChanged, &chat, mark);
    QObject::connect(&memory, &memory::MemoryService::enabledChanged, &chat, mark);
}

}
