# Instance types

Design notes. The induction section is implemented in `coerce.c` and `scheme.c`. The
reduction section isn't implemented.

Notation: `a`, `b`, `c` are implicit types, `S` is a scheme type, `S'` is an
instantiation of `S`, `ρ` is a skolem type, `C` is any other explicit type, and
`M` is the matter of `Instance(M)`.

## What an instance type is

`Instance(M)` is a virtual point in the type graph, not a real type. It has no
runtime representation, no solution, and never appears in one. It's only ever the
target of a rule.

We never emit a coercion to `Instance(M)`. The two expressions that create one
(instance and invoke) need a value of type `solution(M)`, so the coercion is
always `solution(source) → solution(M)`. Each records the instance type as its
node's target, as that's what the rule from the source is drawn to.

An instantiation opens exactly one layer: one scheme type, with all of its binders.
If its matter is itself a scheme type, then that isn't instantiated.

The two ranks mean different things:

- The rank of the instance limits which sources it accepts. Adjusting an instance
  lowers this rank and keeps the same `M`.
- The rank of `M` is where the instantiation's fresh implicit types go.

## Induction

An implicit type doesn't interact with an instance. `a => Instance(M)` only makes
the instance (or its adjustment) an upper bound of `a`, to be passed on to each
explicit type that flows into `a`.

When an explicit type reaches an instance:

1. If there's already a rule from the source to `Instance(M)`, stop.
2. If its rank is higher than the instance's, adjust it to `S₀`, record
   `S => Instance(M)` with center `S₀`, and continue with `S₀ => Instance(M)`. (A
   join or a skolem is taken apart first, so it's each part that's adjusted.)
3. Otherwise, continue as follows:

| Source   | Continues as                 | Records                                                            |
| -------- | ---------------------------- | ------------------------------------------------------------------ |
| `S`      | `S' => M`                    | `S => S'` with the vector, and `S => Instance(M)` with center `S'` |
| `ρ`      | `meet(ρ) => Instance(M)`     | Nothing, as `ρ` always goes through `meet(ρ)`                      |
| Join     | each member `=> Instance(M)` | `join => Instance(M)`                                              |
| `C`      | `C => M`                     | `C => Instance(M)`                                                 |

- The *vector* is the implicit types that take the place of the scheme's binders.
  It belongs to `S => S'`, because `S' => M` is an ordinary rule.
- `S => S'` and `S => Instance(M)` are only records, so they're inserted with
  `rule_just_insert`. `S' => M` is a normal rule, and can add bounds.
- Without the `S => Instance(M)` rule in step 2, there'd be no path from `S` to the
  instance if an implicit type that has `S` as a bound is solved to `solution(M)`.
- If `S` reaches both an instance and its adjustment, it can be instantiated once for
  each. That's redundant but sound, as both have the same `M`.
- A skolem always goes through its meet, as `coerce_step` does now. The skolem may
  stand for a scheme, so its instance isn't known to be the skolem itself.
  `∀(u: u -> *) lambda x = x[]` is valid, and the result is ⊤.
  `∀(u: u -> u) lambda x = x[]` isn't, as it needs `⊤ => ρ`.
- `S => Instance(M)` means that `S` is instantiated here, and `S => M` means that `S`
  is a subtype of `M`. Both can hold, for example if `Join(S, ∀t. S)` reaches the
  instance, so neither can take the place of the other.

If nothing explicit ever reaches the instance, then it adds no lower bound to `M`.
⊥ is then a correct solution, for example for `f` in `lambda f = f 1` if it has no
caller.

## Reduction

The reductor never solves an instance type. It looks at `a => Instance(M)` only to
find `M`, when it computes the upper semisolution of `a`.

### Semisolutions of `a`, where `a => Instance(M)`

**Lower**: always valid. By closure, each implicit type below `a` has the instance
as an upper bound too, and each explicit type that flowed into `a` has a path to
`M`. `a` stays polymorphic, and is instantiated where it's used.

**Upper**: `solution(M)` takes the place of the instance, and is met with the other
upper bounds of `a`. A scheme that flows into `a` is instantiated on its way in.
This is impossible if either:

1. `rank(a) < rank(M)`, or
2. `M` can't be solved before `a`.

If any one of `a`'s instances is impossible, then the whole upper semisolution is,
since leaving out a bound makes the meet too large. `a` then takes its lower
semisolution.

`solution(M)` is only used to solve `a`. There's no `a => M` rule, as that would
coerce a scheme to `M` without instantiating it.

### Why `rank(a) < rank(M)` is impossible

Instantiating `S` to `M` may need the coercions of a skolem that's only in scope in
the body of a higher rank:

```
-- The syntax of the bounds is made up
g = lambda f = ∀(u <: Integer: u -> Integer) lambda x = f x
s = ∀(t <: Integer: t -> Integer) lambda y = y
h = g s
```

Here `M` is `ρ -> b`. Turning `s` into `ρ -> Integer` needs `ρ => Integer`, which
isn't known until `u` is chosen. But `f` gets its value before that, and uses the
same value for every `u`. So `f` has to hold the scheme. A trap can't take the
place of the coercion, since it's called when `f x` is.

The check is conservative, as `M` can have a higher rank without mentioning a
skolem. It also means that the walk never goes up in rank, so a lower rank is still
always solved first, which `is_bound_rule` depends on.

Adjusting `M` to the rank of `a` instead would reject valid programs: `ρ -> ρ`
would become `⊤ -> ⊥`.

### Why `M` has to be solved first

Normally, `a` can ignore an implicit bound that isn't solved yet, as that type will
see the solution of `a`. But the closure doesn't go through an instance, so nothing
chosen for `a` is seen by `M`. If `a` picked an upper bound `U` first, `M` could
then pick `Integer`, and there'd be no coercion from `a` to `M`.

If `M` is solved first, then there's always a coercion from `a` to `solution(M)`,
even if `M` picks its lower semisolution, as that includes everything that reached
the instance.

`M` can't be solved first if it depends on `a`. For example, `M` is `a -> b` in
`f f`. To handle this in the walk:

1. Walk the lower bounds of `a`, so that its lower semisolution is ready.
2. Walk its upper bounds, including through each instance to its `M`.
3. If that reaches `a` again through an instance, solve `a` as its lower
   semisolution there, and continue. This isn't a recursive type.

### Solving an instantiation

The vector is made of ordinary implicit types with the rank of `M`. They can be
solved at any time before coercions are emitted, but walking the nodes may never
reach them, so the vector of each `S => S'` rule has to be solved explicitly.

Then, for each `S => S' => M`, record:

- `solution(S) => solution(S')`, with the solution of each type in the vector
- `solution(S) => solution(M)`, with center `solution(S')`

If two instantiations have the same solutions at both ends, either will do.

`solution(M)` can itself be a scheme, for example if `S` is `∀t. ∀u. …`. If `a` is
solved to it, then the coercion at the instance is the identity, and must not
instantiate it again.

## Open questions

- How are the bounds of a scheme compiled? The argument about rank assumes that a
  bounded variable's coercions are passed at runtime, or that a scheme is
  specialized for each instantiation.
- How does `a` pick between its semisolutions if both are possible?
  `implicit_solution` always returns the lower one now.
