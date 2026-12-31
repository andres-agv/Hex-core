// El mismo cliente contra helios_runtime y un modelo de verdad. Solo corre si
// HEXCORE_RUNTIME y HEXCORE_MODEL apuntan al ejecutable y al HNF; necesita GPU.
// Las pruebas van repartidas por tema en test_runtime_real_<tema>.cpp; aquí, la
// clase y las ayudas que comparten.
#pragma once

#include <QColor>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "desk_home.hpp"
#include "hexcore/chat_session.hpp"
#include "hexcore/chat_template.hpp"
#include "hexcore/conversation_store.hpp"
#include "hexcore/memory/memory_service.hpp"
#include "hexcore/memory/memory_store.hpp"
#include "hexcore/memory_wiring.hpp"
#include "hexcore/runtime_client.hpp"
#include "hexcore/web_client.hpp"

using hexcore::RuntimeClient;

// Ayudas compartidas (en test_runtime_real.cpp).
bool rewritesAnsweredTurn(const QString& source, const hexcore::ModelInfo& model);
int mustReuse(const QJsonObject& previous, bool rewrites);
QList<int> numbersIn(const QString& text);

class RuntimeRealTest : public QObject {
    Q_OBJECT
private slots:
    // QTest las corre en el orden en que se declaran: es el de antes de repartirlas.
    void memoriaConElModeloDeVerdad();  // test_runtime_real_memoria.cpp
    void init();  // test_runtime_real.cpp
    void creaImagenesConElModeloReal();  // test_runtime_real_imagenes.cpp
    void cargaPideLaPlantillaYConversa();  // test_runtime_real_chat.cpp
    void laPlantillaDaElMismoPromptQueElMotor();  // test_runtime_real_chat.cpp
    void conContextoAutomatico();  // test_runtime_real_chat.cpp
    void piensaSiSeLePide();  // test_runtime_real_chat.cpp
    void usaLaWebSiLeHaceFalta();  // test_runtime_real_web.cpp
    void consigueUnArchivo();  // test_runtime_real_web.cpp
    void buscaEnLoHablado();  // test_runtime_real_recall.cpp
    void elChatNuevoNoReleeLasInstrucciones();  // test_runtime_real_recall.cpp
    void loQueVieneAlCasoSeUsaConNaturalidad();  // test_runtime_real_recall.cpp
    void sabeLoSuyoSinSacarlo();  // test_runtime_real_recall.cpp
    void reiniciarConOtroContexto();  // test_runtime_real_chat.cpp
    void unaRespuestaLargaSeSigueSola();  // test_runtime_real_chat.cpp
    void siElContextoSeLlenaAMediaRespuestaSigue();  // test_runtime_real_chat.cpp
    void compactaYSeAcuerda();  // test_runtime_real_chat.cpp
    void pararAMediaRespuestaYSeguir();  // test_runtime_real_chat.cpp
    void guardarCerrarReabrirYSeguir();  // test_runtime_real_chat.cpp
    void unAdjuntoSinTextoNoEsUnEncargo();  // test_runtime_real_chat.cpp
    void sigueLeyendoUnLibro();  // test_runtime_real_chat.cpp
    void imagenesConElPromptEntero();  // test_runtime_real_imagenes.cpp
    void imagenesEnLaSesionYAlReabrir();  // test_runtime_real_imagenes.cpp
    void variasImagenesEnUnTurno();  // test_runtime_real_imagenes.cpp
};
