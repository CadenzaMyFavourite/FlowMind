cmake_minimum_required(VERSION 3.20)
project(high_performance_task_scheduler VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(BUILD_TESTING "Build scheduler tests" ON)

add_library(scheduler_lib
    src/scheduler.cpp
    src/simulation.cpp
)

target_include_directories(scheduler_lib
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_compile_features(scheduler_lib PUBLIC cxx_std_17)

if(MSVC)
    target_compile_options(scheduler_lib PRIVATE /W4 /permissive-)
else()
    target_compile_options(scheduler_lib PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(scheduler_sim src/main.cpp)
target_link_libraries(scheduler_sim PRIVATE scheduler_lib)

if(BUILD_TESTING)
    enable_testing()
    add_executable(scheduler_tests tests/test_scheduler.cpp)
    target_link_libraries(scheduler_tests PRIVATE scheduler_lib)
    add_test(NAME scheduler_tests COMMAND scheduler_tests)
endif()
