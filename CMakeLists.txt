cmake_minimum_required(VERSION 3.8.0)

project(netmd_wizard VERSION 0.2.1.2 LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

if(CMAKE_VERSION VERSION_LESS "3.7.0")
    set(CMAKE_INCLUDE_CURRENT_DIR ON)
endif()

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(PkgConfig REQUIRED)
find_package(Qt5 COMPONENTS Widgets REQUIRED)
find_package(Qt5 COMPONENTS Core REQUIRED)
find_package(Qt5 COMPONENTS Gui REQUIRED)
find_package(Qt5 COMPONENTS Network REQUIRED)

find_library(GCRYPT NAMES gcrypt libgcrypt Hint /usr/lib/x86_64-linux-gnu)
find_library(GPG_ERR NAMES gpg-error libgpg-error Hint /usr/lib/x86_64-linux-gnu)
find_library(THREAD NAMES pthread libpthread Hint /usr/lib/x86_64-linux-gnu)
find_library(LIB_USB NAMES usb-1.0 libusb-1.0 Hint /usr/lib/x86_64-linux-gnu)

pkg_check_modules(CDIO REQUIRED libcdio)
pkg_check_modules(CDDA REQUIRED libcdio_cdda)
pkg_check_modules(PARANOIA REQUIRED libcdio_paranoia)
pkg_check_modules(LIBISO REQUIRED libiso9660)
pkg_check_modules(LIBUDF REQUIRED libudf)
pkg_check_modules(TAGLIB REQUIRED taglib)
pkg_check_modules(NETMD REQUIRED libnetmd++)

SET(CMAKE_EXE_LINKER_FLAGS_DEBUG "-g")
if (NOT APPLE)
    SET(CMAKE_EXE_LINKER_FLAGS_RELEASE "-s")
endif()

add_definitions(-DQT_DEPRECATED_WARNINGS -DQT_MESSAGELOGCONTEXT -DNO_PROGRAM)

add_custom_target(git_version_h COMMAND cd ${CMAKE_SOURCE_DIR} && ./upd_git_version.sh)

# include directories
set(IDIRS
    include
    ${CDIO_INCLUDE_DIRS}
	${CDDA_INCLUDE_DIRS}
	${PARANOIA_INCLUDE_DIRS}
	${LIBISO_INCLUDE_DIRS}
	${LIBUDF_INCLUDE_DIRS}
	${TAGLIB_INCLUDE_DIRS}
	${NETMD_INCLUDE_DIRS}
    .
)

list(REMOVE_DUPLICATES "IDIRS")

include_directories(${IDIRS})

# link directories
set(LDIRS
	${CDIO_LIBRARY_DIRS}
	${CDIO_LIBRARY_DIRS}
	${CDDA_LIBRARY_DIRS}
	${PARANOIA_LIBRARY_DIRS}
	${LIBISO_LIBRARY_DIRS}
	${LIBUDF_LIBRARY_DIRS}
	${TAGLIB_LIBRARY_DIRS}
	${NETMD_LIBRARY_DIRS}
)

list(REMOVE_DUPLICATES "LDIRS")

link_directories(${LDIRS})

# static libs
set(SLIBS
    ${CDIO_LIBRARIES}
	${CDDA_LIBRARIES}
	${PARANOIA_LIBRARIES}
	${LIBISO_LIBRARIES}
	${LIBUDF_LIBRARIES}
	${TAGLIB_LIBRARIES}
	${NETMD_LIBRARIES}
)

list(REMOVE_DUPLICATES "SLIBS")

add_executable(netmd_wizard
    caboutdialog.ui
    ccddbentriesdialog.ui
    cdaoconfdlg.ui
    cnamingdialog.ui
    mainwindow.ui
    settingsdlg.ui
    caboutdialog.cpp
    ccddb.cpp
    ccddbentriesdialog.cpp
    cmusicbrainzdlg.cpp
    ctrackiddlg.cpp
    ccditemmodel.cpp
    ccdtableview.cpp
    ccliprocess.cpp
    cdaoconfdlg.cpp
    cjacktheripper.cpp
    cmdtreemodel.cpp
    cmdtreeview.cpp
    cnamingdialog.cpp
    cnetmd.cpp
    cxenc.cpp
    cffmpeg.cpp
    audio.cpp
    main.cpp
    mainwindow.cpp
    helpers.cpp
    mdtitle.cpp
    settingsdlg.cpp
    statuswidget.cpp
    donesound.cpp
    apptabs.cpp
    ctocmanip.cpp
    cueparser.cpp
    ctranslit.cpp
    resources.qrc
    qdarkstyle/dark/darkstyle.qrc
    qdarkstyle/light/lightstyle.qrc
    res/skins/skins.qrc
    res/glass/glass.qrc
)

add_dependencies(netmd_wizard git_version_h)

# optional local error sound (not in the repo), else res/error_quack.wav is used
if (EXISTS ${CMAKE_SOURCE_DIR}/res/private/private.qrc)
    target_sources(netmd_wizard PRIVATE res/private/private.qrc)
endif()

set(MYCFLAGS
    -W -Wall
	${CDIO_CFLAGS_OTHER}
	${CDDA_CFLAGS_OTHER}
	${PARANOIA_CFLAGS_OTHER}
	${LIBISO_CFLAGS_OTHER}
	${LIBUDF_CFLAGS_OTHER}
	${TAGLIB_CFLAGS_OTHER}
	${NETMD_CFLAGS_OTHER}
)

list(REMOVE_DUPLICATES "MYCFLAGS")

target_compile_options(netmd_wizard PRIVATE ${MYCFLAGS})

target_link_libraries(netmd_wizard
    Qt5::Widgets 
    Qt5::Core 
    Qt5::Network 
    Qt5::Gui 
    ${SLIBS}
    ${LIB_USB}
    ${GCRYPT}
    ${GPG_ERR}
    ${THREAD}
    ${LIB_USB}
)

if (WIN32)
    target_link_libraries(netmd_wizard winmm)
    # GUI subsystem: no black console window at start
    set_target_properties(netmd_wizard PROPERTIES WIN32_EXECUTABLE TRUE)
    # exe icon + version info (qmake uses it via RC_FILE)
    target_sources(netmd_wizard PRIVATE program.rc)
endif()

if (APPLE)
    # macOS app bundle; libcdio has no CD-Text on Mac, drutil (cdrutil) does it
    find_package(Qt5 COMPONENTS Xml REQUIRED)
    target_sources(netmd_wizard PRIVATE cdrutil.cpp res/minidisc.icns)
    set_source_files_properties(res/minidisc.icns PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    target_link_libraries(netmd_wizard Qt5::Xml "-framework CoreFoundation" "-framework IOKit")
    set_target_properties(netmd_wizard PROPERTIES
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_BUNDLE_NAME "NetMD Wizard PRO"
        MACOSX_BUNDLE_GUI_IDENTIFIER "com.davidhbot.netmdwizardpro"
        MACOSX_BUNDLE_ICON_FILE "minidisc.icns"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${APP_VERSION}"
        MACOSX_BUNDLE_BUNDLE_VERSION "${APP_VERSION}")
endif()
