# El núcleo no enlaza ningún módulo de ventana: tiene que poder correr sin pantalla.
qt_add_library(hexcore STATIC
    include/hexcore/version.hpp
    src/version.cpp
    include/hexcore/runtime_client.hpp
    src/runtime_client.cpp
    include/hexcore/chat_session.hpp
    src/chat_session.cpp
)
target_include_directories(hexcore PUBLIC include)
target_compile_definitions(hexcore PRIVATE HEXCORE_VERSION="${PROJECT_VERSION}")
target_link_libraries(hexcore PUBLIC Qt6::Core)
