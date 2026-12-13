# TODO

## Bound variables

Implemented `bound-variables.md` far enough to do what the old design did.
Every binder today is one variable (the detector announces only `argv[0]`),
bounded by `⊥` and `⊤` (`scheme_sign_return` gives no others).

Done:

1. **Inductor state** (`common.h`, `node.c`): `open_scheme` and `sign_scheme`
   are replaced by `size_t rank`, the rank of the open scope.
2. **`scheme_open`** (`scheme.c`): replaces `substitute`. `scheme_instance`
   opens a scheme with fresh implicit types at the site, and restrains each to
   its opened bounds unless they're `⊥` or `⊤`.
3. **Signs** (`node.c`): a sign is built with `muon_scheme_type`, each binder
   a member's name with `⊥` and `⊤`, and nothing is pushed while it's built.
   `name_sign_return` walks up from a name through its ancestors (the node
   cursors): a variable of a sign on that chain is `Bound(depth, index)`, and
   any other variable is its member's node type. A member's node type is
   `Bound(0, index)` until its ∀ expression opens it.
4. **The ∀ expression** (`node.c`): `scheme_expr_next` enters the body's
   scope (`rank++`), makes a skolem type `ρ` per binder at that rank, with its
   bounds opened, and sets each member's node type to its `ρ`. That does the
   opening table's job for now. `scheme_expr_return` reopens the matter with
   the members' `ρ`, restrains the body to it, leaves the scope (`rank--`), and
   returns the sign's scheme.
5. **`coerce`** (`induce.c`): asserts both sides are closed, reads a skolem
   type as its bounds (as it read a variable), and instantiates a scheme at the
   `Instance`'s `site`. It still asserts the target isn't a scheme: M <: P is
   out of scope.
6. **`extrude`** (`induce.c`): no `Frame`. A scheme is rebuilt like a core
   type, from its extruded matter and bounds; a bound type's rank is 0, so it's
   never reached. A skolem type decays as a variable did, and the copy of an
   `Instance` keeps its `site`. Every extrusion is cached in one array keyed
   `(type, rank, charge)`, searched linearly. The roots come from `coerce`,
   which asserts they're closed.

7. **`standard.c`**: `list_head` is a scheme over `Bound(0, 0)`.
8. **Check**: it builds. `basic_tests.txt` fails as it did before, since it
   still writes `define`. `sample.muon` aborts as it did before:
   `id = ∀(t: t -> *) lambda x = x` gives its hole `⊤` (the second validity
   case in `bound-variables.md`), so `id2` and `e`, which need `id x` to be a
   `t` or an `Integer`, are rejected. With `t -> t` they check.

Not needed yet:

- M <: P (a cast to a scheme), P <: P, and existentials.
- Syntax for bounds, the sign check against recursive bounds, and decay
  through cycles of bare siblings.
- Coercion witnesses (generalize, decay, and those extrusion records) and an
  opening table of its own. `reductor/coercion.c` isn't built.
- The reductor, which needs a wholesale rewrite.
- More than one variable per binder: the detector would announce each
  `argv[i]`. A bound type's `index` is ready for it.

## `scheme_open` walks every path

`scheme_open` has no memo, so a shared subtype that contains an occurrence is
opened once for each place it occurs. Interning makes the results one pointer,
but the work is repeated. It's bounded by the size of the sign as written,
since Muon has no type aliases. If that changes, memoize on `(type, n)`: the
same type means something else at another binder depth.

## `scheme_open` walks with the type cursors

Rewrite the recursion as a walk with the type cursors. Walk the copies, not the
originals: copy a type that has to be rebuilt as it's entered, with its members
unopened, and continue into the copy. Put each opened member in its slot in the
copy, and activate a copy once it's finished, after returning from it, since
activating it may free it. The originals are interned and shared, so their
cursors are never used.

## Ranks

`extrusion.md` still describes ranks on schemes, including the `SIZE_MAX`
rule. `bound-variables.md` replaces it.
