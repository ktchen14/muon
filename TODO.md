# TODO

## Levels

A scope is a `∀` expression's scheme while its body is open
(`Inductor.open_scheme`), or `NULL` for the static scope. Why comparing scope
ranks is safe is in the comment on `open_scheme` (`source/inductor/common.h`).

Every interaction between types happens along a path, and every path carries a
level: a scope. Subtyping is a relation at a level, `S <: T` at `L`, never
between two bare types. Implement this invariant:

- **Recording.** A path generated from syntax takes the scope it was generated
  in. A path composed through an implicit type takes the minimum of its parts'
  levels and that type's scope.
- **Propagation.** Everything derived from a path is at that path's level:
  decomposition, bounds, instantiation.
- **One edge, many paths.** An edge's level is the minimum over all the paths
  it summarizes. Levels only go down. When one does, everything derived from
  the edge is derived again at the new level. The result doesn't depend on the
  order the paths arrive in.

Any interaction may decide by the level. The only consumer so far is variable
decay.

### Store a level on each edge

Each `Rule` gets a level: a scope, as a `MuonSchemeType *` (`NULL` for
static), compared by `scheme_rank`. Levels are only ever compared with other
scopes or with a variable's binder; why that's safe is in the comment on
`Inductor.open_scheme` (`source/inductor/common.h`).

### `type_restrain` takes the level

Every call states its level; none reads `inductor->open_scheme`. A restrain
can run long after the code that generated it was induced, while the inductor
is in an unrelated scope.

- `node_restrain`: `inductor->open_scheme`, the scope the constraint is
  generated in. Each `node_restrain` runs while its node's scope is open; when
  a construct closes a scope, restrain before closing it, as
  `scheme_expr_return` does.
- Composition through an implicit type: the minimum of the two edges' levels
  and that type's scope. This includes the closure's insertions, which
  currently bypass `type_restrain` through `rule_insert`.
- Everything else derived from an edge (decomposition, a variable against its
  bound, instantiation's `matter′ ⇒ T` and bound constraints): that edge's
  level.

The early return becomes: if the edge exists at the same or a lower level,
return. Otherwise lower it and derive everything from it again.

`S == T` doesn't prove `S <: T`: interned types are pointer-equal, but a
variable inside may not be visible at the level.

### Variable decay

Along a path whose level can't see a variable, read the variable as its
bounds. In practice: `V <: V` holds only at a level that can see `V`;
otherwise it's `ub(V) <: lb(V)`. Against anything else, `V` is compared
through its bounds either way.

`V` is visible at `L` iff `rank(binder of V) ≤ scheme_rank(L)`:

- In its own body, a `∀` expression's variable is visible.
- Outside it, the binder's rank is deeper than the level, so the variable
  decays.
- A `∀` sign's variable has infinite rank, so it always decays: that's the
  M <: P rule (`M <: ∀b. N` means `M <: N` with `b` read as its bounds). The
  binder pairs of P <: P are the one exception.

Variables are all the same `MuonVariableType`; nothing marks them.

### Instantiation

`S <: Instance(T)` at level `L`:

1. Look up the instantiation of `S` at this site, keyed by
   `(S, Instance(T))`. If there is none, instantiate `S`: create the fresh
   variables at the site's scope (the `Instance(T)`'s `open_scheme`), since that's
   the scope the instantiation runs in, and substitute into the matter and the
   bounds. Store the result.
2. The result is `matter′`, with substituted bounds `lb′` and `ub′`.
3. Restrain `matter′ <: T` and `lb′ <: β <: ub′` at `L`.

Step 1 is pure type construction and never calls `type_restrain`; holes
included, since an implicit type is shared, never copied. Today the only edges
`scheme_instance` creates are the bound constraints (`source/inductor/scheme.c`);
move them out of it, into step 3. So every edge an instantiation gives rise to
is in step 3, at `L`.

Only fresh variables are created at the site. Everything read from `S`, matter
and bounds alike, is read at `L`. Bounds are part of `S`'s contents, as the
encoding `∀(L <: a <: U) M ≈ ∀a. (L -> a) -> (a -> U) -> M` shows. Bound edges
at the site's level would break the invariant: when `S` escaped from a sibling
scope, the site can't see the variables in its bounds, so those edges would
have a level that can't see their own endpoints.

Lowering `S ⇒ Instance(T)` repeats only step 3, with the stored types. The
fresh variables don't depend on the level, so deriving again reuses them;
instantiating again would make unrelated ones. Decomposition gets this from
interning, but fresh variables and rebuilt nested signs aren't interned, so
the instantiation's result must be kept: store it on the `S ⇒ Instance(T)`
rule.

Also pass the incoming edge's reason to the bound constraints instead of
`NULL`.

### Instantiation rebuilds a nested sign only if it changed

Visibility doesn't read a `∀` sign's parent or rank, so `substitute`
(`source/inductor/scheme.c`) only has to rebuild a nested sign when something
inside it changes, as for core types. Today it rebuilds every one (there's a
TODO there).

### Coalescing ignores levels

An edge can be deeper than one of its endpoints: in the recursive-hole example,
`a ⇒ h` is at the body's level, while `h` is in the enclosing scope. Reading
`h`'s bounds must decay `a`. `reduce_implicit_type` needs to read bounds at the
type's own scope.
