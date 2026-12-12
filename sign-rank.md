# Ranks for nested signs

## Problem

Today a sign nested in another sign, and every scheme rebuilt by instantiation
or extrusion, opens rank `SIZE_MAX`. Its scope is never open, and `SIZE_MAX`
makes its variables decay whenever they meet an implicit type. But it's a lie:
the scheme isn't nested in every scope.

A `∀` expression at rank `r` opens two branches:

- its sign, where nested schemes are;
- its body, where nested `∀` expressions open `r + 1`, `r + 2`, ….

A rank is only a depth, and the two branches can't share one count of depth:
a sign nested at `r + 1` would collide with a `∀` expression in the body at
`r + 1`. Once a nested sign can be opened as a target (higher-rank types), its
rigid variables could then meet implicit types of an unrelated scope without
extrusion:

```
forall(a in forall(b in a -> b)) lambda x -> forall(c in *) x
```

Here `b` and the scope of `forall(c in *) x` would share a rank.

Because nested signs sit at `SIZE_MAX`, `scheme_free_rank` can't tell a
variable bound by the walked scheme from one bound by an enclosing nested
sign, which is also at `SIZE_MAX`. So it marks bound variables in their
cursors during the walk.

## Idea

Make the rank a pair, compared lexicographically, with the sign branch major:

```
rank = (sign depth, body depth)
```

Pack it in a `size_t` with the sign depth in the high bits: the sign depth is
a multiple of `SIGN_UNIT = 1 << k`. Comparisons stay plain integer comparisons,
and nothing ever reads the two depths back out.

The sign branch then lies above every scope on the body branch, which is what
`SIZE_MAX` was approximating: `SIZE_MAX` is the special case of an infinite
sign depth. A variable of a nested sign is above every implicit type of an
open scope, so it's still extruded when it meets one. When a nested sign is
opened as a target at `(1, d)`, implicit types of the body's scopes at
`(0, d + 1)` are below it, so they can't capture its variables either.

## Ranks

Everything on the body branch has sign depth 0, so its number is unchanged.
Only schemes compute a rank, and only by adding `1` or `SIGN_UNIT`:

| Type                                 | Rank                                       |
|--------------------------------------|--------------------------------------------|
| core, join, meet                     | deepest rank of its components (unchanged) |
| implicit type, `Instance`            | the open scope's rank (unchanged)          |
| variable                             | its scheme's rank (unchanged)              |
| scheme of a `∀` expression           | the open scope's rank + 1                  |
| scheme nested in a sign              | its parent's rank + `SIGN_UNIT`            |
| outermost image of a rebuilt scheme  | see below                                  |
| nested image                         | its parent image's rank + `SIGN_UNIT`      |

A hole (`*`) is still created in the open scope (`implicit_sign_return`), so
in a `∀` expression's sign it's at `r - 1`, nested sign or not.

## scheme_free_rank

A scheme at rank `r` binds exactly the variables at `r` or deeper that appear
in it: each is bound by it or by a scheme nested in it, since a variable is
only in scope inside its own sign. Implicit types and `Instance`s are never
bound, so they always count.

Walking from the scheme, for each type reached:

1. `newrank <= result`: skip it.
2. `newrank < r`: everything in it is free; take its `newrank` and don't enter
   it.
3. an implicit type or `Instance`: take its `newrank`.
4. a variable (`newrank >= r`): bound; skip it.
5. a core, join, meet or scheme type: enter it.

No marking and no clearing: the loop that marks the scheme's own variables, the
marking of a nested scheme's variables before `type_continue`, and the branch
of the scheme case that clears them all go away.

In the example `S = ∀(u: ∀(v: ∀(w: v -> w) -> u) -> *)`, with `S` at `(0, d)`,
`M = ∀(v: …)` at `(1, d)` and `N = ∀(w: …)` at `(2, d)`:

- `S`: skips `u`, `v` and `w`, counts the hole at `(0, d - 1)`;
- `M`: counts `u` at `(0, d)`, so `newrank(M) = (0, d)`;
- `N`: counts `v` at `(1, d)`, so `newrank(N) = (1, d)`.

When `S` is extruded, `M` mentions `u` and `N` mentions `v`, so both are
rebuilt. A rank that only ignored `v` because it's at `SIZE_MAX` would leave
`N` unchanged inside the rebuilt `M`, with a stale `v`.

## Extrusion

The comparison `newrank <= rank` and the decay of variables outside the frame
are unchanged. Extrusion rebuilds less: a nested scheme no longer has
`newrank = SIZE_MAX` whenever it mentions an enclosing nested sign's variable,
so it's rebuilt only when what it mentions is.

`scheme_type_allocate` has to be given a rank for every image.

## Implementation notes

- Add `SIGN_UNIT`, and choose `k`. Nesting of signs and of `∀` expressions is
  shallow (C requires 127 nested blocks, C++ recommends 256), so a 32/32 split
  is ample. Decide what happens when either depth overflows.
- `scheme_type_allocate`: take the rank as an argument instead of defaulting
  to `SIZE_MAX`.
- `scheme_sign_continue` (`node.c`): a `∀` expression's sign keeps
  `rank(O) + 1`; a nested sign gets `rank(parent) + SIGN_UNIT`.
- `scheme_sign_return` uses `rank == SIZE_MAX` to tell a nested sign from an
  outermost one. Use `node->tag`, `outer`, or `scheme` instead.
- `extrude` (`induce.c`) and `substitute` (`scheme.c`): rank each image.
- `standard.c`: its schemes need a rank of at least 1.
- `scheme_free_rank` (`type.c`): as above. An `Instance` is no longer
  unreachable in the walk.
- `extrusion.md` (A scheme's scope rank is fixed at allocation) describes the
  `SIZE_MAX` rule; update it.

## Open questions

- **Outermost image rank.** Extruding a scheme to `R` leaves its implicit
  copies at `R`, and they count as free, so `scheme_free_rank` is right with
  the image at `R` or above. `R` puts its variables on the body branch at the
  open scope's rank; `R + SIGN_UNIT` puts the image on the sign side like
  every other scheme that's never opened as a body. It matters if the image is
  later opened as a target. The same choice applies to `substitute`, with the
  open scope's rank in place of `R`.
- A scheme's `newrank` is below its rank in a sign, since holes are at
  `r - 1`, but not necessarily for an image at `R`.
