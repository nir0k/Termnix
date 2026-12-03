cmake_minimum_required(VERSION 4.3)

# The product version lives only in the repository's VERSION file.
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/../VERSION" TERMNIX_VERSION LIMIT_COUNT 1)
string(STRIP "${TERMNIX_VERSION}" TERMNIX_VERSION)

project(Termnix VERSION ${TERMNIX_VERSION} LANGUAGES CXX)

include(GNUInstallDirs)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(TERMNIX_WERROR "Treat compiler warnings as errors" OFF)
option(TERMNIX_BUILD_TESTS "Build the unit tests" ON)

# Qt 6.11 is what the KDE Flatpak runtime 6.11 ships. Telnet runs on Qt Network, serial ports on
# Qt Serial Port, the library on Qt's SQLite driver, the keyring talks D-Bus through libsecret,
# and the app lock follows screen locks through logind on Qt D-Bus.
find_package(Qt6 6.11 REQUIRED COMPONENTS
    Core Gui Widgets Svg Network Sql SerialPort DBus Test LinguistTools)
# The terminal emulation: Ghostty's terminal core with a stable C ABI since 1.0.
find_package(ghostty-vt 1.0 REQUIRED CONFIG)
# SSH and SFTP; 0.12 brought keys on security keys (sk-ssh-ed25519, sk-ecdsa) when it is built
# with libfido2.
find_package(libssh 0.12 REQUIRED CONFIG)
# AES-256-GCM and Argon2id for the library's secrets; Argon2id came with OpenSSL 3.2.
find_package(OpenSSL 3.2 REQUIRED COMPONENTS Crypto)
# FIDO2 hmac-secret for unlocking with a security key, and the Secret Service keyring. Neither
# library installs a CMake package, so pkg-config finds them.
find_package(PkgConfig REQUIRED)
pkg_check_modules(FIDO2 REQUIRED IMPORTED_TARGET libfido2>=1.13)
pkg_check_modules(SECRET REQUIRED IMPORTED_TARGET libsecret-1>=0.20)

qt_standard_project_setup(I18N_SOURCE_LANGUAGE en I18N_TRANSLATED_LANGUAGES ru)

add_compile_options(-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion)
if(TERMNIX_WERROR)
    add_compile_options(-Werror)
endif()
add_compile_definitions(
    QT_NO_CAST_FROM_ASCII
    QT_NO_CAST_TO_ASCII
    QT_NO_URL_CAST_FROM_STRING
    QT_NO_KEYWORDS
    QT_DISABLE_DEPRECATED_UP_TO=0x060B00
    TERMNIX_VERSION="${PROJECT_VERSION}")

# Generated sources (moc, rcc, translations) live in the build tree; this configuration keeps
# clang-tidy from reporting on them while the project's own .clang-tidy covers src/ and tests/.
file(WRITE "${CMAKE_BINARY_DIR}/.clang-tidy"
    "Checks: '-*,bugprone-assert-side-effect'\nInheritParentConfig: false\n")

add_subdirectory(src)

qt_add_translations(TARGETS termnix termnix_app termnix_core termnix_terminal termnix_ui
    TS_FILE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/i18n"
    TS_FILE_BASE termnix
    LUPDATE_OPTIONS -no-obsolete -locations none)

if(TERMNIX_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
