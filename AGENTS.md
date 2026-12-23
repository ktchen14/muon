# AGENTS.md - Muon Programming Language

## Project Overview

Muon is an extensible dataflow language implemented in C. It features a type system based on Algebraic Subtyping (the SimpleSub algorithm), with explicit polymorphism via `∀` annotations rather than let-polymorphism.

## Build Commands

- **Build**: `cmake --build build`
- **Clean build**: `rm -rf build && mkdir build && cmake -B build`
- **Run**: `./build/muon sample.muon`
- **Run with DOT graph output**: `DOT=1 ./build/muon sample.muon` (writes `out.dot` and `out.dot.png`)
- **Test**: `cmake --build build --target test` or `ctest --test-dir build`
- **Format**: `cmake --build build --target format`

## Pipeline

The compiler pipeline is: **scan** → **detect** → **induce** → **reduce** → **author**

| Stage | Directory | Purpose |
|-------|-----------|---------|
| scan | `source/scan/` | Lexer (re2c) + parser (Bison) producing AST |
| detect | `source/detector/` | Name resolution and binding |
| induce | `source/inductor/` | Type inference — constraint generation |
| reduce | `source/inductor/reduce.c` | Coalescing — solving constraints to concrete types |
| author | `source/author/` | LLVM code generation (currently disabled) |

The reductor (`source/reductor/`) contains coercion witness extraction (post-inference).

## Source Organization

- `header/muon/` — Public API headers
- `source/` — Implementation, organized by pipeline stage
- `source/engine/` — Core data structures (types, cores, nodes)
- `source/common/` — Shared utilities (vectors, areas, debugging)

Standards: C23 throughout. Requires LLVM for code generation.

## Code Style

### Naming

| Element | Convention | Example |
|---------|------------|---------|
| Types | `PascalCase` with `Muon` prefix | `MuonNode`, `MuonEngine` |
| Functions | `snake_case` with `muon_` prefix (public) | `muon_implicit_type()` |
| Variables | `snake_case` | `engine`, `rule_length` |
| Macros/Enums | `UPPER_SNAKE_CASE` with `MUON_` prefix | `MUON_EACH_NODE_STEM` |

### Conventions

- Use `_Bool` (not `bool`)
- Use `size_t` for sizes and counts
- Use `goto except` pattern for error cleanup
- Use `assert()` for internal invariants
- 2-space indentation
- Use X-macro pattern (`MUON_EACH_*`) for code generation over tagged unions

### Formatting

- Opening brace on same line
- Space after keywords (`if (`, `for (`), no space before function call parens
- Imports: corresponding header, local headers, parent headers, system headers

## Language Syntax

```
-- Definitions (no `define` keyword)
x = 42
flag = true

-- Lambdas
identity = lambda x = x

-- Records
point = (x: 42, y: true)

-- Vectors
numbers = [1, 2, 3]

-- Scheme expressions (∀ or @ are interchangeable)
id = ∀(t: t -> t) lambda x = x
f = @(u: u -> (foo: u)) lambda x = (foo: id x)

-- Type annotations with * holes
g = ∀(u: u -> *) lambda x = (1, x)

-- Datatypes and coercions
datatype MyBoolean = MyTrue | MyFalse
instance MyBoolean <: Integer = switch (case MyTrue = 1, case MyFalse = 0)

-- Type cast
x = expr ∷ sign
```

## Type System (Inductor)

The type system is based on **Algebraic Subtyping** using the **SimpleSub** algorithm. There is no let-polymorphism; polymorphism requires explicit `∀` annotations.

### Key Concepts

**Types** (`header/muon/engine/type.h`): Every type has a `tag`, `id`, `rank` (the deepest scope of what's free in it: for an implicit type, a skolem type or an instantiation site, its own rank), and `rise` (how far out the bound types in it point; 0 if closed). Ranks count the ∀ bodies that are open, so the static scope is rank 0.

| Type | Tag | Description |
|------|-----|-------------|
| `MuonBoundType` | `MUON_BOUND_TYPE` | A bound variable inside a scheme type, by `rise` and `index` |
| `MuonCoreType` | `MUON_CORE_TYPE` | Structural types (functions, records, etc.) with variance per member |
| `MuonImplicitType` | `MUON_IMPLICIT_TYPE` | Inference variables (unknowns) |
| `MuonInstanceType` | `MUON_INSTANCE_TYPE` | An instantiation site, `Instance(matter)`: only ever a constraint target |
| `MuonJoinType` | `MUON_JOIN_TYPE` | Union types (⊔); empty = ⊥ |
| `MuonMeetType` | `MUON_MEET_TYPE` | Intersection types (⊓); empty = ⊤ |
| `MuonSchemeType` | `MUON_SCHEME_TYPE` | Polymorphic type with binders (each with `join`/`meet` bounds) and a `matter` |
| `MuonSkolemType` | `MUON_SKOLEM_TYPE` | A rigid variable made by opening a scheme, with `join`/`meet` bounds |

**Type headers** (`source/engine/type.h`): every type is allocated behind a mutable `TypeHeader` (traversal scratch: `type_cursor`, `type_series`). An implicit type also has an `ImplicitTypeHeader` in front of that, holding `source_length` and `target_length` (`vertex_length[charge]`), found with `implicit_type_header()`.

**Attitude** (`source/engine/type.h`): A `(type, charge)` pair. Charge 0 = positive/covariant, charge 1 = negative/contravariant. Variance flips charge: `charge ^ member.variance`.

### Constraint Graph

Constraints are represented as **rules** (edges) in a directed graph (`source/inductor/common.h`).

**Rule** (`Rule`):
- `source ⇒ target` means `source <: target`; `vertex[0]` is the source and `vertex[1]` the target
- `tag`: `INSTANCE_RULE` if it instantiates its source, a scheme type, at an instance type; otherwise `NORMAL_RULE`
- `center`: the type that the rule goes through, if it's a path (optional)
- `instance`: in place of `center`, the instance that an `INSTANCE_RULE` goes through
- `reason`: the node that caused it (optional)

**Rule table** (`Inductor.rule`, a `HashVector(Rule)` keyed by `rule_hash(source, target)`):
- `rule_search(inductor, source, target, &offset)` returns the rule, or `NULL` if it isn't there, and stores the offset at which to insert it
- `rule_insert(inductor, source, target, offset)` inserts the rule at that offset, and a dart for each end that's an implicit type
- `rule_just_insert(inductor, source, target, offset)` inserts only the rule, so neither end becomes a bound of the other
- An offset may be stale once anything else is inserted. Rules are never removed

**Dart table** (`Inductor.dart`, a `HashVector(Dart)` keyed by `dart_hash(type, charge, i)`): for each implicit type (the dart's `origin`) at each charge, its bounds in insertion order. When `rule_insert` adds `source ⇒ target`, an implicit target gets the source as its next bound at charge 0 (a lower bound), and an implicit source gets the target as its next bound at charge 1 (an upper bound). Iterate them by index:

```c
for (size_t i = 0; i < vertex_length(type, charge); i++) {
  MuonType *vertex = dart_vertex_at(inductor, type, charge, i);
```

`vertex_length` is re-read on each pass, so a dart added during the loop is visited. Lookup is by `(type, charge, i)`, not by slot, so inserting during the loop is safe.

### Constraint Generation (`coerce` in `coerce.c`)

`coerce(inductor, source, target)` defers a `source <: target` constraint onto a stack; `coerce_type` drains it through `coerce_step`:
- **Implicit ⇒ explicit**: adjust the target, then relate each lower bound of the source to it
- **Explicit ⇒ implicit**: adjust the source, then relate it to each upper bound of the target
- **Implicit ⇒ implicit**: relate each lower bound of the source to the target, and the source to each upper bound of the target
- **Join source** / **meet target**: constrain each member
- **Skolem**: use its `meet` as a source, its `join` as a target
- **Instance target**: instantiate a scheme source, then constrain it to the matter
- **Core ⇒ Core**: match cores, recurse into members with variance

**Transitive closure**: the bounds of an implicit type include every type that's reachable from it, implicit types included. `reduce` depends on this. When a bound of one end is related to the other end, usually just the edge is inserted, as the closure already covers the rest. `coerce_step` explains when it has to call `coerce` instead.

**Rank invariant**: each bound of an implicit type T is either an implicit type itself or has rank ≤ T. An explicit type is moved to the implicit type's rank with `adjust` (`adjust.c`) before it becomes a bound of it. If this changes the type, then the original rule is also recorded with `rule_just_insert`, with the adjustment as its `center`.

### Schemes (`scheme.c`)

- **Entering a ∀ body** (`scheme_entrance`): the rank goes up by one, and each binder becomes a fresh skolem type at that rank, with the binder's bounds. The opened matter is related to the scheme type by a rule.
- **Instantiation** (`scheme_instance`): each binder becomes a fresh implicit type at the site's rank, and its bounds are coerced to it (`join <: α <: meet`).

### Three Kinds of Type Variables in a ∀

| Kind                   | Created by                                | Rank                   | Polymorphism                                         |
| ------                 | -----------                               | ---------------------- | -------------                                        |
| Scheme variables (`u`) | `∀(u: ...)` binding                       | the body's rank        | Universally quantified, rigid (skolem types)         |
| `*` holes              | `*` in type annotation (`implicit_sign`)  | the enclosing rank     | Monomorphic to the scheme, solved during subsumption |
| Inference variables    | Lambda params, etc. during body inference | the body's rank        | Polymorphic to the scheme                            |

The key invariant question (currently unsolved): when constraining `X <: u` during subsumption, determining which `X` are valid depends on how polymorphic `X` is relative to the scheme.

### Coalescing (`reduce.c`)

See `solution.md` for the design. It isn't all implemented: the solution picked is always the lower semisolution, and no rules between solutions are recorded.

`reduce_type` performs a depth-first traversal, solving each type once (`Inductor.solution`, by type id) and reconstructing every type that isn't an implicit type from the solutions of the types in it.

An implicit type is entered at charge 0 to walk its lower bounds, and then continues into itself at charge 1 to walk its upper bounds. The walk continues into each explicit bound, but into an implicit bound only if its rank is **strictly lower**. So a cycle of implicit types isn't followed, and reaching a type that's still being walked means that it's recursive, which is rejected.

After both, `reduce_implicit_type` computes a **semisolution** at each charge: a join of the solutions of its lower bounds, or a meet of the solutions of its upper bounds. An implicit bound that isn't solved yet is left out. `is_bound_rule` excludes some other bounds, and `simplify` deduplicates the rest and removes redundant types via `assess`. `implicit_solution` picks one of the two as the solution. Semisolutions aren't stored.

### Subsumption for ∀ Expressions

In `scheme_expr_return` (`node.c`): after the body is inferred, it's coerced against the opened matter of the scheme's declared type. After this, we need validity checks to reject:

1. **Scheme variables acquiring concrete bounds**: e.g., `∀(u: u -> u) lambda x = 1` — `Integer` ends up related to the skolem for `u`.

2. **`*` holes depending on scheme-polymorphic variables**: e.g., `∀(u: u -> *) lambda x = x` — the `*` can't be resolved without mentioning `u`.

3. **Retroactive generalization**: e.g., `∀(u: u -> u) g` where `g` is monomorphic — external inference variables get identified with scheme variables.
