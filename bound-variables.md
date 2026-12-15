# Bound variables

A variable inside a scheme and a variable that the body of a `∀` is checked
against are different things, so they're split, in the locally nameless style:

- A **bound type** is an occurrence of a scheme's variable inside it. It has no
  identity and no scope.
- A **skolem type** `ρ` is a fresh atom, made when a scheme is opened, at the
  rank of the scope it's opened in.

Only skolem types and implicit types ever meet anything. A scheme is an ordinary
structural type: interned, with a `rank` computed at construction like a core
type's. Schemes aren't scopes.

## Status

Built far enough to do what the old design did. Every binder today is one
variable (the detector announces only `argv[0]`), bounded by `⊥` and `⊤`
(`scheme_sign_return` gives no others).

Not built yet:

- M <: P (a cast to a scheme), P <: P, and existentials.
- Syntax for bounds, the sign check against recursive bounds, and decay
  through cycles of bare siblings.
- Coercion witnesses (generalize, decay, and those adjustment records) and an
  opening table of its own. `reductor/coercion.c` isn't built.
- The reductor, which needs a wholesale rewrite.
- More than one variable per binder: the detector would announce each
  `argv[i]`. A bound type's `index` is ready for it.

### `scheme_open` walks every path

`scheme_open` has no memo, so a shared subtype that contains an occurrence is
opened once for each place it occurs. Interning makes the results one pointer,
but the work is repeated. It's bounded by the size of the sign as written,
since Muon has no type aliases. If that changes, memoize on `(type, n)`: the
same type means something else at another binder depth.

### `scheme_open` walks with the type cursors

Rewrite the recursion as a walk with the type cursors. Walk the copies, not the
originals: copy a type that has to be rebuilt as it's entered, with its members
unopened, and continue into the copy. Put each opened member in its slot in the
copy, and activate a copy once it's finished, after returning from it, since
activating it may free it. The originals are interned and shared, so their
cursors are never used.

## Why `rise > 0` never meets anything

Schemes are only ever opened from the outside in: every way into a scheme's
matter that compares it with something (a ∀ expression, instantiation, M <: P,
P <: P) opens the scheme first, and by then its nested schemes are closed.
`adjust` and `scheme_open` pass through a scheme's matter without opening it,
but never compare what they pass through. A finished sign is closed, opening a
closed scheme gives a closed result, and adjustment never creates or removes
bound types. So closedness is asserted, not checked.

## Validity of a ∀ expression

The body is inferred one rank up, against the sign opened with skolem types at
that rank. A skolem type meeting an implicit type at its own rank is an edge;
meeting one below it, it's adjusted and decays; meeting a concrete type, it
decays. The validity cases fall out without checks:

- `∀(u: u -> u) lambda x = 1`: `Integer <: ρ_u` decays to `Integer <: ⊥`, an
  error.
- `∀(u: u -> *) lambda x = x`: `ρ_u` reaches the hole at `r`, is adjusted and
  decays to `⊤`. The hole is `⊤`, which mentions no `u`.
- `∀(u: u -> u) g`, `g` monomorphic: `g`'s implicit types are at `<= r`, so
  `ρ_u` decays when it meets them, an error.

## M <: P

Open `P` at the current rank `+ 1`, and compare `M` with the result. `P`'s
skolem types decay whenever they meet anything in `M`, through the ordinary
rules:

```
(lambda x = x) ∷ ∀(a: a -> a)     -- α -> α <: ρ -> ρ, ρ decays: fails
```

## P <: P

`S <: T`, with variables matched by name: every variable of `S` must match one
of `T`; a variable of `T` may stay unmatched.

1. Open both at the current rank `+ 1`. Matched variables share one skolem
   type, which carries `T`'s bounds; an unmatched variable of `T` gets its own.
2. With bounds, for each match `a ↦ b`: `L_a[ρ] <: L_b[ρ]` and
   `U_b[ρ] <: U_a[ρ]`. `T`'s range must fit in `S`'s.
3. Compare the matters.

Skolem types have identities, so shadowing can't confuse the match. Nested
schemes are compared the same way at the next rank. Names are part of a
scheme's intern key, since matching is by name.

## Bounds on variables

Muon has no recursive types, so a variable's bounds can't mention it under a
type constructor, through any chain of its siblings' bounds: `∀(a <: Ord a)`
is rejected. The sign check rejects a cycle in the graph from each variable to
the variables its bounds mention under a constructor. A cycle through bare
variables, outside any constructor, is fine: `∀(a <: b, b <: a)` just makes
`a` and `b` equivalent.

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

A sibling under a constructor decays by ordinary adjustment. Those references
are acyclic, and a skolem type from an enclosing opening can't mention this
opening's, so decay terminates and the single memo needs no context.

Only adjustment needs the walk. When a skolem type meets a concrete type in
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
what adjustment does to it: a `ρ_b` that reaches a monomorphic `γ` goes along
`ρ_b ⇒ ⊤ ⇒ γ`. The mirror, `⊥ ⇒ ρ`, never carries a value.

Adjustment records a structural witness for each edge it inserts: a variance
coercion over a core type's members, and for a scheme a P <: P witness,

```
Λβ. (variance over the matter, with decays) ∘ instance β
```

Under a uniform representation, generalization, instantiation and decay are
the identity. With dictionaries or sizes per variable, `Λρ` takes one parameter
per `ρ`, `instance α` passes each `α`'s solution, and decay to `⊤` boxes using
`ρ`'s dictionary, which is in scope because `Λρ` abstracts over it.

## Open questions

- Whether matching by name in P <: P is too strict for some uses.
