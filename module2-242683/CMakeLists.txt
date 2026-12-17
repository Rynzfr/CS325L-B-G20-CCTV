# Motion worker: a separate C program that the dashboard starts with fork + exec
add_executable(b20_motion_worker motion/motion_worker.c)
target_link_libraries(b20_motion_worker PRIVATE b20_common Threads::Threads)

# Archive worker: stores motion events as clips (archive back end)
add_executable(b20_archive_worker archive_backend/archive_worker.c)
target_link_libraries(b20_archive_worker PRIVATE b20_common Threads::Threads)

# Qt part of module 2, linked into the dashboard
add_library(module2_lib STATIC
  WorkerProcess.cpp
  WorkerProcess.h
  motion/MotionTab.cpp
  motion/MotionTab.h
)
set_target_properties(module2_lib PROPERTIES AUTOMOC ON)
target_include_directories(module2_lib PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}
  ${CMAKE_CURRENT_SOURCE_DIR}/motion
)
target_link_libraries(module2_lib PUBLIC Qt6::Widgets b20_common)

# Test tool: writes simulated frames into the frames FIFO
add_executable(b20_fake_camera tools/fake_camera.c)
target_link_libraries(b20_fake_camera PRIVATE b20_common)

# M6 experiment: SJF vs Priority scheduling of detection jobs
add_executable(b20_motion_sched experiments/sched_experiment.c)
target_link_libraries(b20_motion_sched PRIVATE m)
