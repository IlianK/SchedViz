cmake_minimum_required(VERSION 3.16)

project(SchedViz VERSION 0.1 LANGUAGES CXX)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Widgets)
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Widgets)

# Processes and schedulers (Qt Core only), shared by the app and the tests
set(CORE_SOURCES
    sched/process.cpp
    sched/process.h
    sched/scheduler.cpp
    sched/scheduler.h
)

# Everything that draws: the app, and the test that uses its window
set(WINDOW_SOURCES
    mainwindow.cpp
    mainwindow.h
    palette.h
    gantt.cpp
    gantt.h
    schedview.cpp
    schedview.h
    compareview.cpp
    compareview.h
    codeview.cpp
    codeview.h
    codedrawer.cpp
    codedrawer.h
    resources/resource.qrc
)

if(${QT_VERSION_MAJOR} GREATER_EQUAL 6)
    qt_add_executable(SchedViz MANUAL_FINALIZATION main.cpp ${WINDOW_SOURCES} ${CORE_SOURCES})
else()
    add_executable(SchedViz main.cpp ${WINDOW_SOURCES} ${CORE_SOURCES})
endif()

target_include_directories(SchedViz PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(SchedViz PRIVATE Qt${QT_VERSION_MAJOR}::Widgets)

set_target_properties(SchedViz PROPERTIES
    MACOSX_BUNDLE TRUE
    WIN32_EXECUTABLE TRUE
)

if(QT_VERSION_MAJOR EQUAL 6)
    qt_finalize_executable(SchedViz)
endif()

# --- Tests: cmake --build <dir> && ctest --test-dir <dir> --output-on-failure ---
option(SCHEDVIZ_BUILD_TESTS "Build the tests" ON)
if(SCHEDVIZ_BUILD_TESTS)
    enable_testing()
    find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Test)

    add_executable(tst_sched tests/tst_sched.cpp ${CORE_SOURCES})
    target_include_directories(tst_sched PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(tst_sched PRIVATE Qt${QT_VERSION_MAJOR}::Core Qt${QT_VERSION_MAJOR}::Test)
    add_test(NAME tst_sched COMMAND tst_sched)

    add_executable(tst_window tests/tst_window.cpp ${WINDOW_SOURCES} ${CORE_SOURCES})
    target_include_directories(tst_window PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(tst_window PRIVATE Qt${QT_VERSION_MAJOR}::Widgets Qt${QT_VERSION_MAJOR}::Test)
    add_test(NAME tst_window COMMAND tst_window)
    set_tests_properties(tst_window PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
