# TODO

## Ranks

Ranks live on types, and a type is extruded where it moves into a type of a
lower rank: see `extrusion.md`.

## Instantiation rebuilds a nested sign only if it changed

`substitute` (`source/inductor/scheme.c`) only has to rebuild a nested sign
when something inside it changes, as for core types. Today it rebuilds every
one (there's a TODO there).
