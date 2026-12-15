add_executable(simple-test IMPORTED GLOBAL)
set_target_properties(simple-test PROPERTIES
  IMPORTED_LOCATION "${CMAKE_CURRENT_SOURCE_DIR}/simple-test")
