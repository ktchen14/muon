#include "hash.h"

#include "common.h"
#include "vector.h"

#include <assert.h>
#include <errno.h>
#include <stdckdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

HashVector(void) hash_allocate(size_t member, size_t volume) {
  assert(member % _Alignof(Hash) == 0);
  assert((volume & volume - 1) == 0);

  HashVector(void) result;
  if ((result = (vector_allocate)(member, volume)) == NULL)
    return NULL;
  return memset(result, 0, member * volume);
}

// HashVector *hash_vector(size_t volume) {
//   assert((volume & volume - 1) == 0);
//
//   size_t size = volume;
//   if (struct_size_overflow(HashVector, item, &size))
//     return errno = ENOMEM, NULL;
//
//   HashVector *result;
//   if ((result = malloc(size)) == NULL)
//     return NULL;
//   *result = (HashVector) {.volume = volume};
//   for (size_t i = 0; i < volume; i++)
//     result->item[i] = (struct HashItem) {};
//
//   return result;
// }

HashVector(void) hash_insert_rehash(
    HashVector(void) vector, size_t member, const void *object, size_t i) {
  // TODO: Insert the object at i first and migrate from i rather than from 0:
  // from the end of the run at i to the start of it everything is append only
  (void) i;

  size_t volume;
  if (ckd_mul(&volume, vector_volume(vector), 2))
    return errno = ENOMEM, NULL;

  HashVector(void) result;
  if ((result = hash_allocate(member, volume)) == NULL)
    return NULL;

  Hash (*data)[member / sizeof(Hash)] = vector;
  for (size_t j = 0; j < vector_volume(vector); j++) {
    if (*data[j] == 0)
      continue;

    size_t k = 0;
    while ((hash_at)(result, member, *data[j], k) != NULL)
      k++;
    result = (hash_insert)(result, member, data[j], k);
  }

  Hash hash = *(const Hash *) {object};
  size_t k = 0;
  while ((hash_at)(result, member, hash, k) != NULL)
    k++;
  result = (hash_insert)(result, member, object, k);

  return vector_delete(vector), result;
}

HashVector *hash_rehash(HashVector *vector, Hash hash, size_t *i) {
  size_t offset = offsetof(HashVector, item);
  size_t item = sizeof(struct HashItem[2]);

  size_t size = vector->volume;
  if ((struct_size_overflow) (sizeof(HashVector), offset, item, &size))
    return errno = ENOMEM, NULL;

  HashVector *result;
  if ((result = malloc(size)) == NULL)
    return NULL;
  *result = (HashVector) {vector->volume * 2, vector->length};
  for (size_t i = 0; i < result->volume; i++)
    result->item[i] = (struct HashItem) {};

  for (size_t j = 0, i; j < vector->volume; j++) {
    struct HashItem next;
    if ((next = vector->item[j]).object == NULL)
      continue;

    i = hash_slot(result, next.hash, next.hash);
    while ((next = MOVE(result->item[i], next)).object != NULL)
      i = hash_slot(result, next.hash, i + 1);
  }
  free(vector);

  return *i = hash_slot(result, hash, hash), result;
}
