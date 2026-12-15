#ifndef MUON_TEST_COMMON_H
#define MUON_TEST_COMMON_H

#include <stddef.h>

typedef struct {
  const char *name;
  void (*test)();
} Test;

extern Test test_roster[4096];
extern size_t test_length;

/// Define a test with the @a name
#define TEST(name) MUON_INDIRECT(DEFINE_TEST, name, __LINE__)

#ifndef MUON_INDIRECT
/// @internal Expands to <tt>emit(...)</tt>
#define MUON_INDIRECT(emit, ...) emit(__VA_ARGS__)
#endif /* MUON_INDIRECT */

/// @internal Used to define a test with the @a name and @a number
#define DEFINE_TEST(name, number) \
  static void test_##number(); \
  [[gnu::constructor]] static void register_##number() { \
    test_roster[test_length++] = (Test) {name, test_##number}; \
  } \
  static void test_##number()

#endif /* MUON_TEST_COMMON_H */
