add_executable(main-test EXCLUDE_FROM_ALL main.c)
set_target_properties(main-test PROPERTIES OUTPUT_NAME muon)
target_compile_options(main-test PRIVATE
  -Wall -Wextra -Werror -pedantic)
target_link_libraries(main-test muon)

add_test(NAME main-test
  COMMAND ${CMAKE_COMMAND} --build "${CMAKE_BINARY_DIR}" --target main-test
)
set_tests_properties(main-test PROPERTIES FIXTURES_SETUP main-test)
