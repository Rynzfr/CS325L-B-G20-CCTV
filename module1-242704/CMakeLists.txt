# Capture worker: a separate C program that the dashboard starts with fork + exec
add_executable(b20_capture_worker camera/capture_worker.c)
target_link_libraries(b20_capture_worker PRIVATE b20_common Threads::Threads)

# Qt part of module 1, linked into the dashboard
add_library(module1_lib STATIC
  camera/CameraController.cpp
  camera/CameraController.h
  camera/CameraTab.cpp
  camera/CameraTab.h
  archive_front/ArchiveTab.cpp
  archive_front/ArchiveTab.h
)
set_target_properties(module1_lib PROPERTIES AUTOMOC ON)
target_include_directories(module1_lib PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/camera
  ${CMAKE_CURRENT_SOURCE_DIR}/archive_front
)
target_link_libraries(module1_lib PUBLIC Qt6::Widgets b20_common)

# M6 experiment: FCFS vs Round Robin scheduling of frame jobs
add_executable(b20_camera_sched experiments/sched_experiment.c)
