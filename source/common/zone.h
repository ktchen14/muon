/// @file source/common/zone.h

#ifndef MUON_COMMON_ZONE_I
#define MUON_COMMON_ZONE_I

#include "common.h"

#include <assert.h>
#include <stdckdint.h>
#include <stddef.h>

typedef struct Zone {
  /// The active area's data, or @c NULL if no area is active
  char *data;

  /// Size left in the active area's data
  size_t volume;

  size_t area;

  /// The volume is always a multiple of this
  size_t unit;
} Zone;

/**
 * @brief Create a zone
 *
 * The behavior is undefined if @a unit isn't a fundamental alignment or if
 * @a area isn't a multiple of @a unit.
 *
 * @param area size in bytes of the usable space in an area of the zone
 * @param unit alignment of every object in the zone
 * @return the zone
 */
Zone zone_create(size_t area, size_t unit);

/// Delete the @a zone and deallocate each object in it
[[gnu::nonnull]] void zone_delete(Zone *zone);

[[gnu::nonnull]] static inline void *zone_allocate(
    Zone *zone, size_t size, size_t unit) {
  /// @internal Allocate an object in the @a zone from a newly created area
  [[gnu::nonnull]] void *zone_extend_allocate(Zone *zone, size_t size);

  assert(unit > 0);
  assert(zone->unit % unit == 0);
  (void) unit;
  assert(size > 0);

  size_t volume;
  if (rare(ckd_sub(&volume, zone->volume, size)))
    return zone_extend_allocate(zone, size);
  volume &= -zone->unit;

  return &zone->data[zone->volume = volume];
}

#define zone_allocate(zone, T) ( \
  (typeof(T) *) zone_allocate((zone), sizeof(T), _Alignof(T)) \
)

/// @internal Remove the @a zone's active area and deallocate each object in it
[[gnu::nonnull]] void zone_reduce(Zone *zone);

/**
 * @brief Deallocate the @a object in the @a zone
 *
 * The behavior is undefined if @a object isn't the most recently allocated
 * object that's still allocated in the @a zone, or if @a size isn't the size it
 * was allocated with.
 *
 * @param zone the zone that the object was allocated in
 * @param object the object to deallocate
 * @param size size of the object
 * @return the most recently allocated object that's still allocated in the
 *   @a zone, or @c NULL if there's none
 */
[[gnu::nonnull]] static inline void *zone_deallocate(
    Zone *zone, const void *object, size_t size) {
  assert(zone->data != NULL);
  assert(object == &zone->data[zone->volume]);
  (void) object;

  size = size + zone->unit - 1 & -zone->unit;

  if (rare((zone->volume += size) >= zone->area))
    zone_reduce(zone);

  return zone->data != NULL ? &zone->data[zone->volume] : NULL;
}

#define zone_deallocate(zone, object) ( \
  zone_deallocate((zone), (object), sizeof(*(object))) \
)

#endif /* MUON_COMMON_ZONE_I */
