# La interfaz es una biblioteca aparte del ejecutable para que las pruebas puedan
# cargar las mismas pantallas.
qt_add_library(hexui STATIC backend.hpp backend.cpp markdown.hpp markdown.cpp markdown_highlight.cpp title_bar.hpp title_bar.cpp
               desktop_entry.hpp desktop_entry.cpp web_guard.hpp web_guard.cpp
               video_thumbs.hpp video_thumbs.cpp
               panel_tabs.hpp panel_tabs.cpp links.hpp links.cpp
               system_start.hpp system_start.cpp background.hpp background.cpp)
set_source_files_properties(Theme.qml Helpers.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(hexui
    URI HexCore
    VERSION 1.0
    QML_FILES Main.qml SettingsView.qml HxButton.qml HxField.qml HxIcon.qml Theme.qml
              SettingsPage.qml SettingsGroup.qml SettingRow.qml SegmentBar.qml Segment.qml
              SettingsButton.qml SettingsField.qml SettingsNote.qml SettingsCombo.qml SettingsSpin.qml HxDialog.qml HomeIntro.qml RoundAction.qml EngineCard.qml ContextRing.qml
              PersonalityPage.qml MemoryPage.qml MemoryFactRow.qml RemotePage.qml LendEngineGroup.qml RemoteEngineGroup.qml PairingLink.qml AccountForm.qml PermissionCard.qml AgentToolsDialog.qml HxSwitch.qml
              Helpers.qml EnginePage.qml EngineGroup.qml EngineHero.qml ModelsPage.qml ModelTile.qml AbilityIcon.qml
              CopyablePath.qml DownloadProgress.qml ConversationSettingsPage.qml AgentProfileGroup.qml WebPage.qml
              InterfacePage.qml DataPage.qml UpdatesPage.qml
              StudioState.qml StudioView.qml StudioForm.qml StudioOption.qml StudioSlot.qml StudioStart.qml StudioHeader.qml StudioList.qml
              StudioRow.qml StudioResult.qml StudioStage.qml StudioLoras.qml StudioThumb.qml StudioPlayer.qml
              Sidebar.qml ConversationList.qml ConversationRow.qml SidebarButton.qml GearIcon.qml UpdateBanner.qml
              ConversationView.qml ConversationHeader.qml MessageItem.qml ThinkingBlock.qml
              UserBubble.qml ImageInProgress.qml GeneratedImage.qml PictureButton.qml SourcesBlock.qml CommandsBlock.qml
              ChatIndex.qml
              WebIcon.qml DocumentIcon.qml AnswerText.qml CodeBlock.qml FileCard.qml WeatherCard.qml PlanCard.qml
              RunningTasks.qml SkyIcon.qml DocumentChip.qml
              FileActions.qml Composer.qml PopupCard.qml ChoiceRow.qml BrainIcon.qml ImageViewer.qml
              SidePanel.qml PanelView.qml PanelPdf.qml PanelText.qml PanelImage.qml PanelNone.qml PanelHtml.qml PanelDesk.qml DeskChanges.qml CompactedLine.qml WatcherLine.qml
              PanelWeb.qml BrowserBar.qml TitleStrip.qml ModeSwitch.qml WindowButtons.qml WindowEdges.qml
              ThemeCard.qml AccentChip.qml Welcome.qml WelcomeIntro.qml WelcomeStory.qml WelcomeSteps.qml
              WelcomeModels.qml WelcomeDownloads.qml SetupResume.qml AlreadyOpen.qml
    RESOURCES assets/hector.png assets/hector-caballo.png assets/hex.png assets/hex-logo.png
)
# La letra de la interfaz va dentro: la misma en Windows y en Linux.
qt_add_resources(hexui "hexui_fonts" PREFIX "/fonts" BASE "${CMAKE_SOURCE_DIR}/third_party/lato"
    FILES "${CMAKE_SOURCE_DIR}/third_party/lato/Lato-Regular.ttf" "${CMAKE_SOURCE_DIR}/third_party/lato/Lato-Italic.ttf"
          "${CMAKE_SOURCE_DIR}/third_party/lato/Lato-Bold.ttf" "${CMAKE_SOURCE_DIR}/third_party/lato/Lato-BoldItalic.ttf")
target_include_directories(hexui PUBLIC .)
target_link_libraries(hexui PUBLIC Qt6::Quick Qt6::QuickControls2 Qt6::WebEngineQuick hexcore PRIVATE Qt6::Network Qt6::Widgets Qt6::Multimedia)
if(WIN32)
    target_link_libraries(hexui PRIVATE dwmapi)
endif()

qt_add_executable(hex-core main.cpp app_log.hpp app_log.cpp)
# El icono del ejecutable en Windows (el de la ventana va en main.cpp).
if(WIN32)
    target_sources(hex-core PRIVATE hex-core.rc)
endif()
set_target_properties(hex-core PROPERTIES WIN32_EXECUTABLE ON)
target_link_libraries(hex-core PRIVATE hexui hexuiplugin Qt6::Widgets)
if(WIN32)
    target_link_libraries(hex-core PRIVATE dbghelp)
endif()
