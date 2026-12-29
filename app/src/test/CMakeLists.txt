# Unit tests for pure-logic code in app/src/util (command bar ranking, URL-or-search rule, CRX
# header parsing, favicon HTML parsing, download file names, search suggestions). Only the sources under test are
# compiled in, so no window, WebKit or display is needed. Run with ctest.
option(ORION_BUILD_UI_TESTS "Build the app/src/util unit tests" ON)
if(ORION_BUILD_UI_TESTS)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(UI_TEST_GLIB REQUIRED IMPORTED_TARGET glib-2.0 gdk-pixbuf-2.0)

    set(UTIL ${CMAKE_CURRENT_SOURCE_DIR}/../util)
    function(orion_ui_test name)
        add_executable(${name} ${ARGN})
        set_property(TARGET ${name} PROPERTY CXX_STANDARD 20)
        target_include_directories(${name} PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}
            ${CMAKE_CURRENT_SOURCE_DIR}/..
            ${CMAKE_CURRENT_SOURCE_DIR}/../core_module
        )
        target_link_libraries(${name} PRIVATE PkgConfig::UI_TEST_GLIB)
        add_test(NAME ${name} COMMAND ${name})
    endfunction()

    orion_ui_test(orion_ui_command_bar_tests
        command_bar_tests.cpp ${UTIL}/command_bar_search.cpp ${UTIL}/design_util.cpp)
    orion_ui_test(orion_ui_url_detector_tests
        url_or_search_detector_tests.cpp ${UTIL}/url_or_search_detector.cpp)
    orion_ui_test(orion_ui_crx_tests
        crx_util_tests.cpp ${UTIL}/crx_util.cpp)
    orion_ui_test(orion_ui_picture_in_picture_tests
        picture_in_picture_tests.cpp ${UTIL}/picture_in_picture.cpp)
    orion_ui_test(orion_ui_float_on_top_tests
        float_on_top_tests.cpp ${UTIL}/float_on_top.cpp)
    orion_ui_test(orion_ui_favicon_download_tests
        favicon_download_tests.cpp ${UTIL}/favicon_parse.cpp ${UTIL}/download_filename.cpp)
    orion_ui_test(orion_ui_search_suggestions_tests
        search_suggestions_tests.cpp ${UTIL}/search_suggestions.cpp ${UTIL}/url_or_search_detector.cpp)
    orion_ui_test(orion_ui_last_session_tests
        last_session_tests.cpp)
endif()
