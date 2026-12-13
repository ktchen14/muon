# Bound variables

This supersedes `sign-rank.md`, which now only lists what to undo, and what
of it is done. A variable
inside a scheme and a variable that the body of a `∀` is checked against are
different things, and today one type plays both roles. A bound occurrence has
no scope of its own: it means "the binder's i-th variable". Giving it an
identity and a scope forces the scheme to be a scope too, with a rank of its
own, which is where the walk, the rebuilds and the special comparison rules
came from.

So the two are split, in the locally nameless style:

- A **bound type** `Bound(depth, index)` is an occurrence of a scheme's
  variable inside it: the `index`-th variable of the scheme `depth` binders
  out. It has no identity and no scope.
- A **skolem type** `ρ` is a fresh atom, made when a scheme is opened, at the
  rank of the scope it's opened in.

Only skolem types and implicit types ever meet anything. A scheme is an ordinary
structural type: interned, and with a `rank` computed at construction like a
core type's.

## Status

Done: the types in `header/muon/engine/type.h` and `source/engine/type.c`, as
under C types below.

Not done: everything that uses them, so the build is broken until it is. That's
`scheme_open`, the ∀ expression, instantiation, M <: P, P <: P, extrusion,
decay, coercions, the sign check for bounds, the opening table and the
`Inductor` changes, and porting `source/standard.c` and the reductor.

## Rank

A rank is the depth of a scope; the static scope is 0. A scope is opened by an
opening (below), and ranks are enough to identify scopes: openings are strictly
nested, and extrusion only compares ranks on the chain of open scopes. Schemes
aren't scopes.

Every type has two numbers, computed when it's constructed and never changed:

| Type                       | `rank`                          | `rise`                             |
|----------------------------|---------------------------------|------------------------------------|
| bound type                 | 0                               | `depth + 1`                        |
| implicit type, skolem type | its rank                        | 0                                  |
| `Instance`                 | its rank, lowered by extrusion  | 0                                  |
| core, join, meet           | max of its members, or 0        | max of its members, or 0           |
| scheme                     | max of its matter and bounds    | `max(0, max(matter, bounds) - 1)`  |

`rank` is the deepest rank of what's free in a type: holes, skolem types
from enclosing openings, implicit types put there by instantiation, and
extrusion copies. A bound type contributes nothing, so a scheme never has to
exclude its own variables, and no walk is needed.

`rise` is the furthest binder out from the type that a bound type in it points
at, counting the innermost binder around it as 1; 0 means closed. It's the
same shape as `rank`, but relative instead of absolute: `rank` counts open
scopes from the root, `rise` counts binders from the type outward. They can't
be merged: giving bound types absolute depths is the old design.

Neither field is stale: an implicit type's and a skolem type's ranks are fixed,
and the one type extrusion lowers, `Instance`, is never a component.

### The invariant

> A type with `rise > 0` exists only inside a closed scheme's matter or
> bounds. It never reaches `type_restrain`, and is never the root of
> `extrude` or `scheme_open`.

Schemes are only ever opened from the outside in: every way into a scheme's
matter that compares it with something (a ∀ expression, instantiation, M <: P,
P <: P) opens the scheme first, and by then its nested schemes are closed.
The walks that pass through a scheme's matter without opening it, `extrude`
and `scheme_open` themselves, rebuild what they pass through and never compare
it, and bound types they reach are left alone (or, in `scheme_open`, replaced).
So a nested scheme with a bound type that points past it is never opened on its
own, and such bound types never meet anything.

A finished sign is closed, since the detector resolves every name to a binder
inside it. Opening a closed scheme replaces every occurrence of its own
variables, so the result is closed. Extrusion never creates or removes bound
types. So this is an assertion, not a check: `assert(type->rise == 0)` at the
top of `type_restrain`, and at the roots of `extrude` and `scheme_open`.

`rise` is only needed for the assertion and for a shortcut in opening; it
could be dropped in favor of a debug-only walk.

## Opening

`scheme_open(S, argv)` substitutes `argv[i]` for each occurrence of `S`'s
`i`-th variable in its matter and bounds. It walks with `n`, the number of
binders crossed so far, starting at 0:

- `Bound(d, i)` with `d == n` points at `S`: replace it with `argv[i]`.
- `Bound(d, i)` with `d < n` is bound by a nested scheme: keep it.
- A subtree with `rise <= n` contains nothing that points at `S`: return it
  unchanged without walking it.

Only one binder is opened at a time and what's substituted is atoms, never
terms with bound types, so indices are never shifted. Only the paths to the
occurrences are rebuilt; the rest is shared through interning.

It's used two ways:

- **opening** proper: `argv` is fresh skolem types at a new rank;
- **instantiation**: `argv` is fresh implicit types at the use site.

## A ∀ expression

`∀(u: Σ) body`, in a scope at rank `r`:

1. **Build the sign** at `r`. The detector resolves each `u` to
   `Bound(depth, index)`, where `depth` counts the nested signs between the
   occurrence and its binder. Each hole `*` is a fresh implicit type at `r`.
   The result is a closed, interned `S = ∀(u). M`, with `rank(S) <= r`.
2. **Enter a scope** at `r + 1`.
3. **Open `S`**: a skolem type `ρᵢ` at `r + 1` for each variable, and
   `M' = scheme_open(S, ρ)`. Record `ρ` for the node in the opening table. If
   the body can name `u`, it resolves to `ρ_u`.
4. **Infer the body** at `r + 1`, with type `B`. Its implicit types are at
   `r + 1`.
5. **Restrain `B <: M'`.**
6. **Leave the scope**, back to `r`. Inference adds nothing more at `r + 1`,
   but the edges stay for the reductor.
7. **The expression's type is `S`.**

In step 5 the ordinary rules apply: `ρ` meeting an implicit type at `r + 1` is
an edge, so the body's own variables may take it; `ρ` meeting an implicit type
below `r + 1` is extruded and decays; `ρ` meeting a concrete type decays. The
validity cases fall out without checks:

- `∀(u: u -> u) lambda x = 1`: `Integer <: ρ_u` decays to `Integer <: ⊥`, an
  error.
- `∀(u: u -> *) lambda x = x`: `ρ_u` reaches the hole at `r`, is extruded and
  decays to `⊤`. The hole is `⊤`, which mentions no `u`.
- `∀(u: u -> u) g`, `g` monomorphic: `g`'s implicit types are at `<= r`, so
  `ρ_u` decays when it meets them, an error.

### Example

`id = ∀(t: t -> t) lambda x = x` at `r = 0`:

1. `S = ∀(t). Bound(0,0) -> Bound(0,0)`, with `rank` 0.
2. Enter rank 1.
3. `M' = ρ_t -> ρ_t`, with `ρ_t` at 1.
4. `B = α -> α`, with `α` at 1.
5. `ρ_t <: α` and `α <: ρ_t`, both at 1: fine.
6. Leave rank 1.
7. `id : S`.

### Example: a monomorphic callee

```
foo = lambda c -> ...                     -- foo : γ -> φ, both at 0
bar = ∀(b: b -> X) lambda d = foo(d)
```

Opening gives `ρ_b -> X'` at 1; the body is `δ -> ε` at 1, with `δ <: γ` and
`φ <: ε`. Then `ρ_b <: δ` gives `ρ_b <: γ`; `γ` is at 0, so `ρ_b` is extruded
at positive charge and decays: `⊤ <: γ`. `foo` must accept anything, as it
must, since `b` can be anything. If `X` is `b`, `φ <: ρ_b` decays to
`φ <: ⊥`: a monomorphic `foo` can't produce a `b`. If `X` is `*`, its hole at 0
takes `φ`.

## Nested schemes

`∀(a: (∀(b: a -> b)) -> a)`:

- The inner scheme is `N = ∀(b). Bound(1,0) -> Bound(0,0)`, with `rank` 0
  and `rise` 1: its `a` points one binder past it. That's fine, since `N`
  exists only inside `S` until `S` is opened.
- `S = ∀(a). N -> Bound(0,0)` is closed.
- Opening `S` with `ρ_a` turns `N` into `N' = ∀(b). ρ_a -> Bound(0,0)`, closed,
  with `rank` `r + 1`.

From there `N'` is an ordinary scheme whose free parts are skolem types: it can
meet implicit types, be instantiated, be the target of M <: P (opened at the
current rank `+ 1`, on the same chain as `ρ_a`), or be extruded.

### Example: a scheme with a free skolem type decays

```
k = ∀(a: (∀(b: b -> a)) -> *) lambda f = f
```

1. `S = ∀(a). N -> η`, where `N = ∀(b). Bound(0,0) -> Bound(1,0)` and the
   hole `η` is at 0.
2. Opening at 1 gives `N' = ∀(b). Bound(0,0) -> ρ_a`, with `rank` 1.
3. The body is `φ -> φ` at 1.
4. `N' <: φ` is an edge. `φ <: η` gives `N' <: η`, and `η` is at 0, so `N'` is
   extruded to 0 at positive charge: `ρ_a`, covariant, decays to `⊤`;
   `Bound(0,0)` is untouched. The result `∀(b). Bound(0,0) -> ⊤` is interned,
   closed, at `rank` 0, and cached under `(N', 0, +)`.
5. `k : ∀(a). (∀(b). b -> a) -> ∀(b). b -> ⊤`.

There are no fresh variables, no frame, and no re-ranking.

## Comparisons that involve a scheme

### Instantiation

A scheme reaching an `Instance` is instantiated with fresh implicit types
`αᵢ` at the `Instance`'s site, and the result restrained to the matter. With
bounds, also `Lᵢ[α] <: αᵢ` and `αᵢ <: Uᵢ[α]`.

### M <: P

Open `P` at the current rank `+ 1`, and compare `M` with the result. `P`'s
skolem types decay whenever they meet anything in `M`, through the ordinary
rules. With `P = ∀(a: a -> a)`:

```
(lambda x = x) ∷ ∀(a: a -> a)     -- α -> α <: ρ -> ρ, ρ decays: fails
```

### P <: P

`S <: T`, with variables matched by name: every variable of `S` must match one
of `T`; a variable of `T` may stay unmatched.

1. Open both at the current rank `+ 1`. Matched variables share one skolem
   type, which carries `T`'s bounds; an unmatched variable of `T` gets its own.
2. With bounds, for each match `a ↦ b`: `L_a[ρ] <: L_b[ρ]` and
   `U_b[ρ] <: U_a[ρ]`. `T`'s range must fit in `S`'s.
3. Compare the matters.

Skolem types have identities, so shadowing can't confuse the match, and no stack
of matched pairs is needed. Nested schemes are compared the same way at the
next rank.

Names are part of a scheme's intern key, since matching is by name:
`∀(a). a -> a` and `∀(b). b -> b` are distinct types. Pointer equality is a
fast path only for identically named schemes.

## Extrusion

`extrude(τ, R, charge)` returns `τ` if `rank(τ) <= R`. Otherwise:

- an implicit type: its copy at `R`;
- a skolem type: decays, to its `meet` at positive charge and its `join` at
  negative charge, extruded the same way;
- a core, join or meet type: rebuilt from its extruded members, flipping the
  charge by variance;
- a scheme: rebuilt from its extruded matter and bounds. Bound types are left
  alone;
- an `Instance`: the same, with rank `R`.

A scheme is extruded exactly like a core type. Its result depends only on
`(τ, R, charge)`, never on a frame, so there's one global memo keyed
`(root, R, charge)`.

## Bounds on variables

A binder entry is `(name, join, meet)`. The bounds may mention the scheme's own
variables as `Bound(0, j)`, and enclosing schemes' variables at greater depth.

Muon has no recursive types, so a variable's bounds can't mention it under a
type constructor, through any chain of its siblings' bounds: `∀(a <: Ord a)`
is rejected. The sign check rejects a cycle in the graph from each variable to
the variables its bounds mention under a constructor.

A cycle through bare variables, outside any constructor, is fine:
`∀(a <: b, b <: a)` just makes `a` and `b` equivalent.

Opening allocates every `ρ` first, then builds the bounds with
`scheme_open`, then sets them and activates each `ρ`, so bounds can mention
any other `ρ` of the opening. A skolem type's rank is still its
opening's: everything free in its bounds is at or below it.

### Decay terminates

Decaying `ρ` at positive charge replaces it with its `meet`; at negative
charge, with its `join`. A sibling that appears bare in that bound, outside any
constructor (directly, or as a member of a join or meet), is at the same rank
as `ρ`, so it decays too, at the same charge. So decay follows bare siblings
with a visited set, and a revisit contributes the identity: `⊤` in a meet,
`⊥` in a join. With `∀(a <: b, b <: a)`, `a` and `b` both decay to `⊤` at
positive charge.

That's exact, not an approximation: every skolem type in a cycle of bare
siblings decays to the same type, the meet (or join) of the cycle's other
bounds. So the walk through bare siblings is one step, memoized only at its
root, and the result doesn't depend on where the decay started.

A sibling under a constructor decays by ordinary extrusion. Those references
are acyclic, and a skolem type from an enclosing opening can't mention this
opening's, so decay terminates and the single memo needs no context.

Only extrusion needs the walk. When a skolem type meets a concrete type in
`type_restrain`, it decays one step to its bound, and the edge memo stops the
cycle there. A skolem type keeps its bounds as written: replacing them with the
decayed ones would lose `ρ_a <: ρ_b`.

## Coercions

The body check of a ∀ expression yields a coercion `B ⇒ M'`. The expression's
value is

```
body : B  ──[B ⇒ M']──▶  M'  ──[Λρ]──▶  S
```

`Λρ`, **generalization**, abstracts over the opening's skolem types; its
witness is the node's `ρ` vector from the opening table. It's the mirror of
**instantiation**, `S ──[instance α]──▶ scheme_open(S, α)`, like a type lambda
and a type application.

**Decay** is the coercion from a skolem type to its bound, the counterpart of
what extrusion does to it. In `bar` above, `d` reaches `foo` along
`ρ_b ⇒ ⊤ ⇒ γ`. The mirror, `⊥ ⇒ ρ`, never carries a value.

Extrusion records a structural witness for each edge it inserts: a variance
coercion over a core type's members, and for a scheme a P <: P witness,

```
Λβ. (variance over the matter, with decays) ∘ instance β
```

Under a uniform representation, generalization, instantiation and decay are
the identity. With dictionaries or sizes per variable, `Λρ` takes one parameter
per `ρ`, `instance α` passes each `α`'s solution, and decay to `⊤` boxes using
`ρ`'s dictionary, which is in scope because `Λρ` abstracts over it.

## C types

### MuonType

```c
typedef const struct MuonType {
  MuonTypeTag tag : sizeof(MuonTypeTag) * CHAR_BIT - 1;
  _Bool explicit : 1;
  const MuonEngine *engine;
  size_t id;

  /// The deepest rank of what's free in this type: for an implicit type, a
  /// skolem type or an instantiation site, its own rank
  size_t rank;

  /// The furthest binder out from this type that a bound type in it points
  /// at, counting the innermost binder around it as 1, or 0 if it's closed
  size_t rise;
} MuonType;
```

### MuonBoundType (new)

```c
typedef const struct MuonBoundType {
  MUON_TYPE_HEADER;
  size_t index;
} MuonBoundType;
```

Interned. Its depth isn't stored: it's `rise - 1`, so `Bound(depth, index)`
is `muon_bound_type(engine, depth + 1, index)`.

### MuonSkolemType (was MuonVariableType)

```c
/// A skolem: a fresh rigid variable, made by opening a scheme
typedef const struct MuonSkolemType {
  MUON_TYPE_HEADER;
  MuonName *name;
  MuonType *join;
  MuonType *meet;
} MuonSkolemType;
```

No `scheme` pointer. Fresh at every opening, not interned. Built with
`skolem_type_allocate(engine, name, rank)`, which leaves `join` and `meet` to
be set, and `skolem_type_activate`, which asserts they're closed and at or
below its rank.

A skolem type is `explicit` and has its id from allocation, since its bounds
may mention a sibling that isn't activated yet. It's an atom that's its own
solution whatever its bounds.

### MuonSchemeType

```c
/// A binder in a scheme type
typedef struct MuonBinder {
  MuonName *name;
  MuonType *join; ///< Its lower bound, which may mention bound types
  MuonType *meet; ///< Its upper bound, which may mention bound types
} MuonBinder;

typedef const struct MuonSchemeType {
  MUON_TYPE_HEADER;
  MuonType *matter;
  size_t argc;
  MuonBinder argv[] MUON_HINT(counted_by(argc));
} MuonSchemeType;
```

No scope rank, `scheme` or `outer`; its `rank` is the header's. Interned on
its matter and its binders, names included. Built with
`scheme_type_allocate(engine, argc)` and `scheme_type_activate`, or with
`muon_scheme_type`.

### MuonInstanceType

`MuonSchemeType *open_scheme` becomes:

```c
  size_t site; ///< The rank to instantiate into
```

Its header's `rank` is given apart from `site`: it's `site` where it's made,
and extrusion makes a copy with the same `site` at a lower `rank`.

### MUON_EACH_TYPE

`VariableType` becomes `SkolemType`; `BoundType` is added.

### Inductor

- `MuonSchemeType *open_scheme` becomes `size_t rank`, the rank of the open
  scope; `scheme_rank()` goes away.
- An opening table maps each ∀ node to its `MuonSkolemType *` vector.
- The extrusion memo is one global map keyed `(root, R, charge)`.

### Functions

- `muon_bound_type(engine, rise, index)`.
- `muon_scheme_type(engine, matter, argc, argv)`.
- `muon_instance_type(engine, rank, site, matter)`.
- `scheme_open(inductor, scheme, argv)`, replacing `substitute`.

### Coercion kinds

- generalize: a ∀ node's `ρ` vector;
- decay: a skolem type to its `join` or `meet`.

## What goes away

- `scheme_free_rank` and its DAG concern.
- Ranks of schemes and of rebuilt images.
- Rebuilding a scheme to move it in rank.
- The local extrusion maps and the frame.
- The rule that `coerce`'s sides are on one chain of scopes: skolem types are
  only made by openings on the current chain, so it holds automatically.
- P <: P's `k`, its rebuild of the lower side, its stack of matched pairs and
  its shadowing caveat.

## Costs

- Every opening substitutes: ∀ expressions, M <: P and P <: P, besides
  instantiation, which already did. Linear in the paths that change.
- Two numbers per type.
- A type with bound types that point past it can't be printed without its
  binders' names. `muon_type_debug` takes the chain of schemes around the type
  in `MuonTypeDebugArgs::scheme`, and prints a bound type whose binder isn't in
  it as `^depth.index`.
- The opening table, and witnesses recorded by extrusion.

## Open questions

- Whether matching by name in P <: P is too strict for some uses.
