#ifndef MUON_ENGINE_NAME_I
#define MUON_ENGINE_NAME_I

#include <muon/engine/name.h>

#include "common.h"

#include <stddef.h>
#include <string.h>

/// Literal printf specifier for a name
#define PRIsNAME "%s"

/// Used with PRIsNAME to emit the text of the @a name
#define DEBUG_NAME(name) ((name)->text)

typedef const struct Referent {
  MuonNode *node;
} Referent;

typedef struct {
  /// @internal Used to resolve the name to what it refers to
  Referent *referent;

  _Alignas(MuonName) char name[];
} NameHeader;

/// Return the referent of the @a name
[[gnu::const, gnu::nonnull, gnu::returns_nonnull]]
static inline Referent **name_referent(MuonName *name) {
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wcast-align"
#pragma GCC diagnostic ignored "-Wcast-qual"
  auto header = (NameHeader *) ((char *) name - offsetof(NameHeader, name));
#pragma GCC diagnostic pop
  return &header->referent;
}

/// Compare name @a a to name @a b
[[gnu::nonnull, gnu::pure]] static inline int name_cmp(
    MuonName *a, MuonName *b) {
  int result;
  if ((result = memcmp(a->text, b->text, minimum(a->length, b->length))) != 0)
    return result;
  return (a->length > b->length) - (b->length > a->length);
}

#endif /* MUON_ENGINE_NAME_I */
