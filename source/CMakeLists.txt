# add_subdirectory(author)
# target_link_libraries(muon PUBLIC muon-author)

add_subdirectory(common)
target_link_libraries(muon PUBLIC muon-common)

add_subdirectory(engine)
target_link_libraries(muon PUBLIC muon-engine)

add_subdirectory(scan)
target_link_libraries(muon PUBLIC muon-scan)

target_sources(muon PRIVATE
  inductor/assess.c
  inductor/common.c
  inductor/adjust.c
  inductor/coerce.c
  inductor/node.c
  inductor/reduce.c
  inductor/scheme.c

  detector/detect.c

  # reductor/coercion.c

  # runner.c
  standard.c standard.h
  status.c
)

if(PROJECT_IS_TOP_LEVEL)
  add_executable(inductor-test EXCLUDE_FROM_ALL inductor/test.c)
  target_link_libraries(inductor-test muon)

  add_test(NAME inductor-test
    COMMAND ${CMAKE_COMMAND} --build "${CMAKE_BINARY_DIR}" --target inductor-test
  )
  set_tests_properties(inductor-test PROPERTIES FIXTURES_SETUP inductor-test)

  add_test(NAME inductor-expr COMMAND
    simple-test $<TARGET_FILE:inductor-test> "${CMAKE_CURRENT_SOURCE_DIR}/inductor/test/expr.test"
  )
  set_tests_properties(inductor-expr PROPERTIES FIXTURES_REQUIRED inductor-test)
endif()
