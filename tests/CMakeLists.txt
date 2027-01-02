# QTest based tests
if(NOT USINGQT6)
	qt5_add_resources(SUBSURFACE_TEST_RESOURCES ../subsurface.qrc)
else()
	qt_add_resources(SUBSURFACE_TEST_RESOURCES ../subsurface.qrc)
endif()

# Access test data (dive folder) from SUBSURFACE_SOURCE by default.
# In cross compilation cases or when test will not be executed at build time
# a differnt value can be set via cmake -DSUBSURFACE_TEST_DATA.
if(NOT SUBSURFACE_TEST_DATA)
	if(CMAKE_SYSTEM_NAME STREQUAL "Windows")
		# For windows case we expect tests to be executed
		# with WORKING_DIRECTORY pointing to folder where test data can be found
		set(SUBSURFACE_TEST_DATA .)
	else()
		set(SUBSURFACE_TEST_DATA ${SUBSURFACE_SOURCE})
	endif()
endif()

add_library(RESOURCE_LIBRARY STATIC ${SUBSURFACE_TEST_RESOURCES} testbase.cpp)
target_link_libraries(RESOURCE_LIBRARY
	subsurface_corelib
	${QT_TEST_LIBRARIES}
	)

if(CMAKE_SYSTEM_NAME STREQUAL "Windows")

	# Prepare a staging_tests folder
	# Test can run accessing data and dependecies for build time testing
	# or can be deployed for target testing
	# It inludes:
	#  - test data
	#  - test binaries (see TEST macro)
	#  - test binaries dependencies (see TEST macro)
	set(WINDOWS_STAGING_TESTS ${CMAKE_BINARY_DIR}/staging_tests)
	install(DIRECTORY ${SUBSURFACE_SOURCE}/dives DESTINATION ${WINDOWS_STAGING_TESTS})

	# Check if we can run tests locally using wine
	# Add a fake test used to ensure data is deployed to WINDOWS_STAGING_TESTS before running
	find_program(WINE_PROGRAM wine)
	if(WINE_PROGRAM)
		add_test(
			NAME InstallTestsDataAndDependencies
			COMMAND "${CMAKE_COMMAND}" --build ${CMAKE_CURRENT_BINARY_DIR} --target install
			)
		set_tests_properties(InstallTestsDataAndDependencies PROPERTIES FIXTURES_SETUP WindowsTestStaging)
	endif()
endif()

# define libraries to use, due to the fact that some library names are different between mobile and desktop
# extra settings are needed
# even though the targets are test executable the overall target is the same
if (SUBSURFACE_TARGET_EXECUTABLE MATCHES "DesktopExecutable")
	set(TEST_SPECIFIC_LIBRARIES subsurface_models_desktop)
else()
	set(TEST_SPECIFIC_LIBRARIES subsurface_models_mobile )
endif()

# Helper function TEST used to created rules to build, link, install and run tests
function(TEST NAME FILE)
	if(DEFINED ARGV2)
		set(CFGARG "CONFIGURATIONS" ${ARGV2})
	endif()
	get_filename_component(HDR "${FILE}" NAME_WE)
	add_executable(${NAME} ${FILE} ${HDR}.h)
	target_link_libraries(
		${NAME}
		subsurface_backend_shared
		${TEST_SPECIFIC_LIBRARIES}
		subsurface_corelib
		RESOURCE_LIBRARY
		${QT_TEST_LIBRARIES}
		${SUBSURFACE_LINK_LIBRARIES}
		)

	if(CMAKE_SYSTEM_NAME STREQUAL "Windows")
		# Re-install dependencies in WINDOWS_STAGING_TESTS (and not in WINDOWSSTAGING)
		# to avoid packing testing related dlls in the installer
		install(CODE "execute_process(COMMAND ${CMAKE_COMMAND} -DCMAKE_C_COMPILER=${CMAKE_C_COMPILER} -DSUBSURFACE_TARGET=${NAME} -DSUBSURFACE_SOURCE=${SUBSURFACE_SOURCE} -DSTAGING=${WINDOWS_STAGING_TESTS} -P ${CMAKE_SOURCE_DIR}/cmake/Modules/dlllist.cmake WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})")

		# Run test using wine
		if(WINE_PROGRAM)
			add_test(
				NAME ${NAME} ${CFGARG}
				COMMAND "$<TARGET_FILE:${NAME}>"
				WORKING_DIRECTORY ${WINDOWS_STAGING_TESTS}
				)
			# Set WINEPATH (%PATH%) to WINDOWS_STAGING_TESTS allowing wine to find dlls
			# WINEDEBUG=-all is used to avoid anoying winde debug outputs
			set_tests_properties(${NAME} PROPERTIES ENVIRONMENT "WINEPATH=${WINDOWS_STAGING_TESTS};WINEDEBUG=-all")
			set_tests_properties(${NAME} PROPERTIES DEPENDS PrepareTests)
		endif()
	else()
		add_test(NAME ${NAME} ${CFGARG} COMMAND  $<TARGET_FILE:${NAME}>)
		if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
			set_tests_properties(${NAME} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
		endif()
	endif()
endfunction()

add_definitions(-g)
add_definitions(-DSUBSURFACE_TEST_DATA="${SUBSURFACE_TEST_DATA}")

# Build QML test runner
add_executable(TestQML testqml.cpp)
target_link_libraries(
	TestQML
	subsurface_corelib
	RESOURCE_LIBRARY
	${QT_TEST_LIBRARIES}
	${SUBSURFACE_LINK_LIBRARIES}
)

# SSRF test cases (TBD, convert to standard qTest setup)
TEST(TestUnitConversion testunitconversion.cpp)
TEST(TestOstc4Settings testostc4settings.cpp)
if (SUBSURFACE_TARGET_EXECUTABLE MATCHES "DesktopExecutable")
	if (BTSUPPORT)
		add_executable(TestBtDevicePowerDialog testbtdevicepowerdialog.cpp testbtdevicepowerdialog.h)
		target_link_libraries(TestBtDevicePowerDialog subsurface_generated_ui subsurface_interface
			subsurface_profile ${SUBSURFACE_MAPWIDGET} subsurface_backend_shared
			subsurface_models_desktop subsurface_commands subsurface_corelib subsurface_stats
			${QT_TEST_LIBRARIES} ${SUBSURFACE_LINK_LIBRARIES})
		if(CMAKE_SYSTEM_NAME STREQUAL "Windows")
			install(CODE "execute_process(COMMAND ${CMAKE_COMMAND} -DCMAKE_C_COMPILER=${CMAKE_C_COMPILER} -DSUBSURFACE_TARGET=TestBtDevicePowerDialog -DSUBSURFACE_SOURCE=${SUBSURFACE_SOURCE} -DSTAGING=${WINDOWS_STAGING_TESTS} -P ${CMAKE_SOURCE_DIR}/cmake/Modules/dlllist.cmake WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})")
			if(WINE_PROGRAM)
				add_test(NAME TestBtDevicePowerDialog COMMAND $<TARGET_FILE:TestBtDevicePowerDialog>
					WORKING_DIRECTORY ${WINDOWS_STAGING_TESTS})
				set_tests_properties(TestBtDevicePowerDialog PROPERTIES
					ENVIRONMENT "WINEPATH=${WINDOWS_STAGING_TESTS};WINEDEBUG=-all"
					DEPENDS InstallTestsDataAndDependencies)
			endif()
		else()
			add_test(NAME TestBtDevicePowerDialog COMMAND $<TARGET_FILE:TestBtDevicePowerDialog>)
			if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
				set_tests_properties(TestBtDevicePowerDialog PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
			endif()
		endif()
		set(TEST_BT_DEVICE_POWER_DIALOG TestBtDevicePowerDialog)
	endif()
	add_executable(TestOstc4Dialog testostc4dialog.cpp testostc4dialog.h)
	target_link_libraries(TestOstc4Dialog subsurface_generated_ui subsurface_interface
		subsurface_profile ${SUBSURFACE_MAPWIDGET} subsurface_backend_shared
		subsurface_models_desktop subsurface_commands subsurface_corelib subsurface_stats
		${QT_TEST_LIBRARIES} ${SUBSURFACE_LINK_LIBRARIES})
	add_test(NAME TestOstc4Dialog COMMAND $<TARGET_FILE:TestOstc4Dialog>)
	if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
		set_tests_properties(TestOstc4Dialog PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
	endif()
	set(TEST_OSTC4_DIALOG TestOstc4Dialog)

	add_executable(TestPreferencesDialog testpreferencesdialog.cpp)
	target_link_libraries(TestPreferencesDialog subsurface_desktop_preferences subsurface_models_desktop
		subsurface_interface subsurface_generated_ui subsurface_profile ${SUBSURFACE_MAPWIDGET}
		subsurface_backend_shared subsurface_commands subsurface_corelib subsurface_stats
		RESOURCE_LIBRARY ${QT_TEST_LIBRARIES} ${SUBSURFACE_LINK_LIBRARIES})
	# AI-generated (Claude)
	if(CMAKE_SYSTEM_NAME STREQUAL "Windows" AND CMAKE_CROSSCOMPILING)
		install(CODE "execute_process(COMMAND ${CMAKE_COMMAND} -DCMAKE_C_COMPILER=${CMAKE_C_COMPILER} -DSUBSURFACE_TARGET=TestPreferencesDialog -DSUBSURFACE_SOURCE=${SUBSURFACE_SOURCE} -DSTAGING=${WINDOWS_STAGING_TESTS} -P ${CMAKE_SOURCE_DIR}/cmake/Modules/dlllist.cmake WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})")
		if(WINE_PROGRAM)
			add_test(NAME TestPreferencesDialog COMMAND "${WINE_PROGRAM}" "$<TARGET_FILE:TestPreferencesDialog>"
				WORKING_DIRECTORY ${WINDOWS_STAGING_TESTS})
			set_tests_properties(TestPreferencesDialog PROPERTIES
				ENVIRONMENT "WINEPATH=${WINDOWS_STAGING_TESTS};WINEDEBUG=-all"
				FIXTURES_REQUIRED WindowsTestStaging)
		endif()
	else()
		add_test(NAME TestPreferencesDialog COMMAND $<TARGET_FILE:TestPreferencesDialog>)
		if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
			set_tests_properties(TestPreferencesDialog PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
		endif()
	endif()
	set(TEST_PREFERENCES_DIALOG TestPreferencesDialog)

	add_executable(TestTextHyperlinkEventFilter testtexthyperlinkeventfilter.cpp testtexthyperlinkeventfilter.h)
	target_link_libraries(TestTextHyperlinkEventFilter subsurface_generated_ui subsurface_interface
		subsurface_profile ${SUBSURFACE_MAPWIDGET} subsurface_backend_shared
		subsurface_models_desktop subsurface_commands subsurface_corelib subsurface_stats
		${QT_TEST_LIBRARIES} ${SUBSURFACE_LINK_LIBRARIES})
	add_test(NAME TestTextHyperlinkEventFilter COMMAND $<TARGET_FILE:TestTextHyperlinkEventFilter>)
	if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
		set_tests_properties(TestTextHyperlinkEventFilter PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
	endif()
	set(TEST_TEXT_HYPERLINK_EVENT_FILTER TestTextHyperlinkEventFilter)
	TEST(TestRegressionRendering testregressionrendering.cpp)
	target_link_libraries(TestRegressionRendering subsurface_stats ${SUBSURFACE_LINK_LIBRARIES})
	set(TEST_REGRESSION_RENDERING TestRegressionRendering)
	TEST(TestStatsLabelRaster teststatslabelraster.cpp)
	target_link_libraries(TestStatsLabelRaster subsurface_stats ${SUBSURFACE_LINK_LIBRARIES})
	set(TEST_STATS_LABEL_RASTER TestStatsLabelRaster)
	TEST(TestDiveTextItem testdivetextitem.cpp)
	target_sources(TestDiveTextItem PRIVATE ../profile-widget/divetextitem.cpp ../profile-widget/divetextitem.h)
	set(TEST_DIVE_TEXT_ITEM TestDiveTextItem)
endif()
TEST(TestProfile testprofile.cpp)
TEST(TestGpsCoords testgpscoords.cpp)
TEST(TestVersion testversion.cpp)
TEST(TestParse testparse.cpp)
TEST(TestLibdivecomputer testlibdivecomputer.cpp)
TEST(TestTankGasGuess testtankgasguess.cpp)
TEST(TestAirPressure testAirPressure.cpp)
TEST(TestSurfaceGf testsurfacegf.cpp)
TEST(TestOtuCns testotucns.cpp)
if (BTSUPPORT)
	TEST(TestHelper testhelper.cpp)
endif()
TEST(TestParsePerformance testparseperformance.cpp)
TEST(TestPlan testplan.cpp)
if (SUBSURFACE_TARGET_EXECUTABLE MATCHES "DesktopExecutable")
TEST(TestDivePlannerModel testdiveplannermodel.cpp)
set(TEST_DIVE_PLANNER_MODEL TestDivePlannerModel)
endif()
TEST(TestDiveSiteDuplication testdivesiteduplication.cpp)
TEST(TestRenumber testrenumber.cpp)
# this keeps randomly failing and I don't understand why
# too many false positives, so disabling this test for now
TEST(TestGitStorage testgitstorage.cpp storageconfig)
if (SUBSURFACE_TARGET_EXECUTABLE MATCHES "DesktopExecutable")
TEST(TestPicture testpicture.cpp)
set(TEST_PICTURE TestPicture)
endif()
# Uses the real undo commands instead of the stubs from testbase.cpp, so it
# is set up like TestOstc4Dialog and does not link RESOURCE_LIBRARY.
if (SUBSURFACE_TARGET_EXECUTABLE MATCHES "DesktopExecutable")
	add_executable(TestPasteDives testpastedives.cpp testpastedives.h)
	target_link_libraries(TestPasteDives subsurface_commands subsurface_models_desktop
		subsurface_backend_shared subsurface_corelib
		${QT_TEST_LIBRARIES} ${SUBSURFACE_LINK_LIBRARIES})
	add_test(NAME TestPasteDives COMMAND $<TARGET_FILE:TestPasteDives>)
	if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
		set_tests_properties(TestPasteDives PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
	endif()
	set(TEST_PASTE_DIVES TestPasteDives)
endif()
TEST(TestMerge testmerge.cpp)
if (SUBSURFACE_TARGET_EXECUTABLE MATCHES "DesktopExecutable")
# the update decision does not depend on the rest of the desktop interface
TEST(TestUpdateCheck testupdatecheck.cpp)
target_sources(TestUpdateCheck PRIVATE ../desktop-widgets/updatecheck.cpp)
set(TEST_UPDATE_CHECK TestUpdateCheck)
endif()
TEST(TestTagList testtaglist.cpp)
if (SUBSURFACE_TARGET_EXECUTABLE MATCHES "DesktopExecutable")
TEST(TestCylindersModelSensorRefresh testcylindersmodelsensorrefresh.cpp)
set(TEST_CYLINDERS_MODEL_SENSOR_REFRESH TestCylindersModelSensorRefresh)
endif()

if (SUBSURFACE_TARGET_EXECUTABLE MATCHES "DesktopExecutable" AND NOT NO_PRINTING)
	TEST(TestPrinting testprinting.cpp)
	target_sources(TestPrinting PRIVATE
		../desktop-widgets/printer.cpp
		../desktop-widgets/templatelayout.cpp
	)
	set(TEST_PRINTING TestPrinting)
endif()

if (SUBSURFACE_TARGET_EXECUTABLE MATCHES "DesktopExecutable" AND NOT NO_USERMANUAL AND USINGQT6 AND QLITEHTML_FOUND)
	add_executable(TestUserManual testusermanual.cpp testusermanual.h)
	target_link_libraries(TestUserManual subsurface_generated_ui subsurface_interface
		subsurface_profile ${SUBSURFACE_MAPWIDGET} subsurface_backend_shared
		subsurface_models_desktop subsurface_commands subsurface_corelib subsurface_stats
		RESOURCE_LIBRARY ${QT_TEST_LIBRARIES} ${SUBSURFACE_LINK_LIBRARIES})
	if(REQUIRE_USERMANUAL OR BUILD_DOCS OR INSTALL_DOCS)
		add_test(NAME TestUserManual COMMAND $<TARGET_FILE:TestUserManual>)
		# The packaged manual is looked up next to the executable, but the build only stages it in
		# the top level build directory. Make it visible next to TestUserManual as well. The script
		# does nothing if the executable is built there already and never replaces anything but a
		# link. This is not done for MSVC, where symlinks are avoided and the tests are not run.
		add_dependencies(TestUserManual install_documentation)
		if(NOT MSVC)
			add_custom_command(TARGET TestUserManual POST_BUILD
				COMMAND ${CMAKE_COMMAND} -DTEST_DIR=$<TARGET_FILE_DIR:TestUserManual>
					-DDOC_DIR=${CMAKE_BINARY_DIR}/Documentation
					-P ${CMAKE_CURRENT_SOURCE_DIR}/stagemanual.cmake)
		endif()
	else()
		# The packaged manual is only staged next to the build when the documentation is built
		# or installed. Without it the packaged manual smoke test would skip itself, so only
		# register the test that does not need it.
		add_test(NAME TestUserManual COMMAND $<TARGET_FILE:TestUserManual> testLocalResourcesAnchorsAndSearch)
		message(STATUS "TestUserManual does not cover the packaged manual, enable BUILD_DOCS or INSTALL_DOCS for that")
	endif()
	if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
		set_tests_properties(TestUserManual PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
	endif()
	if(REQUIRE_USERMANUAL)
		set_property(TEST TestUserManual APPEND PROPERTY ENVIRONMENT "SUBSURFACE_TEST_REQUIRE_USERMANUAL=1")
	endif()
	set(TEST_USER_MANUAL TestUserManual)
endif()

#if (SUBSURFACE_TARGET_EXECUTABLE MATCHES "MobileExecutable")
#TEST(TestPlannerShared testplannershared.cpp)
#endif()

TEST(TestQPrefCloudStorage testqPrefCloudStorage.cpp)
TEST(TestCheckCloudConnection testcheckcloudconnection.cpp)
TEST(TestCloudStorageAuthenticate testcloudstorageauthenticate.cpp)
TEST(TestQPrefDisplay testqPrefDisplay.cpp)
TEST(TestQPrefDiveComputer testqPrefDiveComputer.cpp)
TEST(TestQPrefDivePlanner testqPrefDivePlanner.cpp)
TEST(TestQPrefGeneral testqPrefGeneral.cpp)
TEST(TestQPrefLog testqPrefLog.cpp)
TEST(TestQPrefEquipment testqPrefEquipment.cpp)
TEST(TestQPrefMedia testqPrefMedia.cpp)
TEST(TestQPrefGeocoding testqPrefGeocoding.cpp)
TEST(TestQPrefLanguage testqPrefLanguage.cpp)
TEST(TestQPrefPartialPressureGas testqPrefPartialPressureGas.cpp)
TEST(TestQPrefProxy testqPrefProxy.cpp)
TEST(TestQPrefTechnicalDetails testqPrefTechnicalDetails.cpp)
TEST(TestQPrefUnits testqPrefUnits.cpp)
TEST(TestQPrefUpdateManager testqPrefUpdateManager.cpp)
TEST(TestOstcFirmware testostcfirmware.cpp)
TEST(TestformatDiveGasString testformatDiveGasString.cpp)
TEST(TestFormatNotes testformatnotes.cpp)
TEST(TestRuler testruler.cpp)
TEST(TestMobileCylinderEdit testmobilecylinderedit.cpp)
if (SUBSURFACE_TARGET_EXECUTABLE MATCHES "DesktopExecutable")
TEST(TestTankInfoModel testtankinfomodel.cpp)
set(TEST_TANK_INFO_MODEL TestTankInfoModel)
TEST(TestDiveFilter testdivefilter.cpp)
set(TEST_DIVE_FILTER TestDiveFilter)
TEST(TestSurfaceIntervalColumn testsurfaceintervalcolumn.cpp)
set(TEST_SURFACE_INTERVAL_COLUMN TestSurfaceIntervalColumn)
TEST(TestSurfaceGfColumn testsurfacegfcolumn.cpp)
set(TEST_SURFACE_GF_COLUMN TestSurfaceGfColumn)
TEST(TestCylindersColumn testcylinderscolumn.cpp)
set(TEST_CYLINDERS_COLUMN TestCylindersColumn)
TEST(TestPreferencesDefaults testpreferencesdefaults.cpp)
if (USINGQT6)
	qt_wrap_ui(TEST_PREFERENCES_DEFAULTS_UI_HDRS ../desktop-widgets/preferences/preferences_defaults.ui)
else()
	qt5_wrap_ui(TEST_PREFERENCES_DEFAULTS_UI_HDRS ../desktop-widgets/preferences/preferences_defaults.ui)
endif()
target_sources(TestPreferencesDefaults PRIVATE
	../desktop-widgets/preferences/abstractpreferenceswidget.cpp
	../desktop-widgets/preferences/preferences_defaults.cpp
	${TEST_PREFERENCES_DEFAULTS_UI_HDRS}
)
target_include_directories(TestPreferencesDefaults PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
set(TEST_PREFERENCES_DEFAULTS TestPreferencesDefaults)
endif()
add_test(NAME TestQML COMMAND $<TARGET_FILE:TestQML> -input ${SUBSURFACE_SOURCE}/tests)

# this is currently broken
#if (SUBSURFACE_TARGET_EXECUTABLE MATCHES "MobileExecutable")
#	set(TEST_PLANNER_SHARED TestPlannerShared)
#endif()

add_custom_target(check COMMAND ${CMAKE_CTEST_COMMAND}
	DEPENDS
	TestUnitConversion
	TestOstc4Settings
	${TEST_BT_DEVICE_POWER_DIALOG}
	${TEST_OSTC4_DIALOG}
	${TEST_PREFERENCES_DIALOG}
	${TEST_TEXT_HYPERLINK_EVENT_FILTER}
	${TEST_REGRESSION_RENDERING}
	${TEST_STATS_LABEL_RASTER}
	${TEST_DIVE_TEXT_ITEM}
	TestProfile
	TestGpsCoords
	TestVersion
	TestParse
	TestPlan
	${TEST_DIVE_PLANNER_MODEL}
	TestAirPressure
	TestSurfaceGf
	TestOtuCns
	TestDiveSiteDuplication
	TestRenumber
	${TEST_PICTURE}
	${TEST_PASTE_DIVES}
	TestMerge
	${TEST_UPDATE_CHECK}
	TestTagList
	${TEST_CYLINDERS_MODEL_SENSOR_REFRESH}
	${TEST_PLANNER_SHARED}
	${TEST_PRINTING}
	${TEST_USER_MANUAL}
	TestQPrefCloudStorage
	TestCheckCloudConnection
	TestCloudStorageAuthenticate
	TestQPrefDisplay
	TestQPrefDiveComputer
	TestQPrefDivePlanner
	TestQPrefGeneral
	TestQPrefLog
	TestQPrefEquipment
	TestQPrefMedia
	TestQPrefGeocoding
	TestQPrefLanguage
	TestQPrefPartialPressureGas
	TestQPrefProxy
	TestQPrefTechnicalDetails
	TestQPrefUnits
	TestQPrefUpdateManager
	TestOstcFirmware
	TestformatDiveGasString
	TestFormatNotes
	TestQML
	TestRuler
	TestMobileCylinderEdit
	${TEST_TANK_INFO_MODEL}
	${TEST_DIVE_FILTER}
	${TEST_SURFACE_INTERVAL_COLUMN}
	${TEST_SURFACE_GF_COLUMN}
	${TEST_CYLINDERS_COLUMN}
	${TEST_PREFERENCES_DEFAULTS}
)

# useful for debugging CMake issues
# print_all_variables()
