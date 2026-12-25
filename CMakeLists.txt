cmake_minimum_required(VERSION 3.21)
project(HexCore VERSION 0.11.0 LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Widgets Network Pdf Sql Quick QuickControls2 WebEngineQuick Multimedia LinguistTools Test)
qt_standard_project_setup(REQUIRES 6.8)

enable_testing()
# libsodium (C), compilada con el programa: la usa el motor prestado.
add_subdirectory(third_party/libsodium)
add_subdirectory(core)
add_subdirectory(app)
add_subdirectory(tests)

# Ningún fichero propio pasa de 700 líneas (ver cmake/check_file_sizes.cmake).
add_test(NAME FileSizeTest COMMAND ${CMAKE_COMMAND}
    -DROOT=${CMAKE_SOURCE_DIR} -DMAX_LINES=700 "-DDIRS=core;app;tests"
    -P ${CMAKE_SOURCE_DIR}/cmake/check_file_sizes.cmake)

# Los textos del código van en inglés y el español en app/i18n/hexcore_es.ts.
# `cmake --build build --target update_translations` recoge los textos nuevos.
qt_add_translations(TARGETS hex-core ${HEXCORE_WINDOW_TEST_TARGETS}
    SOURCE_TARGETS hexui hexcore
    TS_FILES app/i18n/hexcore_es.ts
    RESOURCE_PREFIX /i18n
)
