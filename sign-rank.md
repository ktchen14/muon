# Ranks for schemes

This replaces the `SIZE_MAX` rank of nested signs and rebuilt schemes. Every
scheme gets an ordinary rank, and comparisons that involve a scheme's variables
are arranged so that ranks stay meaningful.

## The rule

Scopes form a tree, and a rank is a depth in it. A rank comparison only means
"is an ancestor of" between scopes on one chain. So:

> Whenever `coerce(A, B)` is called, the scope of `A` is an ancestor of the
> scope of `B`, or the other way around.

Monotypes follow it for free: everything a comparison sees lives in the chain
of open scopes, since what leaves a closed scope is extruded out of it.
Polytypes bring their own scope, their binder, and two binders can be siblings:

```
lambda x: forall(a in forall(b in a -> b)) =
  x: forall(a in forall(b in a -> b))
```

So a scheme's variables never meet anything directly: every comparison that
involves them first puts them where the rule holds.

## newrank

`newrank(τ)` is the rank at which `τ` can move into an extrusionary type
unchanged. An extrusionary type is an implicit type or an `Instance`; when a
type meets one at rank `R` and its `newrank` is above `R`, it's extruded to
`R`.

| Type                      | `newrank`                                          |
|---------------------------|----------------------------------------------------|
| implicit type, `Instance` | its extruding rank `R`                             |
| core, join, meet          | the greatest `newrank` of its members              |
| variable                  | its scheme's rank                                  |
| scheme                    | the greatest `newrank` of what's free in it, or 0  |

## Ranks of schemes

Each `∀` adds 1 to the rank of the scope it's in, with one counter:

| Scheme                             | Rank                                  |
|------------------------------------|---------------------------------------|
| sign of a `∀` expression           | the open scope's rank + 1             |
| any other sign (a cast's, say)     | the open scope's rank + 1             |
| scheme nested in a sign            | its parent's rank + 1                 |
| image rebuilt by extrusion to `R`  | `R + 1`; nested images one deeper     |
| image rebuilt by instantiation     | the open scope's rank + 1; nested one deeper |
| image rebuilt by P <: P            | `k` (below); nested one deeper        |

A hole (`*`) is still created in the open scope, at its rank
(`implicit_sign_return`), so in the sign of a scheme at `r` it's at `r - 1`.

The invariant this keeps: **what's free in a scheme is below its rank.** Free
variables belong to enclosing schemes, holes are in the open scope, and an
image's free parts are at or below the rank it was rebuilt for.

## scheme_free_rank

By the invariant, a variable at a scheme's rank or deeper that appears in it is
bound by it or by a scheme nested in it. Implicit types and `Instance`s are
never bound. Walking from a scheme at rank `r`, for each type reached:

1. `newrank <= result`: skip it.
2. `newrank < r`: everything in it is free; take its `newrank`.
3. an implicit type or `Instance`: take its `newrank`.
4. a variable: it's bound; skip it.
5. a core, join, meet or scheme type: enter it.

No marking, no clearing. A scheme's `newrank` is then below its rank.

Equivalently, a variable reached in the walk is bound exactly when its scheme
is on the walk's stack, i.e. its scheme's charge-0 cursor isn't empty (and its
scheme isn't `NULL`).

Today the walk can't go exponential: a sign is written out in full, there are
no type aliases, variables have no written bounds, and rebuilding replaces
leaves with leaves. If bounds that mention other variables are added, a
decaying variable can turn into a DAG with exponentially many paths; then the
walk needs a visit stamp (an epoch in `TypeHeader`), and `extrude` needs to
cache composites (below).

## Comparisons that involve a scheme

### A ∀ expression

For `S` at rank `r`:

1. Induce the sign.
2. Induce the body, at `r`.
3. Extrude the body's type to `r` (normally a no-op).
4. Compare it with `S`'s matter. `S`'s variables are rigid at `r`, and the
   body's implicits at `r`, which are in `S`'s scope, may take them.

### M <: P

Extrude `P`'s matter at negative charge, to any rank in `[newrank(P), p - 1]`
(they all give the same result), where `p` is `P`'s rank. Every variable of `P`
decays: in a position that ends on the right of `<:` to its lower bound, on the
left to its upper bound. Nested schemes that mention them are rebuilt with them
decayed. Then compare `M` with the result.

The charge is negative wherever `P` comes from (a cast's sign, a function's
parameter): in M <: P it's always the target. With `P = ∀(a: a -> a)`:

```
(lambda x = x) ∷ ∀(a: a -> a)     -- α -> α <: ⊤ -> ⊥: fails, as it must
```

Polymorphism is explicit, so a monotype can only satisfy `P` through its
variables' bounds. `P`'s variables never reach `coerce`.

### P <: P

`S <: T`, with no instantiation: variables are matched by name. Every variable
of `S` must match one of `T` (an injective map from `S`'s variables into
`T`'s); a variable of `T` may stay unmatched. So the top scheme has infinitely
many variables.

1. Let `k = max(rank(S), rank(T))`. Since a scheme's `newrank` is below its
   rank, `k` is above everything free in either side.
2. Rebuild the scheme of lower rank as an image at `k`, keeping its variables'
   names; nothing is extruded. If the ranks are equal, rebuild neither.
3. Push the pair onto a stack of matched pairs in the `Inductor`.
4. Compare the matters.
5. Pop the pair.

In step 4:

- A variable meeting a variable of the same name, bound by the two schemes of
  one pair on the stack, holds. That's limited to pairs on purpose: a global
  "same name" rule breaks with shadowing.
- A variable of `T` that no variable of `S` matches decays when it meets
  anything, like any variable meeting something other than itself.
- A variable that meets an implicit type below `k`, such as a hole or a free
  implicit of either side, is extruded to it and decays. A hole may take the
  other side's nonvariable parts: what mentions no variable at `k` directly,
  the rest with those variables decayed.
- Two nested schemes are compared the same way. Their ranks are `k + 1` and
  so on at the same depth on both sides, so they normally need no rebuild.
  A nested scheme against a monotype is M <: P, or a mismatch if the scheme is
  the source and the monotype isn't an implicit type.

Bounds are unchecked: once variables can have them, a match `a ↦ b` also needs
`b`'s bounds to fit within `a`'s.

## Extrusion

`extrude` is unchanged: `newrank <= rank` returns the type as it is, a variable
outside the frame decays, and a scheme in the frame is rebuilt with fresh
variables. Rebuilt images need ranks, as above.

### Caching

The result of extruding a type depends on:

| Type              | depends on                                            |
|-------------------|-------------------------------------------------------|
| implicit type     | `(root, R, charge)` — its copy and bounds use no frame |
| variable          | its scheme's image if it has one, else `(R, charge)`  |
| core, join, meet  | its members' results                                  |
| scheme            | `(R, charge)` and the images of the schemes that bind its free variables |

A result that depends on a frame mentions variables of images built in that
rebuild, and a root is never rebuilt twice for the same `(R, charge)`, so it
can't be reused outside that rebuild. So:

- a global map, keyed `(type, R, charge)`, holds results that use no frame;
- a local map, opened when a root scheme starts being rebuilt and dropped when
  it's done, holds the results that do. Rebuilds can nest (an implicit copy's
  bounds can reach another root), so local maps form a stack.

Each result reports whether it used the frame: a variable mapped through it
does, and a composite or scheme does if any member does. Lookups check the
local map, then the global one.

## Implementation notes

- `scheme_type_allocate`: take the rank as an argument instead of defaulting
  to `SIZE_MAX`.
- `scheme_sign_continue` (`node.c`): rank every sign, not only a `∀`
  expression's. `scheme_sign_return` uses `rank == SIZE_MAX` to tell a nested
  sign from an outermost one; use `node->tag`, `outer` or `scheme` instead.
- `extrude` (`induce.c`), `substitute` (`scheme.c`): rank each image.
- `standard.c`: rank its schemes.
- `scheme_free_rank` (`type.c`): as above. An `Instance` is no longer
  unreachable in the walk.
- `coerce`: M <: P and P <: P are new; today it asserts the target is never a
  scheme.
- `extrusion.md` describes the `SIZE_MAX` rule; it's superseded by this.

## Open questions

- Bounds on variables: the bounds check in P <: P, and what decaying through
  bounds does to the walk and to extrusion.
- Whether matching by name is too strict for some uses.
