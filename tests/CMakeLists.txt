qt_add_executable(test_version test_version.cpp)
target_link_libraries(test_version PRIVATE Qt6::Test hexcore)
add_test(NAME VersionTest COMMAND test_version)

# Runtime de mentira: el mismo protocolo que helios_runtime, sin modelo ni GPU.
qt_add_executable(fake_runtime fake_runtime.cpp fake_media.cpp fake_messages.cpp)
target_link_libraries(fake_runtime PRIVATE Qt6::Core)

qt_add_executable(test_runtime_client test_runtime_client.cpp)
target_link_libraries(test_runtime_client PRIVATE Qt6::Test hexcore)
target_compile_definitions(test_runtime_client PRIVATE FAKE_RUNTIME="$<TARGET_FILE:fake_runtime>")
add_dependencies(test_runtime_client fake_runtime)
add_test(NAME RuntimeClientTest COMMAND test_runtime_client)

qt_add_executable(test_engine_server test_engine_server.cpp)
target_link_libraries(test_engine_server PRIVATE Qt6::Test Qt6::Network hexcore)
target_compile_definitions(test_engine_server PRIVATE FAKE_RUNTIME="$<TARGET_FILE:fake_runtime>")
add_dependencies(test_engine_server fake_runtime)
add_test(NAME EngineServerTest COMMAND test_engine_server)

qt_add_executable(test_engine_cipher test_engine_cipher.cpp)
target_link_libraries(test_engine_cipher PRIVATE Qt6::Test hexcore)
add_test(NAME EngineCipherTest COMMAND test_engine_cipher)

qt_add_executable(test_engine_host test_engine_host.cpp)
target_link_libraries(test_engine_host PRIVATE Qt6::Test hexcore)
target_compile_definitions(test_engine_host PRIVATE FAKE_RUNTIME="$<TARGET_FILE:fake_runtime>")
add_dependencies(test_engine_host fake_runtime)
add_test(NAME EngineHostTest COMMAND test_engine_host)

qt_add_executable(test_chat_template test_chat_template.cpp)
target_link_libraries(test_chat_template PRIVATE Qt6::Test hexcore)
add_test(NAME ChatTemplateTest COMMAND test_chat_template)

qt_add_executable(test_turn_prompt test_turn_prompt.cpp fake_messages.cpp)
target_link_libraries(test_turn_prompt PRIVATE Qt6::Test hexcore)
add_test(NAME TurnPromptTest COMMAND test_turn_prompt)

qt_add_executable(test_thinking test_thinking.cpp)
target_link_libraries(test_thinking PRIVATE Qt6::Test hexcore)
add_test(NAME ThinkingTest COMMAND test_thinking)

qt_add_executable(test_tool_calls test_tool_calls.cpp)
target_link_libraries(test_tool_calls PRIVATE Qt6::Test hexcore)
add_test(NAME ToolCallsTest COMMAND test_tool_calls)

qt_add_executable(test_document test_document.cpp)
target_link_libraries(test_document PRIVATE Qt6::Test hexcore)
add_test(NAME DocumentTest COMMAND test_document)

qt_add_executable(test_office test_office.cpp)
target_link_libraries(test_office PRIVATE Qt6::Test Qt6::Gui hexcore)
add_test(NAME OfficeTest COMMAND test_office)

qt_add_executable(test_document_writer test_document_writer.cpp)
target_link_libraries(test_document_writer PRIVATE Qt6::Test Qt6::Gui Qt6::Pdf hexcore)
add_test(NAME DocumentWriterTest COMMAND test_document_writer)

qt_add_executable(test_web test_web.cpp)
target_link_libraries(test_web PRIVATE Qt6::Test Qt6::Network hexcore)
add_test(NAME WebTest COMMAND test_web)

qt_add_executable(test_conversation_store test_conversation_store.cpp)
target_link_libraries(test_conversation_store PRIVATE Qt6::Test Qt6::Sql hexcore)
add_test(NAME ConversationStoreTest COMMAND test_conversation_store)

qt_add_executable(test_memory_rules test_memory_rules.cpp)
target_link_libraries(test_memory_rules PRIVATE Qt6::Test hexcore)
add_test(NAME MemoryRulesTest COMMAND test_memory_rules)

qt_add_executable(test_memory_store test_memory_store.cpp)
target_link_libraries(test_memory_store PRIVATE Qt6::Test Qt6::Sql hexcore)
add_test(NAME MemoryStoreTest COMMAND test_memory_store)

qt_add_executable(test_memory_matching test_memory_matching.cpp profile_fixture.hpp)
target_link_libraries(test_memory_matching PRIVATE Qt6::Test hexcore)
add_test(NAME MemoryMatchingTest COMMAND test_memory_matching)

qt_add_executable(test_settings test_settings.cpp)
target_link_libraries(test_settings PRIVATE Qt6::Test hexcore)
target_compile_definitions(test_settings PRIVATE HEX_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
add_test(NAME SettingsTest COMMAND test_settings)

# ChatSession sobre el runtime de mentira, un ejecutable por tema; lo común,
# en chat_session_fixture.hpp.
foreach(topic Turn Compact Events Conversations Engine Images ImageSizes Documents Web Weather Memory Agent AgentDesk Changes Files Profile Programs Installer Downloads Plugins Plan Desk Aside Watchers Wake Messages)
    string(TOLOWER ${topic} name)
    qt_add_executable(test_chat_session_${name} test_chat_session_${name}.cpp chat_session_fixture.hpp)
    target_link_libraries(test_chat_session_${name} PRIVATE Qt6::Test Qt6::Gui hexcore)
    target_compile_definitions(test_chat_session_${name} PRIVATE FAKE_RUNTIME="$<TARGET_FILE:fake_runtime>")
    add_dependencies(test_chat_session_${name} fake_runtime)
    add_test(NAME ChatSession${topic}Test COMMAND test_chat_session_${name})
    list(APPEND _chat_session_tests ChatSession${topic}Test)
endforeach()

# El Estudio (imágenes y videos fuera del chat) sobre el runtime de mentira.
qt_add_executable(test_studio test_studio.cpp)
target_link_libraries(test_studio PRIVATE Qt6::Test Qt6::Gui hexcore)
target_compile_definitions(test_studio PRIVATE FAKE_RUNTIME="$<TARGET_FILE:fake_runtime>")
add_dependencies(test_studio fake_runtime)
add_test(NAME StudioTest COMMAND test_studio)

qt_add_executable(test_memory_service test_memory_service.cpp)
target_link_libraries(test_memory_service PRIVATE Qt6::Test Qt6::Gui hexcore)
target_compile_definitions(test_memory_service PRIVATE FAKE_RUNTIME="$<TARGET_FILE:fake_runtime>")
add_dependencies(test_memory_service fake_runtime)
add_test(NAME MemoryServiceTest COMMAND test_memory_service)

qt_add_executable(test_memory_notes test_memory_notes.cpp)
target_link_libraries(test_memory_notes PRIVATE Qt6::Test Qt6::Gui hexcore)
target_compile_definitions(test_memory_notes PRIVATE FAKE_RUNTIME="$<TARGET_FILE:fake_runtime>")
add_dependencies(test_memory_notes fake_runtime)
add_test(NAME MemoryNotesTest COMMAND test_memory_notes)

qt_add_executable(test_recall test_recall.cpp)
target_link_libraries(test_recall PRIVATE Qt6::Test Qt6::Gui Qt6::Sql hexcore)
target_compile_definitions(test_recall PRIVATE FAKE_RUNTIME="$<TARGET_FILE:fake_runtime>")
add_dependencies(test_recall fake_runtime)
add_test(NAME RecallTest COMMAND test_recall)

if(WIN32)
    qt_add_executable(test_powershell_script test_powershell_script.cpp)
    target_link_libraries(test_powershell_script PRIVATE Qt6::Test hexcore)
    add_test(NAME PowershellScriptTest COMMAND test_powershell_script)
endif()

qt_add_executable(test_zip test_zip.cpp)
target_link_libraries(test_zip PRIVATE Qt6::Test Qt6::Gui Qt6::Network hexcore)
target_compile_definitions(test_zip PRIVATE FAKE_RUNTIME="$<TARGET_FILE:fake_runtime>")
add_dependencies(test_zip fake_runtime)
add_test(NAME ZipTest COMMAND test_zip)

qt_add_executable(test_remote test_remote.cpp)
target_link_libraries(test_remote PRIVATE Qt6::Test Qt6::Gui Qt6::Network hexcore)
target_compile_definitions(test_remote PRIVATE FAKE_RUNTIME="$<TARGET_FILE:fake_runtime>")
add_dependencies(test_remote fake_runtime)
add_test(NAME RemoteTest COMMAND test_remote)

qt_add_executable(test_remote_limits test_remote_limits.cpp)
target_link_libraries(test_remote_limits PRIVATE Qt6::Test Qt6::Gui Qt6::Network hexcore)
target_compile_definitions(test_remote_limits PRIVATE FAKE_RUNTIME="$<TARGET_FILE:fake_runtime>")
add_dependencies(test_remote_limits fake_runtime)
add_test(NAME RemoteLimitsTest COMMAND test_remote_limits)

qt_add_executable(test_remote_desk test_remote_desk.cpp)
target_link_libraries(test_remote_desk PRIVATE Qt6::Test Qt6::Gui Qt6::Network hexcore)
target_compile_definitions(test_remote_desk PRIVATE FAKE_RUNTIME="$<TARGET_FILE:fake_runtime>")
add_dependencies(test_remote_desk fake_runtime)
add_test(NAME RemoteDeskTest COMMAND test_remote_desk)

qt_add_executable(test_remote_watchers test_remote_watchers.cpp)
target_link_libraries(test_remote_watchers PRIVATE Qt6::Test Qt6::Gui Qt6::Network hexcore)
add_test(NAME RemoteWatchersTest COMMAND test_remote_watchers)

qt_add_executable(test_remote_conversations test_remote_conversations.cpp)
target_link_libraries(test_remote_conversations PRIVATE Qt6::Test Qt6::Gui Qt6::Network hexcore)
target_compile_definitions(test_remote_conversations PRIVATE FAKE_RUNTIME="$<TARGET_FILE:fake_runtime>")
add_dependencies(test_remote_conversations fake_runtime)
add_test(NAME RemoteConversationsTest COMMAND test_remote_conversations)

qt_add_executable(test_remote_stream test_remote_stream.cpp)
target_link_libraries(test_remote_stream PRIVATE Qt6::Test Qt6::Gui Qt6::Network Qt6::Qml hexcore)
target_compile_definitions(test_remote_stream PRIVATE FAKE_RUNTIME="$<TARGET_FILE:fake_runtime>"
                                                      HEX_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
add_dependencies(test_remote_stream fake_runtime)
add_test(NAME RemoteStreamTest COMMAND test_remote_stream)

# Los observadores del agente, con procesos de verdad.
qt_add_executable(test_watchers test_watchers.cpp)
target_link_libraries(test_watchers PRIVATE Qt6::Test Qt6::Sql hexcore)
add_test(NAME WatchersTest COMMAND test_watchers)

# Que Hex, al recibir SIGTERM, salga parando lo suyo (Linux).
if(UNIX)
    qt_add_executable(test_stop_signals test_stop_signals.cpp)
    target_link_libraries(test_stop_signals PRIVATE Qt6::Test Qt6::Sql hexcore)
    add_test(NAME StopSignalsTest COMMAND test_stop_signals)
endif()

# Con Qt Widgets: QApplication, como Hex, para que haya icono junto al reloj.
qt_add_executable(test_background test_background.cpp)
target_link_libraries(test_background PRIVATE Qt6::Test Qt6::Widgets hexui)
add_test(NAME BackgroundTest COMMAND test_background)

qt_add_executable(test_markdown test_markdown.cpp)
target_link_libraries(test_markdown PRIVATE Qt6::Test hexui)
target_compile_definitions(test_markdown PRIVATE HEX_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
add_test(NAME MarkdownTest COMMAND test_markdown)

# La ventana de verdad sobre el runtime de mentira, un ejecutable por tema
# (test_main_window_<tema>.cpp) con lo común en window_test_support.
qt_add_library(window_test_support STATIC window_test_support.hpp window_test_support.cpp)
target_link_libraries(window_test_support PUBLIC Qt6::Test Qt6::Network hexui)
target_compile_definitions(window_test_support PUBLIC FAKE_RUNTIME="$<TARGET_FILE:fake_runtime>")
set(window_test_targets)
set(window_tests)
foreach(topic IN ITEMS chat composer messages streaming images settings models updates welcome sharing panel browser frame studio watchers)
    qt_add_executable(test_main_window_${topic} test_main_window_${topic}.cpp)
    target_link_libraries(test_main_window_${topic} PRIVATE window_test_support Qt6::Test Qt6::Network hexui hexuiplugin)
    add_dependencies(test_main_window_${topic} fake_runtime)
    string(SUBSTRING ${topic} 0 1 first)
    string(TOUPPER ${first} first)
    string(SUBSTRING ${topic} 1 -1 rest)
    add_test(NAME MainWindow${first}${rest}Test COMMAND test_main_window_${topic})
    list(APPEND window_test_targets test_main_window_${topic})
    list(APPEND window_tests MainWindow${first}${rest}Test)
endforeach()
# Graba el video que luego se ve en el reproductor.
target_link_libraries(test_main_window_studio PRIVATE Qt6::Multimedia)
# Las traducciones se meten en cada uno desde el CMakeLists de arriba.
set(HEXCORE_WINDOW_TEST_TARGETS ${window_test_targets} PARENT_SCOPE)

# Contra el motor y un modelo reales. Sin HEXCORE_RUNTIME y HEXCORE_MODEL se salta.
qt_add_executable(test_runtime_real test_runtime_real.hpp test_runtime_real.cpp test_runtime_real_memoria.cpp
    test_runtime_real_recall.cpp test_runtime_real_chat.cpp test_runtime_real_web.cpp test_runtime_real_imagenes.cpp)
target_link_libraries(test_runtime_real PRIVATE Qt6::Test Qt6::Gui Qt6::Sql hexcore)
add_test(NAME RuntimeRealTest COMMAND test_runtime_real)
set_tests_properties(RuntimeRealTest PROPERTIES SKIP_RETURN_CODE 77)
set_tests_properties(RuntimeRealTest ${window_tests} PROPERTIES TIMEOUT 900)

# Las pruebas necesitan las DLL de Qt a mano.
get_target_property(_qt_core_location Qt6::Core LOCATION)
get_filename_component(_qt_bin "${_qt_core_location}" DIRECTORY)
set_tests_properties(VersionTest MemoryRulesTest MemoryStoreTest RuntimeClientTest ChatTemplateTest ThinkingTest DocumentTest WebTest SettingsTest ConversationStoreTest ${_chat_session_tests} MemoryServiceTest MemoryNotesTest RecallTest RemoteTest RemoteLimitsTest ${window_tests} RuntimeRealTest PROPERTIES
    ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qt_bin}")

qt_add_executable(test_model_library test_model_library.cpp)
target_link_libraries(test_model_library PRIVATE Qt6::Test Qt6::Network hexcore)
add_test(NAME ModelLibraryTest COMMAND test_model_library)
qt_add_executable(test_engine_manager test_engine_manager.cpp)
target_link_libraries(test_engine_manager PRIVATE Qt6::Test Qt6::Network hexcore)
add_test(NAME EngineManagerTest COMMAND test_engine_manager)
qt_add_executable(test_app_updater test_app_updater.cpp)
target_link_libraries(test_app_updater PRIVATE Qt6::Test Qt6::Network hexcore)
add_test(NAME AppUpdaterTest COMMAND test_app_updater)
set_tests_properties(AppUpdaterTest PROPERTIES ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qt_bin}")
