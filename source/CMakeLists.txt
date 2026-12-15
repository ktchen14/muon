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
  inductor/extrude.c
  inductor/coerce.c
  inductor/node.c
  inductor/scheme.c

  detector/detect.c

  # reductor/coercion.c
  # reductor/reduce.c

  # runner.c
  standard.c standard.h
  status.c
)
