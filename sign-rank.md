# Ranks for schemes: what to undo

Superseded by `bound-variables.md`. These are the parts of the old state, in
which a sign that isn't a `∀` expression's, and every scheme rebuilt by
instantiation or extrusion, opens `SIZE_MAX`, that `bound-variables.md`
removes or replaces.

The types are done; everything that uses them isn't, so the build is broken
until it is.

## Types (`header/muon/engine/type.h`, `source/engine/type.c`): done

- `MuonVariableType` and its `scheme` pointer: split into `MuonBoundType`
  inside schemes and `MuonSkolemType` made by opening.
- `MuonSchemeType::rank` (a scope rank, `SIZE_MAX` by default in
  `scheme_type_allocate`) and the `scheme`/`outer` union: removed. A scheme's
  `rank` is the header's.
- `scheme_free_rank`: the walk that marks each scheme's variables in their
  charge-0 cursors to tell bound from free. Removed; a scheme's rank is the max
  of its matter's and bounds', at construction.
- `MuonType::newrank`: renamed `rank`.
- `MuonInstanceType::open_scheme`: became `site`.
- `scheme_rank()` (`source/engine/type.h`): removed.

## Users of the old types: not done

- `source/standard.c`: builds its scheme with `scheme_type_allocate(engine,
  NULL, 1)` and `muon_variable_type`. Becomes `muon_scheme_type` over
  `Bound(0, 0)`.
- `reduce_type` (`reduce.c`): its `MUON_VARIABLE_TYPE` case, and its
  `newrank` comparison in `reduce_implicit_type`.

## Inductor (`source/inductor/`): not done

- `Inductor::open_scheme` (`common.h`), and each `scheme_rank()` call, which
  no longer exists: becomes `size_t rank`.
- `scheme_sign_continue` (`node.c`): ranks a `∀` expression's sign as a scope
  (`outer`, `rank + 1`) when it's allocated. `scheme_sign_return` tells a
  nested sign from an outermost one by `rank == SIZE_MAX`.
- `scheme_expr_next` and `scheme_expr_return` (`node.c`): open and close the
  sign as `open_scheme`. Replaced by opening the sign into skolem types at
  `rank + 1`.
- `extrude` (`induce.c`): rebuilds a scheme with fresh variables, mapping its
  variables through a stack of `Frame`s, and leaves an outermost scheme alone
  (`frame == NULL`). Replaced by extruding a scheme like a core type, with one
  global memo.
- `substitute` (`scheme.c`): rebuilds each nested sign so it can find its new
  parent. Replaced by `scheme_open`.
- `coerce` asserts its target is never a scheme: M <: P and P <: P are new.

## Why SIZE_MAX had to go

It's sound only because of polarity: an outermost scheme is a target only in
its own body check, and only inner schemes appear in negative positions.
Anything that makes an outermost scheme a target (P <: P, coercions,
existentials) breaks that silently. And `scheme_free_rank` can't tell a
variable bound by the walked scheme from one bound by an enclosing nested
sign, both at `SIZE_MAX`, which is why it marks cursors.

`extrusion.md` still describes the `SIZE_MAX` rule.
