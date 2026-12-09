# TODO

## Ranks

A scope is a `∀` expression's scheme while its body is open
(`Inductor.open_scheme`), or `NULL` for the static scope. Why comparing scope
ranks is safe is in the comment on `open_scheme` (`source/inductor/common.h`).

Every interaction between types happens along a path, and every path carries a
rank: a scope. Subtyping is a relation at a rank, `S <: T` at `L`, never
between two bare types. Implement this invariant:

- **Recording.** A path generated from syntax takes the scope it was generated
  in. A path composed through an implicit type takes the minimum of its parts'
  ranks and that type's scope. A path from an implicit type back to itself
  lowers its scope to the path's rank: anything passing through it can go
  around that loop.
- **Propagation.** Everything derived from a path is at that path's rank:
  decomposition and bounds. Instantiation is the exception: see
  `instantiation.md`.
- **One edge, many paths.** An edge's rank is the minimum over all the paths
  it summarizes. Ranks only go down. When one does, everything derived from
  the edge is derived again at the new rank. The result doesn't depend on the
  order the paths arrive in.

Any interaction may decide by the rank. The only consumer so far is variable
decay.

### Lowering

Edges carry a rank and `type_restrain` takes one. What's left: the early
return becomes "if the edge exists at the same or a lower rank, return".
Otherwise lower it and derive everything from it again.

`S == T` doesn't prove `S <: T`: interned types are pointer-equal, but a
variable inside may not be visible at the rank.

### Variable decay

Along a path whose rank can't see a variable, read the variable as its
bounds. In practice: `V <: V` holds only at a rank that can see `V`;
otherwise it's `ub(V) <: lb(V)`. Against anything else, `V` is compared
through its bounds either way.

`V` is visible along an edge of rank `r` iff `V`'s binder's rank is at most
`r`:

- In its own body, a `∀` expression's variable is visible.
- Outside it, the binder's rank is greater than the edge's, so the variable
  decays.
- A `∀` sign's variable has infinite rank, so it always decays: that's the
  M <: P rule (`M <: ∀b. N` means `M <: N` with `b` read as its bounds). The
  binder pairs of P <: P are the one exception.

Variables are all the same `MuonVariableType`; nothing marks them.

### Instantiation

The design is in `instantiation.md`. In short, for `S <: Instance(T)` at rank
`L`, with `O` the rank of `Instance(T)`'s open scheme:

- `S`'s own variables become fresh implicit types in `Instance(T)`'s open
  scheme.
- A hole whose rank is greater than `L` is extruded, with a link at `L`.
- A free variable whose scope's rank is greater than `L` is replaced by its
  decayed bound.
- `S′ <: T` and `lb′ <: β <: ub′` are derived at `O`.

Building is pure type construction and never calls `type_restrain`, except for
the extrusion links. Today the only edges `scheme_instance` creates are the
bound constraints (`source/inductor/scheme.c`): move them out of it.

The result is stored on the `S ⇒ Instance(T)` rule: fresh types aren't
interned, so instantiating again would make unrelated ones. Lowering reuses
the stored result unless a free variable's or hole's scope rank lies between
the old and new rank; then it builds and derives another one, keeping the
first.

Also pass the incoming edge's reason to the bound constraints instead of
`NULL`.

### Instantiation rebuilds a nested sign only if it changed

Visibility doesn't read a `∀` sign's parent or rank, so `substitute`
(`source/inductor/scheme.c`) only has to rebuild a nested sign when something
inside it changes, as for core types. Today it rebuilds every one (there's a
TODO there).

### Coalescing ignores ranks

An edge can be deeper than one of its endpoints: in the recursive-hole example,
`a ⇒ h` is at the body's rank, while `h` is in the enclosing scope. Reading
`h`'s bounds must decay `a`. `reduce_implicit_type` needs to read bounds at the
type's own scope.
