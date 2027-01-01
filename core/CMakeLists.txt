# El núcleo tiene que poder correr sin pantalla: de Qt Gui usa solo la lectura de
# imágenes (QImage), que no necesita ventana ni QGuiApplication. De Qt PDF, solo
# sacar el texto de un PDF adjunto, que tampoco. Crear un PDF o un Word
# (document_writer) sí maqueta texto: eso solo se hace con la ventana abierta.
qt_add_library(hexcore STATIC
    include/hexcore/version.hpp
    src/version.cpp
    include/hexcore/runtime_client.hpp
    src/runtime_client.cpp
    src/runtime_client_remote.cpp
    src/media_info.cpp
    include/hexcore/chat_template.hpp
    src/chat_template.cpp
    include/hexcore/thinking.hpp
    src/thinking.cpp
    include/hexcore/tool_calls.hpp
    src/tool_calls.cpp
    include/hexcore/chat_tool.hpp
    src/chat_tool.cpp
    include/hexcore/web_tools.hpp
    src/web_tools.cpp
    include/hexcore/weather_tool.hpp
    src/weather_tool.cpp
    include/hexcore/disk_tools.hpp
    src/disk_tools.cpp
    src/disk_walk.hpp
    include/hexcore/agent_toolset.hpp
    include/hexcore/async_tool.hpp
    include/hexcore/confirmed_tool.hpp
    src/confirmed_tool.cpp
    include/hexcore/disk_change_tools.hpp
    src/disk_change_tools.cpp
    include/hexcore/running_programs.hpp
    src/running_programs.cpp
    include/hexcore/program_closer.hpp
    src/program_closer.cpp
    include/hexcore/installed_apps.hpp
    src/installed_apps.cpp
    include/hexcore/program_opener.hpp
    src/program_opener.cpp
    include/hexcore/system_stats.hpp
    src/system_stats.cpp
    include/hexcore/system_monitor.hpp
    src/system_monitor.cpp
    include/hexcore/own_folders.hpp
    src/own_folders.cpp
    include/hexcore/command_runner.hpp
    src/command_runner.cpp
    src/powershell_script.hpp
    src/powershell_script.cpp
    include/hexcore/package_catalog.hpp
    src/package_catalog.cpp
    include/hexcore/program_installer.hpp
    src/program_installer.cpp
    include/hexcore/web_fetch.hpp
    src/web_fetch.cpp
    include/hexcore/program_downloader.hpp
    src/program_downloader.cpp
    include/hexcore/file_preview.hpp
    src/file_preview.cpp
    include/hexcore/file_tools.hpp
    src/file_tools.cpp
    src/word_search.cpp
    include/hexcore/file_writer.hpp
    src/file_writer.cpp
    src/disk_cleanup.hpp
    src/disk_cleanup.cpp
    include/hexcore/trash_tool.hpp
    src/trash_tool.cpp
    include/hexcore/image.hpp
    src/image.cpp
    include/hexcore/document.hpp
    src/document.cpp
    include/hexcore/document_writer.hpp
    src/document_writer.cpp
    src/document_content.hpp
    src/document_content.cpp
    src/document_docx.cpp
    src/document_xlsx.cpp
    src/xlsx_formulas.cpp
    src/document_text.cpp
    src/document_pdf.cpp
    src/text_fold.hpp
    src/text_fold.cpp
    src/document_reader.hpp
    src/document_reader.cpp
    src/memory_tool.hpp
    src/memory_tool.cpp
    src/recall_tool.hpp
    src/recall_tool.cpp
    src/zip_writer.hpp
    src/zip_writer.cpp
    src/office_text.hpp
    src/office_text.cpp
    src/docx_text.cpp
    src/xlsx_text.cpp
    src/xlsx_cells.hpp
    src/zip_reader.hpp
    src/zip_reader.cpp
    src/zip_tool.hpp
    src/zip_tool.cpp
    src/chat_session_desk.cpp
    src/desk_intake.hpp
    src/desk_intake.cpp
    include/hexcore/file_packer.hpp
    src/file_packer.cpp
    src/plan_tool.hpp
    src/plan_tool.cpp
    include/hexcore/desk.hpp
    src/desk.cpp
    src/desk_text.hpp
    src/desk_text.cpp
    src/agent_desk.hpp
    src/agent_desk.cpp
    src/code_outline.cpp
    src/project_files.cpp
    src/project_notes.hpp
    src/project_notes.cpp
    src/desk_tool.hpp
    src/desk_tool.cpp
    src/background_command.hpp
    src/background_command.cpp
    include/hexcore/watchers.hpp
    include/hexcore/watcher_waker.hpp
    src/watcher_waker.cpp
    include/hexcore/notices.hpp
    src/notices.cpp
    src/watchers.cpp
    src/watchers_stop.cpp
    src/process_stopper.hpp
    src/process_stopper.cpp
    include/hexcore/stop_signals.hpp
    src/stop_signals.cpp
    src/watcher_store.hpp
    src/watcher_store.cpp
    src/watcher_tool.hpp
    src/watcher_tool.cpp
    include/hexcore/web_address.hpp
    src/web_address.cpp
    include/hexcore/web_text.hpp
    src/web_text.cpp
    include/hexcore/web_client.hpp
    src/web_client.cpp
    include/hexcore/conversation_store.hpp
    src/conversation_store.cpp
    src/conversation_store_desk.cpp
    src/conversation_store_cards.cpp
    src/conversation_store_search.cpp
    include/hexcore/past_talk.hpp
    include/hexcore/file_download.hpp
    src/file_download.cpp
    include/hexcore/engine_manager.hpp
    src/engine_manager.cpp
    include/hexcore/app_updater.hpp
    src/app_updater.cpp
    include/hexcore/model_library.hpp
    include/hexcore/agent_profile.hpp
    src/agent_profile.cpp
    src/model_catalog.cpp
    src/model_library.cpp
    include/hexcore/gpu_info.hpp
    src/gpu_info.cpp
    include/hexcore/settings.hpp
    src/settings.cpp
    src/settings_remote.cpp
    src/settings_studio.cpp
    include/hexcore/background_turns.hpp
    src/background_turns.cpp
    include/hexcore/system_prompt.hpp
    src/system_prompt.cpp
    include/hexcore/turn_prompt.hpp
    src/turn_prompt.cpp
    include/hexcore/chat_event.hpp
    include/hexcore/message_model.hpp
    src/message_model.cpp
    # ChatSession, repartida por asunto; chat_messages y chat_tools son ayudantes internos.
    src/chat_messages.hpp
    src/chat_messages.cpp
    src/chat_tools.hpp
    src/chat_tools.cpp
    src/builtin_tools.hpp
    src/builtin_tools.cpp
    src/tool_rules.cpp
    src/agent_toolset.cpp
    src/async_tool.cpp
    src/agent_catalog.cpp
    include/hexcore/engine_host.hpp
    src/engine_host.cpp
    include/hexcore/turn_state.hpp
    include/hexcore/chat_session.hpp
    src/chat_session.cpp
    src/chat_session_turn.cpp
    src/chat_session_activity.cpp
    src/chat_session_aside.cpp
    src/chat_session_room.cpp
    src/chat_session_card.cpp
    src/conversation_card.hpp
    src/conversation_card.cpp
    src/chat_session_tools.cpp
    src/chat_session_images.cpp
    src/chat_session_store.cpp
    include/hexcore/image_maker.hpp
    src/image_maker.cpp
    # La memoria entre conversaciones: módulo aparte; ChatSession solo ve MemoryHooks.
    include/hexcore/memory/memory_types.hpp
    include/hexcore/memory/memory_hooks.hpp
    include/hexcore/memory/fact_rules.hpp
    src/memory/fact_rules.cpp
    include/hexcore/memory/memory_store.hpp
    src/memory/memory_store.cpp
    src/memory/memory_store_dates.hpp
    src/memory/memory_store_queue.cpp
    include/hexcore/memory/memory_context.hpp
    src/memory/memory_context.cpp
    include/hexcore/memory/extraction.hpp
    src/memory/extraction.cpp
    include/hexcore/memory/person_requests.hpp
    src/memory/person_requests.cpp
    include/hexcore/memory/note_rules.hpp
    src/memory/note_rules.cpp
    include/hexcore/memory/spelling.hpp
    src/memory/spelling.cpp
    include/hexcore/memory/recall.hpp
    src/memory/recall.cpp
    include/hexcore/memory/matching.hpp
    src/memory/matching.cpp
    src/memory/word_family.hpp
    src/memory/word_family.cpp
    include/hexcore/memory/memory_service.hpp
    src/memory/memory_service.cpp
    src/memory/memory_service_recall.cpp
    include/hexcore/memory_wiring.hpp
    include/hexcore/hex_host.hpp
    src/hex_host.cpp
    include/hexcore/studio/studio_types.hpp
    include/hexcore/studio/studio_store.hpp
    include/hexcore/studio/studio.hpp
    src/studio/studio_types.cpp
    src/studio/studio_store.cpp
    src/studio/studio.cpp
    src/studio/studio_engine.cpp
    src/studio/studio_learn.cpp
    src/hex_host_studio.cpp
    src/hex_host_watchers.cpp
    src/hex_host_notices.cpp
    src/hex_host_sharing.cpp
    src/hex_host_phone.cpp
    include/hexcore/personality.hpp
    src/personality.cpp
    # El acceso desde el móvil: servidor HTTP propio sobre QTcpServer y su página.
    include/hexcore/remote/engine_cipher.hpp
    src/remote/engine_cipher.cpp
    include/hexcore/remote/engine_link.hpp
    src/remote/engine_link.cpp
    include/hexcore/remote/engine_server.hpp
    src/remote/engine_server.cpp
    include/hexcore/remote/http_message.hpp
    src/remote/http_message.cpp
    include/hexcore/remote/account_gate.hpp
    src/remote/account_gate.cpp
    include/hexcore/remote/peer_policy.hpp
    include/hexcore/remote/remote_account.hpp
    src/remote/remote_account.cpp
    include/hexcore/remote/remote_devices.hpp
    src/remote/remote_devices.cpp
    include/hexcore/remote/remote_network.hpp
    src/remote/remote_network.cpp
    include/hexcore/remote/remote_server.hpp
    src/remote/remote_server.cpp
    src/remote/remote_api.cpp
    src/remote/remote_options.cpp
    src/remote/remote_desk.cpp
    src/remote/remote_watchers.cpp
    src/remote/remote_conversations.cpp
    ${PROJECT_SOURCE_DIR}/third_party/qrcodegen/qrcodegen.cpp
)
# La página del móvil va dentro de Hex: nada de Internet. El icono es el de la app.
set_source_files_properties(${PROJECT_SOURCE_DIR}/app/assets/hex.png PROPERTIES QT_RESOURCE_ALIAS icon.png)
qt_add_resources(hexcore "remote_page"
    PREFIX "/hexcore/remote"
    BASE remote
    FILES remote/phone.html remote/phone.css remote/phone.js remote/phone-messages.js remote/phone-steps.js remote/phone-cards.js remote/phone-code.js remote/phone-conversations.js remote/phone-markdown.js remote/phone-text.js remote/phone-agent.js remote/phone-desk.js remote/phone-watchers.js remote/manifest.webmanifest ${PROJECT_SOURCE_DIR}/app/assets/hex.png
)
target_include_directories(hexcore PUBLIC include)
# minja y nlohmann/json solo se ven desde dentro: las cabeceras públicas usan tipos de Qt.
target_include_directories(hexcore SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party)
target_compile_definitions(hexcore PRIVATE HEXCORE_VERSION="${PROJECT_VERSION}")
target_link_libraries(hexcore PUBLIC Qt6::Core Qt6::Network PRIVATE Qt6::Gui Qt6::Pdf Qt6::Sql hexsodium)
# zip_reader descomprime con zlib: la que lleva Qt dentro o, si Qt usa la del
# sistema (en Linux), esa.
find_package(Qt6ZlibPrivate QUIET)
if(TARGET Qt6::ZlibPrivate)
    target_link_libraries(hexcore PRIVATE Qt6::ZlibPrivate)
else()
    find_package(ZLIB REQUIRED)
    target_link_libraries(hexcore PRIVATE ZLIB::ZLIB)
endif()
if(WIN32)
    # gpu_info lee la VRAM de la tarjeta con DXGI.
    target_link_libraries(hexcore PRIVATE dxgi)
    # running_programs pregunta al Gestor de reinicio quién tiene un fichero abierto.
    target_link_libraries(hexcore PRIVATE rstrtmgr)
    # installed_apps lee y abre el menú de aplicaciones del shell (COM).
    target_link_libraries(hexcore PRIVATE ole32 shell32 uuid)
    # system_stats lee la memoria de cada proceso.
    target_link_libraries(hexcore PRIVATE psapi)
endif()
if(MSVC)
    set_source_files_properties(src/chat_template.cpp PROPERTIES COMPILE_OPTIONS "/bigobj")
endif()
