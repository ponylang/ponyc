# Pony Language Design

This reading map indexes the Pony language design topic files in `design/language/`. Each topic file contains language design principles, their implications, and examples.

## Language Design Principles

Each topic file starts with a `## Principles` section for the rules that define what a Pony program means. Keep `## Principles` free of links to any `## Implications` section.

## Implications

An implication describes a consequence of one or more language design principles. When recording an implication, link to each principle you rely on. Explain why the result follows and which principle an alternative would violate.

Each topic file has its `## Implications` section immediately after `## Principles`.

## Adding and Updating Topic Files

Place each principle or implication in the single topic file that fits it best rather than duplicating it across files. Open each topic file with its `#` title and a short scope paragraph that links back to `../PONY_LANGUAGE_DESIGN.md`. Place every `####` rule or implication under a `###` group heading inside `## Principles` or `## Implications`. In large `####` sections, you may add `#####` subheadings. When mechanisms span multiple `####` principles, you may place a cross-principle vocabulary or mechanism map table directly under `## Principles` before the first `###` heading. Link each entry only to sections under `## Principles`. When a `#####` subsection defines a term or mechanism for the whole file, you can link directly to that subsection from the table. Keep `###` and `####` heading slugs unique across all topic files, and keep `#####` heading slugs unique among all headings within each topic file.

Link within the same topic file using `#anchor` (targeting `###`, `####`, or `#####` anchors, or `#principles` for a cross-principle map table), across topic files using `<topic>.md#anchor` (targeting `###`, `####`, or `#####` anchors), and to top-level design files using `../<FILE>.md#anchor`. Never link from any `## Principles` section to any `## Implications` section.

Update `## Topic Files` below whenever you add, rename, move, or remove a topic file or a `###` heading. Update same-file links, incoming cross-file links, and unanchored `**Label** in [...]` prose references whenever you rename, move, or remove a `###`, `####`, or `#####` heading or a referenced bold sub-label. When you promote a referenced bold sub-label to a `#####` subheading with the same title, existing incoming `**Label** in [...](<topic>.md#<h4-anchor>)` references remain valid, and you do not need to migrate them in the same change.

## Topic Files

- [Declarations, Expressions, Control Flow, Packages, and Privacy](language/expressions-and-control-flow.md): Platforms, compile-time errors, declarations (including sub-expression local scope), expressions (including `Bool`-valued conditions), `match` expressions (case failure-path variable state and pattern-capture scoping), loops, `try`, `with`, packages, privacy, identity, arithmetic, literals, evaluation order, return-position auto-consume, synthesized methods, and compiler-generated calls.
  - Principles: Platforms, Compile-time errors, Declarations, Expressions, Loops, Errors, `with` blocks, Packages, Privacy, Identity, Arithmetic.
  - Implications: Literals, `Bool`-valued conditions, Loop expressions, Synthesized methods, Evaluation order, Return-position auto-consume, Value identity across static types, Try expressions, Match expressions, Compiler-generated calls.
- [Traits, Interfaces, Default Arguments, and Type Aliases](language/traits-interfaces-and-aliases.md): Default arguments (including `where` and `update` named-argument agreement), transparent and recursive type aliases, traits, trait inheritance (including conflicting inherited methods with clause-set matching and numeric literals in trait default methods), interfaces, and `struct` trait default methods.
  - Principles: Default arguments, Type aliases, Traits, Interfaces.
  - Implications: Trait inheritance, Structs, Transparent type aliases and recursive transparent type aliases.
- [Object Literals, Lambdas, and Partial Applications](language/objects-lambdas-and-partial-application.md): Object literals, object-literal identity, variable captures, object-literal fields, lambdas, bare lambda expressions and branch combination, object-literal and lambda errors, and partial applications.
  - Principles: Object literals, Lambdas.
  - Implications: Object literal identity, Object literal captures, Object literal fields, Object literal and lambda errors, Partial applications.
- [Patterns, Matching, and Casting](language/patterns-matching-and-casting.md): Value patterns, runtime type descriptors, ephemeral `match` fallthrough, identity-comparing and qualifying `primitive` value patterns, static `match` exhaustiveness, and capability-safe `match` and `as`.
  - Principles: Patterns.
  - Implications: Exhaustive match, Matching and casting.
- [Subtyping and Recursive Types](language/subtyping-and-recursive-types.md): Subtyping and method lookup, method-kind subtyping (`be` and `fun`), static equivalence, union-to-concrete layout classification, written-type validation, normalized structural type agreement, interface and recursive-alias reflexivity, alpha-equivalence renaming, environment conditions, non-monotone check boundaries, open-world quantification, whole-program indeterminate subtyping, and finite recursive subtyping.
  - Principles: Subtyping and method lookup.
  - Implications: Statically equivalent types and union-to-concrete classification, Method-kind subtyping, Open-world type quantification, Recursive subtyping.
- [Unions, Intersections, and Type Merging](language/unions-intersections-and-merging.md): Union and intersection subtyping, order-independent type merging, intersection normalization to disjunctive normal form (DNF), equivalent-tuple joining in unions, stated unions, unstated constructed unions, held-position ephemeral-member dropping, post-aliasing deduplication, value-only union collapsing, and tuple-element projection and tuple destructuring.
  - Principles: Union, intersection, and type merging.
  - Implications: Intersection normalization and type merging, Stated unions and value-only union collapsing, Tuple-element projection and tuple destructuring.
- [Compound Call Signatures](language/compound-call-signatures.md): Synthesized union and intersection call signatures, union automatic receiver recovery, compound enclosing `recover` sendability, four-pass collapsing (narrowed type parameters and equivalent tuples), outer-union covering, caller outcome handling, and implications for `where` and `update` named-argument agreement, contextual parameter intersections, and bound-argument capture.
  - Principles: Compound-call signature synthesis and collapsing.
  - Implications: Compound calls and contextual candidates.
- [Generics and Constraints](language/generics-and-constraints.md): Exact capability matching on type parameter constraints and `iftype` conditions, constructable constraints, `&` type constraints, field lookup on constructable type parameters, generic invariance, upper bounds, right-hand type-parameter matching, definition-time checking, and `#any*`/`#send*` ephemeral type arguments.
  - Principles: Generic type parameters and constraints.
  - Implications: Ephemeral type arguments, Constructable constraints, Field lookup on constructable type parameters, Right-hand type-parameter matching.
- [Type Inference](language/type-inference.md): Default type arguments, local contextual type inference (projected tuple-alternative candidate lists, same-shape capability collapsing, arrays, interface array-element extraction, automatic `recover iso` priority for qualifying array-type projected alternatives, lambdas, callable structural-shape filtering, standalone reference-capability defaults on capability-set candidates, literals, and contextual candidate collapsing), call-site type-argument inference, and strict-then-loose call-site default type-argument resolution.
  - Principles: Default type arguments, contextual inference, and call-site inference.
  - Implications: Type argument inference, Contextual inference from expected types.
- [`iftype` and Specializations](language/iftype-and-specializations.md): Four-valued `iftype` clause evaluation, constructive refutation, declaration-order specialization selection, `iftype` guard coverage (override matching and shadowing), `iftype` expressions, and branch-leaving type derivation (including shared post-capability deduplication).
  - Principles: `iftype` clauses and specializations, `iftype` expressions.
  - Implications: `iftype`.
- [Capabilities and Garbage Collection](language/capabilities-and-gc.md): Ephemeral types and aliasing, sendability, `tag` opacity, garbage-collection tracing (including `Pointer[A]` tracing), and explicit capabilities on open type parameters and bare types.
  - Principles: Capabilities, aliasing, and tracing.
  - Implications: Explicit capabilities on open type parameters and bare types, Garbage collection and opacity.
- [Viewpoints and Recovery](language/viewpoints-and-recovery.md): Viewpoint adaptation, `this->` method binding, `.>` chaining receivers, `recover` isolation, automatic recovery, ephemeral tuple viewpoints, and extracting viewpoint adaptation on destructive field reads.
  - Principles: Viewpoint adaptation and isolation.
  - Implications: Viewpoint adaptation and recovery.
- [Construction, Actors, and Program Lifecycle](language/construction-actors-and-lifecycle.md): Program startup and shutdown, `_final` restrictions, whole-program indeterminate checks, `\noalloc\`, actors and behaviours, field initialisation, consumed-field checks, incomplete `this`, and `embed` fields.
  - Principles: Program lifecycle, Whole-program checking, `\noalloc\`, Actors and behaviours, Construction and embedded fields.
  - Implications: Finalisers, `\noalloc\` verification, Actors.
- [Foreign Function Interface (FFI), Bare Types, and `\c_api\`](language/ffi-bare-types-and-c-api.md): FFI safety and C representation mapping, bare functions, bare lambda C ABI and capability rules, `addressof`, `Pointer[None]` call-site arguments, and `\c_api\` exports.
  - Principles: Foreign function interface (FFI).
  - Implications: FFI, `addressof`, and `\c_api\`.
