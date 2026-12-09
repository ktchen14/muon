# Next: ranks on edges

The tasks in `TODO.md`, in the order I'd implement them. Each section leaves
the build working; section 1 changes no behavior, so a regression there is a
bug in the plumbing, not in the design. Edges already carry a rank, and
`type_restrain` already takes one.

The design for instantiation is in `instantiation.md`.

Small programs to check by hand (keep them in a scratch directory):

- **A** `id = ∀(t: t -> t) lambda x = x` — must pass.
- **B** `y = id[] 1` after A — must pass.
- **C** `k = ∀(u: u -> u) lambda z = id[] z` after A — must pass.
- **D** `f = ∀(a: a -> *) lambda x = x` then `g = (f[] 1) ∷ Integer` — must
  fail. The hole gets `a` at the body's rank, and `a ⇒ h ⇒ … ⇒ Integer`
  composes at the static rank, giving `ub(a) = ⊤ <: Integer`.
- **E** `f = ∀(a: a -> Integer) lambda x = x` — must fail: `a <: Integer` with
  `a` visible still compares through `ub(a) = ⊤`.

D and E go through a variable's bounds, which happens whether or not it's
visible, so they don't test decay itself. Decay only changes `V <: V`, and A
covers the visible case. I couldn't build a `V <: V` at a rank that can't see
`V` with today's syntax: it needs `V` to leave its body through an outer type
and come back in, which takes recursion or a local definition. Add that test
once either exists.

## 1. Lowering

1. Split `type_restrain` in two:
   - `type_restrain(inductor, source, target, rank, reason)`: look up the
     edge. If it exists at the same or a lower rank, return it. If it exists at
     a higher rank, lower its `rank`. If it doesn't exist, insert it. Then call
     `rule_derive` on it.
   - `rule_derive(inductor, rule)`: everything after the insertion today
     (the three implicit cases, decomposition, instantiation), reading the
     rank from `rule->rank`.
2. The closure's direct `rule_insert` calls (the `INDIRECT_RULE` edges) go
   through the same lookup-lower-insert step, but a lowered one isn't derived
   again. The closure is transitively complete, so the compositions through a
   lowered edge are among the ones the current pass is making. The one change:
   where an existing edge used to skip the inner loop that composes through
   it, a lowered one runs it.
3. Termination: an edge's rank only goes down, and ranks are finite, so each
   edge is derived at most once per rank.
4. Check: A–C unchanged; on a program where the same pair is reached at two
   ranks (e.g. `S ⇒ u` from the body and again from static), the DOT output
   shows the lower one.

## 2. Stop treating `S == T` as proof

Today four places skip a comparison of a type with itself:

- `assert(source != target)` at the top of `type_restrain`;
- `rule->source == target` / `rule->target == source` in the two
  implicit-and-explicit cases, and `a_rule->source == b_rule->target` in the
  implicit ⇒ implicit case;
- `next_source == next_target` in core decomposition;
- `next == instance_type->matter` for an Instance.

For an implicit type, `ξ <: ξ` at rank `r` always holds, but it's a path
from `ξ` back to itself through `r`: anything passing through `ξ` can go around
it. That's the same as `ξ` being in a scope of rank `r`, so lower `ξ`'s scope to
`r` (its rank only goes down, like an edge's) and compose every edge into `ξ`
with every edge out of it again. The closure's self-pairs, from cycles of
implicit types, do the same. Never store a self-edge on an implicit type (it
would make `rule_next` visit the edge from both ends). For anything else,
decompose:
`X <: X` reaches a variable `V <: V`, which section 3 decides by rank. Don't
store `X ⇒ X` for a non-implicit `X`; just derive from it.

After this, A's body check reaches `t <: t`, so this section is where A starts
depending on section 3. Do 2 and 3 together if that's easier to test.

## 3. Variable decay

1. `V` is visible along an edge at `rank` if
   `scheme_rank(V->scheme) <= rank`. Only `V <: V` asks, so compare inline.
2. Replace the "Unsupported: variable type in a nonimplicit comparison" abort
   in `type_restrain` with, for an edge at `rank`:
   - `V <: V`: holds if `V` is visible; otherwise derive `ub(V) <: lb(V)`;
   - `V <: X` (X not `V`, not implicit): derive `ub(V) <: X`;
   - `X <: V`: derive `X <: lb(V)`;
   - `V <: W`, two variables: derive `ub(V) <: lb(W)`.
   All at the same `rank`. `ub` is `meet`, `lb` is `join`.
3. `ub(V)` is often `⊤` (an empty meet) and `lb(V)` often `⊥` (an empty join).
   `⊤` on the left and `⊥` on the right currently hit the "meet on the left or
   join on the right" abort. An *empty* meet on the left against a non-`⊤`
   target, or an empty join on the right against a non-`⊥` source, is a type
   error, not unsupported: report it as a mismatch.
4. Check: A passes (it reaches a visible `t <: t`); B passes; D and E fail
   with a mismatch, not an abort. C fails with `⊤ <: ⊥` until section 4: its
   `id ⇒ Instance(T)` is at rank 0, so instantiation derives `u <: u` at 0.

## 4. Instantiation

Implements `instantiation.md`. For `S ⇒ Instance(T)` at rank `L`, with `O` the
rank of `Instance(T)`'s open scheme:

1. Give `Rule` a place for an instantiation's result: a pointer that's
   non-`NULL` only on an `S ⇒ Instance(T)` edge. It holds `S′`, each fresh
   implicit type `β`, its substituted bounds `lb′` and `ub′`, and the `L` it was
   built at. Look at reusing `MuonInstance` (`source/engine/instance.c`).
2. Split `scheme_instance` (`source/inductor/scheme.c`) so it only builds. It
   takes `L` and no longer calls `type_restrain`. `substitute` handles each
   type it meets:
   - a variable whose `scheme` is `S`: its `β`, created in
     `instance_type->open_scheme`;
   - a free variable `V` with `scheme_rank(V->scheme) > L`: its decayed bound,
     `V->meet` in positive position and `V->join` in negative position,
     substituted the same way;
   - any other free variable: itself;
   - a hole `H` with `scheme_rank(H->open_scheme) > L`: a fresh implicit type
     in `instance_type->open_scheme`, linked by `H <: U` (positive) or
     `N <: H` (negative) at rank `L`;
   - any other hole: itself.
   A variable's bounds are substituted with the polarity flipped for `ub` and
   kept for `lb`.
3. In `rule_derive` for `S ⇒ Instance(T)`: if the rule has no stored result,
   build one and store it. Then restrain `S′ <: T` and `lb′ <: β <: ub′` at
   `O`, passing the rule's `reason`, not `NULL`.
4. Lowering the rule from `L` to `L′`: if no free variable's or hole's scope
   rank lies in `(L′, L]`, lower only the extrusion links. Otherwise build
   another result at `L′` and derive it, keeping the first.
5. Check: B and C pass, and in C the body's `u <: u` is at the body's rank, not
   0.

## 5. Rebuild a nested sign only if it changed

In `substitute` (`source/inductor/scheme.c`), a nested sign is rebuilt even
when nothing inside it mentions a substituted variable (there's a TODO there).
To share it instead, substitute its bounds and matter with its own variables
mapped to themselves first; if nothing changed, share it; otherwise allocate
the new scheme and substitute again with fresh variables. Optional: this is an
optimization, and it can't be tested until M <: P lets a nested sign through
the body check.

## 6. Coalescing reads bounds at the type's scope

There's no coalescing in this tree yet (`source/inductor/reduce.c` doesn't
exist, despite `CLAUDE.md`). When it's written: reading the bounds of an
implicit type `h` reads each edge at the minimum of the edge's rank and
`scheme_rank(h->open_scheme)`, and decays every variable not visible there,
by polarity (`ub` in a positive position, `lb` in a negative one), rebuilding
the bound with the decayed variables. In D, `h`'s lower bound `a` reads as `⊤`.

## Not in this plan

- **M <: P** (a scheme type as a target) still asserts in `type_restrain`. It
  decomposes `M <: matter` with the scheme's variables read as their bounds,
  which section 3 already provides once the assert is replaced.
- **P <: P** with binder pairs.
- The failing `basic_tests.txt` case still uses the old `define` keyword.
