#include "zone.h"

#include "common.h"

#include <assert.h>
#include <errno.h>
#include <stddef.h>
#include <stdlib.h>

struct Area {
  /// The next area's data, or @c NULL if this is the last area
  char *next;

  /// Size left in the next area's data
  size_t next_volume;

  _Alignas(max_align_t) char data[];
};

Zone zone_create(size_t area, size_t unit) {
  assert(unit > 0);
  assert(_Alignof(max_align_t) % unit == 0);
  assert(area % unit == 0);
  return (Zone) {.area = area, .unit = unit};
}

void zone_delete(Zone *zone) {
  while (zone->data != NULL)
    zone_reduce(zone);
}

void *zone_extend_allocate(Zone *zone, size_t size) {
  size_t volume = maximum(size, zone->area);

  size_t area_size = volume;
  if (struct_size_overflow(struct Area, data, &area_size))
    return errno = ENOMEM, NULL;

  struct Area *area;
  if ((area = malloc(area_size)) == NULL)
    return NULL;
  *area = (struct Area) {
    .next = zone->data, .next_volume = zone->volume
  };

  zone->data = area->data;
  zone->volume = (volume - size) & -zone->unit;
  return &zone->data[zone->volume];
}

void zone_reduce(Zone *zone) {
  // TODO: Keep the last area when it's empty, and free it only in zone_delete().
  // Otherwise, a zone that's repeatedly emptied allocates an area each time.

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wcast-align"
  auto area = (struct Area *) (zone->data - offsetof(struct Area, data));
#pragma GCC diagnostic pop

  zone->data = area->next;
  zone->volume = area->next_volume;
  free(area);
}
