qt_add_executable(hex-core main.cpp)
qt_add_qml_module(hex-core
    URI HexCore
    VERSION 1.0
    QML_FILES Main.qml
)
set_target_properties(hex-core PROPERTIES WIN32_EXECUTABLE ON)
target_link_libraries(hex-core PRIVATE Qt6::Quick hexcore)
