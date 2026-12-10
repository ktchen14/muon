# TODO

## Ranks

Ranks live on types, and a type is extruded where it moves into a type of a
lower rank: see `extrusion.md`.

## Instantiation rebuilds a nested sign only if it changed

`substitute` (`source/inductor/scheme.c`) only has to rebuild a nested sign
when something inside it changes, as for core types. Today it rebuilds every
one (there's a TODO there).

## Pass the reason to the bound constraints

`scheme_instance` restrains each variable's bounds with a `NULL` reason. Pass
the reason of the edge that reached the instantiation site instead.
