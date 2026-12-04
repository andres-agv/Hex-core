# La interfaz es una biblioteca aparte del ejecutable para que las pruebas puedan
# cargar las mismas pantallas.
qt_add_library(hexui STATIC backend.hpp backend.cpp)
qt_add_qml_module(hexui
    URI HexCore
    VERSION 1.0
    QML_FILES Main.qml
)
target_include_directories(hexui PUBLIC .)
target_link_libraries(hexui PUBLIC Qt6::Quick Qt6::QuickControls2 hexcore)

qt_add_executable(hex-core main.cpp)
set_target_properties(hex-core PROPERTIES WIN32_EXECUTABLE ON)
target_link_libraries(hex-core PRIVATE hexui hexuiplugin)
