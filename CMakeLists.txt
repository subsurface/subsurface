# cmake based build of Subsurface

# Uncomment his to see all commands cmake actually executes
# set(CMAKE_VERBOSE_MAKEFILE ON)

cmake_minimum_required(VERSION 3.16)
project(Subsurface)

# don't process generated files - this is new in 3.10
# AI-generated (Claude)
# CMP0071 is intentionally kept at OLD. Under NEW, AUTOMOC/AUTOUIC also scan
# GENERATED sources; we add many generated files directly to targets - the
# qrc_*.cpp emitted by qt_add_resources()/qt5_add_resources() (desktop, mobile
# and Android/iOS, including the generated translations.qrc), and the ui_*.h
# produced by qt_wrap_ui() that make up the subsurface_generated_ui library
# (which has CMAKE_AUTOMOC ON). OLD keeps these out of AUTOMOC/AUTOUIC, matching
# the current, working behaviour on all platforms. Switching to NEW would change
# autogen behaviour across desktop and mobile/Android at once and can only be
# validated with full per-platform builds, so we retain OLD until that is done
# rather than silence a cosmetic deprecation warning.
#
# NOTE: A separate, non-fatal deprecation warning about a
# cmake_minimum_required() call requesting a compatibility version below 3.10
# originates in the Android NDK 27.2 toolchain file (build/cmake/flags.cmake),
# not in this tree. It is out of our control and is expected to clear with a
# future NDK bump; do not patch it here.
if (POLICY CMP0071)
	cmake_policy(SET CMP0071 OLD)
endif()

# support Packagename_ROOT environment variable
if (POLICY CMP0074)
  cmake_policy(SET CMP0074 NEW) # CMake 3.12
endif ()

# global settings

set(CMAKE_MODULE_PATH
	${${PROJECT_NAME}_SOURCE_DIR}/cmake/Modules
	${${PROJECT_NAME}_SOURCE_DIR}/../install-root/lib/cmake
	${CMAKE_INSTALL_PREFIX}/lib/cmake
	${CMAKE_MODULE_PATH}
)

set(CMAKE_AUTOMOC ON)
include(MacroOutOfSourceBuild)
MACRO_ENSURE_OUT_OF_SOURCE_BUILD(
    "We don't support building in source, please create a build folder elsewhere and remember to run git clean -xdf to remove temporary files created by CMake."
)

#Option for memory debugging
option(SUBSURFACE_ASAN_BUILD "enable memory debugging of Subsurface binary" OFF)

#Option for profiling
option(SUBSURFACE_PROFILING_BUILD "enable profiling of Subsurface binary" OFF)

#Options regarding usage of pkgconfig
option(LIBGIT2_FROM_PKGCONFIG "use pkg-config to retrieve libgit2" OFF)
option(LIBDC_FROM_PKGCONFIG "use pkg-config to retrieve libdivecomputer" OFF)

#Library Handling
option(FORCE_LIBSSH "force linking with libssh to workaround libgit2 bug" ON)
option(LIBGIT2_DYNAMIC "search for libgit2.so before libgit2.a" OFF)

#Options regarding disabling parts of subsurface.
option(NO_PRINTING "disable the printing support" OFF)
option(NO_USERMANUAL "don't include a viewer for the user manual" OFF)
option(REQUIRE_USERMANUAL "require a packaged user manual for desktop builds" OFF)

#Options regarding enabling parts of subsurface
option(BUILD_DOCS "build the user manual" OFF)
option(INSTALL_DOCS "include the user manual in the packaging" OFF)
option(BTSUPPORT "enable support for QtBluetooth" ON)
option(FTDISUPPORT "enable support for libftdi based serial" OFF)
option(LIBRAW_SUPPORT "enable support for LibRaw images" ON)

# Options regarding What should we build on subsurface
option(BUILD_TESTS "Build the tests" OFF)

# Option whether we should try to build against Qt6, if it is available
option(BUILD_WITH_QT6 "try to build against Qt6 (incomplete)" OFF)

# Option to indicate whether this is a build run on Flathub
option(FLATHUB_BUILD "customize build for Flathub)" OFF)

SET(SUBSURFACE_TARGET_EXECUTABLE "DesktopExecutable" CACHE STRING "The type of application, DesktopExecutable, MobileExecutable, CLI or DownloaderExecutable")
LIST(APPEND SUBSURFACE_ACCEPTED_EXECUTABLES  "DesktopExecutable" "MobileExecutable" "DownloaderExecutable" "CLI")
SET_PROPERTY(CACHE SUBSURFACE_TARGET_EXECUTABLE PROPERTY STRINGS ${SUBSURFACE_ACCEPTED_EXECUTABLES})

#verify if Platform is correct and warn on wxit with example.
list (FIND SUBSURFACE_ACCEPTED_EXECUTABLES ${SUBSURFACE_TARGET_EXECUTABLE}  _index)
if (_index EQUAL -1)
  message(FATAL_ERROR "Requested platform not supported, please use one of the following:
    ${SUBSURFACE_ACCEPTED_EXECUTABLES}

    inputted value was: ${SUBSURFACE_TARGET_EXECUTABLE}

    Example: -DSUBSURFACE_TARGET_EXECUTABLE=DesktopExecutable")
endif()

# SUBSURFACE_SOURCE may be used in subdirectories (tests)
set(SUBSURFACE_SOURCE ${CMAKE_SOURCE_DIR})
add_definitions(-DSUBSURFACE_SOURCE="${SUBSURFACE_SOURCE}")

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED TRUE)
# MSVC requires C++20 for designated initializers;
# Kirigami 6 requires C++20
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED TRUE)

#
# TODO: This Compilation part should go on the Target specific CMake.
#
if (CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
	set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wno-inconsistent-missing-override -Wno-unused-command-line-argument")
	if ((CMAKE_SYSTEM_NAME MATCHES "Darwin") AND
	   ((CMAKE_SYSTEM_VERSION MATCHES "11.4.") OR
	    (CMAKE_OSX_DEPLOYMENT_TARGET MATCHES "10.7") OR
	    (CMAKE_OSX_DEPLOYMENT_TARGET MATCHES "10.8")))
		set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -stdlib=libc++")
	endif()
elseif (CMAKE_CXX_COMPILER_ID STREQUAL "AppleClang")
	set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wno-inconsistent-missing-override -Wno-unused-command-line-argument")
elseif (CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
	# Warn about possible float conversion errors
	# Use NOT VERSION_LESS since VERSION_GREATER_EQUAL is not available
	# in currently used cmake version.
	if (NOT CMAKE_CXX_COMPILER_VERSION VERSION_LESS "4.9.0")
		set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wfloat-conversion")
		set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wfloat-conversion")
	endif()

elseif (CMAKE_CXX_COMPILER_ID STREQUAL "Intel")
  # using Intel C++
elseif (CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
  # using Visual Studio C++
  # Disable Qt version tagging which causes segment errors on MSVC
  add_definitions(-DQT_NO_VERSION_TAGGING)
endif()

# set up profiling
if (SUBSURFACE_PROFILING_BUILD)
	SET(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -pg")
	SET(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -pg")
	SET(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} -pg")
endif()
# set up ASan
if (SUBSURFACE_ASAN_BUILD)
	SET(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fsanitize=address")
	SET(CMAKE_C_FLAGS "${CMAKE_CXX_FLAGS} -fsanitize=address")
endif()

# Compiler-specific warning flags
if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
	# MSVC: /W4 is similar to -Wall, format warnings are on by default
	set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} /W4")
	set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /W4")
else()
	# GCC/Clang
	set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wall -Werror=format")
	set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wall -Werror=format")
endif()

# by default optimize with -O2 even for debug builds (GCC/Clang only)
if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
	set(GCC_OPTIMIZATION_FLAGS "-O2" CACHE STRING "GCC optimization flags")
	message(STATUS "GCC optimization flags: " ${GCC_OPTIMIZATION_FLAGS})
	set(CMAKE_C_FLAGS_DEBUG "${CMAKE_C_FLAGS_DEBUG} ${GCC_OPTIMIZATION_FLAGS}")
	set(CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG} ${GCC_OPTIMIZATION_FLAGS}")
endif()

# pkgconfig for required libraries
find_package(PkgConfig)
include(pkgconfig_helper)

# The 'HandleFindXXX' are special libraries that subsurface needs
# to find and configure in a few different ways because of a few
# developers that prefer pkg-config over CMake, so we try to make
# everyone happy. It also sets some variables for each library, so
# if you think a module miss anything, take a look on the specific
# module file.
include(HandleFindGit2)
include(HandleFindLibDiveComputer)
include(HandleFindQLiteHtml)
include(HandleFtdiSupport)
include(HandleVersionGeneration)
include(RunOnBuildDir)
include(cmake_variables_helper)

if(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
	include_directories(${CMAKE_OSX_SYSROOT}/usr/include/libxml2)
	LIST(APPEND SUBSURFACE_LINK_LIBRARIES -lxml2 -lxslt -lsqlite3)
elseif(CMAKE_SYSTEM_NAME STREQUAL "iOS")
	# On iOS, libxml2 and libxslt come from our cross-compiled install prefix;
	# sqlite3 is provided by the iOS SDK
	pkg_config_library(LIBXML libxml-2.0 REQUIRED)
	pkg_config_library(LIBXSLT libxslt REQUIRED)
	LIST(APPEND SUBSURFACE_LINK_LIBRARIES -lsqlite3)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Windows" AND CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
	# On Windows with MSVC/vcpkg, set paths directly
	# Use SUBSURFACE_VCPKG_ROOT to avoid conflicts with vcpkg toolchain variables
	# The vcpkg toolchain sets VCPKG_INSTALLED_DIR based on toolchain file location,
	# which can point to VS bundled vcpkg instead of the one we installed deps to
	# AI-generated (Claude)
	# Normalize to forward slashes: this path gets embedded verbatim into
	# generated install(CODE ...) script text below, where a native
	# backslash path (e.g. "C:\vcpkg") would be misparsed as an escape
	# sequence (e.g. "\v") by the generated cmake_install.cmake.
	if(DEFINED SUBSURFACE_VCPKG_ROOT)
		file(TO_CMAKE_PATH "${SUBSURFACE_VCPKG_ROOT}" _VCPKG_ROOT_NORMALIZED)
		set(_VCPKG_PREFIX "${_VCPKG_ROOT_NORMALIZED}/installed/x64-windows")
	elseif(DEFINED ENV{VCPKG_ROOT})
		file(TO_CMAKE_PATH "$ENV{VCPKG_ROOT}" _VCPKG_ROOT_NORMALIZED)
		set(_VCPKG_PREFIX "${_VCPKG_ROOT_NORMALIZED}/installed/x64-windows")
	else()
		set(_VCPKG_PREFIX "C:/vcpkg/installed/x64-windows")
	endif()
	message(STATUS "Using vcpkg prefix: ${_VCPKG_PREFIX}")

	# libxml2: headers are in include/libxml2/, library is libxml2.lib
	set(LIBXML2_INCLUDE_DIR "${_VCPKG_PREFIX}/include/libxml2")
	set(LIBXML2_LIBRARY "${_VCPKG_PREFIX}/lib/libxml2.lib")
	# libxslt: headers are in include/, library is libxslt.lib
	set(LIBXSLT_INCLUDE_DIR "${_VCPKG_PREFIX}/include")
	set(LIBXSLT_LIBRARIES "${_VCPKG_PREFIX}/lib/libxslt.lib")
	# sqlite3: library is sqlite3.lib
	set(SQLITE3_LIBRARY "${_VCPKG_PREFIX}/lib/sqlite3.lib")

	include_directories(${LIBXML2_INCLUDE_DIR} ${LIBXSLT_INCLUDE_DIR})

	LIST(APPEND SUBSURFACE_LINK_LIBRARIES ${LIBXML2_LIBRARY} ${LIBXSLT_LIBRARIES} ${SQLITE3_LIBRARY})
else()
	pkg_config_library(LIBXML libxml-2.0 REQUIRED)
	pkg_config_library(LIBSQLITE3 sqlite3 REQUIRED)
	pkg_config_library(LIBXSLT libxslt REQUIRED)
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Windows" AND CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
	# Use direct path - _VCPKG_PREFIX was set above
	LIST(APPEND SUBSURFACE_LINK_LIBRARIES "${_VCPKG_PREFIX}/lib/zip.lib")
else()
	pkg_config_library(LIBZIP libzip REQUIRED)
endif()

# zlib, already a dependency of libzip, uncompresses the dive logs in Shearwater Cloud databases
find_package(ZLIB REQUIRED)
include_directories(${ZLIB_INCLUDE_DIRS})
LIST(APPEND SUBSURFACE_LINK_LIBRARIES ZLIB::ZLIB)

if(NOT ANDROID AND NOT CMAKE_SYSTEM_NAME STREQUAL "iOS" AND NOT SUBSURFACE_TARGET_EXECUTABLE STREQUAL "CLI")
	if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
		pkg_config_library(BLUEZ bluez REQUIRED)
	endif()
	if(CMAKE_SYSTEM_NAME STREQUAL "Windows" AND CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
		find_package(libusb CONFIG QUIET)
		if(libusb_FOUND)
			set(LIBUSB_FOUND TRUE)
			get_target_property(LIBUSB_INCLUDE_DIRS libusb-1.0 INTERFACE_INCLUDE_DIRECTORIES)
			set(LIBUSB_LIBRARIES libusb-1.0)
			include_directories(${LIBUSB_INCLUDE_DIRS})
			LIST(APPEND SUBSURFACE_LINK_LIBRARIES ${LIBUSB_LIBRARIES})
		endif()
		find_package(libraw CONFIG QUIET)
		if(libraw_FOUND)
			set(LIBRAW_FOUND TRUE)
			LIST(APPEND SUBSURFACE_LINK_LIBRARIES libraw::raw_r)
		endif()
		set(LIBMTP_FOUND FALSE)
 		unset(LIBMTP_LIBRARIES)

		find_path(LIBMTP_INCLUDE_DIR libmtp.h
			PATHS "${_VCPKG_PREFIX}/include"
			NO_DEFAULT_PATH)
		find_library(LIBMTP_LIBRARY_RELEASE
			NAMES libmtp mtp
			PATHS "${_VCPKG_PREFIX}/lib"
			NO_DEFAULT_PATH)
		find_library(LIBMTP_LIBRARY_DEBUG
			NAMES libmtp mtp
			PATHS "${_VCPKG_PREFIX}/debug/lib"
			NO_DEFAULT_PATH)
		if(LIBMTP_INCLUDE_DIR AND (LIBMTP_LIBRARY_RELEASE OR LIBMTP_LIBRARY_DEBUG))
			set(LIBMTP_FOUND TRUE)
			unset(LIBMTP_LIBRARIES)
			if(LIBMTP_LIBRARY_RELEASE AND LIBMTP_LIBRARY_DEBUG)
				list(APPEND LIBMTP_LIBRARIES optimized "${LIBMTP_LIBRARY_RELEASE}" debug "${LIBMTP_LIBRARY_DEBUG}")
			elseif(LIBMTP_LIBRARY_RELEASE)
				list(APPEND LIBMTP_LIBRARIES "${LIBMTP_LIBRARY_RELEASE}")
			else()
				list(APPEND LIBMTP_LIBRARIES "${LIBMTP_LIBRARY_DEBUG}")
			endif()
			list(APPEND LIBMTP_LIBRARIES ole32 portabledeviceguids propsys)
			include_directories(${LIBMTP_INCLUDE_DIR})
			message(STATUS "libmtp found: ${LIBMTP_LIBRARIES}")
		endif()
	else()
		pkg_config_library(LIBUSB libusb-1.0 QUIET)
		pkg_config_library(LIBMTP libmtp QUIET)
		pkg_config_library(LIBRAW libraw_r )
	endif()
endif()

include_directories(.
	${CMAKE_CURRENT_BINARY_DIR}
	${CMAKE_BINARY_DIR}
	${CMAKE_BINARY_DIR}/desktop-widgets
)

# decide what to do about Qt
# this is messy because we want to support older Qt5 versions, newer Qt5 versions,
# and Qt6 when enabled / available.
#
# The mobile QML UI (mobile-widgets/qml) already uses a Qt6-only Kirigami version
# so mobile builds always need Qt6 - select it automatically instead of requiring
# the user to also pass -DBUILD_WITH_QT6=ON.
if(SUBSURFACE_TARGET_EXECUTABLE MATCHES "MobileExecutable")
	set(BUILD_WITH_QT6 ON)
endif()
if(BUILD_WITH_QT6)
	set(CHECK_QT6 "Qt6")
endif()

# figure out which version of Qt we are building against
# in theory this should get us all the variables set up correctly, but that
# ended up failing in subtle ways to do what was advertized; in the Qt5 case
# some of the variables didn't get set up, so we'll immediately call it again
# for Qt5
find_package(QT NAMES ${CHECK_QT6} Qt5 REQUIRED COMPONENTS Core Widgets)

# right now there are a few things that don't work with Qt6
# let's disable them right here and remember our Qt version
if(QT_VERSION_MAJOR STREQUAL "6")
	set(USINGQT6 ON)
	set(QT5OR6 "")
	# for Qt6 we want the Qt5 compatibility package
	LIST(APPEND QT_EXTRA_COMPONENTS Core5Compat)
	LIST(APPEND QT_TEST_LIBRARIES Qt::Core5Compat)

	# as of Qt 6.3 by default QtLocation isn't included, but one can
	# build the module from source; so let's look if the user has installed
	# it (or if a newer version is out that includes it, anyway)
	find_package(Qt6 COMPONENTS Location)
	if(Qt6Location_FOUND)
		message(STATUS "Found Qt6Location")
		LIST(APPEND QT_EXTRA_COMPONENTS Location)
		add_definitions(-DMAP_SUPPORT)
		set(MAPSUPPORT ON)

		# at least on macOS something goes sideways and we fail to load the
		# QML files with a weird error about Qml.WorkerScript missing
		# linking Subsurface against that component appears enough to hack
		# around that, but that feels... wrong
		if(APPLE)
			find_package(Qt6 COMPONENTS QmlWorkerScript)
			LIST(APPEND SUBSURFACE_LINK_LIBRARIES Qt6::QmlWorkerScript)
		endif()
	endif()
else()
	# as mentioned above, since some variables appear to fail to populate
	# on some platforms, simply run this again the 'old' way
	find_package(Qt5 REQUIRED COMPONENTS Core Widgets)
	set(USINGQT6 OFF)
	set(QT5OR6 "5")
	set(QT_VERSION ${Qt5_VERSION})
	set(QT_INSTALL_PREFIX ${_qt5Core_install_prefix})
	# for Qt5 we want the Location component (which is missing so far in Qt6)
	LIST(APPEND QT_EXTRA_COMPONENTS Location)
	add_definitions(-DMAP_SUPPORT)
	set(MAPSUPPORT ON)
endif()
message(STATUS "building with Qt ${QT_VERSION}")

# Project Target specific configuration should go here,
# if the configuration is too big or would disrupt the normal code flux,
# move it somewhere else (another file) and include it.
if (SUBSURFACE_TARGET_EXECUTABLE MATCHES "DesktopExecutable")
	if(APPLE)
		set(SUBSURFACE_TARGET Subsurface)
	else()
		set(SUBSURFACE_TARGET subsurface)
	endif()
	list(APPEND QT_EXTRA_COMPONENTS QuickWidgets)
	remove_definitions(-DSUBSURFACE_MOBILE)
	add_definitions(-DSUBSURFACE_DESKTOP)
	if(NO_USERMANUAL)
		message(STATUS "building without built-in user manual support")
		add_definitions(-DNO_USERMANUAL)
	else()
		set(REQUEST_QLITEHTML ON)
		set(REQUEST_WEBKIT ON)
	endif()
	if(NO_PRINTING)
		message(STATUS "building without printing support")
		add_definitions(-DNO_PRINTING)
	else()
		set(REQUEST_WEBKIT ON)
	endif()

	# Try QLiteHtml first, but ONLY for Qt6 builds
	# If QLiteHtml is found, use it (this is the preferred option for Qt6)
	if(USINGQT6 AND QLITEHTML_FOUND)
		message(STATUS "building with QLiteHtml (Qt6)")
		LIST(APPEND QT_EXTRA_COMPONENTS PrintSupport)
		LIST(APPEND SUBSURFACE_LINK_LIBRARIES ${QLITEHTML_LIBRARIES})
		add_definitions(-DUSE_QLITEHTML)
		set(REQUEST_WEBKIT OFF)
	endif()

	# Try WebKit next (Qt5 only, has best printing support)
	if(REQUEST_WEBKIT)
		# Because Qt5WebKitWidgets isn't a part of the "regular" Qt5, we can't get it the normal way
		find_package(Qt5WebKitWidgets QUIET)
		if(Qt5WebKitWidgets_FOUND STREQUAL "1")
			LIST(APPEND QT_EXTRA_COMPONENTS PrintSupport WebKitWidgets)
			LIST(APPEND SUBSURFACE_LINK_LIBRARIES Qt5::WebKitWidgets)
			message(STATUS "building with QtWebKit")
		else()
			message(STATUS "didn't find QtWebKit or QLiteHtml, building without user manual and printing support")
			add_definitions(-DNO_PRINTING)
			add_definitions(-DNO_USERMANUAL)
			set(NO_PRINTING ON)
			set(NO_USERMANUAL ON)
		endif()
	endif()
	if(REQUIRE_USERMANUAL)
		if(NO_USERMANUAL)
			message(FATAL_ERROR "REQUIRE_USERMANUAL needs a desktop manual viewer (QLiteHtml with Qt6 or QtWebKit with Qt5); disable NO_USERMANUAL or install a supported viewer backend.")
		endif()
		if(NOT BUILD_DOCS AND NOT INSTALL_DOCS)
			message(FATAL_ERROR "REQUIRE_USERMANUAL needs a packaged manual: enable BUILD_DOCS to generate it or INSTALL_DOCS to install existing documentation files.")
		endif()
	endif()
elseif (SUBSURFACE_TARGET_EXECUTABLE MATCHES "MobileExecutable")
	# Qt6 is selected automatically above; this only catches the case where
	# Qt6 itself isn't installed and find_package() fell back to Qt5.
	if(NOT USINGQT6)
		message(FATAL_ERROR "Building Subsurface-mobile requires Qt6, but only Qt5 was found.")
	endif()
	# The Kirigami version we use requires Qt 6.8.0, and the edge-to-edge handling
	# that we need on Android devices (but not on iOS / desktop) relies on SafeArea.margins,
	# which only exists from Qt 6.9 onward - so for Android Qt 6.9.0 is our real floor.
	# Enforce it here so the failure is reported against Subsurface's own configure step \
	# instead of failing confusingly later.
	if(QT_VERSION VERSION_LESS 6.8.0)
		message(FATAL_ERROR "Building Subsurface-mobile requires Qt 6.8.0 or newer, found ${QT_VERSION}.")
	endif()
	if(ANDROID AND QT_VERSION VERSION_LESS 6.9.0)
		message(FATAL_ERROR "Building Subsurface-mobile for Android requires Qt 6.9.0 or newer, found ${QT_VERSION}.")
	endif()
	if(NOT (ANDROID OR CMAKE_SYSTEM_NAME STREQUAL "iOS"))
		# add definition to seperate mobile for devices and for desktop
		add_definitions(-DSUBSURFACE_MOBILE_DESKTOP)
	endif()
	if(APPLE)
		set(SUBSURFACE_TARGET Subsurface-mobile)
	else()
		set(SUBSURFACE_TARGET subsurface-mobile)
	endif()
	list(APPEND QT_EXTRA_COMPONENTS QuickControls2)
	list(APPEND QT_EXTRA_COMPONENTS QuickWidgets)
	add_definitions(-DSUBSURFACE_MOBILE)

	message(STATUS "Building Subsurface-mobile requires BT support")
	set(BTSUPPORT ON)
elseif (SUBSURFACE_TARGET_EXECUTABLE MATCHES "DownloaderExecutable")
	if(APPLE)
		set(SUBSURFACE_TARGET Subsurface-downloader)
	else()
		set(SUBSURFACE_TARGET subsurface-downloader)
	endif()
	set(BTSUPPORT ON)
	set(LIBRAW_SUPPORT OFF)
	add_definitions(-DSUBSURFACE_DOWNLOADER)
	message(STATUS "building the embedded Subsurface-downloader app")
elseif (SUBSURFACE_TARGET_EXECUTABLE MATCHES "CLI")
	set(SUBSURFACE_TARGET subsurface-cli)
	set(BTSUPPORT OFF)
	set(LIBRAW_SUPPORT OFF)
	set(MAPSUPPORT OFF)
	add_definitions(-DSUBSURFACE_CLI)
	message(STATUS "building the subsurface-cli tool")
endif()

if(ANDROID)
	set(NO_PRINTING ON)
	set(NO_USERMANUAL ON)
	set(BUILD_TESTS OFF)
	LIST(APPEND SUBSURFACE_LINK_LIBRARIES -llog)
	# AI-generated (Claude)
	# googlemaps static plugin for Android - same approach as iOS;
	# dynamic plugin discovery on Android is unreliable for third-party plugins.
	set(GOOGLEMAPS_LIBRARY GOOGLEMAPS_LIBRARY-NOTFOUND)
	foreach(_root ${CMAKE_FIND_ROOT_PATH})
		if(EXISTS "${_root}/plugins/geoservices/libqtgeoservices_googlemaps.a")
			set(GOOGLEMAPS_LIBRARY "${_root}/plugins/geoservices/libqtgeoservices_googlemaps.a")
			message(STATUS "Found googlemaps static plugin: ${GOOGLEMAPS_LIBRARY}")
			break()
		endif()
	endforeach()
	if(GOOGLEMAPS_LIBRARY)
		LIST(APPEND SUBSURFACE_LINK_LIBRARIES ${GOOGLEMAPS_LIBRARY})
	else()
		message(WARNING "googlemaps plugin not found for Android - map will not work")
	endif()
elseif(CMAKE_SYSTEM_NAME STREQUAL "iOS")
	set(NO_PRINTING ON)
	set(NO_USERMANUAL ON)
	set(BUILD_TESTS OFF)
	execute_process(
		COMMAND bash scripts/get-version.sh 3
		WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
		OUTPUT_VARIABLE SSRF_VERSION_3DIGIT
		OUTPUT_STRIP_TRAILING_WHITESPACE
	)
	execute_process(
		COMMAND bash scripts/get-version.sh 4
		WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
		OUTPUT_VARIABLE SSRF_VERSION_4DIGIT
		OUTPUT_STRIP_TRAILING_WHITESPACE
	)
	if(NOT MACOSX_BUNDLE_GUI_IDENTIFIER)
		set(MACOSX_BUNDLE_GUI_IDENTIFIER "org.subsurface-divelog.subsurface-mobile")
	endif()
	set(MACOSX_BUNDLE_BUNDLE_VERSION "${SSRF_VERSION_4DIGIT}")
	set(MACOSX_BUNDLE_SHORT_VERSION_STRING "${SSRF_VERSION_3DIGIT}")
	find_library(MESSAGEUI_FRAMEWORK MessageUI)
	LIST(APPEND SUBSURFACE_LINK_LIBRARIES ${MESSAGEUI_FRAMEWORK})
	# AI-generated (Claude): UTTypeItem, used by the "Load from file" document picker
	find_library(UNIFORMTYPEIDENTIFIERS_FRAMEWORK UniformTypeIdentifiers)
	LIST(APPEND SUBSURFACE_LINK_LIBRARIES ${UNIFORMTYPEIDENTIFIERS_FRAMEWORK})
	# libgit2 depends on iconv on iOS
	LIST(APPEND SUBSURFACE_LINK_LIBRARIES -liconv)
	# googlemaps static plugin for iOS - search all paths in CMAKE_FIND_ROOT_PATH
	set(GOOGLEMAPS_LIBRARY GOOGLEMAPS_LIBRARY-NOTFOUND)
	foreach(_root ${CMAKE_FIND_ROOT_PATH})
		if(EXISTS "${_root}/plugins/geoservices/libqtgeoservices_googlemaps.a")
			set(GOOGLEMAPS_LIBRARY "${_root}/plugins/geoservices/libqtgeoservices_googlemaps.a")
			break()
		endif()
	endforeach()
	if(GOOGLEMAPS_LIBRARY)
		LIST(APPEND SUBSURFACE_LINK_LIBRARIES ${GOOGLEMAPS_LIBRARY})
	else()
		message(WARNING "googlemaps plugin not found - build it with qmake first")
	endif()
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
	# add pthread to the end of the library list on Linux
	# this is only needed on Ubuntu
	# but shouldn't hurt on other Linux versions
	# in some builds we appear to be missing libz for some strange reason...
	LIST(APPEND SUBSURFACE_LINK_LIBRARIES -lz -lpthread)

	# Test for ARM processor (Raspberry Pi) and add libGLESv2 if found
	if (CMAKE_SYSTEM_PROCESSOR STREQUAL "armv7l" OR CMAKE_SYSTEM_PROCESSOR STREQUAL "armv6l")
		message (STATUS "Found ARM processor. Adding libGLESv2")
		LIST(APPEND SUBSURFACE_LINK_LIBRARIES -lGLESv2)
		set(CMAKE_INSTALL_RPATH_USE_LINK_PATH TRUE)
	endif()
elseif(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
	# AI-generated (Claude)
	# Use the version supplied by the build environment (as version.cmake
	# does for the binary), so that the Info.plist matches the binary and
	# the disk image name.
	if(DEFINED ENV{CANONICALVERSION})
		set(SSRF_VERSION_STRING "$ENV{CANONICALVERSION}")
	else()
		execute_process(
			COMMAND bash scripts/get-version.sh
			WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
			OUTPUT_VARIABLE SSRF_VERSION_STRING
			OUTPUT_STRIP_TRAILING_WHITESPACE
		)
	endif()
	find_library(APP_SERVICES_LIBRARY ApplicationServices)
	find_library(HID_LIB HidApi)
	LIST(APPEND SUBSURFACE_LINK_LIBRARIES ${HID_LIB})
	set(EXTRA_LIBS ${APP_SERVICES_LIBRARY})
	set(ICON_FILE ${CMAKE_SOURCE_DIR}/packaging/macosx/Subsurface.icns)
	if (SUBSURFACE_TARGET_EXECUTABLE MATCHES "MobileExecutable")
		set(MACOSX_BUNDLE_INFO_STRING "Subsurface-mobile")
		set(MACOSX_BUNDLE_BUNDLE_NAME "Subsurface-mobile")
	else()
		set(MACOSX_BUNDLE_INFO_STRING "Subsurface")
		set(MACOSX_BUNDLE_BUNDLE_NAME "Subsurface")
	endif()
	set(MACOSX_BUNDLE_ICON_FILE Subsurface.icns)
	set(MACOSX_BUNDLE_GUI_IDENTIFIER "org.subsurface-divelog")
	set(MACOSX_BUNDLE_BUNDLE_VERSION "${SSRF_VERSION_STRING}")
	set(MACOSX_BUNDLE_SHORT_VERSION_STRING "${SSRF_VERSION_STRING}")
	set(MACOSX_BUNDLE_LONG_VERSION_STRING "${SSRF_VERSION_STRING}")
	set(MACOSX_BUNDLE_COPYRIGHT "Linus Torvalds, Dirk Hohndel, Tomaz Canabrava, Berthold Stoeger and others")
	# Use custom Info.plist template with Bluetooth permissions
	set(MACOSX_BUNDLE_INFO_PLIST "${CMAKE_SOURCE_DIR}/cmake/Modules/MacOSXBundleInfo.plist.in")
	set_source_files_properties(${ICON_FILE} PROPERTIES MACOSX_PACKAGE_LOCATION "Resources")
	set(SUBSURFACE_PKG MACOSX_BUNDLE ${ICON_FILE})
elseif(CMAKE_SYSTEM_NAME STREQUAL "Windows")
	if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
		LIST(APPEND SUBSURFACE_LINK_LIBRARIES wsock32 ws2_32)
		add_definitions(-D_WIN32)
	else()
		# GCC/MinGW
		LIST(APPEND SUBSURFACE_LINK_LIBRARIES -lwsock32 -lws2_32)
		add_definitions(-mwindows -D_WIN32)
	endif()
	remove_definitions(-DUNICODE)
endif()

if(BTSUPPORT)
	set(BLESUPPORT ON)
	list(APPEND QT_EXTRA_COMPONENTS Bluetooth)
	add_definitions(-DBT_SUPPORT)
	add_definitions(-DBLE_SUPPORT)
endif()

if (LIBRAW_SUPPORT)
	if(LIBRAW_FOUND)
		add_definitions(-DLIBRAW_SUPPORT)
	endif()
else()
	message(STATUS "building without built-in libraw support")
endif()

if(ANDROID OR CMAKE_SYSTEM_NAME STREQUAL "iOS")
	# when cross-compiling for Android or iOS, the toolchain file restricts
	# find_package to the sysroot - this ensures system-root paths are also searched
	set(CMAKE_FIND_ROOT_PATH "/;${CMAKE_FIND_ROOT_PATH}")
endif()
set(QT_FIND_COMPONENTS Core Concurrent Widgets Network Svg Positioning Quick ${QT_EXTRA_COMPONENTS})
if (SUBSURFACE_TARGET_EXECUTABLE MATCHES "DesktopExecutable")
	find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS ${QT_FIND_COMPONENTS} LinguistTools Test QuickTest)
elseif (SUBSURFACE_TARGET_EXECUTABLE MATCHES "MobileExecutable")
	if(ANDROID OR CMAKE_SYSTEM_NAME STREQUAL "iOS")
		find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS ${QT_FIND_COMPONENTS} LinguistTools)
	else()
		find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS ${QT_FIND_COMPONENTS} LinguistTools Test QuickTest)
	endif()
elseif (SUBSURFACE_TARGET_EXECUTABLE MATCHES "DownloaderExecutable")
	# let's pick a version that's not ancient
	find_package(Qt${QT_VERSION_MAJOR} 5.11 REQUIRED COMPONENTS ${QT_FIND_COMPONENTS})
	set(BUILD_TESTS OFF)
elseif (SUBSURFACE_TARGET_EXECUTABLE MATCHES "CLI")
	# CLI needs these Qt components for subsurface_corelib dependencies
	set(QT_FIND_COMPONENTS Core Concurrent Gui Network Widgets)
	find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS ${QT_FIND_COMPONENTS})
	set(BUILD_TESTS OFF)
endif()

foreach(_QT_COMPONENT ${QT_FIND_COMPONENTS})
	list(APPEND QT_LIBRARIES Qt${QT5OR6}::${_QT_COMPONENT})
endforeach()
if(NOT ANDROID AND NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
	LIST(APPEND QT_TEST_LIBRARIES ${QT_LIBRARIES} Qt${QT5OR6}::Test Qt${QT5OR6}::QuickTest)
endif()

#set up the subsurface_link_libraries variable
LIST(APPEND SUBSURFACE_LINK_LIBRARIES ${LIBDIVECOMPUTER_LIBRARIES} ${LIBGIT2_LIBRARIES} ${LIBUSB_LIBRARIES} ${LIBMTP_LIBRARIES})
if (NOT SUBSURFACE_TARGET_EXECUTABLE MATCHES "DownloaderExecutable" AND NOT SUBSURFACE_TARGET_EXECUTABLE MATCHES "CLI")
	if(USINGQT6)
		if(MAPSUPPORT)
			qt_add_resources(SUBSURFACE_RESOURCES map-widget/qml/map-widget.qrc)
			set(SUBSURFACE_MAPWIDGET subsurface_mapwidget)
		endif()
		qt_add_resources(SUBSURFACE_RESOURCES subsurface.qrc profile.qrc stats/statsicons.qrc desktop-widgets/qml/statsview2.qrc)
	else()
		qt5_add_resources(SUBSURFACE_RESOURCES subsurface.qrc profile.qrc stats/statsicons.qrc map-widget/qml/map-widget.qrc desktop-widgets/qml/statsview2.qrc)
		set(SUBSURFACE_MAPWIDGET subsurface_mapwidget)
	endif()
endif()

# hack to build successfully on LGTM
if(DEFINED ENV{LGTM_SRC})
	LIST(APPEND SUBSURFACE_LINK_LIBRARIES -lgssapi_krb5 -lhttp_parser)
endif()

# include translations
if (NOT SUBSURFACE_TARGET_EXECUTABLE MATCHES "DownloaderExecutable" AND NOT SUBSURFACE_TARGET_EXECUTABLE MATCHES "CLI")
add_subdirectory(translations)
endif()
add_subdirectory(core)
if (NOT SUBSURFACE_TARGET_EXECUTABLE MATCHES "CLI")
add_subdirectory(qt-models)
add_subdirectory(commands)
endif()
if (NOT SUBSURFACE_TARGET_EXECUTABLE MATCHES "DownloaderExecutable" AND NOT SUBSURFACE_TARGET_EXECUTABLE MATCHES "CLI")
add_subdirectory(profile-widget)
if(MAPSUPPORT)
add_subdirectory(map-widget)
endif()
add_subdirectory(mobile-widgets)
add_subdirectory(stats)
endif()
add_subdirectory(backend-shared)

if (SUBSURFACE_TARGET_EXECUTABLE MATCHES "DesktopExecutable")
	add_subdirectory(desktop-widgets)
endif()
if (SUBSURFACE_TARGET_EXECUTABLE MATCHES "CLI")
	add_subdirectory(profile-widget)
	add_subdirectory(cli)
endif()

# create the executables
if (SUBSURFACE_TARGET_EXECUTABLE MATCHES "MobileExecutable")
	# set up Kirigami using KDE ECM
	# that's available as kde-extra-cmake-modules on Homebrew, on all Linux flavors
	# Windows build of Subsurface-mobile isn't supported
	set(MOBILE_COMPONENTS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/mobile-widgets/3rdparty" CACHE PATH "Directory containing mobile component sources")
	find_package(ECM REQUIRED CONFIG PATHS ${MOBILE_COMPONENTS_DIR}/ECM)
	# KF6KirigamiPlatform declares a dependency on Qt6::GuiPrivate, but some distros
	# (e.g. Debian) don't ship the CMake config for private modules even when the
	# private headers are installed. Since Kirigami is already compiled as a static
	# library, create a shim target so CMake dependency resolution succeeds.
	if(NOT TARGET Qt6::GuiPrivate)
		find_package(Qt6 QUIET COMPONENTS GuiPrivate)
		if(NOT TARGET Qt6::GuiPrivate)
			add_library(Qt6::GuiPrivate INTERFACE IMPORTED)
			set_target_properties(Qt6::GuiPrivate PROPERTIES
				INTERFACE_LINK_LIBRARIES Qt6::Gui
			)
		endif()
	endif()
	find_package(KF6KirigamiPlatform REQUIRED)
	find_package(KF6Kirigami REQUIRED)
	set(CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cmake/ ${CMAKE_MODULE_PATH} ${ECM_MODULE_PATH})
	set(BREEZEICONS_DIR ${MOBILE_COMPONENTS_DIR}/breeze-icons/)

	SET(QML_IMPORT_PATH ${QML_IMPORT_PATH} ${MOBILE_COMPONENTS_DIR}/kirigami/src ${CMAKE_SOURCE_DIR}/mobile-widgets/qml)

	set(MOBILE_SRC
		subsurface-mobile-main.cpp
		subsurface-helper.cpp
	)
	qt_add_resources(MOBILE_RESOURCES mobile-widgets/qml/mobile-resources.qrc)
	qt_add_resources(MOBILE_RESOURCES profile.qrc)
	qt_add_resources(MOBILE_RESOURCES ${MOBILE_COMPONENTS_DIR}/icons.qrc)

	# Embed translation .qm files as Qt resources for Android/iOS
	# (these platforms load translations from ":/")
	set(_trans_qrc "${CMAKE_BINARY_DIR}/translations.qrc")
	file(WRITE ${_trans_qrc} "<RCC>\n  <qresource prefix=\"/\">\n")
	foreach(_qm ${TRANSLATIONS})
		get_filename_component(_qm_name "${_qm}" NAME)
		file(APPEND ${_trans_qrc} "    <file alias=\"${_qm_name}\">${_qm}</file>\n")
	endforeach()
	file(APPEND ${_trans_qrc} "  </qresource>\n</RCC>\n")
	qt_add_resources(MOBILE_RESOURCES ${_trans_qrc})

	if(ANDROID OR CMAKE_SYSTEM_NAME STREQUAL "iOS")
		qt_add_executable(${SUBSURFACE_TARGET} ${SUBSURFACE_PKG} ${SUBSURFACE_RESOURCES})
	else()
		add_executable(${SUBSURFACE_TARGET} ${SUBSURFACE_PKG} ${SUBSURFACE_RESOURCES})
	endif()
	target_sources(${SUBSURFACE_TARGET} PUBLIC ${MOBILE_SRC} ${MOBILE_RESOURCES})
	# ensure .qm files are built before the resource compiler runs
	add_dependencies(${SUBSURFACE_TARGET} translations)
	if(USINGQT6)
		# qt_add_translations() attaches .qm generation commands to both ${SUBSURFACE_TARGET}
		# and ${PROJECT_NAME}_lrelease; Xcode's "new build system" requires a direct dependency
		# between them.
		add_dependencies(${SUBSURFACE_TARGET} ${PROJECT_NAME}_lrelease)
	endif()
	# tell qmlimportscanner where to find Kirigami's QML modules
	set_target_properties(${SUBSURFACE_TARGET} PROPERTIES
		QT_QML_IMPORT_PATH "${Kirigami_INSTALL_PREFIX}/lib/qml"
	)
	target_link_libraries(
		${SUBSURFACE_TARGET}
		PRIVATE
		subsurface_mobile
		subsurface_profile
		${SUBSURFACE_MAPWIDGET}
		subsurface_backend_shared
		subsurface_models_mobile
		subsurface_commands
		subsurface_corelib
		subsurface_stats
		KF6::Kirigami
		${SUBSURFACE_LINK_LIBRARIES}
	)
	qt_import_qml_plugins(${SUBSURFACE_TARGET})

	# iOS-specific target properties and resources
	if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
		target_sources(${SUBSURFACE_TARGET} PRIVATE
			${CMAKE_SOURCE_DIR}/ios/ios-share.mm
			${CMAKE_SOURCE_DIR}/ios/ios-import.cpp
		)
		set_target_properties(${SUBSURFACE_TARGET} PROPERTIES
			MACOSX_BUNDLE TRUE
			MACOSX_BUNDLE_INFO_PLIST "${CMAKE_SOURCE_DIR}/packaging/ios/Info.plist.in"
			XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2"
			XCODE_ATTRIBUTE_ASSETCATALOG_COMPILER_APPICON_NAME "AppIcon"
			XCODE_ATTRIBUTE_DEBUG_INFORMATION_FORMAT "dwarf-with-dsym"
		)
		set(IOS_ASSET_CATALOG "${CMAKE_SOURCE_DIR}/packaging/ios/storeIcon.xcassets")
		target_sources(${SUBSURFACE_TARGET} PRIVATE ${IOS_ASSET_CATALOG})
		set_source_files_properties(${IOS_ASSET_CATALOG} PROPERTIES
			HEADER_FILE_ONLY OFF
		)
		set_target_properties(${SUBSURFACE_TARGET} PROPERTIES
			RESOURCE "${IOS_ASSET_CATALOG}"
		)
		# Update the bundle's Info.plist version at every build so it stays
		# in sync with git (the cmake configure-time values go stale)
		add_custom_command(TARGET ${SUBSURFACE_TARGET} POST_BUILD
			COMMAND ${CMAKE_SOURCE_DIR}/scripts/update-bundle-version.sh
				"$<TARGET_BUNDLE_DIR:${SUBSURFACE_TARGET}>/Info.plist"
			WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
			COMMENT "Updating bundle version from git"
		)
	endif()
elseif (SUBSURFACE_TARGET_EXECUTABLE MATCHES "DesktopExecutable")
	set(SUBSURFACE_APP
		subsurface-desktop-main.cpp
		subsurface-helper.cpp
	)
	source_group("Subsurface App" FILES ${SUBSURFACE_APP})
	if(ANDROID)
		add_library(${SUBSURFACE_TARGET} SHARED ${SUBSURFACE_PKG} ${SUBSURFACE_APP} ${SUBSURFACE_RESOURCES})
	else()
		add_executable(${SUBSURFACE_TARGET} MACOSX_BUNDLE WIN32 ${SUBSURFACE_PKG} ${SUBSURFACE_APP} ${SUBSURFACE_RESOURCES})
	endif()

	# Import Qt6 Bluetooth permission plugin on macOS
	if(USINGQT6 AND APPLE)
		qt_import_plugins(${SUBSURFACE_TARGET}
			INCLUDE Qt::QDarwinBluetoothPermissionPlugin
		)
	endif()

	target_link_libraries(
		${SUBSURFACE_TARGET}
		subsurface_generated_ui
		subsurface_interface
		subsurface_profile
		${SUBSURFACE_MAPWIDGET}
		subsurface_backend_shared
		subsurface_models_desktop
		subsurface_commands
		subsurface_corelib
		subsurface_stats
		${SUBSURFACE_LINK_LIBRARIES}
	)
	add_dependencies(subsurface_desktop_preferences subsurface_generated_ui)
	add_dependencies(subsurface_interface subsurface_generated_ui)
	add_dependencies(subsurface_profile subsurface_generated_ui)
	add_dependencies(subsurface_models_desktop subsurface_generated_ui)
	add_dependencies(subsurface_generated_ui version)
elseif (SUBSURFACE_TARGET_EXECUTABLE MATCHES "DownloaderExecutable")
	set(DOWNLOADER_APP
		subsurface-downloader-main.cpp
		cli-downloader.cpp
	)
	source_group("Downloader App" FILES ${DOWNLOADER_APP})
	add_executable(${SUBSURFACE_TARGET} MACOSX_BUNDLE WIN32 ${SUBSURFACE_PKG} ${DOWNLOADER_APP} ${SUBSURFACE_RESOURCES})
	target_link_libraries(
		${SUBSURFACE_TARGET}
		subsurface_backend_shared
		subsurface_models_downloader
		subsurface_commands
		subsurface_corelib
		${SUBSURFACE_LINK_LIBRARIES}
	)
elseif (SUBSURFACE_TARGET_EXECUTABLE MATCHES "CLI")
	# CLI executable is created in cli/CMakeLists.txt
	LIST(APPEND SUBSURFACE_LINK_LIBRARIES ${LIBDIVECOMPUTER_LIBRARIES} ${LIBGIT2_LIBRARIES} ${LIBUSB_LIBRARIES} ${LIBMTP_LIBRARIES})
endif()

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Android")
	add_dependencies(subsurface_corelib version)
endif()

# add platform specific actions
if(CMAKE_SYSTEM_NAME STREQUAL "Windows")
	file(WRITE ${CMAKE_BINARY_DIR}/qt.conf "[Paths]
Prefix=.
")
endif()

# build an automated html exporter (not applicable for mobile cross-builds)
if(NOT ANDROID AND NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
	add_executable(export-html EXCLUDE_FROM_ALL export-html.cpp ${SUBSURFACE_RESOURCES})
	target_link_libraries(export-html subsurface_corelib ${SUBSURFACE_LINK_LIBRARIES})
endif()

# install Subsurface
# first some variables with files that need installing
set(DOCFILES
	README.md
	ReleaseNotes/ReleaseNotes.txt
	SupportedDivecomputers.txt
	${CMAKE_BINARY_DIR}/Documentation/user-manual.html
	${CMAKE_BINARY_DIR}/Documentation/user-manual_es.html
        ${CMAKE_BINARY_DIR}/Documentation/user-manual_fr.html
        ${CMAKE_BINARY_DIR}/Documentation/user-manual_de.html
)

# add all the translations that we may need
FILE(STRINGS "subsurface_enabled_translations" QTTRANSLATIONS_BASE)

if(NOT DEFINED QT_TRANSLATION_DIR OR QT_TRANSLATION_DIR STREQUAL "")
	if(USINGQT6)
		set(QT_TRANSLATION_DIR ${QtCore_DIR}/../../../translations)
	else()
		set(QT_TRANSLATION_DIR ${Qt5Core_DIR}/../../../translations)
	endif()
endif()
set(QTTRANSLATIONS "")
foreach(QTTRANSLATION ${QTTRANSLATIONS_BASE})
	if (QTTRANSLATION AND EXISTS ${QT_TRANSLATION_DIR}/${QTTRANSLATION})
		set(QTTRANSLATIONS ${QTTRANSLATIONS} ${QT_TRANSLATION_DIR}/${QTTRANSLATION})
	endif()
endforeach()

# now for each platform the install instructions
if(ANDROID)
	# Qt6 handles Android deployment via androiddeployqt, configured through target properties
	# libomp.so is needed at runtime by Kirigami (linked against OpenMP);
	# find it in the NDK toolchain and bundle it into the APK
	if(CMAKE_ANDROID_NDK)
		set(_ndk "${CMAKE_ANDROID_NDK}")
	else()
		set(_ndk "${ANDROID_NDK_ROOT}")
	endif()
	# Map ANDROID_ABI to the NDK library directory prefix
	if(ANDROID_ABI STREQUAL "arm64-v8a")
		set(_ndk_arch "aarch64")
	elseif(ANDROID_ABI STREQUAL "armeabi-v7a")
		set(_ndk_arch "arm")
	elseif(ANDROID_ABI STREQUAL "x86_64")
		set(_ndk_arch "x86_64")
	elseif(ANDROID_ABI STREQUAL "x86")
		set(_ndk_arch "i386")
	else()
		message(WARNING "Unknown ANDROID_ABI '${ANDROID_ABI}', cannot locate libomp")
	endif()
	file(GLOB_RECURSE _libomp_candidates "${_ndk}/toolchains/llvm/prebuilt/*/lib/*/libomp.so")
	set(ANDROID_LIBOMP "")
	foreach(_lib ${_libomp_candidates})
		if(_lib MATCHES "${_ndk_arch}")
			set(ANDROID_LIBOMP "${_lib}")
			break()
		endif()
	endforeach()
	set(_extra_libs "${ANDROID_LIBOMP}")
	# Qt's QSslSocket needs OpenSSL 3.x shared libraries at runtime;
	# they must be bundled into the APK via QT_ANDROID_EXTRA_LIBS.
	# CMAKE_FIND_ROOT_PATH is a list; iterate so the glob works per-prefix.
	foreach(_root ${CMAKE_FIND_ROOT_PATH})
		file(GLOB _ssl_libs "${_root}/lib/libssl_*.so" "${_root}/lib/libcrypto_*.so")
		list(APPEND _extra_libs ${_ssl_libs})
	endforeach()
	set_target_properties(${SUBSURFACE_TARGET} PROPERTIES
		QT_ANDROID_PACKAGE_SOURCE_DIR "${CMAKE_SOURCE_DIR}/android-mobile"
	)
	if(ANDROID_BUILDNR)
		# the Google Play Store requires monotonous versionCode for any upload
		# you cannot reuse that number
		# so we pass in our buildnr (which increases on every push to master)
		# but also allow for a -DVERSION_CODE_OFFSET=n (with 0 <= n <= 9) so we can do a handful more test .aab's if necessary
		if(NOT DEFINED VERSION_CODE_OFFSET)
			set(VERSION_CODE_OFFSET 0)
		endif()
		if(VERSION_CODE_OFFSET GREATER 9)
			message(FATAL_ERROR "VERSION_CODE_OFFSET must be 0-9, got ${VERSION_CODE_OFFSET}")
		endif()
		math(EXPR _version_code "${ANDROID_BUILDNR} * 10 + ${VERSION_CODE_OFFSET}")
		set_target_properties(${SUBSURFACE_TARGET} PROPERTIES
			QT_ANDROID_VERSION_CODE "${_version_code}"
		)
	endif()
	if(ANDROID_VERSION_NAME)
		set_target_properties(${SUBSURFACE_TARGET} PROPERTIES
			QT_ANDROID_VERSION_NAME "${ANDROID_VERSION_NAME}"
		)
	endif()
	if(_extra_libs)
		set_target_properties(${SUBSURFACE_TARGET} PROPERTIES
			QT_ANDROID_EXTRA_LIBS "${_extra_libs}"
		)
	endif()
elseif(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
	set(APP_BUNDLE_DIR "${SUBSURFACE_TARGET}.app")
	# macdeployqt simplifies a lot of this process, but still doesn't get everything right
	# - it misses a couple of resources and frameworks
	# - it seems to always deploy the SQL plugins (even though they aren't needed)
	if (SUBSURFACE_TARGET_EXECUTABLE MATCHES "MobileExecutable")
		set(MACDEPLOY_ARGS "-qmldir=${CMAKE_SOURCE_DIR}/mobile-widgets/qml -appstore-compliant -verbose=0 -executable=${APP_BUNDLE_DIR}/Contents/MacOS/${SUBSURFACE_TARGET} -always-overwrite -libpath=${CMAKE_INSTALL_PREFIX}/lib")
	else()
		set(MACDEPLOY_ARGS "-qmldir=${APP_BUNDLE_DIR}/Contents/Resources/qml -appstore-compliant -verbose=0 -executable=${APP_BUNDLE_DIR}/Contents/MacOS/${SUBSURFACE_TARGET} -always-overwrite -libpath=${CMAKE_INSTALL_PREFIX}/lib")
	endif()
	set(RESOURCEDIR ${CMAKE_BINARY_DIR}/${APP_BUNDLE_DIR}/Contents/Resources)
	set(PLUGINDIR ${CMAKE_BINARY_DIR}/${APP_BUNDLE_DIR}/Contents/PlugIns)
	if(BUILD_DOCS OR INSTALL_DOCS)
		install(DIRECTORY Documentation/images DESTINATION ${RESOURCEDIR}/share/Documentation)
		install(FILES ${DOCFILES} DESTINATION ${RESOURCEDIR}/share/Documentation)
	endif()
	install(DIRECTORY theme DESTINATION ${RESOURCEDIR})
	install(DIRECTORY printing_templates DESTINATION ${RESOURCEDIR})
	install(FILES ${TRANSLATIONS} DESTINATION ${RESOURCEDIR}/translations)
	install(FILES ${QTTRANSLATIONS} DESTINATION ${RESOURCEDIR}/translations)
	install(FILES ${CMAKE_SOURCE_DIR}/gpl-2.0.txt DESTINATION ${RESOURCEDIR})
	install(CODE "execute_process(COMMAND mkdir -p ${RESOURCEDIR}/qml)")
	if(USINGQT6)
		set(QT_INSTALL_PREFIX ${QT6_INSTALL_PREFIX})
	else()
		set(QT_INSTALL_PREFIX ${_qt5Core_install_prefix})
	endif()
	if(MAPSUPPORT)
		install(CODE "execute_process(COMMAND mkdir -p ${PLUGINDIR}/geoservices)")
		# this is really weird. We first try a plugin that ended up in the Qt install prefix
		# then we try one that's in that odd broken install location that the qmake file results in (that includes the QT_INSTALL_PREFIX after our INSTALL_ROOT
		# and finally, for fat binaries, we copy the one that's in the 'logical' spot under the INSTALL_ROOT
		# this should cover all cases and always get us the correct library
		install(CODE "execute_process(COMMAND cp ${QT_INSTALL_PREFIX}/plugins/geoservices/libqtgeoservices_googlemaps.dylib ${PLUGINDIR}/geoservices ERROR_QUIET)")
		install(CODE "execute_process(COMMAND cp ${CMAKE_INSTALL_PREFIX}/${QT_INSTALL_PREFIX}/plugins/geoservices/libqtgeoservices_googlemaps.dylib ${PLUGINDIR}/geoservices ERROR_QUIET)")
		install(CODE "execute_process(COMMAND cp ${CMAKE_INSTALL_PREFIX}/plugins/geoservices/libqtgeoservices_googlemaps.dylib ${PLUGINDIR}/geoservices ERROR_QUIET)")
	endif()
	# this will fail is macdeployqt isn't in the PATH - that seemed to happen in the past, but not recently
	# also, on M1 macOS systems macdeployqt throws a ton of (apparently harmless) errors. Warn the unsuspecting developer
	install(CODE "execute_process(COMMAND macdeployqt ${APP_BUNDLE_DIR} -no-strip ${MACDEPLOY_ARGS})")
	# the next hack is here to delete the sqlite plugin that get's installed even though it isn't needed
	install(CODE "execute_process(COMMAND rm -rf ${CMAKE_BINARY_DIR}/${APP_BUNDLE_DIR}/Contents/PlugIns/sqldrivers)")
	# and another hack to get the QML Components in the right place
	if(MAPSUPPORT)
		if (USINGQT6)
			install(CODE "execute_process(COMMAND rm -rf ${CMAKE_BINARY_DIR}/${APP_BUNDLE_DIR}/Contents/Resources/qml/{QtQuick,QtLocation,QtPositioning})")
			install(CODE "execute_process(COMMAND cp -a ${QT_INSTALL_PREFIX}/qml/QtQuick ${CMAKE_BINARY_DIR}/${APP_BUNDLE_DIR}/Contents/Resources/qml)")
		else()
			install(CODE "execute_process(COMMAND rm -rf ${CMAKE_BINARY_DIR}/${APP_BUNDLE_DIR}/Contents/Resources/qml/{QtQuick.2,QtLocation,QtPositioning})")
			install(CODE "execute_process(COMMAND cp -a ${QT_INSTALL_PREFIX}/qml/QtQuick.2 ${CMAKE_BINARY_DIR}/${APP_BUNDLE_DIR}/Contents/Resources/qml)")
		endif()
		install(CODE "execute_process(COMMAND cp -a ${QT_INSTALL_PREFIX}/qml/QtLocation ${CMAKE_BINARY_DIR}/${APP_BUNDLE_DIR}/Contents/Resources/qml)")
	endif()
	install(CODE "execute_process(COMMAND cp -a ${QT_INSTALL_PREFIX}/qml/QtPositioning ${CMAKE_BINARY_DIR}/${APP_BUNDLE_DIR}/Contents/Resources/qml)")
	if(NOT QT_VERSION VERSION_LESS 5.11.0)
		# and with Qt 5.11 we need another library that isn't copied by macdeployqt
		install(CODE "execute_process(COMMAND rm -rf ${CMAKE_BINARY_DIR}/${APP_BUNDLE_DIR}/Contents/Frameworks/QtPositioningQuick.framework)")
		install(CODE "execute_process(COMMAND cp -a ${QT_INSTALL_PREFIX}/lib/QtPositioningQuick.framework ${CMAKE_BINARY_DIR}/${APP_BUNDLE_DIR}/Contents/Frameworks)")
	endif()
	if(NOT QT_VERSION VERSION_LESS 5.14.0)
		# and with Qt 5.14 we need another library that isn't always copied by macdeployqt
		install(CODE "execute_process(COMMAND rm -rf ${CMAKE_BINARY_DIR}/${APP_BUNDLE_DIR}/Contents/Frameworks/QtQmlWorkerScript.framework)")
		install(CODE "execute_process(COMMAND cp -a ${QT_INSTALL_PREFIX}/lib/QtQmlWorkerScript.framework ${CMAKE_BINARY_DIR}/${APP_BUNDLE_DIR}/Contents/Frameworks)")
	endif()
	install(CODE "execute_process(COMMAND codesign --force --deep --sign - ${APP_BUNDLE_DIR})")
elseif(CMAKE_SYSTEM_NAME STREQUAL "iOS")
	# iOS deployment is handled by Xcode signing and archiving
elseif(CMAKE_SYSTEM_NAME STREQUAL "Windows")
	if (CMAKE_BUILD_TYPE STREQUAL "RelWithDebInfo")
		if(NOT DEFINED OBJCOPY)
			set(OBJCOPY x86_64-w64-mingw32.shared-objcopy)
		endif()
		find_program(OBJCOPY_FOUND ${OBJCOPY})
		if (OBJCOPY_FOUND)
			message(STATUS "Build type is 'RelWithDebInfo'. Creating debug symbols in a separate file.")
			add_custom_command(TARGET ${SUBSURFACE_TARGET} POST_BUILD
				COMMAND ${OBJCOPY} --only-keep-debug ${SUBSURFACE_TARGET}.exe ${SUBSURFACE_TARGET}.exe.debug
				COMMAND ${OBJCOPY} --strip-debug --strip-unneeded ${SUBSURFACE_TARGET}.exe
				COMMAND ${OBJCOPY} --add-gnu-debuglink=${SUBSURFACE_TARGET}.exe.debug ${SUBSURFACE_TARGET}.exe
			)
		endif()
	endif()

	# Windows bundling rules
	# We don't have a helpful tool like macdeployqt for Windows, so we hardcode
	# which libs we need.
	# "make install", copies everything into a staging area
	# "make installer", uses makensis to create an installer executable
	set(WINDOWSSTAGING ${CMAKE_BINARY_DIR}/staging)

	# Set QT_INSTALL_PREFIX from Qt6_DIR or Qt5 variables
	if(USINGQT6)
		if(Qt6_DIR)
			# Qt6_DIR is like /path/to/Qt/lib/cmake/Qt6, go up 3 levels
			get_filename_component(QT_INSTALL_PREFIX "${Qt6_DIR}" DIRECTORY)
			get_filename_component(QT_INSTALL_PREFIX "${QT_INSTALL_PREFIX}" DIRECTORY)
			get_filename_component(QT_INSTALL_PREFIX "${QT_INSTALL_PREFIX}" DIRECTORY)
		elseif(Qt6Core_DIR)
			# Qt6Core_DIR is like /path/to/Qt/lib/cmake/Qt6Core, go up 3 levels
			get_filename_component(QT_INSTALL_PREFIX "${Qt6Core_DIR}" DIRECTORY)
			get_filename_component(QT_INSTALL_PREFIX "${QT_INSTALL_PREFIX}" DIRECTORY)
			get_filename_component(QT_INSTALL_PREFIX "${QT_INSTALL_PREFIX}" DIRECTORY)
		endif()
	else()
		set(QT_INSTALL_PREFIX "${_qt5Core_install_prefix}")
	endif()
	if(NOT QT_INSTALL_PREFIX OR QT_INSTALL_PREFIX STREQUAL "")
		message(FATAL_ERROR "Could not determine Qt install prefix. Qt6_DIR=${Qt6_DIR} Qt6Core_DIR=${Qt6Core_DIR}")
	endif()
	message(STATUS "Qt install prefix for Windows bundling: ${QT_INSTALL_PREFIX}")

	if(BUILD_DOCS OR INSTALL_DOCS)
		install(DIRECTORY Documentation/images DESTINATION ${WINDOWSSTAGING}/Documentation)
		install(FILES ${DOCFILES} DESTINATION ${WINDOWSSTAGING}/Documentation)
	endif()
	install(DIRECTORY theme DESTINATION ${WINDOWSSTAGING})
	install(DIRECTORY printing_templates DESTINATION ${WINDOWSSTAGING})
	install(FILES ${TRANSLATIONS} DESTINATION ${WINDOWSSTAGING}/translations)
	install(FILES ${QTTRANSLATIONS} DESTINATION ${WINDOWSSTAGING}/translations)
	install(FILES ${CMAKE_SOURCE_DIR}/gpl-2.0.txt ${CMAKE_SOURCE_DIR}/packaging/windows/subsurface.ico ${CMAKE_SOURCE_DIR}/packaging/windows/subsurface-installer.ico DESTINATION ${WINDOWSSTAGING})
	install(TARGETS ${SUBSURFACE_TARGET} DESTINATION ${WINDOWSSTAGING})
	install(FILES ${CMAKE_BINARY_DIR}/qt.conf DESTINATION ${WINDOWSSTAGING})

	if(NOT QT_VERSION VERSION_LESS 5.11.0)
		# QtPositioningQuick is required - it's referenced by QML plugins
		if(USINGQT6)
			set(_positioning_quick_dll "${QT_INSTALL_PREFIX}/bin/Qt6PositioningQuick.dll")
		else()
			set(_positioning_quick_dll "${QT_INSTALL_PREFIX}/bin/Qt5PositioningQuick.dll")
		endif()
		if(NOT EXISTS "${_positioning_quick_dll}")
			message(FATAL_ERROR "QtPositioningQuick DLL not found at ${_positioning_quick_dll}. "
				"QT_INSTALL_PREFIX=${QT_INSTALL_PREFIX}. Make sure Qt Positioning module is installed.")
		endif()
		install(FILES "${_positioning_quick_dll}" DESTINATION ${WINDOWSSTAGING})
	endif()

	if(NOT DEFINED MAKENSIS)
		set(MAKENSIS makensis)
	endif()

	# Copy DLLs at install time
	if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
		# For MSVC builds, use windeployqt to copy Qt dependencies
		# and copy vcpkg DLLs
		find_program(WINDEPLOYQT_EXECUTABLE windeployqt HINTS "${QT_INSTALL_PREFIX}/bin")
		if(NOT WINDEPLOYQT_EXECUTABLE)
			message(FATAL_ERROR "windeployqt was not found. Expected it under ${QT_INSTALL_PREFIX}/bin; install Qt's deployment tools.")
		endif()
		message(STATUS "Found windeployqt: ${WINDEPLOYQT_EXECUTABLE}")
		install(CODE "
			message(STATUS \"Running windeployqt on ${WINDOWSSTAGING}/${SUBSURFACE_TARGET}.exe\")
			execute_process(
				COMMAND \"${WINDEPLOYQT_EXECUTABLE}\"
					--verbose 1
					--no-opengl-sw
					--no-system-d3d-compiler
					--qmldir \"${CMAKE_SOURCE_DIR}/mobile-widgets/qml\"
					--qmldir \"${CMAKE_SOURCE_DIR}/map-widget\"
					--qmldir \"${CMAKE_SOURCE_DIR}/stats\"
					\"${WINDOWSSTAGING}/${SUBSURFACE_TARGET}.exe\"
				WORKING_DIRECTORY \"${WINDOWSSTAGING}\"
				RESULT_VARIABLE _windeployqt_result
				OUTPUT_VARIABLE _windeployqt_output
				ERROR_VARIABLE _windeployqt_error
			)
			if(NOT _windeployqt_result EQUAL 0)
				message(FATAL_ERROR
					\"windeployqt failed with code \${_windeployqt_result}.\\n\"
					\"Output:\\n\${_windeployqt_output}\\n\"
					\"Error output:\\n\${_windeployqt_error}\")
			endif()
			message(STATUS \"windeployqt output:\\n\${_windeployqt_output}\")
			if(_windeployqt_error)
				message(STATUS \"windeployqt error output:\\n\${_windeployqt_error}\")
			endif()
		")

		# Manually copy Qt6 core DLLs.
		# windeployqt requires Qt6ShaderTools.dll (a transitive dependency of Qt6Quick
		# via Qt6Gui) to walk the full dependency tree, even when that DLL is not actually
		# needed at runtime. If the qtshadertools module is not installed, windeployqt aborts
		# before copying a single DLL, leaving the staging directory without any Qt libraries.
		# To avoid this, we copy the Qt6 DLLs that Subsurface actually uses explicitly.
		# This list intentionally excludes Qt6WebEngine*.dll (100+ MB each) and debug DLLs.
		if(USINGQT6)
			if(MAPSUPPORT)
				set(_required_map_qt6_dlls Qt6Location Qt6Positioning Qt6PositioningQuick)
			else()
				set(_required_map_qt6_dlls "")
			endif()
			install(CODE "
				message(STATUS \"Copying Qt6 core DLLs from ${QT_INSTALL_PREFIX}/bin...\")
				# Core Qt6 libraries required by Subsurface (release builds only)
				set(_qt6_required_dlls
					# Qt base
					Qt6Core Qt6Gui Qt6Widgets Qt6Network Qt6Xml Qt6Sql Qt6Svg
					Qt6Concurrent Qt6OpenGL Qt6OpenGLWidgets Qt6DBus
					# QML / Quick
					Qt6Qml Qt6QmlCore Qt6QmlMeta Qt6QmlModels
					Qt6QmlNetwork Qt6QmlWorkerScript
					Qt6Quick Qt6QuickTemplates2 Qt6QuickControls2 Qt6QuickWidgets
					Qt6QuickControls2Basic Qt6QuickControls2Impl
					# Subsurface-specific modules that are not map-only
					Qt6Bluetooth Qt6WebChannel Qt6Core5Compat
					Qt6PrintSupport
				)
				foreach(_dll_base \${_qt6_required_dlls})
					set(_dll_path \"${QT_INSTALL_PREFIX}/bin/\${_dll_base}.dll\")
					if(EXISTS \"\${_dll_path}\")
						file(COPY \"\${_dll_path}\" DESTINATION \"${WINDOWSSTAGING}\")
					else()
						message(STATUS \"  Note: \${_dll_base}.dll not found at ${QT_INSTALL_PREFIX}/bin (optional or not installed)\")
					endif()
				endforeach()
				# AI-generated (Claude)
				# Map QML plugins link these libraries, so a map-enabled installer
				# cannot function without all of them.
				foreach(_dll_base ${_required_map_qt6_dlls})
					set(_dll_path \"${QT_INSTALL_PREFIX}/bin/\${_dll_base}.dll\")
					if(NOT EXISTS \"\${_dll_path}\")
						message(FATAL_ERROR \"Required map DLL is missing: \${_dll_path}\")
					endif()
					file(COPY \"\${_dll_path}\" DESTINATION \"${WINDOWSSTAGING}\")
				endforeach()
			")
			if(MAPSUPPORT)
				# AI-generated (Claude)
				# Copy these complete trees independently of windeployqt: it can omit
				# QML metadata and plugin DLLs that runtime module loading requires.
				install(CODE "
					foreach(_qml_module QtLocation QtPositioning)
						set(_qml_module_source \"${QT_INSTALL_PREFIX}/qml/\${_qml_module}\")
						if(NOT IS_DIRECTORY \"\${_qml_module_source}\")
							message(FATAL_ERROR \"Required map QML module directory is missing: \${_qml_module_source}\")
						endif()
						file(MAKE_DIRECTORY \"${WINDOWSSTAGING}/qml\")
						file(COPY \"\${_qml_module_source}\" DESTINATION \"${WINDOWSSTAGING}/qml\")
					endforeach()
				")
			endif()
		endif()

		# Manually copy Qt plugins since windeployqt doesn't always work reliably
		if(NOT QT_INSTALL_PREFIX OR QT_INSTALL_PREFIX STREQUAL "")
			message(FATAL_ERROR "QT_INSTALL_PREFIX is not set - cannot copy Qt plugins. Check Qt6_DIR is set correctly.")
		endif()
		message(STATUS "Will copy Qt plugins from ${QT_INSTALL_PREFIX}/plugins")
		install(CODE "
			message(STATUS \"Copying Qt plugins from ${QT_INSTALL_PREFIX}/plugins...\")
			# Create plugin directories
			file(MAKE_DIRECTORY \"${WINDOWSSTAGING}/plugins/platforms\")
			file(MAKE_DIRECTORY \"${WINDOWSSTAGING}/plugins/styles\")
			file(MAKE_DIRECTORY \"${WINDOWSSTAGING}/plugins/imageformats\")
			file(MAKE_DIRECTORY \"${WINDOWSSTAGING}/plugins/iconengines\")
			file(MAKE_DIRECTORY \"${WINDOWSSTAGING}/plugins/tls\")
			file(MAKE_DIRECTORY \"${WINDOWSSTAGING}/plugins/networkinformation\")
			file(MAKE_DIRECTORY \"${WINDOWSSTAGING}/plugins/geoservices\")
			file(MAKE_DIRECTORY \"${WINDOWSSTAGING}/plugins/position\")
			file(MAKE_DIRECTORY \"${WINDOWSSTAGING}/plugins/generic\")

			# Copy platform plugins (critical - qwindows.dll is required)
			file(GLOB _platform_plugins \"${QT_INSTALL_PREFIX}/plugins/platforms/qwindows.dll\")
			foreach(_plugin \${_platform_plugins})
				file(COPY \"\${_plugin}\" DESTINATION \"${WINDOWSSTAGING}/plugins/platforms\")
			endforeach()

			# Copy style plugins
			file(GLOB _style_plugins \"${QT_INSTALL_PREFIX}/plugins/styles/*.dll\")
			foreach(_plugin \${_style_plugins})
				get_filename_component(_name \"\${_plugin}\" NAME)
				if(NOT _name MATCHES \"d\\\\.dll$\")
					file(COPY \"\${_plugin}\" DESTINATION \"${WINDOWSSTAGING}/plugins/styles\")
				endif()
			endforeach()

			# Copy imageformat plugins (skip debug versions ending in 'd.dll')
			file(GLOB _imgformat_plugins \"${QT_INSTALL_PREFIX}/plugins/imageformats/*.dll\")
			foreach(_plugin \${_imgformat_plugins})
				get_filename_component(_name \"\${_plugin}\" NAME)
				if(NOT _name MATCHES \"d\\\\.dll$\")
					file(COPY \"\${_plugin}\" DESTINATION \"${WINDOWSSTAGING}/plugins/imageformats\")
				endif()
			endforeach()

			# Copy iconengines plugins
			file(GLOB _iconengine_plugins \"${QT_INSTALL_PREFIX}/plugins/iconengines/*.dll\")
			foreach(_plugin \${_iconengine_plugins})
				get_filename_component(_name \"\${_plugin}\" NAME)
				if(NOT _name MATCHES \"d\\\\.dll$\")
					file(COPY \"\${_plugin}\" DESTINATION \"${WINDOWSSTAGING}/plugins/iconengines\")
				endif()
			endforeach()

			# AI-generated (Claude)
			# Copy TLS plugins (for HTTPS support). Schannel is the intended backend;
			# OpenSSL is excluded on purpose. Every Qt 6 TLS backend name ends in
			# 'backend.dll', so a plain 'd.dll' suffix test would also drop the release
			# plugins. A file is a debug build only when '<base>d.dll' has a matching
			# '<base>.dll' next to it (e.g. qschannelbackendd.dll / qschannelbackend.dll).
			if(NOT EXISTS \"${QT_INSTALL_PREFIX}/plugins/tls/qschannelbackend.dll\")
				message(FATAL_ERROR \"Qt TLS backend plugin is missing: ${QT_INSTALL_PREFIX}/plugins/tls/qschannelbackend.dll. HTTPS (map tiles, cloud storage) would not work without it.\")
			endif()
			file(GLOB _tls_plugins \"${QT_INSTALL_PREFIX}/plugins/tls/*.dll\")
			foreach(_plugin \${_tls_plugins})
				get_filename_component(_name \"\${_plugin}\" NAME)
				get_filename_component(_dir \"\${_plugin}\" DIRECTORY)
				set(_tls_is_debug FALSE)
				# CMAKE_MATCH_1 is only set once the match has been evaluated, so
				# this cannot be folded into a single if() with AND.
				if(_name MATCHES \"^(.+)d\\\\.dll$\")
					if(EXISTS \"\${_dir}/\${CMAKE_MATCH_1}.dll\")
						set(_tls_is_debug TRUE)
					endif()
				endif()
				if(NOT _tls_is_debug AND NOT _name MATCHES \"openssl\")
					file(COPY \"\${_plugin}\" DESTINATION \"${WINDOWSSTAGING}/plugins/tls\")
				endif()
			endforeach()

			# Copy networkinformation plugins
			file(GLOB _netinfo_plugins \"${QT_INSTALL_PREFIX}/plugins/networkinformation/*.dll\")
			foreach(_plugin \${_netinfo_plugins})
				get_filename_component(_name \"\${_plugin}\" NAME)
				if(NOT _name MATCHES \"d\\\\.dll$\")
					file(COPY \"\${_plugin}\" DESTINATION \"${WINDOWSSTAGING}/plugins/networkinformation\")
				endif()
			endforeach()

			# Copy geoservices plugins
			file(GLOB _geoservices_plugins \"${QT_INSTALL_PREFIX}/plugins/geoservices/*.dll\")
			foreach(_plugin \${_geoservices_plugins})
				get_filename_component(_name \"\${_plugin}\" NAME)
				if(NOT _name MATCHES \"d\\\\.dll$\")
					file(COPY \"\${_plugin}\" DESTINATION \"${WINDOWSSTAGING}/plugins/geoservices\")
				endif()
			endforeach()

			# Copy position plugins
			file(GLOB _position_plugins \"${QT_INSTALL_PREFIX}/plugins/position/*.dll\")
			foreach(_plugin \${_position_plugins})
				get_filename_component(_name \"\${_plugin}\" NAME)
				if(NOT _name MATCHES \"d\\\\.dll$\")
					file(COPY \"\${_plugin}\" DESTINATION \"${WINDOWSSTAGING}/plugins/position\")
				endif()
			endforeach()

			# Copy generic plugins
			file(GLOB _generic_plugins \"${QT_INSTALL_PREFIX}/plugins/generic/*.dll\")
			foreach(_plugin \${_generic_plugins})
				get_filename_component(_name \"\${_plugin}\" NAME)
				if(NOT _name MATCHES \"d\\\\.dll$\")
					file(COPY \"\${_plugin}\" DESTINATION \"${WINDOWSSTAGING}/plugins/generic\")
				endif()
			endforeach()
		")

		# Copy vcpkg DLLs from the bin directory
		install(CODE "
			message(STATUS \"Copying vcpkg DLLs from ${_VCPKG_PREFIX}/bin...\")
			file(GLOB _vcpkg_dlls \"${_VCPKG_PREFIX}/bin/*.dll\")
			foreach(_dll \${_vcpkg_dlls})
				file(COPY \"\${_dll}\" DESTINATION \"${WINDOWSSTAGING}\")
			endforeach()
		")

		# Copy libdivecomputer DLL - derive bin dir from library path
		if(LIBDIVECOMPUTER_LIBRARIES)
			get_filename_component(_LIBDC_LIB_DIR "${LIBDIVECOMPUTER_LIBRARIES}" DIRECTORY)
			get_filename_component(_LIBDC_PREFIX "${_LIBDC_LIB_DIR}" DIRECTORY)
			install(CODE "
				message(STATUS \"Copying libdivecomputer DLLs from ${_LIBDC_PREFIX}/bin...\")
				file(GLOB _libdc_dlls \"${_LIBDC_PREFIX}/bin/*.dll\")
				foreach(_dll \${_libdc_dlls})
					file(COPY \"\${_dll}\" DESTINATION \"${WINDOWSSTAGING}\")
				endforeach()
			")
		endif()

		# Qt6PrintSupport is a dependency of qlitehtml but windeployqt doesn't detect it
		# because it's not directly linked by subsurface.exe
		if(QLITEHTML_FOUND)
			install(CODE "
				if(EXISTS \"${QT_INSTALL_PREFIX}/bin/Qt6PrintSupport.dll\")
					message(STATUS \"Copying Qt6PrintSupport.dll...\")
					file(COPY \"${QT_INSTALL_PREFIX}/bin/Qt6PrintSupport.dll\" DESTINATION \"${WINDOWSSTAGING}\")
				endif()
			")
		endif()

		# Copy MSVC runtime DLLs
		set(CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS_SKIP TRUE)
		include(InstallRequiredSystemLibraries)
		if(CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS)
			install(FILES ${CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS} DESTINATION ${WINDOWSSTAGING})
		endif()

		# Verify that all essential Qt DLLs made it into the staging directory.
		# If any are missing it means both windeployqt and the manual copy failed,
		# which would produce a silently-broken installer.  Fail loudly here so CI
		# produces a red build instead of a green build with a broken artifact.
		if(USINGQT6)
			# Map Qt DLLs are required only when map support is enabled.
			# Resolve this at configure time so the install script has the right list.
			if(MAPSUPPORT)
				set(_essential_map_dlls "Qt6Location.dll Qt6Positioning.dll Qt6PositioningQuick.dll")
			else()
				set(_essential_map_dlls "")
			endif()
			install(CODE "
				message(STATUS \"Verifying essential Qt6 DLLs in staging directory...\")
				# _essential_map_dlls is expanded at configure time (empty when MAPSUPPORT is OFF)
				set(_essential_qt6_dlls
					Qt6Core.dll Qt6Gui.dll Qt6Widgets.dll Qt6Network.dll
					Qt6Qml.dll Qt6Quick.dll
					${_essential_map_dlls}
				)
				set(_missing \"\")
				foreach(_dll \${_essential_qt6_dlls})
					if(_dll AND NOT EXISTS \"${WINDOWSSTAGING}/\${_dll}\")
						list(APPEND _missing \"\${_dll}\")
					endif()
				endforeach()
				if(_missing)
					string(JOIN \"\\n  \" _missing_str \${_missing})
					message(FATAL_ERROR
						\"Essential Qt6 DLLs are missing from the staging directory:\\n\"
						\"  \${_missing_str}\\n\"
						\"Both windeployqt and the manual copy step failed to provide them.\\n\"
						\"Check that the Qt installation at '${QT_INSTALL_PREFIX}' is correct\\n\"
						\"and that all required Qt modules are installed.\")
				else()
					message(STATUS \"All essential Qt6 DLLs verified in staging directory.\")
				endif()
			")
		endif()
	else()
		# For MinGW/MXE builds, use the existing dlllist.cmake script
		install(CODE "execute_process(COMMAND ${CMAKE_COMMAND} -DCMAKE_C_COMPILER=${CMAKE_C_COMPILER} -DSUBSURFACE_TARGET=${SUBSURFACE_TARGET} -DSUBSURFACE_SOURCE=${SUBSURFACE_SOURCE} -DSTAGING=${WINDOWSSTAGING} -P ${CMAKE_SOURCE_DIR}/cmake/Modules/dlllist.cmake)")
	endif()

	# create the subsurface-x.y.z.exe installer - this needs to depend
	# on the install target but cmake doesn't allow that, so we depend
	# on the fake target instead
	add_custom_target(
		fake_install
		COMMAND "${CMAKE_COMMAND}" --build . --target install
		DEPENDS ${SUBSURFACE_TARGET}
	)

	if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC" AND USINGQT6)
		# AI-generated (Claude)
		# Keep NSIS behind an explicit, reusable validation target. This also
		# prevents direct local `ninja installer` invocations from packaging an
		# incomplete payload (no TLS backend, or an incomplete map runtime
		# when map support is enabled).
		if(MAPSUPPORT)
			set(_validate_mapsupport ON)
		else()
			set(_validate_mapsupport OFF)
		endif()
		add_custom_target(
			validate_windows_msvc_stage
			COMMAND "${CMAKE_COMMAND}" -DSTAGING=${WINDOWSSTAGING}
				-DMAPSUPPORT=${_validate_mapsupport}
				-P "${CMAKE_SOURCE_DIR}/cmake/Modules/ValidateWindowsMsvcStage.cmake"
			DEPENDS fake_install
		)
		set(_installer_dependencies validate_windows_msvc_stage)
	else()
		set(_installer_dependencies fake_install)
	endif()

	add_custom_target(
		installer
		COMMAND ${MAKENSIS} ${WINDOWSSTAGING}/subsurface.nsi
		DEPENDS ${_installer_dependencies}
	)
elseif (CMAKE_SYSTEM_NAME STREQUAL "Linux")
	# the syntax is odd, but this searches for libqtgeoservices_googlemaps.so
	# in the filesystem below our install-root
	# different Linux flavors put the plugin in different directories
	# Flatpak installs the plugin under /app and Qt finds it at runtime
	# through its normal plugin search path, so this symlink step is not needed.
	if (NOT FLATHUB_BUILD)
		# CMAKE_INSTALL_PREFIX always points to the correct location.
		file(GLOB_RECURSE GOOGLEMAPS
			${CMAKE_INSTALL_PREFIX}/libqtgeoservices_googlemaps.so)
		if (NOT GOOGLEMAPS)
			message(STATUS "Cannot find libqtgeoservices_googlemaps.so")
		else()
			add_custom_target(link_googlemaps_plugin ALL COMMAND
				rm -rf ${CMAKE_BINARY_DIR}/geoservices &&
				mkdir -p ${CMAKE_BINARY_DIR}/geoservices &&
				ln -sf ${GOOGLEMAPS} ${CMAKE_BINARY_DIR}/geoservices)
		endif()
	endif()
	install(FILES subsurface.debug DESTINATION bin)
	install(FILES subsurface.desktop DESTINATION share/applications)
	# a failing get-version must not end up as an empty release version in
	# the metainfo on GitHub Actions (see version.cmake)
	install(CODE "
		# AI-generated (Claude)
		# version.cmake writes this header for the binary during the build.
		# Reuse its version unless the caller has already supplied one.
		set(ADD_VERSION_COMMAND sh ${CMAKE_SOURCE_DIR}/scripts/add-version-to-metainfo.sh)
		if(NOT DEFINED ENV{CANONICALVERSION} AND EXISTS \"${CMAKE_BINARY_DIR}/ssrf-version.h\")
			file(STRINGS \"${CMAKE_BINARY_DIR}/ssrf-version.h\" SSRF_VERSION_LINE
				REGEX \"^#define CANONICAL_VERSION_STRING \")
			string(REGEX MATCH \"^#define CANONICAL_VERSION_STRING \\\"([^\\\"]*)\\\"$\"
				SSRF_VERSION_MATCH \"\${SSRF_VERSION_LINE}\")
			if(NOT \"\${CMAKE_MATCH_1}\" STREQUAL \"\")
				set(ADD_VERSION_COMMAND \${CMAKE_COMMAND} -E env
					\"CANONICALVERSION=\${CMAKE_MATCH_1}\" sh ${CMAKE_SOURCE_DIR}/scripts/add-version-to-metainfo.sh)
			endif()
		endif()
		execute_process(COMMAND \${ADD_VERSION_COMMAND}
			WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
			RESULT_VARIABLE ADD_VERSION_RESULT)
		if(NOT \"\${ADD_VERSION_RESULT}\" STREQUAL \"0\" AND \"\$ENV{GITHUB_ACTIONS}\" STREQUAL \"true\")
			message(FATAL_ERROR \"add-version-to-metainfo.sh failed (\${ADD_VERSION_RESULT}) in a GitHub Actions build, see the output above\")
		endif()
	")
	install(FILES metainfo/subsurface.metainfo.xml DESTINATION share/metainfo)
	install(FILES icons/subsurface-icon.svg DESTINATION share/icons/hicolor/scalable/apps)
	if (FLATHUB_BUILD)
		install(FILES icons/org.subsurface_divelog.Subsurface.svg DESTINATION share/icons/hicolor/scalable/apps)
	endif()
	if(BUILD_DOCS OR INSTALL_DOCS)
		install(DIRECTORY Documentation/images DESTINATION share/subsurface/Documentation)
		install(FILES ${DOCFILES} DESTINATION share/subsurface/Documentation)
	endif()
	install(DIRECTORY theme DESTINATION share/subsurface)
	install(DIRECTORY printing_templates DESTINATION share/subsurface)
	install(FILES ${TRANSLATIONS} DESTINATION share/subsurface/translations)
	install(TARGETS ${SUBSURFACE_TARGET} DESTINATION bin)
endif()

if (BUILD_TESTS)
	enable_testing()
	add_subdirectory(tests)
endif()

# useful for debugging CMake issues
# print_all_variables()
