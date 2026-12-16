add_executable(b20_dashboard
  main.cpp
  MainWindow.cpp
  MainWindow.h
)
set_target_properties(b20_dashboard PROPERTIES AUTOMOC ON)
target_link_libraries(b20_dashboard PRIVATE Qt6::Widgets b20_common)
# Each module offers one library; its tabs appear only when it is built.
if(TARGET module1_lib)
  target_link_libraries(b20_dashboard PRIVATE module1_lib)
  target_compile_definitions(b20_dashboard PRIVATE HAVE_MODULE1)
endif()
if(TARGET module2_lib)
  target_link_libraries(b20_dashboard PRIVATE module2_lib)
  target_compile_definitions(b20_dashboard PRIVATE HAVE_MODULE2)
endif()
