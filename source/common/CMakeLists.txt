add_library(muon-common OBJECT
  common.h
  debug.c debug.h
  hash.c hash.h
  vector.c vector.h
  zone.c zone.h
)
target_link_libraries(muon-common PRIVATE muon-header)
