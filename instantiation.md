# Instantiation across ranks

**The invariants:**

1. Two occurrences of a variable unify only if every path between them stays
   within its scope.
2. If any path between them leads outside its scope, the variable decays to
   its bounds.

**The edge invariant:**

1. An edge's rank is the minimum over the paths traversed by the edge.

**Scheme bounds:**

The bounds of a scheme's variables are part of the scheme type.
`∀(Foo <: a <: Bar) T` is almost `∀(a) (Foo -> a) -> (a -> Bar) -> T`. So a
lower bound is in positive position, an upper bound is in negative position,
and instantiation treats both like the rest of the matter.

## Problem 1

In the instantiation `S <: Instance(T)` with rank `L`, a hole in `S` is
reproduced as-is.

The instantiated type gives `S′ <: T` with rank `O`, the rank of the
`Instance(T)`. However, any access to the hole in `S′` occurred through `L`
(assume `L < O`), and that information is lost.

If the hole's rank is greater than `L`, this violates the edge invariant: a
path through the hole into `S′`'s site types composes at the hole's rank, even
though it went through `L`.

## Solution 1

Extrude each hole `H` in `S` whose rank is greater than `L` into a fresh
implicit type in `Instance(T)`'s open scheme:

- if `H` appears in positive position, replace it with a fresh `U`, and draw
  `H <: U` with rank `L`;
- if `H` appears in negative position, replace it with a fresh `N`, and draw
  `N <: H` with rank `L`.

A hole whose rank is ≤ `L` is reproduced as-is.

## Problem 2

In the instantiation `S <: Instance(T)` with rank `L`, a free variable `V` in
`S` (a variable that doesn't belong to `S` or its descendants) is reproduced
as-is.

The instantiated type gives `S′ <: T` with rank `O`, the rank of the
`Instance(T)`. However, any access to `V` in `S′` occurred through `L` (assume
`L < O`), and that information is lost.

If `L` is outside of `V`'s scope, then the `V` in `S′` must not unify with the
`V` in `S`, or with any `V` in another instantiation of `S`. That's invariant
2: the path between them leads through `L`, outside `V`'s scope. But on edges
at rank `O`, it would unify.

## Solution 2

Replace each free variable `V` in `S` whose scope's rank is greater than `L`
with its decayed bound: `ub(V)` in positive position, `lb(V)` in negative
position. Free variables inside that bound are treated the same way.

A free variable whose scope's rank is ≤ `L` is reproduced as-is.

## Instantiation

1. Replace each of `S`'s own variables `a` with a fresh implicit type `β` in
   `Instance(T)`'s open scheme.
2. Apply Solutions 1 and 2 to `S`'s matter and to its variables' bounds,
   giving `S′` and `lb(a)′`, `ub(a)′`.
3. Derive `S′ <: T` and `lb(a)′ <: β <: ub(a)′`, all with rank `O`.

## Requirements on bounds

- No holes.
- No mixing of join and meet.
- Acyclic, so decay terminates.

## Lowering `S ⇒ Instance(T)` from `L` to `L′`

- If no free variable's or hole's scope rank lies in `(L′, L]`, `S′` is
  unchanged. Lower only the extrusion links from Solution 1.
- Otherwise, build another `S′` at `L′` and derive it too. Keep the first one;
  it follows from the higher path, which still exists.
