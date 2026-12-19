#ifndef MUON_COMMON_HASH_I
#define MUON_COMMON_HASH_I

#include "common.h"
#include "vector.h"

#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef size_t Hash;

#if SIZE_MAX > UINT32_MAX
static constexpr Hash HASH_ZERO = UINT64_C(14695981039346656037);
#else
static constexpr Hash HASH_ZERO = UINT32_C(2166136261);
#endif

/// Extend the @a hash code with the @a data of size @a size
[[gnu::nonnull, gnu::pure]] static inline Hash hash_continue(
    Hash hash, const void *data, size_t size) {
#if SIZE_MAX > UINT32_MAX
  static constexpr Hash offset = UINT64_C(1099511628211);
#else
  static constexpr Hash offset = UINT32_C(16777619);
#endif
  for (size_t i = 0; i < size; i++)
    hash = (hash ^ (const unsigned char *) {data}[i]) * offset;
  return hash;
}

/// Extend the @a hash code with the @a object
#define hash_continue(hash, object) \
  hash_continue((hash), &(object), sizeof(object))

/// Return the @a hash code of the @a data of size @a size
[[gnu::nonnull, gnu::pure]] static inline Hash hash_object(
    const void *data, size_t size) {
  return (hash_continue)(HASH_ZERO, data, size);
}

/// Return the hash code of the @a object
#define hash_object(object) hash_object(&(object), sizeof(object))

#define HashVector Vector

[[gnu::malloc]] HashVector(void) hash_allocate(size_t member, size_t volume);

/// Return the object at offset @a i from the @a hash in the @a vector
[[gnu::nonnull]] static inline void *hash_at(
    HashVector(void) vector, size_t member, Hash hash, size_t i) {
  assert(member % sizeof(Hash) == 0);
  Hash (*data)[member / sizeof(Hash)] = vector;

  size_t j = hash + i & vector_volume(vector) - 1;

  Hash next;
  if ((next = *data[j]) == 0)
    return NULL;

  if ((j - next & vector_volume(vector) - 1) < i)
    return NULL;
  return data[j];
}

#define hash_at(vector, hash, i) ( \
  (typeof(vector)) hash_at((vector), sizeof(*(vector)), (hash), (i)) \
)

// typedef struct {
//   size_t volume;
//   size_t length;
//
//   struct HashItem {
//     Hash hash;
//     const void *object;
//   } item[];
// } HashVector;
//
// [[gnu::malloc]] HashVector *hash_vector(size_t volume);

// [[gnu::nonnull]] static inline const void *hash_search(
//     const HashVector *vector, Hash hash, size_t *offset) {
//   for (struct HashItem next;; (*offset)++) {
//     size_t i = hash + *offset & vector->volume - 1;
//
//     if ((next = vector->item[i]).object == NULL)
//       return NULL;
//
//     if ((i - next.hash & vector->volume - 1) < *offset)
//       return NULL;
//
//     if (next.hash == hash)
//       return next.object;
//   }
// }
//
// [[gnu::nonnull, gnu::pure]] static inline size_t hash_slot(
//     const HashVector *vector, Hash hash, size_t i) {
//   size_t offset = i - hash & vector->volume - 1;
//   for (struct HashItem next;; offset++) {
//     size_t i = hash + offset & vector->volume - 1;
//
//     if ((next = vector->item[i]).object == NULL)
//       return i;
//
//     if ((i - next.hash & vector->volume - 1) < offset)
//       return i;
//   }
// }

/// Insert the @a object into the @a vector at offset @a i from its hash
[[gnu::nonnull]] static inline HashVector(void) hash_insert(
    HashVector(void) vector, size_t member, const void *object, size_t i) {
  [[gnu::nonnull]] HashVector(void) hash_insert_rehash(
      HashVector(void) vector, size_t member, const void *object, size_t i);

  assert(member % sizeof(Hash) == 0);
  Hash (*data)[member / sizeof(Hash)] = vector;

  size_t volume = vector_volume(vector);

  if (vector_length(vector) >= volume - volume / 8)
    return hash_insert_rehash(vector, member, object, i);

  Hash hash = *(const Hash *) {object};
  assert(hash != 0);

  size_t j = i = hash + i & volume - 1;
  while (*data[j] != 0)
    j = j + 1 & volume - 1;

  if (j < i) {
    memmove(data[1], data[0], j * member);
    memcpy(data[0], data[volume - 1], member);
    j = volume - 1;
  }
  memmove(data[i + 1], data[i], (j - i) * member);
  memcpy(data[i], object, member);

  return vector_length(vector)++, vector;
}

#define hash_insert(vector, object, i) ( \
  (typeof(vector)) hash_insert((vector), sizeof(*(vector)), (object), (i)) \
)

// /// Insert the @a stator into the @a engine at the @a offset
// [[gnu::nonnull]] static inline HashVector *hash_insert(
//     HashVector *vector, Hash hash, const void *object, size_t offset) {
//   HashVector *hash_rehash(HashVector *vector, Hash hash, size_t *i) //-
//     MUON_HINT_SUFFIX(nonnull);
//
//   size_t i;
//   if (vector->length < vector->volume / 8 * 7)
//     i = hash + offset & vector->volume - 1;
//   else if ((vector = hash_rehash(vector, hash, &i)) == NULL)
//     return NULL;
//
//   struct HashItem next = {hash, object};
//   while ((next = MOVE(vector->item[i], next)).object != NULL)
//     i = hash_slot(vector, next.hash, i + 1);
//   return vector->length++, vector;
// }

#endif /* MUON_COMMON_HASH_I */
