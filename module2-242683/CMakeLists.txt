# Motion worker: a separate C program that the dashboard starts with fork + exec
add_executable(b20_motion_worker motion/motion_worker.c)
target_link_libraries(b20_motion_worker PRIVATE b20_common Threads::Threads)
