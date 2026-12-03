# Connections, cryptography, keyring, security keys and logging; no widgets.
qt_add_library(termnix_core STATIC
    core/Connection.h
    core/Connector.cpp core/Connector.h
    core/Crypto.cpp core/Crypto.h
    core/Error.h
    core/HostKeys.cpp core/HostKeys.h
    core/HostStatus.cpp core/HostStatus.h
    core/KeyFile.cpp core/KeyFile.h
    core/Keyring.cpp core/Keyring.h
    core/AppLock.cpp core/AppLock.h
    core/Protection.cpp core/Protection.h
    core/Library.cpp core/Library.h core/LibraryCopy.cpp core/LibraryHostKeys.cpp
    core/LibraryImport.cpp core/LibraryLock.cpp core/LibraryRecords.cpp core/LibraryRecords.h
    core/LibraryProtect.cpp core/LibraryStore.cpp core/LibraryWrite.cpp
    core/LibraryKey.cpp core/LibraryKey.h
    core/Exchange.cpp core/Exchange.h
    core/Log.cpp core/Log.h
    core/Model.cpp core/Model.h
    core/Recoder.cpp core/Recoder.h
    core/SecurityKey.cpp core/SecurityKey.h
    core/Socks.cpp core/Socks.h
    core/SerialConnection.cpp core/SerialConnection.h
    core/Sftp.cpp core/Sftp.h core/SftpTransfer.cpp core/SftpWorker.cpp core/SftpWorker.h
    core/SshAuth.cpp
    core/SshCommand.cpp
    core/SshConnection.cpp core/SshConnection.h
    core/SshForwarding.cpp core/SshForwarding.h
    core/SshTunnel.cpp core/SshTunnel.h
    core/SshWorker.h
    core/TagColors.h
    core/TelnetCodec.cpp core/TelnetCodec.h
    core/TelnetConnection.cpp core/TelnetConnection.h
)
target_include_directories(termnix_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(termnix_core PUBLIC Qt6::Core Qt6::Network Qt6::SerialPort Qt6::Sql
    PRIVATE ssh OpenSSL::Crypto PkgConfig::FIDO2 PkgConfig::SECRET)
# The log names the source file and line of every message, also in release builds.
target_compile_definitions(termnix_core PUBLIC QT_MESSAGELOGCONTEXT)

# The terminal view: libghostty-vt drawn with QPainter.
qt_add_library(termnix_terminal STATIC
    terminal/BoxDrawing.cpp terminal/BoxDrawing.h
    terminal/KeyMap.cpp terminal/KeyMap.h
    terminal/SchemeFiles.cpp terminal/SchemeFiles.h
    terminal/Schemes.cpp terminal/Schemes.h
    terminal/TerminalInput.cpp terminal/TerminalLinks.cpp
    terminal/TerminalPaint.cpp terminal/TerminalSearch.cpp
    terminal/TerminalView.cpp terminal/TerminalView.h
)
target_include_directories(termnix_terminal PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(termnix_terminal PUBLIC Qt6::Widgets ghostty-vt::ghostty-vt)

# Interface look from the design system, ported from Jotter: palettes, roles, style sheet,
# icons and tag colours.
qt_add_library(termnix_ui STATIC
    ui/Icons.cpp ui/Icons.h
    ui/Palette.cpp ui/Palette.h
    ui/PanelCorners.cpp ui/PanelCorners.h
    ui/Popups.cpp ui/Popups.h
    ui/StyleSheet.cpp ui/StyleSheet.h
    ui/TagColor.cpp ui/TagColor.h
    ui/Theme.cpp ui/Theme.h
    ui/ThemePicker.cpp ui/ThemePicker.h
    ui/Widgets.cpp ui/Widgets.h
)
target_include_directories(termnix_ui PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(termnix_ui PUBLIC Qt6::Widgets PRIVATE Qt6::Svg)

file(GLOB TERMNIX_ICON_FILES CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/resources/icons/*.svg")
qt_add_resources(termnix_ui "icons"
    PREFIX "/"
    BASE "${PROJECT_SOURCE_DIR}/resources"
    FILES ${TERMNIX_ICON_FILES})

# The application: windows and dialogs.
qt_add_library(termnix_app STATIC
    app/Application.cpp app/Application.h
    app/CollectionEditor.cpp app/CollectionEditor.h
    app/ColorField.cpp app/ColorField.h
    app/Confirm.cpp app/Confirm.h
    app/ForwardDialog.cpp app/ForwardDialog.h
    app/ExchangeDialogs.cpp app/ExchangeDialogs.h
    app/FormParts.cpp app/FormParts.h
    app/KeyboardPage.cpp app/KeyboardPage.h
    app/HostEditor.cpp app/HostEditor.h app/HostEditorAdvanced.cpp app/HostEditorAuth.cpp
    app/IdentityEditor.cpp app/IdentityEditor.h
    app/InfoPanel.cpp app/InfoPanel.h app/InfoRows.cpp app/InfoRows.h
    app/KeyDialogs.cpp app/KeyDialogs.h
    app/KeyImportDialog.cpp app/KeyImportDialog.h
    app/KeychainPages.cpp app/KeychainTab.cpp app/KeychainTab.h
    app/LockDialogs.cpp app/LockDialogs.h
    app/LockScreen.cpp app/LockScreen.h
    app/Locker.cpp app/Locker.h
    app/MainWindow.cpp app/MainWindow.h app/MainWindowActions.cpp app/MainWindowRestore.cpp app/MainWindowShortcuts.cpp
    app/MainWindowSidebar.cpp app/MainWindowTabs.cpp
    app/Pages.cpp app/Pages.h
    app/Pane.cpp app/Pane.h app/PaneFind.cpp app/PaneSettings.cpp app/PanePrompt.cpp
    app/PaneState.cpp
    app/Pickers.cpp app/Pickers.h
    app/OwnSchemes.cpp app/OwnSchemes.h
    app/ProtectionDialog.cpp app/ProtectionDialog.h
    app/KnownHostsDialog.cpp app/KnownHostsDialog.h
    app/Prompts.cpp app/Prompts.h
    app/FileBrowser.cpp app/FileBrowser.h app/FileList.cpp app/FileList.h
    app/FileSource.cpp app/FileSource.h app/FilesPanel.cpp app/FilesPanel.h
    app/FilesTab.cpp app/FilesTab.h app/Transfers.cpp app/Transfers.h
    app/Protector.cpp app/Protector.h
    app/QuickConnect.cpp app/QuickConnect.h
    app/RunAside.h
    app/ScreenWatch.cpp app/ScreenWatch.h
    app/SchemeEditor.cpp app/SchemeEditor.h
    app/SchemePicker.cpp app/SchemePicker.h
    app/SecurityKeyStep.cpp app/SecurityKeyStep.h
    app/SecurityPage.cpp app/SecurityPage.h
    app/Settings.cpp app/Settings.h
    app/Shortcuts.cpp app/Shortcuts.h
    app/SettingsLookPages.cpp app/SettingsParts.cpp app/SettingsParts.h
    app/SettingsSessionPages.cpp app/SettingsTab.cpp app/SettingsTab.h
    app/Sidebar.cpp app/Sidebar.h app/SidebarActions.cpp app/SidebarSearch.cpp
    app/SidebarModel.cpp app/SidebarModel.h
    app/SplitParts.cpp app/SplitParts.h
    app/TabBar.cpp app/TabBar.h
    app/TerminalTab.cpp app/TerminalTab.h app/TerminalTabHeader.cpp app/TerminalTabSlots.cpp
    app/UnlockPage.cpp app/UnlockPage.h
    app/WordMatch.cpp app/WordMatch.h
)
target_link_libraries(termnix_app PUBLIC termnix_core termnix_terminal termnix_ui PRIVATE Qt6::DBus)
qt_add_resources(termnix_app "appicons"
    PREFIX "/"
    BASE "${PROJECT_SOURCE_DIR}/resources"
    FILES "${PROJECT_SOURCE_DIR}/resources/app/io.github.nir0k.Termnix-256.png")
# The licence texts of Termnix and of everything it ships, shown in Settings → About.
file(GLOB TERMNIX_LICENSE_FILES CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/resources/licenses/*.txt")
set(TERMNIX_OWN_LICENSE "${PROJECT_SOURCE_DIR}/../LICENSE")
set_source_files_properties("${TERMNIX_OWN_LICENSE}"
    PROPERTIES QT_RESOURCE_ALIAS "licenses/Termnix-Apache-2.0.txt")
qt_add_resources(termnix_app "licenses"
    PREFIX "/"
    BASE "${PROJECT_SOURCE_DIR}/resources"
    FILES ${TERMNIX_LICENSE_FILES} "${TERMNIX_OWN_LICENSE}")

qt_add_executable(termnix app/main.cpp)
target_link_libraries(termnix PRIVATE termnix_app)
install(TARGETS termnix RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# Desktop integration: the desktop entry, AppStream metadata stamped with the version, the
# application icon in every hicolor size, the symbolic icon and the licences of what is shipped.
string(TIMESTAMP TERMNIX_RELEASE_DATE "%Y-%m-%d" UTC)
configure_file("${PROJECT_SOURCE_DIR}/packaging/io.github.nir0k.Termnix.metainfo.xml.in"
    "${PROJECT_BINARY_DIR}/io.github.nir0k.Termnix.metainfo.xml" @ONLY)
install(FILES "${PROJECT_SOURCE_DIR}/packaging/io.github.nir0k.Termnix.desktop"
    DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES "${PROJECT_BINARY_DIR}/io.github.nir0k.Termnix.metainfo.xml"
    DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
foreach(size 16 24 32 48 64 128 256 512)
    install(FILES "${PROJECT_SOURCE_DIR}/resources/app/io.github.nir0k.Termnix-${size}.png"
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/${size}x${size}/apps
        RENAME io.github.nir0k.Termnix.png)
endforeach()
install(FILES "${PROJECT_SOURCE_DIR}/resources/app/io.github.nir0k.Termnix-symbolic.svg"
    DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/symbolic/apps)
install(FILES ${TERMNIX_LICENSE_FILES}
    DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/io.github.nir0k.Termnix)
