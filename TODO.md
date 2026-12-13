# TODO

## Bound variables

Implementing `bound-variables.md` far enough to do what the old design did.
Every binder today is one variable (the detector announces only `argv[0]`),
bounded by `⊥` and `⊤` (`scheme_member_return` gives no others). The build is
broken until steps 3 to 7 are done.

Done:

1. **Inductor state** (`common.h`, `node.c`): `open_scheme` and `sign_scheme`
   are replaced by `size_t rank`, the rank of the open scope.
2. **`scheme_open`** (`scheme.c`): replaces `substitute`. `scheme_instance`
   opens a scheme with fresh implicit types at the site, and restrains each to
   its opened bounds unless they're `⊥` or `⊤`.

To do:

3. **Signs** (`node.c`):
   - `scheme_sign_continue` and `scheme_sign_return`: nothing is pushed. On
     return the sign is built with `muon_scheme_type(engine, matter, argc,
     binders)`, each binder a member's name with `⊥` and `⊤`.
   - `scheme_member_return`: no longer makes a variable. Its node type is set
     when its ∀ expression opens (step 4). Decide what it returns until then.
   - `name_sign_return`: if the detector resolves a name to a scheme member,
     walk up from the occurrence through its ancestors (the node cursors),
     counting the scheme signs passed. If a sign on that chain binds the
     member, the name is `muon_bound_type(engine, depth, index)`. If none does,
     it's a member of an enclosing ∀ expression that's open, and the name is
     that member's node type, its `ρ`.
4. **The ∀ expression** (`node.c`):
   - `scheme_expr_next`, after the sign: `rank++`, then a skolem type per
     binder at the new rank (`skolem_type_allocate`, set the bounds,
     `skolem_type_activate`). Each member node's type becomes its `ρ`, which
     does the opening table's job for now.
   - `scheme_expr_return`: `M' = scheme_open(inductor, S->matter, 0, ρ)`,
     restrain the body to `M'`, `rank--`, and return `S`. Reopening gives the
     same interned `M'`, since a sign has no `Instance` in it, so it needn't be
     stored.
5. **`coerce`** (`induce.c`):
   - Assert `loose == 0` on both sides.
   - `newrank` becomes `rank`.
   - The variable rule (read as its bounds, except against itself) becomes the
     skolem rule.
   - The `Instance` case calls `scheme_instance(inductor, scheme,
     instance_type->site)`.
   - Still assert the target isn't a scheme: M <: P is out of scope.
6. **`extrude`** (`induce.c`):
   - Drop `Frame` and the `frame` parameter, and the `frame == NULL` case of
     the memo lookup.
   - A scheme is rebuilt like a core type, from its extruded matter and
     bounds, with `muon_scheme_type`.
   - A bound type needs nothing: its `rank` is 0, so the early return takes
     it.
   - A skolem type decays as the variable did: its `meet` at positive charge,
     its `join` at negative. No walk through bare siblings is needed while
     every bound is `⊥` or `⊤`.
   - The copy of an `Instance` keeps its `site`; only its `rank` is lowered.
   - Assert `loose == 0` at the root.
7. **`standard.c`**: `list_head` becomes `muon_scheme_type(engine, [Bound(0,0)]
   → Bound(0,0), 1, {t, ⊥, ⊤})`.
8. **Check**: build, run `ctest`, and run `sample.muon`.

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
