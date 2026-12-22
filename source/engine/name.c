#include "name.h"

#include "common.h"
#include "stator.h"

#include <errno.h>
#include <limits.h>
#include <stddef.h>
#include <string.h>

static inline Hash name_hash(Hash hash) {
  return hash >> 3U | (Hash) NAME_PREFIX << sizeof(Hash) * CHAR_BIT - 3;
}

MuonName *muon_name(
    MuonEngine *restrict engine,
    size_t length,
    const char text[restrict static length]) {
  Hash hash = name_hash((hash_object)(text, length));

  MuonName *next;
  size_t i = 0;
  for (; (next = stator_search(engine, hash, &i)) != NULL; i++) {
    if (next->length == length && memcmp(next->text, text, length) == 0)
      return next;
  }

  size_t size = length + 1;
  if (struct_size_overflow(MuonName, text, &size))
    return errno = ENOMEM, NULL;
  if (struct_size_overflow(NameHeader, name, &size))
    return errno = ENOMEM, NULL;

  NameHeader *header;
  if ((header = engine_allocate(engine, size)) == NULL)
    return NULL;
  *header = (NameHeader) {};

  struct MuonName *name = (void *) header->name;
  *name = (MuonName) {.engine = engine, .length = length};
  memcpy(name->text, text, length);
  name->text[length] = '\0';

  return stator_insert(engine, name, hash, i);
}

void muon_name_debug(MuonName *name) {
  debug(PRIsNAME, DEBUG_NAME(name));
}
