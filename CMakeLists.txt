# Atsumari: Roll your Twitch Chat Emotes and Emojis in a ball
# Copyright (C) 2024 - Andrius da Costa Ribas <andriusmao@gmail.com>
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, version 3.
#
# This program is distributed in the hope that it will be useful, but
# WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
# General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program. If not, see <http://www.gnu.org/licenses/>.

cmake_minimum_required(VERSION 3.5)

project(atsumari VERSION 2.4.0 LANGUAGES CXX)

set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(QT NAMES Qt6 REQUIRED COMPONENTS Core Widgets Quick3D WebSockets Network NetworkAuth Gui LinguistTools Test)
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Core Widgets Quick3D WebSockets Network NetworkAuth Gui LinguistTools Test CorePrivate)

qt_standard_project_setup(I18N_TRANSLATED_LANGUAGES pt_BR)

set(PROJECT_SOURCES
        main.cpp
        setupwidget.cpp
        setupwidget.h
        setupwidget.ui
        communityshadersdialog.h
        communityshadersdialog.cpp
        communityshadersloader.h
        communityshadersloader.cpp

        res.qrc
        platformicons.qrc
        twitchchatreader.h twitchchatreader.cpp
        gamerfychatreader.h gamerfychatreader.cpp
        tikfinitychatreader.h tikfinitychatreader.cpp
        twitchauthflow.h twitchauthflow.cpp
        emotewriter.h emotewriter.cpp
        emojimapper.h emojimapper.cpp
        twitchlogmodel.h twitchlogmodel.cpp
        logviewdialog.h logviewdialog.cpp logviewdialog.ui
        pixmapsequencedelegate.h pixmapsequencedelegate.cpp

        settings_defaults.h logsettings.h
        chatplatformsettings.h
        atsumarilauncher.h atsumarilauncher.cpp
        localehelper.h localehelper.cpp
        profiledata.h profiledata.cpp
)

if(WIN32)
    enable_language(RC)
    set(PROJECT_SOURCES
        ${PROJECT_SOURCES}
        appicon/appicon.rc
        3rdparty/breeze-icons.qrc
    )
endif()

qt_add_executable(atsumari
    MANUAL_FINALIZATION
    ${PROJECT_SOURCES}
    indexofrefraction.h
    materialtype.h
)

qt_add_translations(atsumari
    TS_FILE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/i18n
    NO_GENERATE_PLURALS_TS_FILE
)

target_link_libraries(atsumari PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Quick3D
    Qt${QT_VERSION_MAJOR}::WebSockets
    Qt${QT_VERSION_MAJOR}::Network
    Qt${QT_VERSION_MAJOR}::NetworkAuth
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::CorePrivate
)

target_compile_definitions(atsumari PRIVATE ATSUMARI_VERSION="${PROJECT_VERSION}")

set_target_properties(atsumari PROPERTIES
    ${BUNDLE_ID_OPTION}
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}
    MACOSX_BUNDLE TRUE
    WIN32_EXECUTABLE TRUE
)

if(Qt6_VERSION VERSION_GREATER_EQUAL "6.5.0")
    qt_generate_deploy_qml_app_script(
        TARGET atsumari
        OUTPUT_SCRIPT deploy_script
        NO_UNSUPPORTED_PLATFORM_ERROR
    )
    install(SCRIPT ${deploy_script})
endif()

install(TARGETS atsumari
    BUNDLE DESTINATION .
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

qt_finalize_executable(atsumari)

enable_testing()

qt_add_executable(emojimapper_tests
    tests/emojimapper_tests.cpp
    emojimapper.cpp
    emojimapper.h
)

target_link_libraries(emojimapper_tests PRIVATE Qt${QT_VERSION_MAJOR}::Core Qt${QT_VERSION_MAJOR}::Test)

add_test(NAME emojimapper_tests COMMAND emojimapper_tests)

qt_add_executable(emotewriter_tests
    tests/emotewriter_tests.cpp
    emotewriter.cpp
    emotewriter.h
)

target_link_libraries(emotewriter_tests PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
    Qt${QT_VERSION_MAJOR}::Quick3D
    Qt${QT_VERSION_MAJOR}::Test)

add_test(NAME emotewriter_tests COMMAND emotewriter_tests)

qt_add_executable(gamerfychatreader_tests
    tests/gamerfychatreader_tests.cpp
    gamerfychatreader.cpp gamerfychatreader.h
    emojimapper.cpp emojimapper.h
)
target_link_libraries(gamerfychatreader_tests PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Network
    Qt${QT_VERSION_MAJOR}::WebSockets
    Qt${QT_VERSION_MAJOR}::Test)
add_test(NAME gamerfychatreader_tests COMMAND gamerfychatreader_tests)

qt_add_executable(twitchlogmodel_tests
    tests/twitchlogmodel_tests.cpp
    twitchlogmodel.cpp twitchlogmodel.h
    logsettings.h settings_defaults.h logcommandcolors.h
    platformicons.qrc
)
target_link_libraries(twitchlogmodel_tests PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Test)
add_test(NAME twitchlogmodel_tests COMMAND twitchlogmodel_tests)
set_tests_properties(twitchlogmodel_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tikfinitychatreader_tests
    tests/tikfinitychatreader_tests.cpp tests/tikfinitychatreader_tests.h
    tikfinitychatreader.cpp tikfinitychatreader.h
    emojimapper.cpp emojimapper.h
)
target_link_libraries(tikfinitychatreader_tests PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Network
    Qt${QT_VERSION_MAJOR}::WebSockets
    Qt${QT_VERSION_MAJOR}::Test)
add_test(NAME tikfinitychatreader_tests COMMAND tikfinitychatreader_tests)
