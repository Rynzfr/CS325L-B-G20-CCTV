cmake_minimum_required(VERSION 3.16)
project(B20_CCTV LANGUAGES C CXX)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Every program goes into build/bin/
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
find_package(Qt6 REQUIRED COMPONENTS Widgets)
find_package(Threads REQUIRED)
# Shared contract header app/common.h, used by every module
add_library(b20_common INTERFACE)
target_include_directories(b20_common INTERFACE ${CMAKE_SOURCE_DIR}/app)
# A member's module is built only once its folder has a CMakeLists.txt,
# so the project builds at every point, whatever has been pushed so far.
if(EXISTS ${CMAKE_SOURCE_DIR}/module1-242704/CMakeLists.txt)
  add_subdirectory(module1-242704)
endif()
if(EXISTS ${CMAKE_SOURCE_DIR}/module2-242683/CMakeLists.txt)
  add_subdirectory(module2-242683)
endif()
add_subdirectory(app)

# Extra feature experiment: time until all workers acknowledge an emergency
add_executable(b20_ack_experiment extra-feature/ack_experiment.c)
