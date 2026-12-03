set(TERMNIX_TS_FILES
    "${PROJECT_SOURCE_DIR}/i18n/termnix_en.ts"
    "${PROJECT_SOURCE_DIR}/i18n/termnix_ru.ts")

add_test(NAME translations_complete
    COMMAND ${CMAKE_COMMAND} "-DTS_FILES=${TERMNIX_TS_FILES}"
            -P "${PROJECT_SOURCE_DIR}/cmake/CheckTranslations.cmake")

find_program(TERMNIX_LCHECK NAMES lcheck lcheck-qt6 HINTS "${QT6_INSTALL_PREFIX}/${QT6_INSTALL_BINS}")
if(TERMNIX_LCHECK)
    add_test(NAME translations_consistent
        COMMAND ${TERMNIX_LCHECK} --check-finished "${PROJECT_SOURCE_DIR}/i18n/termnix_ru.ts")
endif()

# Tests that need nothing but this computer; they run with QT_QPA_PLATFORM=offscreen (see the dev test preset).
function(termnix_test name)
    qt_add_executable(${name} ${name}.cpp)
    target_link_libraries(${name} PRIVATE Qt6::Test ${ARGN})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endfunction()

termnix_test(tst_telnet termnix_core)
termnix_test(tst_crypto termnix_core)
termnix_test(tst_applock termnix_core)
termnix_test(tst_protection termnix_core Qt6::Sql)
termnix_test(tst_hostkeys termnix_core)
termnix_test(tst_log termnix_core)
termnix_test(tst_terminal termnix_terminal)
termnix_test(tst_terminal_mouse termnix_terminal)
termnix_test(tst_connections termnix_core)
termnix_test(tst_sftp termnix_core)
termnix_test(tst_serial termnix_core)
termnix_test(tst_library termnix_core Qt6::Sql)
termnix_test(tst_recoder termnix_core)
termnix_test(tst_hoststatus termnix_core)
termnix_test(tst_forwarding termnix_core ssh)
termnix_test(tst_exchange termnix_core)
termnix_test(tst_schemes termnix_app)
termnix_test(tst_settings termnix_app)
termnix_test(tst_shortcuts termnix_app)
termnix_test(tst_colors termnix_app)
termnix_test(tst_filelist termnix_app)
termnix_test(tst_keyfile termnix_core ssh)
# The main window tests: one window shared by the classes of several files, run in turn.
termnix_test(tst_mainwindow termnix_app ssh)
target_sources(tst_mainwindow PRIVATE MainWindowTest.cpp MainWindowTest.h tst_mainwindow_pages.cpp
    tst_mainwindow_session.cpp tst_mainwindow_security.cpp
    tst_mainwindow_tabs.cpp tst_mainwindow_preferences.cpp)

# Tests against the stand of tests/docker-compose.yaml (the stand test preset). Without
# TERMNIX_TEST_STAND they say so and count as skipped rather than passed. They share the stand's
# ports and the settings of the main window tests, so each runs alone.
function(termnix_stand_test name)
    termnix_test(${name} ${ARGN})
    set_tests_properties(${name} PROPERTIES
        LABELS stand
        RUN_SERIAL ON
        SKIP_REGULAR_EXPRESSION "TERMNIX_TEST_STAND is not set")
endfunction()

termnix_stand_test(tst_connections_stand termnix_core)
termnix_stand_test(tst_sftp_stand termnix_core)
termnix_stand_test(tst_programs_stand termnix_core termnix_terminal)
termnix_stand_test(tst_hoststatus_stand termnix_core)
termnix_stand_test(tst_forwarding_stand termnix_core)
termnix_stand_test(tst_mainwindow_stand termnix_app)
target_sources(tst_mainwindow_stand PRIVATE MainWindowTest.cpp MainWindowTest.h)
