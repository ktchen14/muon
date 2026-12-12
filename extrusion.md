# Eager extrusion

Ranks live on vertices, not edges. When a type moves into an implicit type or
an `Instance` of lower rank, it's extruded to that rank.

## Rank

A rank is a scope's depth; the static scope is 0. Every type has one:

- an implicit type: the rank of the scope it's created in, assigned at creation;
- an `Instance`: the rank of its `open_scheme` at creation, lowered by
  extrusion;
- a variable: the rank of the scope its scheme opens;
- a core, join or meet type: the deepest rank of its components, or 0;
- a scheme type: the deepest rank of its free variables and implicit types,
  excluding variables bound by it or by a scheme nested in it, or 0.

A scheme type's rank isn't the rank of the scope it opens: `id = ∀(t: t -> t) …`
opens scope 1 and has rank 0. The scheme's current `rank` field is the latter,
and should be renamed so that `rank` means the same thing on every type.

### A scheme's scope rank is fixed at allocation

- The sign of a `∀` expression opens `rank(O) + 1` and gets `outer = O` when
  it's allocated in `scheme_sign_continue`, where `O` is the open scheme.
- Every other sign opens `SIZE_MAX`, and so does every scheme rebuilt by
  instantiation or extrusion.

A sign that's never opened must keep `SIZE_MAX`, so that its variables decay
whenever M <: P exposes them.

`sign-rank.md` proposes replacing `SIZE_MAX` with a rank on a separate sign
branch.

## Extrusion

`extrude(τ, r, pol)` returns `τ` if `rank(τ) ≤ r`. Otherwise it rebuilds `τ`,
entering only components above `r`:

- an implicit type: its copy at `r`;
- a variable: `ub(V)` in positive position, `lb(V)` in negative position,
  extruded the same way;
- a core, join or meet type: rebuilt from its extruded components, flipping the
  polarity by variance;
- a scheme type: rebuilt with fresh variables;
- an `Instance`: the same matter and `open_scheme`, with rank `r`.

It happens only when a type moves into an implicit type or an `Instance`:

- `τ ⇒ ξ` with `rank(τ) > rank(ξ)`: restrain `extrude(τ, rank(ξ), +) ⇒ ξ`;
- `ξ ⇒ τ` with `rank(τ) > rank(ξ)`: restrain `ξ ⇒ extrude(τ, rank(ξ), −)`.

Between two other types, it never happens: decomposing reaches the same result,
because extrusion distributes over components and a variable meeting anything
but itself decays anyway.

### Copies

A copy of an implicit type `ξ` at `r` is a fresh implicit type at `r`, linked
`ξ ⇒ U` if positive and `N ⇒ ξ` if negative.

Each extruded implicit type, scheme type or `Instance` records its root, the
original type it was extruded from. Extruding a copy extrudes its root, and the
link is always from the root, so links never chain. Core, join and meet types
don't need a root: they're interned.

One global memo, keyed on (root, rank, polarity).

Positive and negative copies of the same root are separate types. This is
exact: a positive occurrence only lets values out of `ξ`, and a negative one
only lets them in.

## Instance types

An `Instance(T)` is a use site, never a component of another type. Besides its
rank, it has the rank of its `open_scheme`, which never changes. Instantiation
creates its fresh implicit types there. A scheme that reaches it is extruded
to its rank, then instantiated at its `open_scheme`. Its dual, for
existentials, works the same way.

In C, `id`'s definition (rank 0) reaches a site at rank 1: the `Instance` is
extruded to rank 0, which leaves `id`'s scheme unchanged, and the fresh
variable is created at 1, where `u` is visible.

## Restrain

`type_restrain(S, T)` restrains `S <: T`. Bounds move only through recursive
calls to it.

1. Extrude: if `T` is an implicit type or an `Instance` and
   `rank(S) > rank(T)`, replace `S` with `extrude(S, rank(T), +)`; if `S` is
   one and `rank(T) > rank(S)`, replace `T` with `extrude(T, rank(S), −)`.
2. If `S == T`, return.
3. If the edge `S ⇒ T` exists, return. Otherwise insert it.
4. Derive, counting an `Instance` as concrete:
   - concrete ⇒ implicit: `type_restrain(S, y)` for every successor `y` of `T`;
   - implicit ⇒ concrete: `type_restrain(x, T)` for every predecessor `x` of
     `S`;
   - implicit ⇒ implicit: `type_restrain(x, T)` for every concrete predecessor
     `x` of `S`, and `type_restrain(S, y)` for every concrete successor `y` of
     `T`;
   - concrete ⇒ concrete: decompose:
     - a variable against anything but itself decays: `ub(V) <: T` on the
       left, `S <: lb(V)` on the right;
     - `⊤` and `⊥` mismatch;
     - joins and meets split into their members;
     - an `Instance` target: if `S` is a scheme, instantiate it at the
       `open_scheme` and restrain the result to the matter; otherwise restrain
       `S` to the matter;
     - a scheme source against anything else: mismatch;
     - core ⇒ core: match tags, recurse into members with variance.

Extrusion never restrains. A positive copy `U` of `ξ` gets the link `ξ ⇒ U`
and `extrude(x, r, +) ⇒ U` for each concrete predecessor `x` of `ξ`, all
inserted directly: `U` has no successors yet, so nothing follows from them. A
bound that reaches `ξ` later moves into `U` along the link. A negative copy is
the mirror.

Every call either finds an edge or inserts one, and extrusion is memoized, so
this terminates.

## Principle

Whatever moves into a vertex is extruded to that vertex's rank.

A closure edge `a ⇒ c` built through `b` moves things from `a` to `c` without
moving them into `b`. It's allowed only where that wouldn't change anything:
when `a`, `b` and `c` have the same rank.

There's no invariant on the shape of the graph; each movement and each shortcut
has to follow these rules.

## Optimizations

### Extrude to the lowest rank with the same meaning

`extrude(τ, r)` gives the same result for every rank in `[Z, r]`, where
`Z = rank(extrude(τ, r))`. After computing it, store the result in the memo for
each rank in `[Z, r]`.

A copy of an implicit type stays at `r`: its root can still gain bounds between
`Z` and `r`. So `Z = r` whenever the result contains a copy, and this only
helps when what's above `Z` is variables. It matters most for scheme types,
which are rebuilt with fresh variables and so aren't shared by interning.
