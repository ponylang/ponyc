# Pony Language Design

## Language Design Principles

### Platforms

#### Type checking is platform-independent

Pony has one type system, with no platform-specific type checking rules. If a Pony program type checks on one supported platform, it must type check on every supported platform.

This rule covers type checking, not every later check that can stop a build. A program that type checks everywhere can still fail a platform-specific check later in the build.

#### Platform-sized integer width follows the active data models

Pony supports three data models for platform-sized integers: `ilp32` (32-bit `USize`, `ISize`, `ULong`, and `ILong`), `llp64` (64-bit `USize` and `ISize`, 32-bit `ULong` and `ILong`), and `lp64` (64-bit for all four types). For platform-independent compile-time checks on platform-sized integers (such as integer literal range checks and literal shift-count checks), Pony uses the smallest width that the type has across all active data models that can reach that expression.

- Outside any enclosing `ifdef`, all three data models (`ilp32`, `llp64`, `lp64`) are active, so the smallest width is 32 bits for all four types.
- Only the three data-model flags (`ilp32`, `llp64`, `lp64`) and their boolean combinations (`and`, `or`, `not`, plus `elseif` and `else` branches inheriting the negation of earlier conditions) narrow the active data models over `{ilp32, llp64, lp64}`. OS, architecture, and feature flags do not narrow data models.
- If an enclosing `ifdef` condition is unsatisfiable over `{ilp32, llp64, lp64}` (such as `ifdef lp64 and ilp32`), Pony falls back to 32 bits.

### Foreign function interface (FFI)

#### Using the FFI can violate Pony's safety guarantees

A program that uses the FFI can violate any of Pony's safety guarantees. Make the FFI as safe to use as possible. Every use of the FFI in the standard library should be free of safety bugs. It should also behave as users expect Pony code to behave. Pony's garbage collector must terminate when it traces reference cycles through foreign-allocated `struct` memory.

#### Bare functions, bare lambdas, and `addressof` follow C ABI and capability rules

Bare functions (`fun @...`), bare lambda literals (`@{...}`), and bare lambda types (`@{(...): R}`) use the C calling convention with no receiver (`this`) of their own and cannot be partial (`?`). For how Pony handles written and propagated `this->` in bare functions, bare lambda literals, bare lambdas, and bare lambda types, see [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver). A bare type is not a subtype of `Pointer[None]`:

- **Method names**: A bare lambda literal may declare an explicit public or private method name (defaulting to `apply`), whereas a bare lambda type must have a public method name (`apply` or an explicit public name) and cannot have a private method name.
- **Definition identity**: Each written bare lambda literal and each non-bare-receiver bare-method partial-application site defines one bare lambda definition (matching object-literal identity, so one written once in a trait's default method is one bare lambda definition across all providers of the trait, subject to retained enclosing type arguments and retained originating `fun box` `this->` capabilities).
- **Subtyping**: Because a bare lambda is a raw C function pointer with no wrapper, bare-lambda subtyping is exact and asymmetric between bare lambdas and bare lambda types. A bare lambda type is never a subtype of a bare lambda. Two bare lambdas (from bare lambda literals or non-bare-receiver bare-method partial applications) are subtypes of each other if and only if they instantiate the same bare lambda definition with statically equivalent retained enclosing type arguments and matching retained originating `fun box` `this->` capabilities (see **Bare-lambda identity** in [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver)). A bare lambda or bare lambda type satisfies a bare lambda type if and only if their method names (an explicit public name or `apply`) and parameter counts match and every parameter type and the return type are statically equivalent, not covariant or contravariant (see [Statically equivalent types share one memory representation and unify in runtime type identity and descriptors](#statically-equivalent-types-share-one-memory-representation-and-unify-in-runtime-type-identity-and-descriptors) and [Bare lambdas combine as bare lambda types, not unions](#bare-lambdas-combine-as-bare-lambda-types-not-unions)). While Pony leaves ephemeral type arguments against non-ephemeral constraints unspecified, Pony also re-checks bare-lambda subtyping at each instantiation (see [Pony type checks generic types and methods once at definition](#pony-type-checks-generic-types-and-methods-once-at-definition)).

`addressof` is valid only as a positional argument to an FFI call:

- **Storage locations**: On a `var` local or readable `var` field whose read type is `T`, `addressof` produces `Pointer[T]`. In a `class`'s `_final`, Pony rejects `addressof` on any disallowed `var` field on `this` or reached through an `embed` chain starting at `this` (see [In a `class` or `trait` `_final`, `this` is `tag` except for direct reads of `primitive` and `Pointer` fields](#in-a-class-or-trait-_final-this-is-tag-except-for-direct-reads-of-primitive-and-pointer-fields)). In a `class`'s `_final`, `addressof` on an allowed `var Pointer[A]` field on `this` or reached through such an `embed` chain produces `Pointer[Pointer[A] tag]`. Pony rejects `addressof` on `let` locals, `let` or `embed` fields, parameters, tuple elements, and constructors.
- **Bare functions**: On a bare function (`fun @...`), `addressof` produces its bare lambda type with method name `apply`.
- **Non-bare methods**: On a non-partial `fun` or `be` (`addressof r.m`), `addressof` produces a bare lambda type with method name `apply` taking `r`'s type followed by `m`'s parameters and returning `m`'s return type (`None` for a `be`). Pony rejects `addressof r.m` when `m` is partial (`?`). Pony checks `r` under receiver capability and automatic receiver recovery rules, and checks `m`'s parameter types directly without an extra aliasing step. Therefore, Pony rejects `addressof r.m` for non-`tag` methods on incomplete `this` and on `this` in a `class` or `trait` `_final` (see [Incomplete `this` during construction is `tag` except for direct field access](#incomplete-this-during-construction-is-tag-except-for-direct-field-access) and [In a `class` or `trait` `_final`, `this` is `tag` except for direct reads of `primitive` and `Pointer` fields](#in-a-class-or-trait-_final-this-is-tag-except-for-direct-reads-of-primitive-and-pointer-fields)). Pony does not yet specify `addressof r.m` when `r`'s type carries `this->` (see **Unspecified non-bare `addressof`** in [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver)).

In the example below, `addressof c.set` compiles on `c: C trn` because callers of `@{(C trn, String trn): None}` supply a `String trn^` or `String iso^`:

```pony
use @register[None](cb: @{(C trn, String trn): None})

class C
  var s: (String trn | None) = None
  fun ref set(s': String trn) => s = consume s'

actor Main
  new create(env: Env) =>
    let c: C trn = recover trn C end
    @register(addressof c.set)
```

### Compile-time errors

#### The compiler may reject constructs that have no effect or cannot succeed

A construct that is valid under the language's general rules can still be a compile error when it is statically redundant, unreachable, or unable to succeed. Pony rejects cases like these at compile time so programmers find likely mistakes early instead of carrying dead or misleading code.

Pony does not guarantee a compile error for every such construct. When `ponyc` reports one, the error is intentional rather than a conflict with the general rules. Pony never uses an `indeterminate` subtype check to prove that one of these constructs is redundant, statically fixed, or unable to match (see [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors)). Existing examples include:

- A `try ... else` block whose body cannot raise an error.
- A `return` at the end of a method, where omitting `return` produces the same result.
- An `as` cast when the expression already has the target type or is a subtype of it.
- An `is` or `isnt` comparison with a newly constructed object or between disjoint concrete types, whose result is statically fixed.
- A `match` case with a pattern that can never match, an `as` cast whose target type can never match, or a bare `_` case in a `match` instead of `else`.
- Unreachable code after a jump (`return`, `break`, `continue`, `error`) or after a control expression whose branches all jump away.

### Declarations

#### Order of type declarations, methods, intersections, and unions doesn't change meaning

The order of these things doesn't change what a program means or whether it compiles:

- Type declarations (`class`, `actor`, `primitive`, `struct`, `trait`, `interface`, `type`) within a file or across files in a package. A type can be used before it is declared.
- Method declarations (`new`, `fun`, `be`) with distinct names within a type.
- Types in a provides list, intersection, union, or `&` type constraint (see [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member)): `(S1 & S2)` and `(S2 & S1)` are the same type (or constraint), and `(S1 | S2)` and `(S2 | S1)` are the same type (or constraint).

If reordering any of these changes what a program does or whether it compiles, that's a bug.

This principle doesn't cover other orderings, such as evaluation order, branch order (`if`, `ifdef`, `iftype`, `match`), positional lists (tuples, parameters, type parameters), `iftype` method specializations, or `struct` field layout. Field initializers in classes, actors, structs, and object literals evaluate in declaration order, like statements and call arguments. Reordering field initializers can change what a program does or whether it compiles, for example under consume and definedness checks. When a method has multiple `iftype` specializations, the compiler selects the first one whose guard matches in declaration order. A later specialization shadowed by an earlier guard is a compile error (see [Pony compares `iftype` method specialization guards for override matching and shadowing](#pony-compares-iftype-method-specialization-guards-for-override-matching-and-shadowing)). Reordering fields in a `struct` changes its C memory layout.

The two object literals below differ only in the order they list `S1` and `S2`. Both print "other":

```pony
primitive Name
  fun apply[X](x: X): String =>
    iftype X <: U64 then "u64" else "other" end

trait T0
  fun get(): (U64 | None)
  fun label(): String => Name(get())

trait S1 is T0
  fun get(): U64

trait S2 is T0

trait M
  fun first(): T0 val => object val is (S1 & S2) fun get(): U64 => 1 end
  fun second(): T0 val => object val is (S2 & S1) fun get(): U64 => 1 end

class val C is M
  new val create() => None

actor Main
  new create(env: Env) =>
    env.out.print(C.first().label())
    env.out.print(C.second().label())
```

`label()` is written in `T0`, where `get()` returns `(U64 | None)`. That follows from [Inherited code means what it means where it's written](#inherited-code-means-what-it-means-where-its-written) below. The order `S1` and `S2` are listed in doesn't matter.

A class may be declared before or after the trait it provides, with the same result. Here `Bar` comes before `Foo`, and `Bar.name()` returns "foo". With `Foo` declared first, it returns "foo" too.

```pony
class Bar is Foo
  new create() => None

trait Foo
  fun name(): String => "foo"
```

#### `let` and `var` locals differ only in rebinding

A `let` local and a `var` local declared the same way, both with the same written type or both with none, and bound to the same value in their declaration have the same type. The only difference is that a `var` can be assigned again. If a program never assigns such a `var` again, changing it to a `let`, or such a `let` to a `var`, doesn't change whether the program compiles or what it does. (Match captures are always `let`; this is about locals declared with an assignment.)

Inside a trait's default method, `let a = this` and `var b = this` both make the local a value of the trait's type. This compiles and prints "n n":

```pony
trait T
  fun n(): String => "n"
  fun f(): String =>
    let a = this
    var b = this
    a.n() + " " + b.n()

class C is T
  new create() => None

actor Main
  new create(env: Env) => env.out.print(C.f())
```

#### A local declared in a sub-expression is visible only in that sub-expression

Each sub-expression sequence is its own scope. A local declared inside it ends where that sub-expression ends, and code outside can't use it.

This covers parenthesized sequences, call and named arguments, tuple elements, field initialisers (in classes, actors, structs, and object literals), lambda capture values, default arguments, `for` iterators, `with` initialisers, and `if`, `while`, `repeat`, and `match` conditions, operands, and guards.

It doesn't apply to binding forms that introduce names for an enclosing block: tuple destructuring (`(let a, let b) = f()`), `match` pattern captures (`| let s: String =>` or `| (let a: U8, let b: U8) =>`), `for` variables, and `with` variables. Value patterns in a `match` are expressions, so sub-expressions inside them follow this rule.

This rule scopes names, not effects. Consuming or assigning an outer variable inside a sub-expression still takes effect outside it. Once a sub-expression ends, later code and sibling sub-expressions can reuse the name, though a sub-expression still can't shadow a local or parameter from an enclosing scope. (A field initialiser isn't nested inside a constructor or method, so a constructor or method can use the same name, and a field initialiser can still read fields declared above it.)

In `Main`, `z` ends at the closing parenthesis, so `ponyc` reports "can't find declaration of 'z'":

```pony
actor Main
  new create(env: Env) =>
    let a = (let z: U8 = 1; z)
    env.out.print(z.string())
```

In `Foo`, `x` ends at the end of `y`'s initialiser, so `z` can't use `x`:

```pony
class Foo
  let y: U64 = (let x = U64(1); x)
  let z: U64 = x
  new create() => None
```

#### Visible names in the same namespace cannot match or differ only by case

Pony resolves names with exact case, but rejects any declaration that reuses a name already in scope or differs from one only by case within the same namespace.

Pony has two case-folded namespaces, determined by the first letter after any leading `_`:

- **Type names** (starting with `A`–`Z` or `_A`–`_Z`): classes, actors, primitives, structs, traits, interfaces, type aliases, and type parameters.
- **Value and package-alias names** (starting with `a`–`z` or `_a`–`_z`): local variables, parameters, fields, methods, `match` captures, `for` and `with` bindings, and `use` package aliases.

Because the two namespaces are separate, a type name and a value or package-alias name can share letters differing only by case (such as `class Foo` and `let foo: Foo = Foo`, or `class This` alongside the receiver `this`). Leading underscores (`_foo` and `foo`) and trailing prime characters (`x` and `x'`) are part of the name and keep names distinct, while `_foo` and `_fOo` or `foo'` and `fOo'` still collide.

The rule applies across all visible enclosing and inherited scopes:

- **Packages and imports**: Two types visible in the same file (declared in the same package, imported without an alias, or from `builtin`) cannot match or differ only by case. Two `use` package aliases in the same file also cannot match or differ only by case (see [Each directory is a package with one flat type namespace and file-scoped imports](#each-directory-is-a-package-with-one-flat-type-namespace-and-file-scoped-imports)).
- **Types and inheritance**: Fields, methods, and inherited trait or interface methods on the same type cannot match or differ only by case. Two exact-name exceptions apply: overriding or merging an inherited method, and declaring `iftype` method specializations for the same method. A type parameter cannot match or differ only by case from a visible type or enclosing type parameter.
- **Methods and blocks**: Parameters, locals, fields, methods, and visible `use` package aliases in enclosing scopes cannot shadow one another or differ only by case. Disjoint scopes can reuse names, including separate methods, sibling `if` and `else` branches, sibling sub-expressions, and an object literal's or lambda's own fields, methods, parameters, and locals for outer names it does not capture. An object literal's field initializers and a lambda's capture values follow the class rule (see [An object literal is a class that can capture variables](#an-object-literal-is-a-class-that-can-capture-variables)). A local declared in a field initializer or capture value collides with the literal's fields, methods, and file-level `use` aliases, not with names in the enclosing method or type. When a name is undefined in the literal, the literal captures a matching outer variable if one exists. File-level `use` aliases remain visible inside the literal.
- **The receiver `this`**: No value or package-alias name may differ from `this` only by case (such as `tHis`), even though `this` is a keyword rather than a declaration.
- **Exceptions**: Code can reuse the don't-care name `_` freely. FFI declarations (`use @name`) use exact C symbol names and do not case-fold (see [FFI declarations apply across a package](#ffi-declarations-apply-across-a-package)). Narrowing a type parameter in an `iftype` branch or an `iftype` method specialization guard rebinds that exact type parameter name inside that branch or method. Pony gives compiler-invented parameters, locals, and internal desugaring fields or types hygienic internal names outside Pony's source namespaces. Hygienic internal names never collide with visible user declarations or file-level `use` package aliases. Callers cannot pass arguments to compiler-invented parameters using `where` named arguments.

In `Foo` below, `foo` and `_foo` are valid, and `fOo` fails because it differs from `foo` only by case:

```pony
class Foo
  let foo: U8 = 1
  let _foo: U8 = 2
  fun fOo(): U8 => 3
```

### Expressions

#### Jumps produce no value

A jump (`return`, `break`, `continue`, or `error`) transfers control without producing a value, and Pony has no bottom type. A compound expression gets its type only from the paths that produce a value for it. If no path produces a value for an expression, that expression has no type and cannot appear where a value is required — including a condition (`if`, `while`, `repeat`, or `match` guard), a call argument, a receiver, a `match` operand or value pattern, a `recover` body, an assignment's right-hand side, a `break` or `return` value, a tuple or array element, a lambda capture value, or a default argument.

#### Expression positions accept any expression of the required type

Where Pony expects a value of a given type, any expression that produces a value of that type is valid. Pony does not restrict conditions, operands, arguments, or other value positions to a separate subset of expressions (`ifdef` conditions are compile-time flag expressions, not value expressions). For example, an `if`, `while`, `repeat`, or `match` guard condition accepts any expression of type `Bool`, including a sequence or a branch that jumps on one path and produces a `Bool` on another.

#### Variable state follows statically reachable control-flow paths

At every program point, Pony tracks three static facts about local variables, parameters, `this`, and fields:

- **Definite assignment**: Code can read a local variable or field, consume it, or use its previous value in an assignment (`let old = (x = new_val)`) only if every statically reachable path to that point assigns it. Every statically reachable path to the end of a scope must assign every `var` local declared in that scope without an initializer. Every statically reachable path that returns from a constructor (by reaching its end or executing `return`) must assign every field.
- **Consume state**: A local variable, parameter, `this`, or `var` field is consumed if any statically reachable path to that point consumes it without reassigning it. While it is consumed, code cannot read it, consume it again, or use its previous value in an assignment.
- **Single assignment of `let` and `embed` fields**: Code cannot assign a `let` or `embed` field again if any statically reachable path to that point assigns it.

Where statically reachable paths merge, Pony combines their variable states. A local variable or field is definitely assigned only if every merging path assigns it. A local variable, parameter, `this`, or `var` field is consumed if any merging path leaves it consumed. Code cannot assign a `let` or `embed` field again if any merging path assigns it.

Pony determines statically reachable paths from control-flow structure and static `match` exhaustiveness, never from expression values. Pony does not eliminate branches from constant conditions, value comparisons, or `match` guards (such as `if true`, `if false`, `x == 0`, or `| let n: U64 if true =>`). A path that jumps (`return`, `break`, `continue`, or `error`) or raises an error (`?` or `as`) does not continue past that jump or error point. Instead, that path carries its jump-point or error-point state and the effects of any crossed `try ... then` or `with` disposal clauses to its target. If every statically reachable path through an expression jumps away, code after that expression is unreachable. For `ifdef`, every branch other than a `compile_error` branch stays reachable to preserve platform-independent checking (see [Type checking is platform-independent](#type-checking-is-platform-independent)). For `iftype`, every branch stays statically reachable so Pony checks generic code once against its type-parameter constraints.

Tracking statically reachable paths for variable state never narrows the static type of any variable or type parameter (see [Pony does not have flow typing](#pony-does-not-have-flow-typing)).

#### Pony inserts an implicit `else None` only when the missing `else` path is statically reachable

Eight control-flow expressions (`if`, `ifdef`, `iftype`, `match`, `try`, `while`, `repeat`, and `for`) accept an optional `else` clause. When an expression omits `else`, Pony inserts an implicit `else None` only when a statically reachable path can enter `else`. Otherwise, no `else` path exists. `None` does not enter the expression's type, no unreachable `else` path affects variable state, and the expression jumps away if every statically reachable path jumps away (see [Variable state follows statically reachable control-flow paths](#variable-state-follows-statically-reachable-control-flow-paths) and [Jumps produce no value](#jumps-produce-no-value)).

- **`if`, `ifdef`, and `iftype`**: An omitted `else` is statically reachable, so Pony inserts `else None` (branches of an `if` with a constant condition, non-`compile_error` `ifdef` branches, and `iftype` branches stay reachable).
- **`while` and `for`**: The `while` condition or `for` iterator's `has_next()` can be `false` before the body runs, so Pony inserts `else None`.
- **`repeat`**: Pony inserts `else None` only when a statically reachable `continue` or valueless `break` in the body or condition targets that `repeat` loop (see [A loop's `else` clause supplies the value when the loop exits without one](#a-loops-else-clause-supplies-the-value-when-the-loop-exits-without-one)).
- **`match`**: A statically exhaustive `match` has no `else` path. A non-exhaustive `match` without `else` gets `else None` (or a compile error with `\exhaustive\`).
- **`try`**: Paths enter `else` only from statically reachable error points in the body that no inner `try` catches (see [Variable state in a `try` comes from the paths that reach each clause](#variable-state-in-a-try-comes-from-the-paths-that-reach-each-clause)). Pony inserts `else None` when the `try` omits `else` and the body has at least one such error point. A `try ... then` that omits `else` and has no such error point in its body has no `else` path. Any other `try` whose body has no such error point is a compile error.

#### Every expression has one defined evaluation order

Pony defines one evaluation order for every expression. Static checks for variable state and error points follow that order (see [Variable state follows statically reachable control-flow paths](#variable-state-follows-statically-reachable-control-flow-paths)). Compiler optimizations (such as inlining builtin operators) must not change evaluation order.

Pony has no infix binary operator precedence. Pony requires parentheses to mix different infix binary operators. Repeated uses of the same infix binary operator associate left to right.

- **Sequences, tuples, array literals, literal captures, and FFI calls**: Pony evaluates sub-expressions and FFI arguments (`@f(a, b)`) left to right. In a non-actor object literal, Pony evaluates declared field initializers in declaration order before implicit captures. In an actor object literal, Pony evaluates implicit captures at the literal site before enqueuing `create`, and runs declared field initializers asynchronously in declaration order inside `create`. In a lambda, Pony evaluates explicit captures (including `_` capture values) in written order before implicit captures.
- **Infix binary operators (`a + b`, `a == b`, `a and b`, `a or b`, `a is b`, and similar)**: Pony evaluates the left operand first, including any field lookup when an operator name resolves to a field (such as `b.add` in `b + c`) and any chained field lookups from implicit `.apply` calls. That resulting value is the resolved receiver. Pony then evaluates the right operand (except when static `Bool` `and` or `or` short-circuits), followed by any omitted default arguments in parameter order. For a tuple right operand such as `a + (b, c)`, Pony evaluates the elements left to right before any omitted default arguments. This order applies to every infix binary operator — builtin, user-defined, partial, unsafe, `is`, `isnt`, generic, or trait-dispatched — regardless of platform or inlining. Because the resolved receiver stays live while the right operand runs, Pony aliases the resolved receiver's non-ephemeral capabilities before the call (under the aliasing rules in [Pony rejects `iso` and `trn` initializers in `with` blocks](#pony-rejects-iso-and-trn-initializers-in-with-blocks); ephemeral capabilities stay ephemeral) unless the resolved receiver (ignoring enclosing parentheses) is a local variable, parameter, or `this` that the right operand does not consume, reassign, or take the address of. While Pony leaves ephemeral type arguments against non-ephemeral constraints unspecified, Pony also re-checks infix binary operator receiver aliasing at each instantiation (see [Pony type checks generic types and methods once at definition](#pony-type-checks-generic-types-and-methods-once-at-definition)). For `&` type constraints and distributed unions of `&` type constraints, Pony applies **Universal safety, validity, and subtyping checks** in [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member).
- **Short-circuiting `Bool` `and` and `or`**: Infix `and` and `or` short-circuit when two conditions hold on the unreified static types: the left operand's type satisfies `Bool` under capability-ignoring runtime type checking (see [`match` and `as` test runtime type descriptors, never capabilities](#match-and-as-test-runtime-type-descriptors-never-capabilities)), and `Bool.op_and` (or `Bool.op_or`) is a subtype of the resolved method. Short-circuiting depends only on the unreified static types, not on generic specialization. Pony combines those two conditions under **Every sub-check must hold** and reports a compile error if the combined check finishes as `indeterminate` (see [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors)). For `&` type constraints and distributed unions of `&` type constraints, Pony applies **Universal safety, validity, and subtyping checks** in [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member). Pony evaluates the left operand first, and evaluates the right operand only when the left operand is `true` for `and` or `false` for `or`, merging variable state from the skipped and evaluated paths. Explicit calls `a.op_and(b)` and `a.op_or(b)` do not short-circuit and follow the method-call rule below.
- **Method calls and related call forms**: Pony evaluates positional arguments left to right, then `where` named arguments in written order, then the receiver, and finally any omitted callee defaults in parameter order (see [Default arguments are type-level method overloads](#default-arguments-are-type-level-method-overloads)). This order applies to method calls (including explicit operator calls such as `a.add(b)`), chains (`.>`), unary operators (`-a`, `-~a`, `not a`), constructors, index reads (`a(i)`), index updates (`a(i) = v`), and partial applications (`r~f(a)`).
  - **Constructors**: Pony evaluates receiver-expression side effects after provided arguments, then any omitted callee defaults in parameter order, and then runs declared field initializers in declaration order followed by the constructor body. For an actor, both the declared field initializers and the constructor body run asynchronously in the actor's creation message.
  - **Index updates**: `a(i) = v` desugars to `a.update(i where value = v)`. Pony evaluates `v` after positional and explicit `where` arguments, and before `a` and any omitted callee defaults.
  - **Partial applications**: Omitting callee-defaulted parameters on the generated lambda dispatches to the captured receiver's own callee defaults, evaluating each default only when a call to that lambda omits that parameter.
- **Assignment and tuple assignment**: Pony evaluates the right-hand side before the left-hand side. Chained assignments (`a = b = c`) associate right to left. In a tuple assignment `(t1.x, t2.x) = expr`, Pony evaluates the right-hand side first (left to right for a tuple literal), then evaluates and assigns each target left to right.
- **Conditionals and loops**: Pony evaluates `if` and `elseif` conditions top to bottom until one is `true` (or runs `else`). For `ifdef` and `iftype`, Pony selects the first matching branch top to bottom (or `else`) at compile time (see [Pony evaluates `iftype` expression conditions top to bottom at definition and instantiation](#pony-evaluates-iftype-expression-conditions-top-to-bottom-at-definition-and-instantiation)). In a `while` loop, Pony evaluates the condition before the body. In a `repeat` loop, Pony runs the body before the condition. In a `for` loop, Pony evaluates the iterator once (left to right for tuple iterators), and on each iteration calls `has_next()` (short-circuiting left to right) and `next()` (left to right) before running the body.
- **`match`**: Pony evaluates the operand first and tests cases top to bottom. For a tuple pattern, Pony checks tuple type and arity first and then matches elements left to right until the first mismatch. For a value pattern, Pony checks that the matched value has the runtime type required by the pattern's `eq()` parameter before evaluating the pattern expression and calling `eq()`. Pony evaluates a guard only if its pattern matches, and runs the body of the first matching case (or `else`).
- **`with` and exit clauses**: In a `with` block, Pony evaluates initializers left to right, binds the variables once all initializers complete, runs the body, and calls `dispose()` on each binding in reverse written order (including across tuple bindings) on exit. If a `with` initializer jumps or raises an error, Pony exits without running the body or calling `dispose()` on earlier bindings. Pony evaluates a block's normal result, `return` value, or `break` value before running the `try ... then` and `with` `dispose()` clauses crossed on exit, from innermost to outermost (see [Variable state in a `try` comes from the paths that reach each clause](#variable-state-in-a-try-comes-from-the-paths-that-reach-each-clause)).

In the example below, Pony evaluates infix `+` left to right, and evaluates provided arguments before the receiver (and omitted callee defaults after the receiver) for explicit `.add` and `.f` calls:

```pony
primitive P
  fun def_b(): U64 => 0
  fun def_c(): U64 => 0
  fun expr_a(): U64 => 0
  fun expr_d(): U64 => 0
  fun make_p(): P => P

  fun f(a: U64, b: U64 = P.def_b(), c: U64 = P.def_c(), d: U64 = 0) => None

  fun run() =>
    // Infix `+`: `expr_a()`, then `expr_d()`:
    let sum = expr_a() + expr_d()

    // Explicit `.add`: `expr_d()`, then `expr_a()`:
    let sum2 = expr_a().add(expr_d())

    // Method call: `expr_a()`, `expr_d()`, `make_p()`, then `P.def_b()`
    // and `P.def_c()`:
    make_p().f(expr_a() where d = expr_d())
```

#### Return-position auto-consume acts as an implicit `consume` in evaluation order

In a function (`fun`), Pony auto-consumes a local variable or parameter at a reference in a return position if its type at that reference loses capability when aliased. That type includes `iftype` narrowing (see [Pony does not have flow typing](#pony-does-not-have-flow-typing)) and Pony converting an outer non-sendable variable's capability to `tag` inside `recover`. Auto-consume depends on the variable's type at the reference, not on whether the function's return type requires the unaliased capability (for example, returning a `String iso` local from a `fun` returning `String tag`), except for the implicit `None` rule for a `fun` returning `None` below. Return-position auto-consume acts as an implicit `consume` at that reference in evaluation order (see [Every expression has one defined evaluation order](#every-expression-has-one-defined-evaluation-order) and [Variable state follows statically reachable control-flow paths](#variable-state-follows-statically-reachable-control-flow-paths)). Auto-consume never applies to `this` or fields.

A type loses capability when aliased if, after Pony resolves any alias modifier (`!`), it has an `iso`, `trn`, `#send`, or `#any` capability, or is a viewpoint-adapted type whose adapted capability can be `iso` or `trn` (for example, `this->A` bound to a `fun box` not declared directly on a `primitive`, where that `this` can be `ref`). Pony applies this rule directly, inside a tuple, union, or intersection, or after expanding a type alias (see [A type alias is a transparent name for its body](#a-type-alias-is-a-transparent-name-for-its-body)). Pony determines type-parameter constraint capabilities (including mixed tuple and non-tuple unions and enclosing ephemeral `iftype` bounds), `!` resolution, and viewpoint-adapted capabilities using the rules in [Pony rejects `iso` and `trn` initializers in `with` blocks](#pony-rejects-iso-and-trn-initializers-in-with-blocks). Pony does not auto-consume a variable in an `iftype` branch whose combined constraints are definitely unsatisfiable. For `&` type constraints and distributed unions of `&` type constraints, Pony applies **Existential checks** in [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member). Pony also does not auto-consume a variable whose type at that reference keeps its capability when aliased. Types that keep their capability when aliased include `ref`, `val`, `box`, `tag`, `#read`, `#share`, `#alias`, non-ephemeral already-aliased (`!`) types, and viewpoint-adapted types whose adapted capability cannot be `iso` or `trn` (such as `val->A`, `box->A`, `this->A!` for non-ephemeral `A`, or `this->A` bound to a `fun box` declared directly on a `primitive`). While Pony leaves ephemeral type arguments against non-ephemeral constraints unspecified, Pony also re-checks `A!` aliasing and return-position auto-consume at each instantiation (see [Pony type checks generic types and methods once at definition](#pony-type-checks-generic-types-and-methods-once-at-definition)). A named type (`class`, `actor`, `primitive`, `struct`, `trait`, or `interface`) keeps its capability when aliased whenever its own capability does, regardless of its type arguments (such as `Array[String iso] val`). A tuple keeps its capability when aliased if all its elements do, and a union or intersection keeps its capability when aliased if all its members do.

Return positions of a `fun` are the final expression of the function body and the value of a `return` expression. Return positions also propagate into these sub-expressions: the final expression of a sequence (including a parenthesized expression); the `then`, `elseif`, and `else` branches of `if`, `ifdef`, and `iftype`; the case bodies and `else` of `match`; the body and `else` of `try`; the body of `with`; the body and `else` of a loop; the body of `recover`; and the elements of a tuple literal. Sub-expressions outside that list (including `break` values, `try ... then` clauses, conditions, call arguments, and array literal elements) are not return positions. Constructors (`new`) and behaviours (`be`) have no return positions. For a `fun` returning `None` (written or omitted), Pony appends an implicit `None` to the function body, so the body's final written expression is not a return position. The value of an explicit `return` in that function remains a return position.

### Loops

#### `break`, `continue`, and iteration rules apply to a loop's condition and body, not its `else` clause

A `while` or `repeat` construct has three parts: a condition, a body, and an optional `else` clause. A `for` construct has an iterator expression, a variable binding, a body, and an optional `else` clause.

The condition and body of a `while` or `repeat` construct, and the body of a `for` construct, run on each iteration of that construct:

- `break` and `continue` in those iterating parts target that loop construct.
- Rules for code that may run more than once apply to those iterating parts: assigning to a `let` or `embed` field is forbidden, and any outer variable consumed in a condition or body must be reassigned before that part ends and before any `break` or `continue`.

The `else` clause of a `while`, `repeat`, or `for` construct runs at most once when that construct exits without a value, and the iterator expression of a `for` construct runs once before iteration begins. Neither iterates as part of that construct:

- `break` and `continue` in an `else` clause or in a `for` iterator expression target the enclosing loop construct (or fail to compile if there is none) and run any `try ... then` or `with` disposal clauses crossed on the way out.

#### A loop's `else` clause supplies the value when the loop exits without one

`break` with a value exits the loop construct and gives that value as the construct's value. When a `while`, `repeat`, or `for` construct exits without a value from its body or from a `break` with a value, its `else` clause runs and gives the construct's value (defaulting to `None` when the loop omits `else` and that `else` path is statically reachable; see [Pony inserts an implicit `else None` only when the missing `else` path is statically reachable](#pony-inserts-an-implicit-else-none-only-when-the-missing-else-path-is-statically-reachable)).

This covers three exits:

- A `while` condition evaluates to `false`, or a `for` iterator's `has_next()` returns `false`, before the body ever runs.
- `break` without a value executes in the condition or body (including when a `for` iterator's `next()` raises an error).
- `continue` executes in the condition or body, restarting the loop's continuation check (the `while` or `repeat` condition, or a `for` iterator's `has_next()`) with no carried body value, and that check exits without running the body again.

### Errors

#### Every error point is marked where it is written

Every place where an expression can raise an error is marked at that expression. A reader can find every error point in a block without inspecting other code. The marks are:

- `error`.
- `?` on a call to a partial function or partial constructor (including partial operator and index calls such as `+?` or `a(0)?`).
- `as`, which raises an error when the value does not have the target type.

A partial function or constructor is declared with `?`. Behaviours and actor constructors cannot be partial because callers do not wait for them to finish. Bare functions, bare lambdas, and bare lambda types cannot be partial because they use the C calling convention with no error-return ABI. Every call to a partial function or constructor must be marked with `?`. Applying `?` to any expression that cannot raise an error (such as a non-partial function or constructor call, a behaviour call, an actor constructor call, a bare function or bare lambda call, a partial application, or an FFI call) is a compile error.

Compiler-generated calls follow the same rule. A `for` loop catches errors from `next()` internally and exits to its `else` clause (see [A loop's `else` clause supplies the value when the loop exits without one](#a-loops-else-clause-supplies-the-value-when-the-loop-exits-without-one)). A `for` loop calls `has_next()` without `?` outside that catch, a `with` block calls `dispose()` without `?`, and a `match` value pattern calls `eq()` without `?`. None of those methods may be partial where those constructs call them.

#### Variable state in a `try` comes from the paths that reach each clause

A `try` expression has a body, an optional `else` clause, and an optional `then` clause. A `try` catches errors raised in its body and runs its `else` clause (or an implicit `else None` when the `try` omits `else` and its body has a statically reachable error point that no inner `try` catches; see [Pony inserts an implicit `else None` only when the missing `else` path is statically reachable](#pony-inserts-an-implicit-else-none-only-when-the-missing-else-path-is-statically-reachable)). An error raised in the `else` clause runs the `then` clause and then leaves the `try`. An error, `break`, `continue`, or `return` leaving `then` exits the `try` directly and replaces any pending result, jump, or error from the body or `else` clause. On the way to its target, a `break`, `continue`, or `return` leaving `then` runs each crossed enclosing `try`'s `then` clause (when the jump leaves that `try`'s body or `else` clause) and each crossed enclosing `with`'s disposal clause (when the jump leaves that `with`'s body). An error leaving `then` follows the error rules above for enclosing `try` expressions and runs each crossed enclosing `with`'s disposal clause (when the error leaves that `with`'s body). A `then` clause whose statically reachable paths all jump away is a compile error (see [The compiler may reject constructs that have no effect or cannot succeed](#the-compiler-may-reject-constructs-that-have-no-effect-or-cannot-succeed)).

In the `else` clause, in the `then` clause, or after the `try`, each variable has the combined state of the control-flow paths that reach that point. A variable is consumed if it is consumed on any reaching path. A variable is unassigned for reading if it is unassigned on any reaching path. A `let` or `embed` field cannot be assigned again if it is already assigned on any reaching path.

- **Entering `else`**: Paths enter the `else` clause from each error point in the body that no inner `try` catches, including errors leaving an inner `try`'s `else` or `then` clause (see [Every error point is marked where it is written](#every-error-point-is-marked-where-it-is-written)). Each path carries each variable's state at that error point and the effects of any inner `then` clauses it crosses. A consume on a path that leaves the body by `return`, `break`, or `continue` does not reach `else`, unless a crossed inner `then` clause raises an error that no inner `try` catches.
- **Entering `then`**: Paths enter the `then` clause from a normal finish of the body, from a normal finish of the `else` clause (when the `try` has an explicit `else` clause or an implicit `else None`), from each error point in the `else` clause that no inner `try` catches, and from each `return`, `break`, or `continue` that leaves the body or the `else` clause. A path that crosses an inner `try` carries the effects of that inner `then` clause.
- **Exiting the `try`**: After the `try`, each variable has the combined state of the paths that finish the body or the `else` clause normally and then finish the `then` clause normally. Paths leaving the `try` by `return`, `break`, or `continue` from the body or `else` clause, or by an error from the `else` clause, carry the effects of each crossed `then` and `with` disposal clause to their target, not to code after the `try`. An error, `break`, `continue`, or `return` leaving `then` carries its error-point or jump-point variable state in `then`, plus the effects of each crossed `then` and `with` disposal clause, to its target, not to code after the `try`.

Reassigning a consumed `var` local in an `else` or `then` clause is valid, including when the body consumes the local before an error point and the `else` clause assigns it a new value.

In the example below, the `c` branch consumes `x` and leaves through `return 0` before reaching `a(0)?`, so `x` is not consumed in `else` and this compiles. Replacing `return 0` with `error` sends the consumed `x` to `else`, so Pony rejects `x.size()`:

```pony
class Holder
  var keep: String val = ""

  fun ref f(c: Bool, a: Array[U8]): USize =>
    let x: String iso = recover String end
    try
      if c then
        keep = consume x
        return 0
      end
      a(0)?
      0
    else
      x.size()
    end
```

### `with` blocks

#### Pony rejects `iso` and `trn` initializers in `with` blocks

A `with` binding has no syntax for a written type. A program cannot reassign a `with` binding, so the binding refers to the same value when Pony calls `dispose()` on every exit from the `with` body (see [Every expression has one defined evaluation order](#every-expression-has-one-defined-evaluation-order)). Pony aliases the initializer's type for the binding. Because the binding has no written type and Pony calls `dispose()` on the binding on every exit, Pony rejects `iso` and `trn` initializers. Pony does not implicitly alias a non-ephemeral `iso` or `trn` initializer to `tag` or `box`. Pony does not implicitly widen an ephemeral `iso^` or `trn^` initializer. Pony also does not give the `with` body an `iso` or `trn` binding that Pony must dispose on exit.

For each `with` binding, Pony checks the initializer's type before aliasing that type for the binding. For a tuple or nested tuple binding, Pony checks each bound element's type from the initializer before aliasing that element's type for the binding.

Before applying the rules below, Pony resolves any alias modifier (`!`) already present on a checked type (such as `A!` or `this->A!`). Resolving `!` on an ephemeral capability strips `^` without weakening the capability (`iso^` resolves to `iso`, `trn^` to `trn`, `#send^` to `#send`, and `#any^` to `#any`). Resolving `!` on a non-ephemeral capability weakens `iso` to `tag`, `trn` to `box`, `#send` to `#share`, and `#any` to `#alias`. Pony checks each resulting type whether or not it has an ephemeral modifier (`^`). Pony rejects the `with` binding if any checked type matches a rule below:

- **Concrete types, traits, and interfaces**: A concrete type, trait, or interface with capability `iso` or `trn`.
- **Type parameters**: A type parameter `A` whose capability at the `with` initializer is `iso`, `trn`, `#send`, or `#any`. A type parameter's *constraint capability* comes from its constraint and any enclosing `iftype` bounds:
  - An unconstrained type parameter (`[A]`) has constraint capability `#any`. A single-type constraint gives `A` that type's capability (written or default). For a union constraint (`|`), if every member has the same capability, `A` has that capability. Otherwise, `A` has the smallest capability set containing every member's capability (for example, for a class `Resource`, `A: (Resource iso | Resource ref)` has constraint capability `#any`). For an `&` type constraint or an enclosing `iftype` bound, `A`'s constraint capability is the capability (or smallest capability set) covering the capabilities of all valid Pony types that satisfy `A`'s combined constraints (for example, `A: (Resource #read & Resource #send)` narrows to `val`; see [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member)). Pony tracks definition-time ephemerality per capability across `A`'s constraint chain (including transitive bounds such as `U: T`) and enclosing `iftype` bounds. Pony tests non-ephemeral `iso` whenever `A`'s combined constraints permit non-ephemeral `iso`. Pony tests ephemeral `iso^` whenever `A`'s combined constraints permit `iso` or `iso^` and enclosing `iftype` bounds (directly or transitively) require or explicitly permit `iso^` (`iso^`, `#send^`, or `#any^`). When a union permits both non-ephemeral `iso` and ephemeral `iso^`, Pony tests both. Pony applies the same per-capability rule independently for `trn` versus `trn^` (`trn^` or `#any^`). When `A`'s constraint (or combined constraints) restricts `A` to tuples or permits a union mixing tuple and non-tuple members, Pony checks tuple members elementwise alongside any non-tuple members (so the type loses capability when aliased, and fails in `with`, if any non-tuple member or any tuple member's element does). When an enclosing `iftype` bound makes `A`'s combined constraints definitely unsatisfiable, Pony reports no capability conflict in that branch. For `&` type constraints and distributed unions of `&` type constraints, Pony applies **Universal safety, validity, and subtyping checks** in [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member).
  - In an expression, an occurrence of `A` has `A`'s constraint capability unless Pony sets another capability on that occurrence. Examples include `consume <cap>`, `recover`, a capability on a type alias reference, a constructor call on `A`, and typing an outer non-sendable binding as `tag` inside `recover`.
  - Pony accepts `A` when its capability at the `with` initializer is `ref`, `val`, `box`, `tag`, `#read`, `#share`, or `#alias`. Pony rejects an unaliased `A` or ephemeral `A^` directly before aliasing for the binding when `A`'s capability at the `with` initializer is `iso`, `trn`, `#send`, or `#any`. When a program aliases a non-ephemeral `A` beforehand (`A!`), Pony rejects `A!` if `A`'s combined constraints permit `iso` or `iso^` and an enclosing `iftype` bound (directly or transitively) requires or explicitly permits `iso^` (`iso^`, `#send^`, or `#any^`), or if `A`'s combined constraints permit `trn` or `trn^` and an enclosing `iftype` bound (directly or transitively) requires or explicitly permits `trn^` (`trn^` or `#any^`), because resolving `!` on that ephemeral capability strips `^` without weakening `iso` or `trn`. Otherwise, resolving `!` weakens a non-ephemeral `A`, so Pony accepts `A!`. When a program aliases an ephemeral `A^` beforehand (such as through `let b = consume a`), aliasing strips `^` without weakening the capability, so Pony still rejects the resulting `A` when its capability is `iso`, `trn`, `#send`, or `#any`. At a generic definition, Pony checks a `with` binding against `A`'s capability at the `with` initializer.
- **Viewpoint-adapted types**: A viewpoint-adapted type whose adapted capability is `iso`, `trn`, or undefined for any combination of concrete capabilities of each `this->` viewpoint and enclosing type parameter in the check's connected dependency component (see **Connected dependency component** in [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member)):
  - Each `this->` viewpoint keeps its originating `fun box` method's binding and capability range, whether a programmer writes it directly, an expression produces it from `this` or a field read on `this`, Pony infers it from an expected single-method interface's own signature, or Pony propagates it from an enclosing `fun box` method (see [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver)). Within each combination, each `this->` takes `val` or `box` when bound to a `fun box` method declared directly on a `primitive`, and `ref`, `val`, or `box` otherwise. Occurrences of `this->` bound to the same `fun box` method's receiver take the same capability, while `this->` viewpoints bound to different methods vary independently. Each enclosing type parameter takes one concrete capability `c` from its constraint capability (its single concrete capability, or any member of `#read`, `#send`, `#share`, `#alias`, or `#any`). Pony tests `iso` and `trn` ephemerality per capability according to the constraint-chain and enclosing `iftype` bound rule above (non-ephemeral, ephemeral, or both when a union permits both). Every occurrence of the same type parameter takes the same capability `c`.
  - On an aliased occurrence (such as `A!`), Pony applies `!` to `c` (`c!`, stripping `^` without weakening `iso^` or `trn^`, and weakening non-ephemeral `iso` to `tag` and `trn` to `box`). On an ephemeral occurrence (such as `A^`), the occurrence has capability `c^`. Resolving `!` on `c^` strips `^` without weakening `c`. On an occurrence where Pony sets another capability (as listed under **Type parameters**), Pony replaces `c` with that occurrence's resulting capability. When an occurrence has both such a capability change and `!`, Pony replaces `c` before applying `!`.
  - Pony rejects the `with` binding if any combination produces an undefined adapted capability (such as viewing through `tag`) when Pony checks either the binding's type or the call to `dispose()`.
  - For example, in a `fun box` on a class with `A: TagResource #any` (for a class `TagResource` with `fun tag dispose()`), Pony rejects `this->A` (`ref->iso` adapts to `iso`, and `ref->trn` adapts to `trn`). In the same method, Pony accepts `this->A!` (`ref->iso!` adapts to `tag`, and `ref->trn!` adapts to `box`). In a `fun box` on a class, Pony accepts `this->Resource ref` (`ref->ref`, `val->ref`, and `box->ref` adapt to `ref`, `val`, and `box`). For `A: TagResource iso`, Pony accepts `A->A!` (`iso->iso!` adapts to `tag`).
- **Type aliases**: A type alias whose expanded body matches a rule in this list (see [A type alias is a transparent name for its body](#a-type-alias-is-a-transparent-name-for-its-body)).
- **Unions and intersections**: A union or intersection with any member that matches a rule in this list.

While Pony leaves ephemeral type arguments against non-ephemeral constraints unspecified, Pony also re-checks generic `with` bindings at each instantiation (see [Pony type checks generic types and methods once at definition](#pony-type-checks-generic-types-and-methods-once-at-definition)).

To bind an `iso` or `trn` value in a `with` block, convert the value to an allowed capability before or at the `with` initializer (for example, through a typed `let` or `consume ref`). For a non-ephemeral value, you can also alias the value through a `let` binding first when `dispose()` accepts the aliased capability (`tag` for `iso`, `box` for `trn`).

In the example below, these cases compile: converting `consume x` to `Resource ref` in a `let` before the `with` block, writing `consume ref y` directly, aliasing `z2` through a `let`, binding `this->Resource ref` or `this->A!` in a `fun box`, and binding `A!`. Pony rejects these `with` initializers: an ephemeral `iso^`, a non-ephemeral `iso` (even when `dispose()` is `fun tag`), an ephemeral `trn^`, a tuple containing `iso^`, an unaliased `this->A`, and an unaliased `A` (`A: TagResource #any`).

```pony
class Resource
  fun ref work() => None
  fun box dispose() => None

class TagResource
  fun tag dispose() => None

class Holder[A: TagResource #any]
  embed _res: Resource = Resource
  let _item: A

  new create(item: A) =>
    _item = consume item

  fun box use_field() =>
    with r = _res do
      None
    end

  fun box use_aliased_field() =>
    let a: this->A! = _item
    with r = a do
      None
    end

  // Compile error: `this->A` adapts to `iso` and `trn` when `this` is `ref`:
  // fun box use_raw_field() =>
  //   with r = _item do None end

primitive Helper
  fun use_aliased[A: TagResource #any](a: A!) =>
    with r = a do
      None
    end

  // Compile error: `A` has constraint capability `#any`:
  // fun use_raw[A: TagResource #any](a: A) =>
  //   with r = a do None end

actor Main
  new create(env: Env) =>
    let x: Resource iso = recover iso Resource end
    let ref_x: Resource ref = consume x
    with r = ref_x do
      r.work()
    end

    let y: Resource iso = recover iso Resource end
    with r2 = consume ref y do
      r2.work()
    end

    let z1: Resource iso = recover iso Resource end
    let z2: TagResource iso = recover iso TagResource end
    let z3: Resource iso = recover iso Resource end
    let t: Resource trn = recover trn Resource end

    let aliased_z2 = z2
    with r3 = aliased_z2 do
      None
    end

    let held: TagResource iso = recover iso TagResource end
    Helper.use_aliased[TagResource iso](held)
    let h = Holder[TagResource iso](consume held)
    h.use_field()
    h.use_aliased_field()

    // Compile errors: Pony rejects `iso` and `trn` initializers in `with`:
    // with bad1 = consume z1 do bad1.work() end
    // with bad2 = z2 do None end
    // with bad3 = consume t do bad3.work() end
    // with (bad4, ok) = (consume z3, ref_x) do ok.work() end
```

### Patterns

#### A value pattern is an expression

A `match` case has two kinds of pattern. A capture, such as `let s: String`, matches when the operand's type fits and binds the operand to a name. A value pattern, such as `U32(1)`, is an expression: the case evaluates it and compares the operand with its value. A tuple pattern can mix both kinds, as in `(let s: String, U32(1))`.

Every rule that holds for an expression anywhere else holds in a value pattern. A sequence in a value pattern runs each expression in order, and its value is the value of the last one. This should print "x" and then "matched":

```pony
actor Main
  new create(env: Env) =>
    match U32(1)
    | (env.out.print("x"); U32(1)) => env.out.print("matched")
    end
```

A `let` is a capture only when it is the whole pattern, an element of a tuple pattern, or alone in parentheses. A `let` in a sequence with other expressions declares a local, as it does in any other expression.

#### `match` and `as` test runtime type descriptors, never capabilities

Pony defines capability-ignoring runtime type checking, runtime type descriptors, runtime type identity, and per-value runtime type information according to type kind:

- **Capability-ignoring runtime type checking**: Pony ignores outer capability, ephemerality (`^`), and alias modifier (`!`) at top level, on union or intersection members, and on tuple elements, while keeping capabilities, ephemerality (`^`), and alias modifiers (`!`) significant inside nominal type arguments and method signatures. Pony compares nominal type arguments and bare type arguments on `builtin` generics by [static equivalence](#statically-equivalent-types-share-one-memory-representation-and-unify-in-runtime-type-identity-and-descriptors). Pony compares bare elements of a tuple by bare-lambda subtyping (which already fixes outer capability to `val`, so capability-ignoring matching matches bare-lambda subtyping directly; see [Bare functions, bare lambdas, and `addressof` follow C ABI and capability rules](#bare-functions-bare-lambdas-and-addressof-follow-c-abi-and-capability-rules) and [Values of `struct` and bare types carry no per-value runtime type information](#values-of-struct-and-bare-types-carry-no-per-value-runtime-type-information)). Pony applies interface reflexivity, structural method checking, and provides-list transitivity (see [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors) and [Interfaces and traits](#interfaces-and-traits)). Two types match under **mutual capability-ignoring runtime type checking** when each satisfies the other under capability-ignoring runtime type checking.
- **Runtime type descriptors**: Each concrete named type (`class`, `actor`, `primitive`, or `struct`) has type-level metadata, called a **runtime type descriptor**, and each tuple type has a **tuple runtime type descriptor** (see **Tuple runtime type descriptors** below). A value's own outer capability, ephemerality (`^`), and alias modifier (`!`) are not part of the value's runtime type descriptor. Two concrete named types share one runtime type descriptor if and only if they instantiate the same type definition with statically equivalent type arguments at every nesting depth (including capabilities and ephemerality inside compound type arguments, and direct bare type arguments on concrete `builtin` generics). A standalone polymorphic type or standalone bare type has no runtime type descriptor of its own.
- **Tuple runtime type descriptors**: A tuple's runtime type descriptor contains the tuple's arity, the runtime type descriptor of each concrete named-type element (including a `struct` element) and each nested tuple element, and the bare type of each bare element. Pony ignores outer capability, ephemerality (`^`), and alias modifier (`!`) on tuple elements, directly or inside nested tuples. Pony distinguishes non-equivalent bare element types and unifies statically equivalent bare element types. A bare element matches any bare lambda type whose method name and signature it satisfies. For each polymorphic element slot (a `trait`, `interface`, intersection, or union not statically equivalent to a concrete named type or tuple type), the tuple's runtime type descriptor has no element descriptor, and Pony reads each element value's own per-value runtime type information at runtime. Two tuple types share one tuple runtime type descriptor if and only if they have the same arity, their polymorphic element slots align, each pair of concrete named-type elements shares one runtime type descriptor, each pair of nested tuple elements shares one tuple runtime type descriptor recursively, and each pair of bare elements is statically equivalent.
- **Runtime type identity**: Pony assigns a runtime type identity only to concrete named types and tuple types containing no polymorphic elements (directly or inside nested tuples). Concrete named types never share a runtime type identity with tuple types. Statically equivalent concrete named types and statically equivalent tuple types containing no polymorphic elements share one runtime type identity, and all statically equivalent tuple types share one tuple runtime type descriptor (see [Statically equivalent types share one memory representation and unify in runtime type identity and descriptors](#statically-equivalent-types-share-one-memory-representation-and-unify-in-runtime-type-identity-and-descriptors)). Pony reports a compile error if checking shared runtime type identity or a shared tuple runtime type descriptor finishes as `indeterminate` (see [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors)). After accounting for static equivalence (such as a redundant union over one concrete type), Pony defines runtime type identity across four type kinds:
  - **Concrete named types**: Two concrete named types (`class`, `actor`, `primitive`, or `struct`) share one runtime type identity if and only if they share one runtime type descriptor (under **Runtime type descriptors** above).
  - **Tuple types**: A tuple type containing no polymorphic elements at any nesting depth has a runtime type identity corresponding to its tuple runtime type descriptor (so `(U8, String ref)` and `(U8, String val)` share one runtime type identity). A tuple type containing one or more polymorphic elements (directly or inside nested tuples, such as `(Any val, U8)` or `(Stringable val, U8)`) has a tuple runtime type descriptor and has no runtime type identity of its own. Because Pony reads each polymorphic element value's own per-value runtime type information at runtime during `match` and `as`, two tuple types whose aligned polymorphic element slots hold non-equivalent polymorphic types (such as `(Any val, U8)` and `(Stringable val, U8)`) share one tuple runtime type descriptor while matching different runtime values. By contrast, two tuple types whose aligned polymorphic element slots match the same concrete runtime types (such as `(E1 ref, U8)` and `(E2 val, U8)` for structurally identical interfaces `E1` and `E2`) match the same runtime values.
  - **Polymorphic types**: A standalone polymorphic type (a `trait`, an `interface` including regular lambda types, an intersection, or a union that is not statically equivalent to a concrete named type or tuple type) has neither a runtime type identity nor a runtime type descriptor of its own. Because runtime `match`, `as`, and dispatch test each concrete runtime type against each polymorphic type directly (and polymorphic element slots carry no element descriptor), unifying equivalent standalone polymorphic types has no runtime effect. Inside concrete generic type arguments (such as `Array[I1]` versus `Array[I2]` or `P[I1] is P[I2]`), Pony distinguishes and unifies polymorphic types by static equivalence under **Concrete named types** above.
  - **Bare types**: A bare type (a bare lambda or a bare lambda type) has neither a runtime type identity nor a runtime type descriptor of its own. For tuple types containing bare elements and for concrete `builtin` generic types that accept direct bare type arguments (such as `Array` and `Pointer`; see [Values of `struct` and bare types carry no per-value runtime type information](#values-of-struct-and-bare-types-carry-no-per-value-runtime-type-information)), Pony distinguishes non-equivalent bare types and unifies statically equivalent bare types in the containing type's runtime type descriptor. When the containing type has a runtime type identity (concrete `builtin` generic types and tuple types containing no polymorphic elements), Pony applies that same distinction and unification to its runtime type identity.
- **Per-value runtime type information**: At runtime, Pony reads a value's runtime type during `match`, `as`, dynamic dispatch, and identity operations (`is`, `isnt`, and `digestof`) on values of polymorphic types. Values of `class`, `actor`, and single-value `primitive` types (`primitive` types other than `Bool`, integer primitives, and floating-point primitives) carry per-value runtime type information (for example, through an object header: per-instance metadata that points to the value's runtime type descriptor). When a tuple or a `Bool`, integer, or floating-point primitive has a polymorphic static type, Pony provides per-value runtime type information. For example, Pony can wrap (box) the value in an object that carries an object header. Values of `struct` and bare types have no object header. Pony never boxes them and never attaches per-value runtime type information to them (see [Values of `struct` and bare types carry no per-value runtime type information](#values-of-struct-and-bare-types-carry-no-per-value-runtime-type-information)).

Values never carry the reference's own capability or ephemerality at runtime. `match` and `as` test runtime type descriptors, trait or interface membership, and tuple structure, never the reference's capability or ephemerality. For example, `Array[String ref]` and `Array[String val]` are distinct at runtime, while `String ref` and `String val` are not. Therefore, Pony proves capability and ephemerality safety statically across every valid instantiation of enclosing type parameters and `this->` viewpoints in the check's connected dependency component (see **Connected dependency component** in [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member)) and across every runtime-matching alternative of the operand's static type (including fallthrough across `match` cases and matching a tuple through an empty interface). Across union operand alternatives and cross-case fallthrough paths, Pony combines those checks under **Every sub-check must hold** in **Symmetric three-valued combination** in [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors). For each cross-case fallthrough path on an ephemeral operand, Pony negates static reachability-and-fallthrough overlap under **Negation** and combines that result with pairwise alias compatibility under **At least one sub-check must hold**. For each operand alternative `A` and each non-union member `M` of the pattern or target (after expanding transparent type aliases and distributing unions over tuples, combining checks across all members `M` under **Every sub-check must hold**), capability and ephemerality safety holds when at least one of three checks holds (combined under **At least one sub-check must hold**):

- **Non-overlap**: No valid Pony type `R` (over all valid Pony types, not only types reachable in the current program; see [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member)) matches both `A` and `M` under capability-ignoring runtime type checking. Pony tests whether any valid Pony type `R` matches both `A` and `M` and negates that overlap test under **Negation** in **Symmetric three-valued combination** in [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors), so Pony never uses an `indeterminate` overlap test to exempt `A`. Under that overlap test, any two traits, interfaces, or intersections can overlap through a valid intersection type (see [An intersection type combines traits and interfaces with the same capability and ephemerality](#an-intersection-type-combines-traits-and-interfaces-with-the-same-capability-and-ephemerality)).
- **Direct capability and ephemerality safety**: Without testing whether `A` overlaps `M`, `A`'s capability and ephemerality directly satisfy `M`'s capability and ephemerality requirements (and, for a `match` capture or value-pattern `eq()` parameter, `A`'s capability and ephemerality also satisfy assignment to `M`). For same-arity tuples, Pony applies this direct check elementwise. When `A` (at top level or at a matching tuple position) is an empty interface (or an intersection of empty interfaces) and `M` (at the corresponding position) is a tuple, direct safety requires three constraints. First, `A`'s capability is not opaque `tag`. Second, `A`'s capability and ephemerality satisfy every leaf element of `M` other than untyped `_` across all nesting depths (including `let _: T` captures and value-pattern `eq()` parameter leaves). Third, when `A`'s capability is `iso`, `iso^`, `trn`, or `trn^`, every pair of distinct leaf positions of `M` other than untyped `_` (including `let _: T` captures and value-pattern `eq()` parameter leaves) is **pairwise alias-compatible**. Two capabilities are **pairwise alias-compatible** when two distinct references in the same actor can safely have those capabilities for the same object or shared object graph: after Pony resolves any alias modifier (`!`) and strips any ephemeral modifier (`^`), the incompatible concrete capability pairs are `iso` with `iso`, `trn`, `ref`, `val`, or `box`; `trn` with `trn`, `ref`, or `val`; and `ref` with `val`.
- **Union-member coverage**: When the pattern or target is a union, some non-union member `M'` of that union (whether a non-tuple member or a tuple member, after expanding transparent type aliases and distributing unions over tuples) satisfies both **Direct capability and ephemerality safety** on `(A, M')` and universal coverage over `(A, M)`. Universal coverage holds when no valid Pony type `R` matches both `A` and `M` under capability-ignoring runtime type checking while failing to match `M'` under capability-ignoring runtime type checking. To check universal coverage, Pony determines whether any valid Pony type `R` matches `A` and `M` while failing to match `M'`, and negates that result under **Negation** in **Symmetric three-valued combination** (so an `indeterminate` overlap check never passes vacuously, while a member `M'` that covers every `R` matching `A` still passes even when the overlap check for `A` and `M` finishes as `indeterminate`). For each candidate member `M'`, Pony combines **Direct capability and ephemerality safety** on `(A, M')` with universal coverage under **Every sub-check must hold**, and combines those candidate results across all non-union members `M'` of the union under **At least one sub-check must hold**.

Pony reports a compile error if any combined check finishes as `indeterminate`. While Pony leaves ephemeral type arguments against non-ephemeral constraints unspecified, Pony also re-checks `match` and `as` capability and ephemerality safety at each instantiation (see [Pony type checks generic types and methods once at definition](#pony-type-checks-generic-types-and-methods-once-at-definition)). For `&` type constraints and distributed unions of `&` type constraints, Pony applies **Universal safety, validity, and subtyping checks** in [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member).

In `match` and `as`, Pony distinguishes `struct` types at runtime through a containing type whose values carry per-value runtime type information (for example, `((S1 val, U8) | (S2 val, U8))`, `((Pointer[A], U8) | String)`, and `(Array[S1] | Array[S2])`). On a standalone `struct` value (including a generic `struct` such as `Pointer[A]` matched or cast against `Pointer[U8]`), Pony resolves the type test statically at each concrete instantiation without reading per-value runtime type information. That static check suffices because a `struct` has no subtypes and generic type arguments are invariant. Same-type captures (with or without guards) and value patterns that call `eq()` also work on a standalone `struct` value. On a standalone tuple containing a `struct` element (such as `(Pointer[A], U8)` matched or cast against `(Pointer[U8], U8)`), Pony resolves each `struct` element's type test statically per instantiation. Any polymorphic element in that tuple (such as `Any val` in `(Pointer[A], Any val)`) still uses per-value runtime type information.

Pony rejects a bare type directly as the operand, pattern, or target type of `match` or `as` (including through a type alias or viewpoint). For `&` type constraints and distributed unions of `&` type constraints, Pony applies **Universal safety, validity, and subtyping checks** in [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member). By contrast, in `match` and `as`, Pony accepts tuples containing bare elements (such as `(USize, @{(): None})`, `((@{(): None}, U8) | String)`, and `((@{(): None}, U8) | (@{(U8): None}, U8))`) and `builtin` generic types instantiated with direct bare type arguments (such as `(Array[@{(): None}] | Array[@{(U8): None}])`, `(ReadSeq[@{(): None}] | String)`, `(ReadSeq[@{(): None}] & Any box)`, `Pointer[A]` matched against `Pointer[@{(): None}]`, and `((Pointer[@{(): None}], U8) | (Pointer[@{(U8): None}], U8))`). In those containing types, Pony distinguishes non-equivalent bare types and unifies statically equivalent bare types.

`expr as T` tests `expr`'s runtime type against `T` and raises an error on mismatch (see [Every error point is marked where it is written](#every-error-point-is-marked-where-it-is-written)). When a tuple target matches, `expr as T` recursively drops `_` elements (and inner tuples with no remaining elements) from its result. If that leaves a one-element tuple, `expr as T` unwraps it to that element's type. Pony rejects an `as` target when no element remains overall (including bare `_`). On match, `expr as T` preserves `T`'s (or each remaining element's) capability, `^`, and `!`.

#### Static `match` exhaustiveness comes from unguarded type-covering cases

A `match` is statically exhaustive when its qualifying unguarded cases cover the operand's static type. Qualifying patterns are captures (including `let _: T`), `_` tuple elements, `true` and `false` literals, qualifying `primitive` value patterns, and tuples of those. Together, `true` and `false` cover `Bool`. A `primitive` value pattern qualifies only if the `primitive` is not `Bool`, an integer primitive, or a floating-point primitive. Every applicable definition of that `primitive`'s `eq()` (its unguarded `eq()` method, when applicable, and every applicable `iftype` specialization of `eq()`) must accept that `primitive` type and have the body `this is <param>` (comparing `this` with its parameter). A qualifying `primitive` value pattern covers that `primitive` at every capability that `eq()` accepts. For a tuple containing union or `Bool` elements (directly or nested inside tuples or unions), qualifying unguarded cases cover that tuple when they cover every combination of its element union members and `Bool` values (`true` and `false`).

When a `match` is statically exhaustive, Pony rejects any case after the shortest covering prefix and any `else` clause. Pony checks static `match` exhaustiveness and shortest covering prefixes using capability-ignoring runtime type checking (see [`match` and `as` test runtime type descriptors, never capabilities](#match-and-as-test-runtime-type-descriptors-never-capabilities)). For each operand alternative (or expanded tuple combination), Pony combines coverage across qualifying unguarded cases under **At least one sub-check must hold**. Pony combines those per-alternative outcomes across all operand alternatives under **Every sub-check must hold** and reports a compile error if the combined exhaustiveness or shortest-covering-prefix check finishes as `indeterminate` (see [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors)). For `&` type constraints and distributed unions of `&` type constraints, Pony applies **Universal safety, validity, and subtyping checks** in [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member).

### Subtyping and method lookup

#### A call is typed by the receiver's static type

When you call a method on a value, the call has the signature that the method has on the value's static type. If a class narrows the return type of a trait's method, a call through the class gets the narrower type, and a call through the trait gets the trait's type.

```pony
trait Foo
  fun get(): (U64 | String) => "s"

class C is Foo
  new create() => None
  fun get(): U64 => 7

actor Main
  new create(env: Env) =>
    let c = C
    let f: Foo = c
    let a = c.get()  // U64
    let b = f.get()  // (U64 | String)
```

#### An override may return a narrower type and accept wider ones

A method that implements a trait's method may return a narrower type than the trait declares, and may accept wider parameter types. The reverse is a compile error: a class whose `get()` returns `(U64 | String)` cannot provide a trait whose `get()` returns `U64`. This rule is what makes typing a call by the static type safe. A value used as a `Source` never returns something a `Source` caller can't handle.

When comparing two `fun box` methods, Pony aligns their own `this->` viewpoints over `{ref, val, box}` while keeping propagated `this->` viewpoints independent. When comparing a `fun box` method declared directly on a `primitive` against a non-`box` supertype method, that `primitive` method's own `this->` likewise ranges over `{ref, val, box}` (see **Subtyping alignment and independence** in [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver)). In addition to the return-type rule above, for all method kinds (`new`, `fun`, and `be`), a subtype method must:

- Match the supertype's method type-parameter count. Match the supertype's parameter count, or — for non-bare methods — accept additional trailing parameters that each have a callee default (never `= __loc`) (see [Default arguments are type-level method overloads](#default-arguments-are-type-level-method-overloads)).
- Match or widen each parameter type (compared as ephemeral `^`).
- Match the supertype's default-argument contract: declare a callee default wherever the supertype declares a callee default, and declare `= __loc` wherever the supertype declares `= __loc`.
- Match or widen each method type-parameter constraint under exact capability constraint matching (without converting to ephemeral `^`; for example, `val` widens to `#read` or `#share`, not `box`; see [Type parameter constraints and `iftype` conditions require exact capability matching](#type-parameter-constraints-and-iftype-conditions-require-exact-capability-matching)).
- Keep or omit (never add) `?`.
- Preserve `\noalloc\` (see [`\noalloc\`](#noalloc)).
- Match bare-method status (`@`) (only `fun` can be bare).
- Provide a compatible specialization with a matching guard for every remaining guarded (`undecided`) unambiguously reachable `iftype` specialization on the supertype method (see **Unreachable specializations** in [Pony compares `iftype` method specialization guards for override matching and shadowing](#pony-compares-iftype-method-specialization-guards-for-override-matching-and-shadowing), [Type parameter constraints and `iftype` conditions require exact capability matching](#type-parameter-constraints-and-iftype-conditions-require-exact-capability-matching), and [Statically equivalent types share one memory representation and unify in runtime type identity and descriptors](#statically-equivalent-types-share-one-memory-representation-and-unify-in-runtime-type-identity-and-descriptors)). Pony exempts any supertype specialization that enclosing type-argument substitution makes unreachable because its simplified guard evaluates to `false` or because an earlier simplified guard evaluates to `true` or shadows that specialization's simplified guard. When both sides have resolved effective unguarded signatures, Pony checks the subtype's effective unguarded signature against the supertype's effective unguarded signature: on either side, an unambiguously reachable specialization whose simplified guard evaluates to `true` (under **Guard simplification** in [Pony compares `iftype` method specialization guards for override matching and shadowing](#pony-compares-iftype-method-specialization-guards-for-override-matching-and-shadowing)) replaces that side's original unguarded method. When guard evaluation stops at `indeterminate` or within-type guard shadowing leaves a specialization's reachability or an effective unguarded signature unresolved, Pony propagates `indeterminate` under **Override guard matching** in that same section.

Substituting the supertype's enclosing type arguments can make the supertype method's substituted type-parameter constraints definitely unsatisfiable together (admitting no valid instantiation of the supertype method's type parameters, so no caller can invoke that method under [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member)). Even for such an uncallable method, Pony still enforces all method-level structural requirements: method existence, method kind, receiver capability (or constructor capability for `new`), method type-parameter count, parameter count, default-argument contract, and bare-method status (`@`). For an uncallable method, Pony treats the normal signature and specialization checks (parameter types, return type, method type-parameter constraint widening, partiality (`?`), `\noalloc\`, and `iftype` specializations) as vacuously satisfied. Pony checks the negated joint satisfiability of the supertype method's substituted type-parameter constraints under **Non-monotone check boundary** in [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors). Pony combines negated joint satisfiability with those normal signature and specialization checks under **At least one sub-check must hold**. Pony then combines that result with all method-level structural requirements under **Every sub-check must hold**. Therefore, if all method-level structural requirements pass and checking joint satisfiability finishes as `indeterminate`, Pony yields `subtype` if those normal checks pass and `indeterminate` if they do not, instead of silently treating the method as uncallable.

This compiles:

```pony
trait Source
  fun get(): (U64 | String)
  fun put(x: U64): String

class Narrow is Source
  new create() => None
  fun get(): U64 => 7
  fun put(x: (U64 | String)): String => "wide"
```

#### Which body runs is decided at runtime, but the types are not

A call runs the method body of the value's actual type. The call's type still comes from the static type. Calling `get()` on a `Source` that holds a `Narrow` runs `Narrow`'s `get`, and the result is typed `(U64 | String)`. A `match` recovers the `U64`. Using `Source` and `Narrow` from above, this prints "runs Narrow's get: 7":

```pony
actor Main
  new create(env: Env) =>
    let s: Source = Narrow
    match s.get()
    | let n: U64 => env.out.print("runs Narrow's get: " + n.string())
    | let t: String => env.out.print(t)
    end
```

#### Constructors subtype only constructors

Only a constructor (`new`) can subtype a constructor, and a constructor cannot subtype a `fun` or `be`. A subtype constructor must match or narrow both the supertype constructor's return type (the constructed receiver type) and its capability. Constructor capability subtyping is non-ephemeral (for example, `new iso` subtypes `new iso` and `new tag`, not `new ref` or `new val`).

#### Behaviours and functions can subtype each other

Functions (`fun`) and behaviours (`be`) share one subtyping category with contravariant receiver capability (a subtype method may widen the receiver capability). Every `be` has receiver capability `tag`, returns `None`, is non-partial, and is non-bare. A `be` and a `fun` can therefore subtype each other whenever their signatures satisfy Pony's override rules (see [An override may return a narrower type and accept wider ones](#an-override-may-return-a-narrower-type-and-accept-wider-ones)). Only actors can have behaviours, so a `class`, `primitive`, or `struct` cannot inherit any `be` declaration or `iftype` specialization.

In the example below, `SyncNotifier`'s `fun tag notify` implements `Notifiable`'s `be notify`, and `AsyncLogger`'s `be log` implements `Logger`'s `fun tag log`:

```pony
trait tag Notifiable
  be notify(s: String val)

class tag SyncNotifier is Notifiable
  fun tag notify(s: String box) => None

trait tag Logger
  fun tag log(s: String ref)

actor AsyncLogger is Logger
  be log(s: String tag) => None
```

#### Tuple elements keep their own subtyping rules

A tuple has no reference capability of its own. Pony forbids applying a capability to a type alias whose expanded body is a top-level tuple (see [A type alias is a transparent name for its body](#a-type-alias-is-a-transparent-name-for-its-body)). Sendability (see [A type is sendable when its capability prevents data races across actors](#a-type-is-sendable-when-its-capability-prevents-data-races-across-actors)), aliasing (`!`), and ephemerality (`^`) apply elementwise.

A tuple is a subtype of another tuple when both have the same arity and each element is a subtype of the corresponding element. A tuple is a subtype of an empty interface (such as `Any` with a given capability and ephemeral modifier) if and only if every element of the tuple is a subtype of that interface with the same capability and ephemeral modifier. Likewise, a tuple satisfies an empty-interface constraint (in a type parameter or `iftype` condition) with a capability or capability set (such as `Any val`, `Any #read`, `Any #send`, `Any #share`, `Any #alias`, or `Any #any`) if and only if every element satisfies that constraint (see [Type parameter constraints and `iftype` conditions require exact capability matching](#type-parameter-constraints-and-iftype-conditions-require-exact-capability-matching)). Both empty-interface rules apply recursively to nested tuples. Because a `struct`, a bare type, a `\nosupertype\` type, and an unconstrained type parameter are not subtypes of `Any` on their own, a tuple holding one is not either.

For example, `(USize, Worker tag)` is a subtype of `Any tag` and satisfies `Any #send`. It is not a subtype of `Any val` and does not satisfy `Any #read`, because `Worker tag` is not a subtype of `Any val` and does not satisfy `Any #read`. Similarly, `(String ref, String val)` is a subtype of `Any box` and satisfies `Any #read`, and is not a subtype of `Any ref`.

In the example below, `(USize, Worker tag)` satisfies `Any #send` because both `USize` (`val`) and `Worker tag` (`tag`) are sendable, while instantiating `ReadQueue[Entry]` (`Any #read`) is a compile error:

```pony
actor Worker

type Entry is (USize, Worker tag)

class SendQueue[T: Any #send]
  fun ref push(x: T) => None

class ReadQueue[T: Any #read]
  fun ref push(x: T) => None

actor Main
  new create(env: Env) =>
    SendQueue[Entry].push((1, Worker))
    // Compile error: Worker tag does not satisfy Any #read:
    // ReadQueue[Entry].push((1, Worker))
```

#### Values of `struct` and bare types carry no per-value runtime type information

A `struct` value has C-compatible layout with no object header. A value of a bare type (a bare lambda or a bare lambda type) is a raw C function pointer with no object header. Pony never boxes a `struct` value or a value of a bare type and never attaches per-value runtime type information to those values (see [`match` and `as` test runtime type descriptors, never capabilities](#match-and-as-test-runtime-type-descriptors-never-capabilities)). Therefore, neither a `struct` nor a bare type can be a member of a union or intersection type. This rule applies wherever a program or the compiler forms a union or intersection type: in a type expression, from the branches of a control-flow expression (`if`, `ifdef`, `iftype`, `match`, `try`, `while`, `repeat`, or `for`; for `iftype` branches that do not form a union, see [Pony derives a valid Pony type for values leaving an `iftype` branch](#pony-derives-a-valid-pony-type-for-values-leaving-an-iftype-branch)), or from another expression such as an array literal. For `&` type constraints and distributed unions of `&` type constraints, Pony applies **Universal safety, validity, and subtyping checks** in [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member).

Only specific generics in `builtin` accept direct `struct` or bare type arguments: `Array[A]`, `Pointer[A]`, `Pointer._convert[B]`, `ArrayKeys[A, B]`, `ArrayValues[A, B]`, `ArrayPairs[A, B]`, `ReadSeq[A]`, `ReadElement[A]`, `Seq[A]`, `ResizableSeq[A]`, and `Iterator[A]` accept both `struct` and bare type arguments (on `A`, and on `B` for `Pointer._convert[B]`), and `NullablePointer[A]` requires a `struct` type argument. No other generic named type or generic method (including other generic types and methods in `builtin`) accepts a direct `struct` or bare type argument. By contrast, a tuple containing a `struct` or bare element (such as `(Pointer[U8], U8)` or `(@{(): None}, U8)`) is a tuple type, so any generic type or method accepts that tuple when the generic's constraints allow it. Pony expands transparent type aliases before checking the union/intersection rule and the generic type-argument rule (for example, `type MyPtr[A] is Pointer[A]` accepts a `struct` or bare type argument when its constraints allow that argument and its expanded body is valid at the use site). For `&` type constraints and distributed unions of `&` type constraints on generic type arguments (including `NullablePointer`), Pony applies **Universal safety, validity, and subtyping checks** in [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member).

A `struct` is not a subtype of any trait or interface (including `Any`). A bare type has capability `val` and is not a subtype of `Pointer[None]` or any trait or interface (including `Any`). A bare type is a subtype only of its own type (under bare-lambda nominal identity and retained enclosing type arguments and `this->` capabilities; see [Bare functions, bare lambdas, and `addressof` follow C ABI and capability rules](#bare-functions-bare-lambdas-and-addressof-follow-c-abi-and-capability-rules) and **Bare-lambda identity** in [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver)) or of a bare lambda type whose method name and signature it satisfies.

A `struct` type still has a runtime type descriptor and a runtime type identity. Pony uses them in `match`, `as`, and polymorphic identity operations (`is`, `isnt`, and `digestof`) through a containing type whose values carry per-value runtime type information. On standalone generic `struct` types (and `struct` elements of standalone tuples) in `match` and `as`, Pony resolves the `struct` type test statically per instantiation. A bare type has no runtime type descriptor and no runtime type identity of its own. For the `match` and `as` rules on `struct` types (including `Pointer` and `NullablePointer`), on tuples containing bare elements, and on the `builtin` generic types listed above, see [`match` and `as` test runtime type descriptors, never capabilities](#match-and-as-test-runtime-type-descriptors-never-capabilities) and [Statically equivalent types share one memory representation and unify in runtime type identity and descriptors](#statically-equivalent-types-share-one-memory-representation-and-unify-in-runtime-type-identity-and-descriptors).

#### Pony does not have flow typing

Control flow does not narrow the type of an existing variable or type parameter. A variable keeps its declared or inferred type throughout its scope, regardless of assignments, checks, branches, or early exits. Narrowing in Pony is strictly lexical: a `match` capture introduces a new binding inside its case, an `iftype` expression applies a compile-time subtype bound only inside its `then` branch, and an `iftype` method specialization applies its guard only inside that method.

- **`match`**: Matching a value does not narrow the matched variable itself, whether inside a matching case, in later cases, in `else`, or after an early exit. To use a narrower type, bind a capture (`| let n: U64 => ...`). An exhaustiveness check tests whether a `match` covers every case of the operand's type. It does not subtract earlier cases from the operand's type in later cases or `else`.
- **`iftype`**: An `iftype A <: B then ... else ... end` adds the subtype bound `A <: B` only inside the lexical scope of `then`. That bound does not carry past an early exit from `else`. Pony also has no negative subtype constraints, so failing `A <: B` does not narrow `A` in `elseif`, in `else`, or after an early exit from `then`.

Even though `x` cannot be `None` in the `else` branch, `x` still has type `(U64 | None)`, so `ponyc` rejects this:

```pony
actor Main
  new create(env: Env) =>
    let x: (U64 | None) = None
    match x
    | None => None
    else
      let n: U64 = x
    end
```

Similarly, execution can reach `let n: U64 = x` only when `A <: U64` holds, but `iftype` narrows `A` only inside `then`, so `ponyc` rejects this:

```pony
primitive P
  fun f[A](x: A): U64 =>
    iftype A <: U64 then
      None
    else
      return 0
    end
    let n: U64 = x
    n
```

#### Statically equivalent types share one memory representation and unify in runtime type identity and descriptors

Two types are statically equivalent when each satisfies the other under exact capability and exact ephemerality constraint matching, not under ordinary subtyping. Under that matching, concrete capabilities must be identical, capability sets must cover the same concrete capabilities, and `iso` or `trn` ephemerality must match (see [Type parameter constraints and `iftype` conditions require exact capability matching](#type-parameter-constraints-and-iftype-conditions-require-exact-capability-matching)). Pony combines both directions of static equivalence symmetrically under **Every sub-check must hold** and reports a compile error if checking static equivalence finishes as `indeterminate` (see [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors)). For example, `(U8 | None)` and `(None | U8)` are statically equivalent. For traits or interfaces `T1` and `T2` and an empty interface `Empty` with the same capability and ephemerality, `T1` and `(T1 & Empty)` are statically equivalent, and `(T1 & T2)` and `(T2 & T1)` are statically equivalent. Structurally identical interfaces with the same capability and ephemerality are also statically equivalent. By contrast, for a class `Foo`, `Foo box` and `(Foo val | Foo box)` are subtypes of each other, not statically equivalent. Likewise, `Foo tag` and `(Foo ref | Foo tag)` are subtypes of each other, not statically equivalent. `Foo iso` and `(Foo iso^ | Foo iso)` are also not statically equivalent because `Foo iso^` is ephemeral and `Foo iso` is non-ephemeral. While Pony leaves ephemeral type arguments against non-ephemeral constraints unspecified, Pony also re-checks static equivalence at each instantiation (see [Pony type checks generic types and methods once at definition](#pony-type-checks-generic-types-and-methods-once-at-definition)).

Statically equivalent types share one memory representation. Statically equivalent concrete named types and statically equivalent tuple types containing no polymorphic elements share one runtime type identity, and all statically equivalent tuple types share one tuple runtime type descriptor. Pony also unifies statically equivalent polymorphic types inside concrete generic type arguments, and distinguishes non-equivalent bare types while unifying statically equivalent bare types inside tuple elements and concrete `builtin` generic type arguments. For how Pony assigns runtime type descriptors, runtime type identities, and per-value runtime type information across concrete named types, tuple types, standalone polymorphic types, `struct` types, and bare types, see [`match` and `as` test runtime type descriptors, never capabilities](#match-and-as-test-runtime-type-descriptors-never-capabilities) and [Values of `struct` and bare types carry no per-value runtime type information](#values-of-struct-and-bare-types-carry-no-per-value-runtime-type-information).

`Bool`, integer primitives, and floating-point primitives have multiple values. Every other `primitive` type has a single value. Pony creates one singleton object per runtime type identity for those `primitive` types. Comparing a value of one of those `primitive` types with a value of a statically equivalent type with `is` returns `true`. For example, for a generic single-value `primitive` `P[T]`, comparing `P[(U8 | None)]` with `P[(None | U8)]` with `is` returns `true`.

Statically equivalent types can still differ in compile-time declarations and declared method signatures. For example, structurally identical interfaces with the same capability and ephemerality can declare different parameter names, default arguments, default type arguments, default method bodies, mutual-subtype return or parameter types (such as `Foo box` versus `(Foo val | Foo box)`), or a behaviour (`be`) versus a `fun tag`.

#### An intersection type combines traits and interfaces with the same capability and ephemerality

Every member of an intersection type (after expanding transparent type aliases, distributing any enclosing viewpoint, and flattening nested intersections) must be a `trait` or `interface` (including a viewpoint-adapted `trait` or `interface` such as `T->Stringable`). Pony rejects any intersection type that contains a concrete type (`class`, `actor`, `primitive`, `struct`, or bare type), a tuple, a union, or a type parameter (directly or as the right-hand side of `->`).

Every member of an intersection type must also have the same capability and ephemerality. To compare two members with concrete capabilities (after adapting any viewpoint with a concrete origin), Pony resolves any alias modifier (`!`) using the aliasing rules in [Pony rejects `iso` and `trn` initializers in `with` blocks](#pony-rejects-iso-and-trn-initializers-in-with-blocks) and ignores `^` on capabilities where ephemerality has no effect (`ref`, `val`, `box`, and `tag`). The two members' resulting capability and ephemerality must be identical. For example, for traits or interfaces `T1` and `T2`, `(T1 ref & T2 ref)` and `(T1 iso^ & T2 iso^)` are valid intersection types. By contrast, `(T1 ref & T2 box)`, `(Stringable val & Any box)`, `(Stringable ref & Any tag)`, `(T1 iso^ & T2 iso)`, `(U8 & String val)`, and `(String val & Stringable val)` are compile errors.

- **Generic viewpoints (`this->` and `T->`)**: Every pair of intersection members must satisfy both rules above under every valid instantiation of enclosing type parameters and `this->` viewpoints in the intersection type's connected dependency component (see **Connected dependency component** in [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member) and [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver) for the capabilities each `this->` takes):
  - **Instantiation scope**: Valid instantiations of a type parameter `T` in that connected dependency component are the types that Pony allows as type arguments for `T`'s generic and that satisfy `T`'s constraint and any enclosing `iftype` bounds under exact capability constraint matching (see [Type parameter constraints and `iftype` conditions require exact capability matching](#type-parameter-constraints-and-iftype-conditions-require-exact-capability-matching)). A type parameter `T` used on the left of `->` takes only valid non-tuple, non-union origins (see **Viewpoint origins** in [Viewpoint adaptation maps a member's capability through the origin's capability](#viewpoint-adaptation-maps-a-members-capability-through-the-origins-capability)). In each instantiation, every occurrence of the same type parameter takes the same type, and each `this->` takes one concrete capability from its originating `fun box` method's capability range. Occurrences of `this->` bound to the same `fun box` method's receiver take the same capability, while `this->` viewpoints bound to different methods vary independently. Pony rejects the intersection type if any instantiation makes a viewpoint-adapted member's adapted capability undefined (such as `T->Stringable ref` when `T` can be `tag`). In an `iftype` branch where `T`'s combined constraints are definitely unsatisfiable, Pony reports no intersection-type error. For `&` type constraints and distributed unions of `&` type constraints, Pony applies **Universal safety, validity, and subtyping checks** in [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member).
  - **Definition-time ephemerality**: At a generic definition, Pony tracks ephemerality per capability across each type parameter's constraint chain (including transitive bounds such as `U: T`) and enclosing `iftype` bounds. Pony tests non-ephemeral `iso` whenever the type parameter's combined constraints permit non-ephemeral `iso`. Pony tests ephemeral `iso^` whenever the type parameter's combined constraints permit `iso` or `iso^` and enclosing `iftype` bounds (directly or transitively) require or explicitly permit `iso^` (`iso^`, `#send^`, or `#any^`). When a union permits both non-ephemeral `iso` and ephemeral `iso^`, Pony tests both. Pony applies the same per-capability rule independently for `trn` versus `trn^` (`trn^` or `#any^`). Pony applies any `!` written on the right-hand side of a viewpoint-adapted member to that right-hand side before adapting through the origin, and adapts any `^` written on that right-hand side according to [Viewpoint adaptation maps a member's capability through the origin's capability](#viewpoint-adaptation-maps-a-members-capability-through-the-origins-capability).
  - **Instantiation-time check**: While Pony leaves ephemeral type arguments against non-ephemeral constraints unspecified, Pony also re-checks intersection types at each instantiation (see [Pony type checks generic types and methods once at definition](#pony-type-checks-generic-types-and-methods-once-at-definition)).
  - **Examples**: For traits or interfaces `T1` and `T2`, Pony accepts `(this->T1 ref & this->T2 ref)` inside `fun box`, `(T->T1 ref & T->T2 ref)` for `T: Any val` or `T: Any #read`, and `(T->T1 iso^ & T2 iso^)` for `T: Any iso`. Pony rejects `(T->T1 iso & T->T2 iso^)` for `T: Any iso` because non-ephemeral `T` gives `T1 iso` and `T2 iso^`. Pony also rejects `(T->T1 ref & T2 ref)` for `T: Any #read` because when `T` is `val`, `T->T1 ref` adapts to `T1 val` while `T2 ref` stays `T2 ref`.
- **Where Pony checks**: Outside a type alias definition, Pony validates an intersection type after expanding transparent type aliases, distributing any enclosing viewpoint (`L->(A & B)` distributes to `(L->A & L->B)`), and flattening nested intersections. Pony rejects any resulting intersection type that fails these rules, whether a programmer writes it directly (including as a type argument or inside a generic type or method definition) or Pony produces it (such as by expanding a type alias or applying viewpoint adaptation). For example, both `val->(T1 ref & T2 box)` and `val->Pair` (for `type Pair is (T1 ref & T2 box)`) distribute to the valid intersection `(T1 val & T2 val)`, while `val->(U8 & String)` still fails because `U8` and `String` are concrete types.
- **Type aliases**: Pony checks a type alias only after expanding it and distributing any enclosing viewpoint at each use site, not at the alias definition (see [A type alias is a transparent name for its body](#a-type-alias-is-a-transparent-name-for-its-body) for expansion rules).

These rules apply to intersection types. They do not apply to `&` in provides lists (`is (T1 & T2)`). They also do not apply to `&` type constraints in type parameter constraints or on the right-hand side of `<:` in `iftype` expressions and `iftype` method specialization guards. Inside a type argument (such as `Array[(T1 ref & T2 box)]`) or inside a lambda-type or bare-lambda-type parameter or return type, `&` still forms an intersection type, so these rules apply there. For how Pony checks `&` type constraints, see [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member).

#### Pony synthesizes an order-independent signature for method calls on unions and intersections

Neither unions nor intersections have fields or constructors. For a method call on a union or intersection, Pony synthesizes an order-independent signature (see [Order of type declarations, methods, intersections, and unions doesn't change meaning](#order-of-type-declarations-methods-intersections-and-unions-doesnt-change-meaning)). All methods that contribute to the call must have compatible parameter counts and method type-parameter counts (see [Default arguments are type-level method overloads](#default-arguments-are-type-level-method-overloads)):

- **Unions `(A | B)`**: Every member must declare or inherit the method. Values never carry reference capability at runtime (see [`match` and `as` test runtime type descriptors, never capabilities](#match-and-as-test-runtime-type-descriptors-never-capabilities)), so runtime dispatch cannot distinguish union members that share a runtime type with different capabilities. Therefore, whenever any member's method is `fun box`, Pony first computes one merged dispatched `this` capability in `{ref, val, box}` across all union members from each member's receiver capability, ephemerality, and resolved method kind. Pony then uses that merged capability to instantiate each `fun box` member's own `this->` and evaluate its `iftype` specialization guards (see **Union receivers** in [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver)). Pony checks each member's receiver capability and automatic receiver recovery sendability rules individually. Each call argument must satisfy every member's parameter type. The call's return type is the union of the members' return types. The call is partial (`?`) if any member's method is partial.
- **Intersections `(A & B)`**: At least one member must declare or inherit the method and satisfy the method's receiver capability (including through automatic receiver recovery); those members are the contributing members. When multiple members contribute, each parameter accepts the union of their parameter types. The return type is the intersection of their return types. The call is non-partial if any contributing member's method is non-partial.
- **Type parameters with `&` type constraints**: When a receiver is a type parameter whose combined constraints form an `&` type constraint or a distributed union of `&` type constraints, Pony applies the intersection rule across members of each `&` type constraint and the union rule across branches of a distributed union. For `indeterminate` `&` type constraints and distributed-union branches (including member lookup, receiver-capability or automatic-recovery checking, and synthesized call signatures), Pony applies **Member lookup and call signature synthesis** in [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member).
- **Collapsing and validity**: Before checking union or intersection validity, Pony collapses redundant members across contributing methods in two order-independent phases. First, Pony eliminates every member `M` that another member `N` strictly subsumes under the applicable collapsing rule below. For a synthesized union, `N` strictly subsumes `M` when `M` satisfies `N` and `N` does not satisfy `M` under exact capability and exact ephemerality constraint matching. For a synthesized intersection, `N` strictly subsumes `M` when `N` is a subtype of `M` and `M` is not a subtype of `N` under ordinary subtyping. For each pair of members `M` and `N`, Pony combines the two directions of strict subsumption (negating the reverse direction) under **Every sub-check must hold** in [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors). For each member `M`, Pony then combines those strict-subsumption checks across the other members under **At least one sub-check must hold**. Second, among the remaining members, Pony deduplicates statically equivalent members whose compile-time declarations and declared method signatures match, keeping one representative per equivalence class (subject to **Differing declarations** below). If any member's combined strict-subsumption check or any remaining pair's static-equivalence check finishes as `indeterminate`, Pony reports a compile error. The two collapsing rules and their limits are:
  - **Synthesized unions**: Pony eliminates narrower members under exact capability and exact ephemerality constraint matching (see [Type parameter constraints and `iftype` conditions require exact capability matching](#type-parameter-constraints-and-iftype-conditions-require-exact-capability-matching)) and deduplicates statically equivalent remaining members as above. For example, `String val` and `Stringable val` collapse to `Stringable val`, while `Foo box` and `Foo val` do not collapse.
  - **Synthesized intersections**: Pony eliminates wider members under ordinary subtyping (keeping the narrower subtype) and deduplicates statically equivalent remaining members (see [Statically equivalent types share one memory representation and unify in runtime type identity and descriptors](#statically-equivalent-types-share-one-memory-representation-and-unify-in-runtime-type-identity-and-descriptors)) as above. For example, when two contributing methods return the same `#read` type parameter `T` or the same `struct` `S`, Pony yields `T` or `S`, not `(T & T)` or `(S & S)`. Likewise, when two contributing methods on an intersection return `String iso^` and `String val`, Pony collapses the return type to `String iso^`, and when two return `String val` and `Stringable val`, Pony collapses the return type to `String val`. By contrast, when two contributing methods return mutual subtypes that are not statically equivalent (such as `Foo box` and `(Foo val | Foo box)`) or disjoint types (such as `String val` and `U8 val`), Pony does not collapse those return types and rejects intersection-type formation.
  - **Differing declarations**: In both rules, Pony does not collapse two distinct statically equivalent types whose compile-time declarations or declared method signatures differ, whether directly or recursively inside compound types or generic type arguments. Keeping both types in a synthesized union or valid intersection — and rejecting pairs that contain a type other than a trait or interface in a synthesized intersection (such as `Array[E1]` and `Array[E2]` for structurally identical interfaces `E1` and `E2` with different parameter names) — preserves order-independent named-argument, default-argument, and method-signature checks.
  - **Validity**: Pony rejects the call if any resulting synthesized type is invalid: a synthesized union for a provided parameter on an intersection, a synthesized union or intersection for an unbound partial-application parameter, or a synthesized union or intersection for the return type. Invalid synthesized types include an intersection with mismatched capability or ephemerality, an intersection containing a concrete type, tuple, union, or type parameter (directly or as the right-hand side of `->`), and a union or intersection containing a `struct` or bare type.

In the example below, `u.get()` returns `(String | None)`, and `u.put(U8(1))` satisfies both `A.put` and `B.put`. For `out.print("hi")`, Pony checks `OutActor tag` against `be print` and `OutClass ref` against `fun ref print` individually. For `both.tag_name()`, Pony intersects the return types of `HasA` and `HasB`:

```pony
class A
  fun get(): String => "a"
  fun put(x: (U8 | String)) => None

class B
  fun get(): None => None
  fun put(x: (U8 | Bool)) => None

interface tag OutActor
  be print(s: String)

interface ref OutClass
  fun ref print(s: String)

interface box HasA
  fun tag_name(): Stringable val

interface box HasB
  fun tag_name(): Equatable[String] val

primitive Use
  fun call(
    u: (A | B),
    out: (OutActor tag | OutClass ref),
    both: (HasA & HasB))
  =>
    let r: (String | None) = u.get()
    u.put(U8(1))
    out.print("hi")
    let name: (Stringable val & Equatable[String] val) = both.tag_name()
```

#### Union and intersection subtyping is order-independent, handles recursive interfaces, and does not distribute

Union and intersection subtyping follows these rules (see [Order of type declarations, methods, intersections, and unions doesn't change meaning](#order-of-type-declarations-methods-intersections-and-unions-doesnt-change-meaning)):

- **Unions**: `(A | B) <: T` holds if and only if `A <: T` and `B <: T`. When `T` is a union, that left-hand rule applies first. For a non-union `T` (including an intersection such as `(X & Y)`), `T <: (A | B)` holds if `T <: A` or `T <: B`.
- **Intersections**: `T <: (A & B)` holds if and only if `T <: A` and `T <: B`. `(A & B) <: T` holds if `A <: T` or `B <: T`. When `T` is an interface, `(A & B) <: T` also holds if, for every method of `T`, at least one member of `(A & B)` satisfies that method structurally, and the shared capability and ephemerality of `(A & B)` satisfy `T`'s capability and ephemerality. Pony expands type aliases and resolves type-parameter constraints and viewpoints transparently during this check.
- **Recursive interfaces**: Recursive structural checks and provides-list transitivity on unions and intersections follow the cycle, transitivity, and termination rules in [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors).
- **No distributivity**: Pony does not distribute tuples over unions (for example, `((A | B), C)` is not automatically a subtype of `((A, C) | (B, C))`). The reverse direction, `((A, C) | (B, C)) <: ((A | B), C)`, still holds under the union and tuple subtyping rules.

#### Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors

Pony checks subtyping (`S <: T`) structurally for interfaces and nominally (by type definition and provides lists) for `class`, `actor`, `primitive`, `struct`, and `trait` types (see [Interfaces and traits](#interfaces-and-traits)). Pony checks tuples, unions, intersections, and expanded transparent type aliases componentwise (see [A type alias is a transparent name for its body](#a-type-alias-is-a-transparent-name-for-its-body)). Pony uses four **matching relations**: ordinary subtyping, exact capability constraint matching, exact capability and exact ephemerality constraint matching (see [Type parameter constraints and `iftype` conditions require exact capability matching](#type-parameter-constraints-and-iftype-conditions-require-exact-capability-matching) and [Statically equivalent types share one memory representation and unify in runtime type identity and descriptors](#statically-equivalent-types-share-one-memory-representation-and-unify-in-runtime-type-identity-and-descriptors)), and capability-ignoring runtime type checking (see [`match` and `as` test runtime type descriptors, never capabilities](#match-and-as-test-runtime-type-descriptors-never-capabilities)). Each check runs under one **active matching relation**.

Pony permits recursive interfaces, valid recursive type aliases (see [A recursive type alias must pass through a type argument, have a base case, and have no expansive type-argument cycle](#a-recursive-type-alias-must-pass-through-a-type-argument-have-a-base-case-and-have-no-expansive-type-argument-cycle)), and methods on generic types (or generic methods) whose signatures change type arguments recursively (such as `class GrowBare[X]` with `fun f(): GrowBare[W[X]]`). Therefore, during a recursive subtype check, Pony can reach cyclic chains or chains whose types grow without bound. Pony evaluates recursive subtype checks under eight rules:

- **Three outcomes**: Every subtype check `S <: T` finishes as **`subtype`**, **`definitely not a subtype`**, or **`indeterminate`**. An `indeterminate` outcome comes either from an expansive recursive cycle (defined under **Guaranteed definite termination** in **Termination and the `indeterminate` boundary** below) or from a cyclic non-monotone check (where a non-monotone sub-check revisits an already in-progress pair from outside that sub-check, or where an expansive recursive cycle crosses a non-monotone check boundary; see **Non-monotone check boundary** below). Pony uses that distinction in **Provides-list transitivity** below. Pony reports a compile error whenever a required top-level subtype check finishes as `indeterminate` (see **Where Pony reports `indeterminate` compile errors** below). Pony never silently treats `indeterminate` as `definitely not a subtype`.
- **Symmetric three-valued combination**: When Pony combines multiple sub-checks, Pony propagates `indeterminate` symmetrically so declaration order cannot change the outcome. When Pony applies these combination rules to another three-valued check (such as satisfiability, [constructive refutation](#pony-evaluates-iftype-clauses-using-four-valued-evaluation-and-constructive-refutation), or exhaustiveness), a definite pass maps to `subtype` and a definite fail maps to `definitely not a subtype`:
  - **Every sub-check must hold**: If any sub-check finishes as `definitely not a subtype`, the whole check finishes as `definitely not a subtype`, even if another sub-check finishes as `indeterminate`. Otherwise, if all sub-checks finish as `subtype`, the whole check finishes as `subtype`. Otherwise, the whole check finishes as `indeterminate`. When the combined result is `indeterminate`, that result involves a cyclic non-monotone check if any `indeterminate` sub-check involves a cyclic non-monotone check (otherwise, that result comes solely from an expansive recursive cycle). Pony applies this rule to local checks (outer capability, ephemerality, `struct`, bare, and `\nosupertype\`), every component of a method signature check under [An override may return a narrower type and accept wider ones](#an-override-may-return-a-narrower-type-and-accept-wider-ones), and all methods of a target interface. Pony also applies this rule to all type arguments of a nominal generic, both directions of static equivalence and mutual capability-ignoring runtime type checking, strict-subtype checks, bare-lambda parameter and return type checks, all elements of a tuple, all left-hand members of `(A | B) <: T`, all right-hand members of `T <: (A & B)` and right-hand `&` type constraints, and all concrete instantiations of a capability set or generic viewpoint. Pony also applies this rule to `&` type constraints, `iftype` override guards, `iftype` expressions, call-site type-argument inference, `match` and `as` safety and exhaustiveness, and whole-program checking.
  - **At least one sub-check must hold**: If any sub-check finishes as `subtype`, the whole check finishes as `subtype`, even if another sub-check finishes as `indeterminate`. Otherwise, if all sub-checks finish as `definitely not a subtype`, the whole check finishes as `definitely not a subtype`. Otherwise, the whole check finishes as `indeterminate`. When the combined result is `indeterminate`, that result involves a cyclic non-monotone check if any `indeterminate` sub-check involves a cyclic non-monotone check (otherwise, that result comes solely from an expansive recursive cycle). Pony applies this rule to interface reflexivity alongside structural method checking (see **Interface reflexivity** below), candidate entries of a type's provides list for nominal trait subtyping, provides-list transitivity candidates (see **Provides-list transitivity** below), any right-hand member of `T <: (A | B)`, any member or combined structural check of `(A & B) <: T`, and matching each target interface method across members of an intersection. Pony also applies this rule to synthesized union and intersection collapsing, `&` type constraints, `iftype` override guards, `iftype` expressions, call-site type-argument inference, static `match` exhaustiveness, and whole-program checking.
  - **Negation**: When Pony negates a sub-check (such as the reverse direction of a strict-subtype check or negating `&` type-constraint satisfiability), Pony swaps `subtype` and `definitely not a subtype` while keeping `indeterminate` and its cause unchanged.
- **Interface reflexivity**: For any interface `I` (with zero or more type parameters), `I[A1, ..., An]` satisfies `I[B1, ..., Bn]` when `I[A1, ..., An]`'s outer capability and ephemerality satisfy `I[B1, ..., Bn]`'s outer capability and ephemerality under the active matching relation and each corresponding pair of type arguments is statically equivalent (see [Statically equivalent types share one memory representation and unify in runtime type identity and descriptors](#statically-equivalent-types-share-one-memory-representation-and-unify-in-runtime-type-identity-and-descriptors)). Pony combines this reflexive check with structural method checking under **At least one sub-check must hold** above. Pony therefore still checks instantiations (such as covariant or contravariant generic interfaces) structurally when their type arguments are not statically equivalent.
- **Cycle matching**: Pony defines coinductive cycle matching (closing a cycle by treating an already-in-progress pair as holding) over a chain of in-progress subtype pairs `(S, T)`. Any conforming implementation algorithm produces the same outcomes. While comparing method signatures during a subtype check, Pony introduces method type parameters and `this->` viewpoints distinct from any enclosing type parameters and enclosing `this->` viewpoints (see [Viewpoint adaptation maps a member's capability through the origin's capability](#viewpoint-adaptation-maps-a-members-capability-through-the-origins-capability) and **Subtyping alignment and independence** in [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver)). When Pony reaches a pair `(S2, T2)` that matches an earlier in-progress pair `(S1, T1)` on that chain under the same matching relation, Pony treats `(S2, T2)` as holding while checking the enclosing cycle (subject to **Non-monotone check boundary** below). That match requires matching outer capabilities, ephemerality (`^`), and alias modifiers (`!`) where the active matching relation checks them (under **Outer capability, ephemerality, and alias modifier** below), and requires matching up to **alpha-equivalence** after expanding non-recursive transparent type aliases, subject to five rules:
  - **Alpha-equivalence renaming**: Pony builds a set of introduced method type parameters and introduced `this->` viewpoints to rename at `(S1, T1)` (called the **renamed set at `(S1, T1)`**). A one-to-one renaming maps each introduced method type parameter in that renamed set to a distinct introduced method type parameter at `(S2, T2)`, and maps each introduced `this->` viewpoint in that renamed set to a distinct introduced `this->` viewpoint at `(S2, T2)`. Applying that renaming to `(S1, T1)` yields a renamed pair that matches `(S2, T2)` under **Outer capability, ephemerality, and alias modifier** and **Matching shapes** below, without capturing any unrenamed free type parameter or `this->` viewpoint in scope at `(S2, T2)`. To build that renamed set, Pony starts from every introduced method type parameter and introduced `this->` viewpoint appearing in `(S1, T1)` and repeatedly adds three kinds of items in scope at `(S1, T1)` until no new item qualifies:
    - Any introduced method type parameter or introduced `this->` viewpoint mentioned in the declared constraint of a member already in the set.
    - Any introduced method type parameter whose declared constraint mentions a member already in the set.
    - Any introduced method type parameter or introduced `this->` viewpoint mentioned in an active `iftype` bound that mentions a member already in the set.
  - **Environment conditions**: The renaming must satisfy three environment conditions. First, for each introduced method type parameter `A1` in the renamed set mapped to `A2`, `A2`'s combined constraints at `(S2, T2)` (both its declared constraint and its active `iftype` bounds in scope at `(S2, T2)`) must satisfy `A1`'s renamed combined constraints at `(S1, T1)` under exact capability and exact ephemerality constraint matching. Second, for each introduced `this->` viewpoint `V1` in the renamed set mapped to `V2`, `V2`'s active capability range at `(S2, T2)` must be a subset of `V1`'s active capability range at `(S1, T1)`. Third, Pony checks every active `iftype` bound in scope at `(S1, T1)` (from active narrowings of `iftype` method specialization guards) that mentions any introduced method type parameter or introduced `this->` viewpoint in the renamed set. After Pony applies that renaming, each such renamed active `iftype` bound from `(S1, T1)` must match or shadow an active `iftype` bound in scope at `(S2, T2)` (under **Clause and structural matching** or **Guard shadowing** in [Pony compares `iftype` method specialization guards for override matching and shadowing](#pony-compares-iftype-method-specialization-guards-for-override-matching-and-shadowing), using exact capability and exact ephemerality constraint matching). Pony permits stronger constraints and extra active `iftype` bounds at `(S2, T2)` because stronger bounds at `(S2, T2)` restrict the instantiations that `(S1, T1)` already covers.
  - **Outer capability, ephemerality, and alias modifier**: Under capability-sensitive matching relations, two named types, intersections, or type parameters match when they have the same outer capability, ephemerality (`^`, ignoring `^` on capabilities and capability sets where ephemerality has no effect), and resolved aliasing state (`!`, after resolving `!` on concrete capabilities and capability sets). By contrast, two recursive type-alias references match only when their unexpanded (raw) written outer capability (including absence of a written capability) and raw written modifier (none, `!`, or `^`) match identically. For recursive type-alias references, Pony does not resolve `!` on concrete capabilities or capability sets and does not ignore `^` on `ref`, `val`, `box`, `tag`, `#read`, `#share`, or `#alias`, because a written capability and modifier on a type-alias reference apply separately to non-top-level tuples and nested alias references during unfolding (see [A type alias is a transparent name for its body](#a-type-alias-is-a-transparent-name-for-its-body)). Under capability-ignoring runtime type checking, Pony instead ignores outer capability, ephemerality (`^`), and alias modifier (`!`) at top level, on recursive type-alias references, on union or intersection members, and on tuple elements while keeping capabilities, ephemerality (`^`), and alias modifiers (`!`) significant inside nominal type arguments and method signatures.
  - **Matching shapes**:
    1. **Named types**: `S1` and `S2` instantiate the same named type definition with statically equivalent type arguments, and `T1` and `T2` instantiate the same named type definition with statically equivalent type arguments.
    2. **Intersections**: `S1` and `S2` are intersections with equivalent member sets regardless of member order (under static equivalence, or under mutual capability-ignoring runtime type checking when ignoring outer capabilities), and `T1` and `T2` instantiate the same interface definition with statically equivalent type arguments.
    3. **Recursive type aliases**: At least one side of `(S1, T1)` and `(S2, T2)` is a recursive type-alias reference (or a compound type containing one). Pony checks outer capabilities, ephemerality (`^`), and alias modifiers (`!`) as specified in **Outer capability, ephemerality, and alias modifier** above. Pony compares recursive type-alias references without unfolding them, requiring the same alias definition and statically equivalent alias type arguments. Pony matches named types by the same definition and statically equivalent type arguments. Pony matches intersections and unions by order-independent equivalent member sets (under static equivalence, or under mutual capability-ignoring runtime type checking when ignoring outer capabilities). Pony matches tuples by equal arity and elementwise matching, bare elements inside tuples by static equivalence, and type parameters by the same type parameter under the renaming. Pony matches viewpoint-adapted types by matching the origin under the renaming and recursively matching the right-hand side under these recursive type-alias rules.
  - **Non-matching fallback**: During cycle matching, Pony can run a cycle-matching sub-check (static equivalence or mutual capability-ignoring runtime type checking on type arguments or intersection or union member sets, one-way constraint matching on introduced method type parameters, or clause matching or guard shadowing on active `iftype` bounds). If that sub-check finishes as `indeterminate` or depends cyclically on a cycle-matching sub-check already in progress, Pony treats the candidate in-progress pair `(S1, T1)` as not matching and continues checking rather than aborting the chain.
- **Non-monotone check boundary**: A sub-check is non-monotone when treating an enclosing in-progress check as `subtype` can flip a guard or negated satisfiability result from `true` to `false` or vice versa. Coinductive cycle matching is sound only across monotone sub-checks. Pony therefore enforces a **non-monotone check boundary** whenever Pony enters any of five non-monotone sub-checks inside subtyping:
  - **Covered non-monotone sub-checks and pre-boundary pairs**: A **pre-boundary pair** is any earlier in-progress pair already on the chain before Pony enters one of those five sub-checks (each called a **covered non-monotone sub-check**). Inside any covered non-monotone sub-check, Pony never treats an enclosing pre-boundary pair as holding. Pony still closes fresh cycles that start inside that check by cycle matching. For nested covered non-monotone sub-checks, Pony enforces the same boundary against all pairs already on the chain before Pony enters each nested covered non-monotone sub-check. Pony establishes a non-monotone check boundary when entering any of these five covered non-monotone sub-checks:
    - `iftype` specialization guard evaluation.
    - Same-type `iftype` guard shadowing (declaration-level shadowing and within-type shadowing during guard simplification).
    - `iftype` guard disjointness (see **Earlier overlapping specializations** in [Pony compares `iftype` method specialization guards for override matching and shadowing](#pony-compares-iftype-method-specialization-guards-for-override-matching-and-shadowing)).
    - Negated joint satisfiability of a supertype method's substituted type-parameter constraints (see [An override may return a narrower type and accept wider ones](#an-override-may-return-a-narrower-type-and-accept-wider-ones)).
    - Negated `&` type-constraint or distributed-union branch satisfiability (such as left-hand `&` type-constraint matching and method type-parameter constraint widening; see [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member)).
  - **Checks that establish no new boundary**: Pony does not establish a new non-monotone check boundary when matching override guard clauses mutually (see **Clause and structural matching** in [Pony compares `iftype` method specialization guards for override matching and shadowing](#pony-compares-iftype-method-specialization-guards-for-override-matching-and-shadowing)), when checking coverage by earlier unambiguously reachable supertype specializations (see **Unreachable specializations** and **Earlier overlapping specializations** in that same section), or when matching or checking shadowing on active `iftype` bounds during cycle matching (see **Environment conditions** above). Pony still enforces every active enclosing non-monotone check boundary (blocking every enclosing pre-boundary pair already on the chain). Outside any covered non-monotone sub-check, no enclosing pre-boundary pair is active. Therefore, structurally identical recursive interfaces with `iftype` guards remain statically equivalent whenever guard evaluation itself does not re-enter the enclosing interface pair — including guards testing unrelated types and guards whose method type-parameter constraints do not mention the recursive interface (such as `fun f[A: Any ref](): U8 iftype A <: I1`; see [Statically equivalent types share one memory representation and unify in runtime type identity and descriptors](#statically-equivalent-types-share-one-memory-representation-and-unify-in-runtime-type-identity-and-descriptors)). By contrast, when Pony compares two distinct recursive interfaces whose guard evaluation itself depends on that enclosing interface pair, guard evaluation re-enters the pair across the non-monotone check boundary and Pony finishes the check as `indeterminate` (while reflexive `I1 <: I1` still succeeds via **Interface reflexivity** above). Inside an active covered non-monotone sub-check, Pony still blocks enclosing pre-boundary pairs and finishes any revisit matching a pre-boundary pair as `indeterminate`.
  - **Local checks and pre-boundary matching**: Before comparing a pair `(S2, T2)` inside a covered non-monotone sub-check against enclosing pre-boundary pairs, Pony runs local non-recursive checks (outer capability, ephemerality, `struct`, bare, and `\nosupertype\`) on `(S2, T2)` under `(S2, T2)`'s active matching relation. If any local check fails, Pony immediately finishes checking `(S2, T2)` as `definitely not a subtype`. Otherwise, if `(S2, T2)` matches an enclosing pre-boundary pair `(S1, T1)` under **Cycle matching** above (without requiring the same matching relation), Pony finishes checking `(S2, T2)` as `indeterminate` (involving a cyclic non-monotone check) and propagates that outcome under **Symmetric three-valued combination**. For that pre-boundary match, when Pony checks neither pair under capability-ignoring runtime type checking, Pony applies the capability-sensitive branch of **Outer capability, ephemerality, and alias modifier** and **Matching shapes** above. In that branch, Pony compares raw written outer capability and raw written modifier on recursive type-alias references, compares outer capability, ephemerality (`^`), and resolved aliasing state (`!`) on named types, intersections, and type parameters, and compares intersection and union member sets by static equivalence. When Pony checks either pair under capability-ignoring runtime type checking, Pony applies the capability-ignoring branch of both rules. In that branch, Pony ignores outer capability, ephemerality (`^`), and alias modifier (`!`) at top level, on recursive type-alias references, named types, type parameters, union or intersection members, and tuple elements, and compares intersection and union member sets under mutual capability-ignoring runtime type checking.
  - **Expansive recursive cycles crossing a boundary**: An expansive recursive cycle crosses a non-monotone check boundary when a covered non-monotone sub-check lies on the chain between an earlier pair of the expansive recursive cycle and its expanded revisit. When Pony stops such a cycle at the cutoff (see **Universal termination and implementation-defined cutoff** below), Pony finishes the check as `indeterminate` (involving a cyclic non-monotone check). By contrast, when Pony stops an expansive recursive cycle with no covered non-monotone sub-check between its earlier pair and its expanded revisit (whether outside every covered non-monotone sub-check or wholly within one), Pony finishes the check as `indeterminate` solely due to an expansive recursive cycle.
- **Termination and the `indeterminate` boundary**:
  - **Guaranteed definite termination**: An **expansive recursive cycle** is a cyclic dependency through type definitions or method signatures whose unfolding produces strictly larger non-equivalent types across iterations — in type arguments, compound types, guards, introduced method type parameters, or introduced `this->` viewpoints — even when an `iftype` specialization guard or finite mismatch stops unfolding after finitely many steps. Pony evaluates that cycle structure after expanding non-recursive transparent type aliases, normalizing flat unions and intersections, and reducing idempotent viewpoints. Every finite subtype check with no cyclic non-monotone check (see **Non-monotone check boundary** above) and no expansive recursive cycle terminates with a definite result (`subtype` or `definitely not a subtype`) without stopping at a fixed depth limit, regardless of declaration order (see [Order of type declarations, methods, intersections, and unions doesn't change meaning](#order-of-type-declarations-methods-intersections-and-unions-doesnt-change-meaning)). Such finite checks include:
    - Deep type-argument nesting (such as `Array[Array[Array[Array[Array[U8]]]]]`).
    - Type-argument permutations such as rotations (for example, checking `Rot[A, B, C]` with `fun f(): Rot[B, C, A]` against `RotI[X, Y]` with `fun f(): RotI[Y, X]`, which repeats an in-progress pair after six steps).
    - Generic methods whose signatures introduce method type parameters without forming an unbounded chain (such as checking `class C[X]` with `fun f[B: Any val](x: X): C[B]` against `interface I[X]` with `fun f[B: Any val](x: X): I[B]`, where cycle matching closes `(C[B2], I[B2])` against `(C[B1], I[B1])` by alpha-equivalence).
    - Finite non-cyclic growth and non-expansive `iftype` specialization transitions that do not form an expansive recursive cycle. One example is acyclic parameter-dependency growth, such as `class Cascade[X, Y, Z]` with `fun f(): Cascade[P, W[X], W[Y]]`, where the parameter dependency from `X` to `Y` to `Z` has no cycle and stabilizes after finitely many steps. Another example is a non-expansive `iftype` transition, such as checking `OneStep[U8]` (where `fun f(): OneStep[W[U8]] iftype X <: U8` leads to a non-expansive unguarded `fun f(): (OneStep[X] | OneStep[W[U8]])`) or transitioning from a non-expansive unguarded method to a concrete specialization. By contrast, a method whose unguarded signature expands its own type arguments recursively forms an expansive recursive cycle and falls under the implementation-defined cutoff in **Universal termination and implementation-defined cutoff** below, even when an `iftype` guard matches before the unguarded method after finitely many steps. For example, checking `StopC[U8]` (where `fun f(): U8 iftype X <: W[W[W[W[W[U8]]]]]` matches before the unguarded `fun f(): (StopC[W[X]] | U8)`) against an interface `StopI` with `fun f(): (StopI | U8)` falls under that cutoff.
    - Repeated idempotent or finitely stabilizing transformations. Examples include flat-union additions of already-fixed types that add no new members after the first step (such as `class Sneaky[X]` with `fun f(): Sneaky[(X | U8)]`, where `((String | U8) | U8)` is statically equivalent to `(String | U8)`), idempotent enclosing viewpoints (such as `T->(T->X)` reducing to `T->X`), and nested viewpoints over a fixed finite set of concrete or enclosing origins (not freshly introduced on each revisit around the cycle).
    - Chains of distinct types and finite intersections.
  - **Universal termination and implementation-defined cutoff**: Every subtype check terminates:
    - **Local checks and fallbacks**: Before finishing a pair `(S, T)` as `indeterminate`, Pony runs local non-recursive checks (outer capability, ephemerality, `struct`, bare, and `\nosupertype\`) under **Every sub-check must hold**. Pony also checks cycle matching, interface reflexivity (see **Interface reflexivity** above), and provides-list transitivity (following **Provides-list transitivity** below) under **At least one sub-check must hold**. When Pony reaches a cyclic non-monotone check or an expansive recursive cycle (including growing type arguments, unions, intersections, type aliases, guards, or an unbounded accumulation of introduced method type parameters or introduced `this->` viewpoints during the check) and does not settle the check through those rules or by proving `definitely not a subtype`, Pony finishes the check as `indeterminate`.
    - **Cutoff and five constraints**: Outside the guaranteed finite checks above, the cutoff for stopping an expansive recursive cycle is implementation-defined. This cutoff applies both to unbounded expansive recursive cycles (such as `GrowBare[X]`) and to expansive recursive cycles that would otherwise settle after finitely many steps (such as a method whose unguarded signature expands its own type arguments recursively even when an `iftype` specialization guard matches after finitely many steps, or an expansive recursive cycle that reaches a finite mismatch after finitely many steps). Every implementation must satisfy five constraints. First, every check must terminate. Second, every guaranteed finite check above must produce a definite result. Third, every cutoff outcome must remain independent of the orderings in [Order of type declarations, methods, intersections, and unions doesn't change meaning](#order-of-type-declarations-methods-intersections-and-unions-doesnt-change-meaning) (alongside symmetric three-valued combination). Fourth, every cutoff outcome must match on every supported platform (see [Type checking is platform-independent](#type-checking-is-platform-independent)). Fifth, no implementation may silently treat `indeterminate` as `definitely not a subtype`.
    - **Priority rationale**: Pony requires these five constraints to satisfy Correctness in [The Pony Philosophy](ENGINEERING.md#the-pony-philosophy). Outside the guaranteed finite checks above, Pony leaves the exact cutoff implementation-defined to keep the programmer-facing contract simple under Simplicity in [The Pony Philosophy](ENGINEERING.md#the-pony-philosophy) (relying on guaranteed finite checks and provides-list transitivity rather than a fixed step-count limit) and to keep builds fast under Reasonable build time in [Building, upgrading, and using libraries](ENGINEERING.md#building-upgrading-and-using-libraries). Under Completeness in [The Pony Philosophy](ENGINEERING.md#the-pony-philosophy), Pony guarantees the useful definite finite subset above without specifying a universal cutoff. Under [The Pony Philosophy](ENGINEERING.md#the-pony-philosophy), Simplicity takes precedence over No ambiguity (programmer predictability for expansive recursive cycles) and Fully defined semantics (identical cutoffs across implementations) in [Reading and writing Pony](ENGINEERING.md#reading-and-writing-pony). Implementations may therefore differ on whether a program depending on a finitely settling expansive recursive cycle compiles, so programmers writing portable code must not rely on one. Because conforming implementations never treat `indeterminate` as `definitely not a subtype`, two conforming implementations never both compile the program with different runtime behavior.
  - **Declaration validity**: Unlike expansive recursive type aliases (which have no finite type structure, so Pony rejects them at definition time), Pony allows declaring a type whose methods can cause an expansive recursive cycle or a cyclic non-monotone check (including a method whose `iftype` specialization guard evaluates to `undecided` at definition time). Such a type has a finite representation and valid uses: through nominal traits, through provides-list transitivity, or in checks against unrelated interfaces whose other methods fail as `definitely not a subtype`. Allowing these declarations follows Minimal impact on other code in [Reading and writing Pony](ENGINEERING.md#reading-and-writing-pony) and Completeness in [The Pony Philosophy](ENGINEERING.md#the-pony-philosophy). Pony evaluates each `iftype` specialization guard at definition time (stopping once a guard evaluates to `true`, matching `iftype` expressions; see [Pony selects `iftype` method specializations in declaration order](#pony-selects-iftype-method-specializations-in-declaration-order)). Pony still validates types, `&` type-constraint satisfiability, each `iftype` specialization's signature against the unguarded method on the same type, and declaration-level `iftype` guard shadowing at definition time. Pony reports an `indeterminate` compile error only when one of those checks or another required subtype check finishes as `indeterminate`, or when a checked `iftype` condition or guard evaluates to `indeterminate`.
- **Provides-list transitivity**: When direct structural checking against an interface `T` finishes as `indeterminate` solely due to an expansive recursive cycle (neither a revisit of an enclosing pre-boundary pair inside a covered non-monotone sub-check nor an expansive recursive cycle crossing a non-monotone check boundary), Pony falls back to provides-list entries under these rules:
  - **Named types**: For a `class`, `actor`, `primitive`, `trait`, or `interface` `S`, `S <: T` holds under the active matching relation if any `trait` or `interface` type — or valid intersection of those types — reached directly or transitively through `S`'s provides list (with `S`'s outer capability and ephemerality) satisfies `T`. Pony combines those provides-list checks symmetrically under **At least one sub-check must hold**.
  - **Intersections**: For an intersection `S`, Pony builds candidate types from `S`'s members. For each candidate, Pony replaces one or more members of `S` that declare provides-list entries with one or more `trait` or `interface` types reached directly or transitively through each chosen member's provides list (forming a valid intersection and keeping each replaced member's outer capability and ephemerality). Pony checks those candidate types against `T` and combines those candidate checks symmetrically under **At least one sub-check must hold**.
  - **Constraints**: Three constraints apply to this fallback. First, Pony excludes `struct` (a `struct` is not a subtype of any trait or interface) and requires `T` to be an `interface` (nominal trait subtyping never uses this fallback, and an interface is never a subtype of a trait). Transitive provides-list traversal is finite because provides declarations (`is`) are acyclic (see [Interfaces and traits](#interfaces-and-traits)). Second, when Pony validates a declared `is P` entry on a type `S`, Pony always starts by checking `S` structurally against `P` directly at the top level without short-circuiting through `S`'s own provides list. Once a recursive sub-check during that validation finishes as `indeterminate` solely due to an expansive recursive cycle, provides-list transitivity applies uniformly both during and outside `is ...` validation. Third, Pony runs this fallback only when direct structural checking finishes as `indeterminate` solely due to an expansive recursive cycle. Therefore, Pony never overrides a direct result of `definitely not a subtype` or an `indeterminate` outcome involving a cyclic non-monotone check — including an expansive recursive cycle that crosses a non-monotone check boundary (see **Non-monotone check boundary** above).
- **Where Pony reports `indeterminate` compile errors**: During type checking, Pony reports a compile error whenever a required subtype check, static-equivalence check, or `&` type-constraint check finishes as `indeterminate` after Pony applies the applicable combination rule. These required checks include assignments, calls, overrides, type-parameter constraints, `&` type constraints, short-circuiting `Bool` `and` and `or`, synthesized union and intersection collapsing, bare-lambda branch combination, `this->` simplification, leaving `iftype` branches, automatic `recover iso` array literals, contextual type inference, call-site type-argument inference, static equivalence, `iftype` declarations, inherited `iftype` guards, `iftype` overrides, and `match` and `as` capability, ephemerality, and exhaustiveness checks. Two exceptions apply during type checking. First, for `iftype` expressions and `iftype` specialization guards, Pony applies four-valued `iftype` evaluation before reporting an error (see [Pony evaluates `iftype` clauses using four-valued evaluation and constructive refutation](#pony-evaluates-iftype-clauses-using-four-valued-evaluation-and-constructive-refutation), [Pony selects `iftype` method specializations in declaration order](#pony-selects-iftype-method-specializations-in-declaration-order), and [Pony evaluates `iftype` expression conditions top to bottom at definition and instantiation](#pony-evaluates-iftype-expression-conditions-top-to-bottom-at-definition-and-instantiation)). Second, for the optional checks under [The compiler may reject constructs that have no effect or cannot succeed](#the-compiler-may-reject-constructs-that-have-no-effect-or-cannot-succeed), Pony never uses an `indeterminate` check to prove that an `as` cast is redundant, that an `is` or `isnt` comparison has a statically fixed result, or that a `match` pattern or `as` target can never match. Those optional checks remain optional; Pony adds no mandatory compile errors for them. Pony also reports a compile error for `indeterminate` checks during post-type-checking **Whole-program full instantiation** (see [Pony type checks generic types and methods once at definition](#pony-type-checks-generic-types-and-methods-once-at-definition)) and during whole-program checking (see [Whole-program checking rejects indeterminate layout, dispatch, runtime type, and identity checks](#whole-program-checking-rejects-indeterminate-layout-dispatch-runtime-type-and-identity-checks)).

In the example below, the five-level nested `Array`, the six-step rotation `Rot[P1, P2, P3] <: RotI[R1, R2]`, `GrowWithTrait[P1] <: LoopI`, and reflexive `GrowI[P1] <: GrowI[P1]` all compile. Pony proves `GrowWithTrait[P1] <: LoopI` through `GrowWithTrait`'s `is LoopT` provides-list entry (and the same fallback applies to `is` entries for interfaces, such as `class GrowWithIface[X] is LoopI`). Checking `GrowBare[P1]` against `LoopI` is a compile error because the check enters an expansive recursive cycle, and checking `Flip` against `FlipI` is a compile error because evaluating `Flip.f`'s `iftype` guard re-enters `Flip <: FlipI` across a non-monotone check boundary:

```pony
primitive P1
primitive P2
primitive P3
primitive R1
primitive R2

class W[X]

interface RotI[X, Y]
  fun f(): RotI[Y, X]

class Rot[A, B, C]
  fun f(): Rot[B, C, A] => Rot[B, C, A]

interface LoopI
  fun f(): LoopI

interface GrowI[X]
  fun grow(): GrowI[W[X]]

trait LoopT
  fun f(): LoopT

class GrowWithTrait[X] is LoopT
  fun f(): GrowWithTrait[W[X]] => GrowWithTrait[W[X]]

class GrowBare[X]
  fun f(): GrowBare[W[X]] => GrowBare[W[X]]

interface FlipI
  fun f[A: Flip](): U8

class Flip
  fun f[A: Any ref](): U8 iftype A <: FlipI => 1
  fun f[A: Any ref](): (U8 | String) => "no"

actor Main
  new create(env: Env) =>
    let deep: Array[Array[Array[Array[Array[U8]]]]] =
      Array[Array[Array[Array[Array[U8]]]]]
    let rot: RotI[R1, R2] = Rot[P1, P2, P3]
    let ok: LoopI = GrowWithTrait[P1]
    // Compile error: checking `GrowBare[P1] <: LoopI` enters an expansive recursive cycle,
    // and `GrowBare` provides no type satisfying `LoopI`:
    // let bad: LoopI = GrowBare[P1]
    // Compile error: evaluating `Flip.f`'s guard under `A: Flip` re-enters `Flip <: FlipI`
    // across a non-monotone check boundary:
    // let bad_flip: FlipI = Flip

  fun id(g: GrowI[P1]): GrowI[P1] => g
```

#### Pony evaluates `iftype` clauses using four-valued evaluation and constructive refutation

Pony evaluates `iftype` expression conditions and `iftype` method specialization guards to `true`, `false`, `undecided`, or `indeterminate` (**four-valued `iftype` evaluation**). Each clause has the form `L <: R` (with subject `L` and right-hand side `R`), tested under exact capability constraint matching (see [Type parameter constraints and `iftype` conditions require exact capability matching](#type-parameter-constraints-and-iftype-conditions-require-exact-capability-matching)), not ordinary subtyping. An outcome is `undecided` only before full instantiation, when uninstantiated (**open**) type parameters or uninstantiated (**open**) `this->` viewpoints (regardless of their constraints or capability ranges) prevent a definite result. A clause or pair `(L, R)` is **type-closed** when it contains no open type parameters and no open `this->` viewpoints after expanding non-recursive transparent type aliases (see [A type alias is a transparent name for its body](#a-type-alias-is-a-transparent-name-for-its-body)) and simplifying any `this->` viewpoints that simplify away under **When `this->` simplifies away** in [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver); otherwise it is **open**. An outcome is `indeterminate` when Pony reaches a cyclic non-monotone check (under **Non-monotone check boundary**) or an expansive recursive cycle (see [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors)).

Pony evaluates an `L <: R` clause in three ordered steps:

1. **Provability (`true`)**: Pony checks whether `L` satisfies `R` directly under exact capability constraint matching, using all enclosing constraints, active `iftype` bounds, and active `this->` capability ranges from **Capability range** in [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver). When `R` is an `&` type constraint, Pony combines member checks symmetrically under **Every sub-check must hold** (so a definite failure on one member yields `definitely not a subtype` even if another member check finishes as `indeterminate`; for an open clause, if Pony also constructively refutes that member under **Constructive refutation (`false`)** below, Pony refutes the clause to `false` under **`&` type constraint on `R`**). If the provability check finishes as `subtype`, Pony evaluates the clause to `true`. For a type-closed clause, if the provability check finishes as `definitely not a subtype`, Pony evaluates the clause to `false`, and if it finishes as `indeterminate`, Pony evaluates the clause to `indeterminate` (without running constructive refutation or returning `undecided`).
2. **Constructive refutation (`false`)**: Otherwise (for an open clause whose provability check does not finish as `subtype`), Pony runs constructive refutation (defined below) on the open clause. If constructive refutation yields `refuted`, Pony evaluates the clause to `false`.
3. **`indeterminate` or `undecided`**: When provability does not finish as `subtype` and constructive refutation does not yield `refuted`, Pony evaluates the clause to `indeterminate` if either check finishes as `indeterminate`, and to `undecided` otherwise (deferring evaluation until full instantiation). When an open clause evaluates to `indeterminate`, that outcome involves a cyclic non-monotone check if provability or constructive refutation finishes as `indeterminate` involving a cyclic non-monotone check (otherwise, that outcome comes solely from an expansive recursive cycle).

For constructive refutation, Pony evaluates an open pair `(L, R)` to **`refuted`** (making the `iftype` clause `false`), **`not refuted`**, or **`indeterminate`** under four mechanics:

- **Outcomes and combination**: Under **Symmetric three-valued combination**, `refuted` maps to `subtype` and `not refuted` maps to `definitely not a subtype`. Pony combines the four constructive checks below under **At least one sub-check must hold** and combines component sub-checks symmetrically under **Every sub-check must hold** or **At least one sub-check must hold**, so an `indeterminate` sub-check never silently yields `refuted` or `not refuted`.
- **Active matching relation**: Pony begins under exact capability constraint matching as its active matching relation. Pony keeps that active matching relation across unions, `&` type constraints, and tuple elements, and switches to exact capability and exact ephemerality constraint matching whenever structural refutation recurses into invariant type arguments or bare parameter and return types.
- **Alias unfolding and cycle tracking**: Pony expands non-recursive transparent type aliases eagerly and unfolds recursive type-alias references on demand, preserving outer capability, ephemerality (`^`), and alias modifier (`!`) under [A type alias is a transparent name for its body](#a-type-alias-is-a-transparent-name-for-its-body). Pony tracks in-progress open pairs `(L, R)` under the active matching relation for cycle detection, matching recursive type-alias references without unfolding them (as in **Recursive type aliases** in [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors)). Pony treats a revisited in-progress open pair as `not refuted`.
- **Type-closed sub-pairs**: Whenever recursive structural refutation below reaches a type-closed sub-pair (as defined above), Pony evaluates that sub-pair directly under the active matching relation, yielding `refuted` when the check finishes as `definitely not a subtype`, `not refuted` when it finishes as `subtype`, and `indeterminate` otherwise.

Constructive refutation yields `refuted` when any of four constructive checks holds:

1. **Unsatisfiable right-hand `&` type constraint**: Pony negates three-valued `&` type-constraint satisfiability of `R` under **Negation** (yielding `refuted` when `R` is definitely unsatisfiable, `not refuted` when `R` is satisfiable, and `indeterminate` when checking satisfiability finishes as `indeterminate`; see [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member)).
2. **Unsatisfiable combined `&` type constraint**: Pony expands non-recursive transparent type aliases (unfolding recursive type-alias references on demand with cycle detection) and distributes viewpoints over tuples, unions, and intersections. When `L` is not a union after those steps (that is, a type parameter, named type, bare type, tuple, intersection, or a viewpoint-adapted form of one of those), Pony negates three-valued `&` type-constraint satisfiability of `(L & R)` under **Negation** (yielding `refuted` when `(L & R)` is definitely unsatisfiable, `not refuted` when satisfiable, and `indeterminate` when checking satisfiability finishes as `indeterminate`; see [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member)).
3. **Incompatible capability or ephemerality**: No valid capability and ephemerality combination of `L` and `R` satisfies the active matching relation, covering capability mismatches against capability sets or concrete capabilities, ephemerality mismatches, and `this->` capability ranges.
4. **Structural refutation**: Pony expands non-recursive transparent type aliases (unfolding recursive type-alias references on demand with cycle detection) and distributes viewpoints over tuples, unions, and intersections. Pony checks the seven cases below, testing **Union on `L`** before **Union on `R`**. For the last four cases, Pony first strips any remaining outer viewpoint origin (whose capability rules Pony checks under **Incompatible capability or ephemerality** above):
   - **Union on `L`**: `L` is a union and Pony constructively refutes any member of `L` against `R` (under **At least one sub-check must hold**).
   - **`&` type constraint on `R`**: `R` is an `&` type constraint and Pony constructively refutes `L` against any member of `R` (under **At least one sub-check must hold**).
   - **Union on `R`**: `R` is a union, `L` is not an open type parameter (neither directly, nor with a capability or modifier (`!` or `^`), nor as the right-hand side of one or more viewpoints), and Pony constructively refutes `L` against every member of `R` (under **Every sub-check must hold**).
   - **Abstract versus concrete, and interface versus trait**: `L` is a `trait`, `interface`, or intersection and `R` is a concrete named type; or `L` is an `interface` (or an intersection whose members are all interfaces) and `R` is a `trait`.
   - **Tuples**: One of four cases holds. First, `L` is a tuple and `R` is a concrete named type, a trait, a non-empty interface, an intersection containing any trait or non-empty interface, or a tuple of different arity. Second, `R` is a tuple and `L` is any named type (concrete, trait, or interface), an intersection, or a tuple of different arity. Third, both sides are same-arity tuples and Pony constructively refutes any corresponding element pair (preserving unstripped element types, under **At least one sub-check must hold**). Fourth, `L` is a tuple and `R` is an empty interface (or an intersection whose members are all empty interfaces), and Pony constructively refutes any element of `L` against unstripped `R` (preserving unstripped element types and unstripped `R`, under **At least one sub-check must hold**).
   - **Bare types**: One of five cases holds. First, one side is a bare type (a bare lambda or bare lambda type) and the other is a non-bare named type (concrete, trait, or interface), an intersection, or a tuple. Second, `L` is a bare lambda type while `R` is a bare lambda. Third, both sides are bare lambdas instantiating distinct bare lambda definitions, or both instantiate the same bare lambda definition and one of two conditions fails: Pony constructively refutes at least one direction of static equivalence for a retained enclosing type argument (combining both directions under **At least one sub-check must hold**), or no valid combination of retained originating `fun box` `this->` capabilities can match. Fourth, both sides are bare types whose method names (an explicit name or `apply`) or parameter counts differ. Fifth, both sides are bare types and Pony constructively refutes either direction of static equivalence for any corresponding parameter or return type (preserving unstripped parameter and return types, and combining both directions under **At least one sub-check must hold**).
   - **Concrete named types**: Both sides are concrete named types instantiating distinct type definitions, or both instantiate the same concrete named type definition and Pony constructively refutes either direction of static equivalence for any corresponding invariant type argument (combining both directions under **At least one sub-check must hold**, such as `Array[A] ref <: Array[U8] ref` when `A: String`).

Four-valued `iftype` evaluation applies to compound `and` and `or` guards on `iftype` method specializations at definition time, before full instantiation, during override guard simplification, and at full instantiation. Pony evaluates each clause independently (without cross-combining separate clauses sharing a subject into one `&` type constraint), combines clause outcomes symmetrically before reporting an error, and never defers an `indeterminate` clause behind an `undecided` clause. For an `and` guard, Pony yields `false` if any clause is `false`; otherwise `indeterminate` if any clause is `indeterminate`; otherwise `undecided` if any clause is `undecided`; otherwise `true` (when every clause is `true`). For an `or` guard, Pony yields `true` if any clause is `true`; otherwise `indeterminate` if any clause is `indeterminate`; otherwise `undecided` if any clause is `undecided`; otherwise `false` (when every clause is `false`). When a compound `and` or `or` guard evaluates to `indeterminate`, that outcome involves a cyclic non-monotone check if any `indeterminate` clause involves a cyclic non-monotone check (otherwise, that outcome comes solely from an expansive recursive cycle). For how Pony applies four-valued `iftype` evaluation to `iftype` method specializations and `iftype` expression chains, see [Pony selects `iftype` method specializations in declaration order](#pony-selects-iftype-method-specializations-in-declaration-order) and [Pony evaluates `iftype` expression conditions top to bottom at definition and instantiation](#pony-evaluates-iftype-expression-conditions-top-to-bottom-at-definition-and-instantiation).

#### Pony selects `iftype` method specializations in declaration order

When a call, method reference (including partial application or `addressof`), polymorphic dispatch, or runtime invocation of a special method (`_init`, `_final`, or an actor's `_event_notify` asynchronous event handler) targets a method with `iftype` specializations, Pony substitutes the receiver's dispatched `this` capability, the receiver's type arguments, and the method's type arguments into each guard. That `this` substitution applies only to the target method's own `this->`. Any `this->` carried in receiver or method type arguments, or propagated from an enclosing `fun box` method, stays bound to its originating method. For `fun box`, Pony determines the dispatched `this` capability (for non-union, union, and open receivers) using the rules in **Call-site and runtime instantiation** in [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver). Pony then evaluates the guards in declaration order using four-valued `iftype` evaluation (see [Pony evaluates `iftype` clauses using four-valued evaluation and constructive refutation](#pony-evaluates-iftype-clauses-using-four-valued-evaluation-and-constructive-refutation)).

At definition time, Pony evaluates each specialization guard in declaration order under the declaring type's and method's own constraints, stopping once a guard evaluates to `true`, and reports a compile error when any guard up to that point evaluates to `indeterminate`. Even after a guard evaluates to `true`, Pony still validates the types, `&` type-constraint satisfiability, each specialization's signature against the unguarded method on the same type, and declaration-level guard shadowing across the method group's specializations. Pony rejects the declaration as a compile error whenever an earlier specialization's guard shadows a later specialization's guard, or whenever checking a specialization against the unguarded method or checking declaration-level guard shadowing finishes as `indeterminate` (see [Pony compares `iftype` method specialization guards for override matching and shadowing](#pony-compares-iftype-method-specialization-guards-for-override-matching-and-shadowing)). For a `fun box` method declared directly on a `primitive`, Pony evaluates that method's own `this->` over `{ref, val, box}` for definition-time guard evaluation, guard `&` type-constraint satisfiability, and declaration-level guard shadowing (see **Capability range** in [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver)).

At each reached instantiation (whether through a call, method reference, polymorphic dispatch, or runtime invocation of a special method, under **Program reachability before full instantiation** or **Whole-program full instantiation** in [Pony type checks generic types and methods once at definition](#pony-type-checks-generic-types-and-methods-once-at-definition)), Pony acts on each guard's evaluated outcome in declaration order:

- **`false`**: Pony skips that specialization.
- **`true`**: Pony selects that specialization, skips all later specializations without evaluating their guards, and skips the unguarded method.
- **`undecided`**: Before full instantiation, Pony treats that specialization as reachable and continues checking later guards (and the unguarded method if no guard evaluates to `true`).
- **`indeterminate`**: Pony reports a compile error (including when any specialization guard that is `undecided` at definition time or before full instantiation evaluates to `indeterminate` at a partial or full instantiation).

For how Pony applies four-valued `iftype` evaluation to `iftype` and `elseif` expressions, see [Pony evaluates `iftype` expression conditions top to bottom at definition and instantiation](#pony-evaluates-iftype-expression-conditions-top-to-bottom-at-definition-and-instantiation).

#### Pony compares `iftype` method specialization guards for override matching and shadowing

When comparing two specialization guards — either for override guard matching or for guard shadowing — Pony matches method type parameters by position regardless of name. A specialization guard is a single `L <: R` guard, a flat `and` chain, or a flat `or` chain; compound guards cannot nest. Pony compares clauses without applying the compared guards' own narrowings to guard subjects or guard right-hand sides, while keeping enclosing constraints and enclosing `iftype` bounds. In both guard subjects and guard right-hand sides, nominal generic type arguments remain invariant under static equivalence (see [Type arguments of nominal generic types are invariant](#type-arguments-of-nominal-generic-types-are-invariant)). Pony compares unnarrowed guard subjects using static equivalence (see [Statically equivalent types share one memory representation and unify in runtime type identity and descriptors](#statically-equivalent-types-share-one-memory-representation-and-unify-in-runtime-type-identity-and-descriptors)). However, both at top level and inside compound types in a guard subject (such as tuples, unions, or generic type arguments), Pony keeps each type parameter separate from every other type parameter and from every non-type-parameter type (for example, `A: C ref`, `B: C ref`, and `C ref` for a class `C` do not match as guard subjects).

- **Override guard matching**:
  - **Type-parameter and `this->` alignment**: When matching a subtype method's specializations against a supertype method's specializations, Pony substitutes each side's enclosing type arguments and aligns the two methods' type parameters by position. Pony keeps the subtype method's own type parameters and constraints during the first evaluation in **Subtype evaluation** below. During the re-evaluation in **Subtype evaluation** and in all subsequent within-type shadowing, clause-set matching, and overlapping-specialization checks, Pony replaces the subtype method's type parameters with the supertype method's type parameters by position and uses the supertype method's constraints. For `fun box` methods, Pony also aligns the two compared methods' own `this->` viewpoints. Any `this->` substituted from an enclosing type argument or propagated from an enclosing `fun box` method stays bound to its originating method (see **Subtyping alignment and independence** in [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver)). Pony can then match the guards under legal constraint widening (see [An override may return a narrower type and accept wider ones](#an-override-may-return-a-narrower-type-and-accept-wider-ones)).
  - **Guard simplification**: When substituting the supertype's enclosing type arguments makes the supertype method's substituted type-parameter constraints definitely unsatisfiable together, Pony applies the uncallable-method override rule in [An override may return a narrower type and accept wider ones](#an-override-may-return-a-narrower-type-and-accept-wider-ones) (combining negated joint satisfiability with the normal signature, constraint-widening, and specialization checks under **At least one sub-check must hold** in [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors)). For normal guard simplification, Pony simplifies both the supertype's and the subtype's guards in declaration order, evaluating every supertype and subtype guard under **Non-monotone check boundary** in [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors):
    - **Supertype evaluation**: Pony evaluates each supertype guard and its clauses in declaration order under the supertype's substituted enclosing type arguments and the supertype's method type-parameter constraints using four-valued `iftype` evaluation (`true`, `false`, `undecided`, or `indeterminate`), stopping once a guard evaluates to `true` or `indeterminate` (see [Pony evaluates `iftype` clauses using four-valued evaluation and constructive refutation](#pony-evaluates-iftype-clauses-using-four-valued-evaluation-and-constructive-refutation)).
    - **Subtype evaluation**: Pony evaluates each subtype guard in declaration order under the same stopping rule. For each clause of a subtype guard, Pony first evaluates that clause under the subtype's own substituted enclosing type arguments and the subtype's own method type-parameter constraints. If that first evaluation yields definite `true` or `false`, Pony keeps that clause outcome directly. If that first evaluation yields `undecided` or `indeterminate`, Pony replaces the subtype method's type parameters with the supertype method's type parameters by position, re-evaluates that clause under the subtype's substituted enclosing type arguments and the supertype's method type-parameter constraints, and uses that re-evaluated outcome.
    - **Clause reduction and `indeterminate` recording**: Pony combines each guard's clause outcomes under [Pony evaluates `iftype` clauses using four-valued evaluation and constructive refutation](#pony-evaluates-iftype-clauses-using-four-valued-evaluation-and-constructive-refutation). In an `undecided` `or` guard, Pony drops clauses that evaluate to `false`. In an `undecided` `and` guard, Pony drops clauses that evaluate to `true`. Every remaining clause in an `undecided` guard is therefore `undecided`. If dropping `true` or `false` clauses leaves one clause, Pony reduces the compound guard to a single `L <: R` guard. If a guard on either side evaluates to `indeterminate`, Pony records that `indeterminate` outcome (preserving its cause) without skipping method-level structural requirements, constraint widening, or any earlier evaluated checks, and combines all outcomes symmetrically under **Every sub-check must hold** in [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors).
    - **Unreachable specializations**: Each side's **evaluated** specializations are the specializations in declaration order up to and including the first `true` guard, or before the first `indeterminate` guard. In declaration order over each side's evaluated specializations, Pony marks a specialization unreachable if its simplified guard evaluates to `false`. For each evaluated specialization whose simplified guard evaluates to `undecided` or `true`, Pony checks whether any earlier evaluated specialization whose simplified guard is not `false` shadows that later specialization's simplified guard (using **Non-monotone check boundary** in [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors)), combining those shadowing checks across those earlier specializations under **At least one sub-check must hold**. If that combined shadowing check finishes as `subtype`, Pony marks the later specialization unreachable. If that combined shadowing check finishes as `definitely not a subtype`, the later specialization is **unambiguously reachable**. If that combined shadowing check finishes as `indeterminate`, that later specialization has **unresolved reachability**, and Pony records that `indeterminate` outcome (preserving its cause) without skipping method-level structural requirements, constraint widening, or any unambiguously reachable specialization, combining all outcomes symmetrically under **Every sub-check must hold**. A subtype does not need to provide a matching specialization for any supertype specialization marked unreachable on that supertype instantiation.
    - **Effective unguarded signature**: If guard evaluation on a side stops at an `indeterminate` guard (with no earlier `true` guard), or if an evaluated specialization on that side whose simplified guard evaluates to `true` has unresolved reachability, that side's effective unguarded signature is unresolved. Whenever either side's effective unguarded signature is unresolved, Pony skips checking the effective unguarded method pair while keeping all method-level structural requirements, constraint widening, checks on earlier evaluated, unambiguously reachable specializations, and recorded `indeterminate` outcomes under **Every sub-check must hold**. When the supertype's effective unguarded signature is unresolved, Pony also skips **Earlier overlapping specializations** targeting the supertype's effective unguarded signature. When the supertype's effective unguarded signature is resolved and only the subtype's effective unguarded signature is unresolved, Pony still runs **Earlier overlapping specializations** below against the supertype's resolved effective unguarded signature. Otherwise, both sides have a resolved effective unguarded signature. When an unambiguously reachable supertype specialization's simplified guard evaluates to `true` (directly or through a `true` clause in an `or` guard), Pony treats that specialization as the supertype's effective unguarded method signature, making later specializations and the original unguarded method unreachable. Likewise, when an unambiguously reachable subtype specialization's simplified guard evaluates to `true`, Pony checks that subtype specialization (rather than the subtype's unguarded method, which is unreachable through the supertype) against the supertype's effective unguarded method signature.
  - **Clause and structural matching**:
    - **Candidate matching and `indeterminate` fallback**: For every remaining unambiguously reachable supertype specialization `G` whose simplified guard is `undecided` (skipping any supertype specialization marked unreachable or having unresolved reachability from **Unreachable specializations** above), Pony tests each evaluated, unambiguously reachable subtype specialization `S` whose simplified guard is `undecided` for both clause-set matching against `G`'s simplified guard (regardless of clause order or duplicate clauses) and signature compatibility against `G` (under [An override may return a narrower type and accept wider ones](#an-override-may-return-a-narrower-type-and-accept-wider-ones)). For each candidate `S`, Pony combines guard matching and signature compatibility under **Every sub-check must hold**, and combines those candidate outcomes across all candidate subtype specializations under **At least one sub-check must hold**. If subtype guard evaluation stops at an `indeterminate` guard or any subtype specialization has unresolved reachability, then whenever no evaluated, unambiguously reachable subtype specialization matches `G`'s simplified guard as `subtype` and the combined candidate check finishes as `definitely not a subtype`, `G`'s match check yields `indeterminate` (carrying the recorded cause) instead of `definitely not a subtype`. Whenever `G`'s match check finishes as `indeterminate` (whether from a candidate's guard match or signature check finishing as `indeterminate`, an `indeterminate` subtype guard stop point, or unresolved subtype reachability), Pony still runs **Earlier overlapping specializations** below against `G`.
    - **Clause matching**: Pony does not establish a new non-monotone check boundary for clause-set matching while still blocking any enclosing pre-boundary pair already active on the chain (see **Non-monotone check boundary** in [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors)). Two clauses match when their unnarrowed guard subjects match as above and each unnarrowed guard right-hand side satisfies the other under exact capability and exact ephemerality constraint matching. Within each clause pair, Pony combines guard-subject matching with both directions of the right-hand-side check under **Every sub-check must hold**. (Guard right-hand sides can contain capability sets and `&` type constraints in addition to valid Pony types; see [Type parameter constraints and `iftype` conditions require exact capability matching](#type-parameter-constraints-and-iftype-conditions-require-exact-capability-matching) and [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member).)
    - **Compound guard matching**: Pony treats a single `L <: R` guard as a one-clause guard. If both simplified guards use the same connective (`and` or `or`) or at least one is a single guard, they match when every clause of the subtype guard matches at least one clause of the supertype guard and every clause of the supertype guard matches at least one clause of the subtype guard. If one simplified guard is an `and` guard and the other is an `or` guard, they match when every clause of the `and` guard matches every clause of the `or` guard. Pony combines candidate clause matches under **At least one sub-check must hold** and combines those outcomes across all required clause checks under **Every sub-check must hold**.
  - **Earlier overlapping specializations**: For each earlier subtype specialization selected under **Trigger cases** below, Pony checks whether that specialization can run where Pony selects a different specialization or the effective unguarded method on the supertype:
    - **Trigger cases**:
      1. Before a matching subtype specialization or resolved effective unguarded method, Pony selects every earlier evaluated, unambiguously reachable subtype specialization, skipping any earlier specialization with unresolved reachability from **Unreachable specializations** above.
      2. When the supertype's effective unguarded signature is resolved and only the subtype's effective unguarded signature is unresolved, Pony selects every evaluated, unambiguously reachable `undecided` subtype specialization against the supertype's resolved effective unguarded signature, skipping any specialization with unresolved reachability.
      3. When a resolved unambiguously reachable supertype specialization `G`'s match check finishes as `indeterminate` under **Clause and structural matching** above, Pony selects each evaluated, unambiguously reachable `undecided` subtype specialization against `G` before any `indeterminate` guard stop point, strictly before the first subtype specialization with unresolved reachability (stopping at that first unresolved specialization rather than skipping past it), and up to and including the first specialization, if any, whose guard match or signature check against `G` finishes as `indeterminate`. Pony combines those checks with `G`'s `indeterminate` match outcome under **Every sub-check must hold**.
    - **Alternatives**: Pony splits an `or` guard into its individual `or` alternatives, and treats a single `L <: R` guard or an `and` guard as one alternative.
    - **Compatibility, coverage, or disjointness**: Either that earlier subtype specialization satisfies Pony's override rules against the supertype's selected signature, or every alternative of its simplified guard satisfies one of two conditions. First, an earlier unambiguously reachable supertype specialization's simplified guard covers that alternative by shadowing it under **Guard shadowing** below (without establishing a new non-monotone check boundary while still blocking any enclosing pre-boundary pair already active on the chain). If no earlier unambiguously reachable supertype specialization covers that alternative as `subtype` and any supertype specialization before the supertype's selected signature has unresolved reachability from **Unreachable specializations** above, coverage for that alternative yields `indeterminate` (carrying the recorded cause) instead of `definitely not a subtype`. Second, when the supertype's selected signature is a guarded specialization (never the effective unguarded method, which has no restricting guard), that alternative is disjoint from the supertype's selected specialization guard (so Pony never selects both specializations for any instantiation).
    - **Disjointness**: Pony checks disjointness using **Non-monotone check boundary** in [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors). When the supertype's selected specialization guard is an `or` guard, Pony splits that supertype guard into its individual `or` alternatives and checks disjointness against each `or` alternative, combining those per-alternative outcomes across all `or` alternatives of the supertype guard under **Every sub-check must hold**. An alternative of the earlier subtype guard is disjoint from a single or `and` supertype guard (or from an `or` alternative of a supertype `or` guard) when a candidate shared guard subject `S` from either alternative's clauses and a subset of clauses containing at least one clause from each alternative satisfy two conditions. First, every clause in that subset matches `S` under guard-subject matching above. Second, the `&` type constraint formed by combining those clauses' right-hand sides is definitely unsatisfiable (see [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member)). For each candidate shared guard subject and subset, Pony combines those guard-subject matching checks with negated `&` type-constraint satisfiability under **Every sub-check must hold**. Pony combines those outcomes across all such subsets and candidate shared subjects under **At least one sub-check must hold**.
    - **Symmetric combination**: Pony combines signature compatibility with coverage or disjointness under **At least one sub-check must hold** in [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors). For coverage or disjointness, Pony combines all alternatives of the earlier subtype guard under **Every sub-check must hold**. For each alternative, Pony combines disjointness from the supertype's selected guard with coverage across earlier supertype specializations under **At least one sub-check must hold**. Pony propagates `indeterminate` into the override check.
- **Guard shadowing**: Declaration-level shadowing on a single type compares written guards directly, while override guard matching compares simplified guards. One exception applies: when a single local `iftype` specialization precedes remaining guarded inherited specializations (see [A local method declaration overrides inherited default bodies](#a-local-method-declaration-overrides-inherited-default-bodies)), Pony compares the local specialization's written guard against each remaining inherited specialization's simplified (post-substitution) guard. On a single type, Pony rejects a later `iftype` specialization shadowed by an earlier guard as a compile error, and reports a compile error if declaration-level guard shadowing finishes as `indeterminate`. For a `fun box` method declared directly on a `primitive`, Pony evaluates that method's own `this->` over `{ref, val, box}` during declaration-level guard shadowing, matching override checking and structural interface matching (see **Capability range** in [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver)). Pony uses **Non-monotone check boundary** in [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors) for same-type shadowing (declaration-level shadowing and within-type shadowing during guard simplification). By contrast, when checking coverage by earlier supertype specializations in **Earlier overlapping specializations** above, or when checking active `iftype` bound shadowing during cycle matching (see **Environment conditions** in [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors)), Pony does not establish a new non-monotone check boundary while still blocking any enclosing pre-boundary pair already active on the chain. Pony combines all shadowing sub-checks symmetrically under [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors). For two single `L <: R` guards, the earlier guard shadows the later guard when their unnarrowed guard subjects match as above and the later unnarrowed guard right-hand side satisfies the earlier unnarrowed guard right-hand side under exact capability constraint matching (or under exact capability and exact ephemerality constraint matching when checking active `iftype` bounds in **Environment conditions**). Pony combines guard-subject matching with that right-hand-side check under **Every sub-check must hold**. For compound guards, Pony applies these rules in order:
  - If the later guard is an `or` guard, the earlier guard shadows the later guard when the earlier guard shadows every clause of that later `or` guard.
  - Otherwise, if the earlier guard is an `or` guard, the earlier guard shadows the later guard when any clause of that earlier `or` guard shadows the later guard.
  - If an earlier single guard precedes a later `and` guard, the earlier guard shadows the later guard when the earlier guard shadows any clause of that later `and` guard.
  - If both guards are `and` guards, the earlier guard shadows the later guard when every clause of the earlier guard shadows some clause of the later guard.
  - If an earlier `and` guard precedes a later single guard, the earlier guard shadows the later guard when every clause of the earlier `and` guard shadows that later single guard.

### Default arguments

#### Default arguments are type-level method overloads

Pony has two kinds of default argument: a *callee default* (any default expression other than `= __loc`) and the call-site implicit argument `= __loc` (`loc: SourceLoc = __loc`). A method with callee defaults acts as a family of type-level overloads on its declaring type, not as call-site syntactic sugar copied from the static receiver type:

- **Dynamic dispatch and evaluation**: When a call omits one or more parameters with callee defaults (whether trailing or through `where` named arguments), Pony dispatches to the runtime receiver's own callee defaults — and, for `iftype` method specializations, to the selected specialization's own callee defaults. Pony evaluates omitted callee defaults in parameter order after the receiver (see [Every expression has one defined evaluation order](#every-expression-has-one-defined-evaluation-order)). Partial applications (`r~f(...)`) preserve this dynamic dispatch when a caller omits parameters with callee defaults on the generated lambda.
- **Closed and non-partial**: Callee defaults are closed (they cannot reference value-level `this`, fields, parameters, or outer locals; for type-level `this->` in `fun box` default arguments, see [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver)) and cannot contain unhandled error points (`?`). Because callee defaults are closed, omitting a parameter with a callee default passes no caller aliases across an `iso`, `trn`, or `recover` boundary.
- **`= __loc` is a call-site implicit argument**: Pony expands a `= __loc` default (`loc: SourceLoc = __loc`) at the call site rather than inside the callee.
- **Subtyping and arity subtyping**:
  - If a supertype method declares a callee default at parameter position `i`, a subtype method must declare a callee default at position `i` (not `= __loc`).
  - If a supertype method declares `= __loc` at parameter position `i`, a subtype method must declare `= __loc` at position `i`.
  - For non-bare methods, a subtype method with `N > M` parameters satisfies a supertype method with `M` parameters when every extra trailing parameter `M..N-1` has a callee default (never `= __loc`). Bare methods (`fun @...` and `@{(...): R}`) require `N == M`.
  - Every `iftype` specialization in a method group must declare a callee default wherever the unguarded method declares one, and `= __loc` wherever the unguarded method declares `= __loc`. A specialization's callee defaults have that specialization's guard narrowings in scope.
- **Unions and intersections**:
  - On a union `(A | B)`, a call with omitted arguments is valid when every member accepts the provided arguments, has the same method type-parameter count, and resolves each named argument to the same parameter index. For each omitted position, either all members must declare `= __loc`, or every member must declare a callee default (or have fewer parameters). Under these rules, omitted parameters may differ in type or arity across union members.
  - Pony rejects a partial application (`u~f()`) on a union when unbound parameters differ in arity or have invalid synthesized intersections (after collapsing redundant members that are statically equivalent or strict subtypes as in [Pony synthesizes an order-independent signature for method calls on unions and intersections](#pony-synthesizes-an-order-independent-signature-for-method-calls-on-unions-and-intersections)).
  - On an intersection `(A & B)`, at least one contributing member must declare a callee default (or have fewer parameters) for each omitted position, or declare `= __loc` when `= __loc` applies.

In the example below, `u.f()` dispatches dynamically to `"bob"` on `A`, `"fred"` on `B`, and `"zero"` on `C` (via arity subtyping):

```pony
class A
  fun f(x: String = "bob"): String => x

class B
  fun f(x: String = "fred"): String => x

class C
  fun f(): String => "zero"

interface HasZeroArgF
  fun f(): String

actor Main
  new create(env: Env) =>
    let u: (A | B | C) = B
    let i: HasZeroArgF = u
    env.out.print(u.f() + " " + i.f())
```

### Type aliases

#### A type alias is a transparent name for its body

A `type` declaration defines a transparent name for its body (the type after `is`), not a distinct type. In type positions, a type alias and its expanded body are statically equivalent (see [Statically equivalent types share one memory representation and unify in runtime type identity and descriptors](#statically-equivalent-types-share-one-memory-representation-and-unify-in-runtime-type-identity-and-descriptors)). They have the same meaning at every type-position use site. Pony checks recursive-alias rules and rejects written `this->` at the alias declaration (see [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver)), and checks expanded alias bodies at each use site.

- **Type parameters**: A type alias can declare type parameters with constraints and defaults. At each use site, Pony checks supplied or default type arguments against the alias's constraints.
- **Capabilities and modifiers**:
  - **Expansion order and scope**: A programmer can write a capability (or a capability set where capability sets are valid), a modifier (`^` or `!`), or both on a type alias reference. When a type alias reference has a modifier without a capability, Pony expands the alias first (substituting type arguments and unfolding nested aliases). Pony then applies aliasing (`!`) or ephemerality (`^`) to the expanded type as a whole, descending into unions, intersections, `&` type constraints (see [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member)), and tuples, and applying to viewpoint-adapted types as a whole (see [Viewpoint adaptation maps a member's capability through the origin's capability](#viewpoint-adaptation-maps-a-members-capability-through-the-origins-capability)). Under `!`, Pony removes `^` on an ephemeral type, keeps `!` on an aliased type, adds `!` to a type without `^` or `!` that loses capability when aliased (`iso`, `trn`, `#send`, or `#any`), and leaves other types unchanged. Under `^`, Pony keeps `!` on an aliased type, keeps `^` on an ephemeral type, and adds `^` to a type without `^` or `!`. When a type alias reference has a capability (with or without a modifier), Pony applies that capability and any modifier to the alias body before substituting type arguments. Pony applies them to a top-level named type, type parameter, or nested alias reference, descending into union members, intersection or `&` type constraint members, and the right-hand side of `->`. At those written positions, the capability replaces any written or default capability. Any modifier written with that capability replaces any written modifier. When a capability without a modifier reaches a nested alias reference that has a modifier without a written capability (such as `S!` or `S^` for a nested alias `S`), Pony substitutes the enclosing alias's type arguments into that nested alias reference. Pony then applies that capability without a modifier to that nested alias, expands that nested alias, and applies that nested alias reference's modifier to the expanded type as a whole by aliasing (`!`) or ephemerality (`^`). At every other written position (including a nested alias reference with both a written capability and a written modifier), a capability without a modifier leaves any written modifier unchanged. Pony leaves type arguments of named types, nested alias type arguments, and the left-hand side of `->` unchanged.
  - **Tuples**: Pony rejects a capability on a type alias reference whose expanded body at that site (before instantiating enclosing type parameters) is a top-level tuple. Because Pony distributes `->` over tuple elements, a top-level viewpoint-adapted type whose right-hand side expands to a tuple (such as `box->(String iso, U8)`) expands to a top-level tuple. When a type alias reference has a modifier (`!` or `^`) without a capability, Pony expands the alias and applies aliasing (`!`) or ephemerality (`^`) elementwise across any tuple in the expanded type. When a capability on a type alias reference reaches a non-top-level tuple (as a member of a union or `&` type constraint, or on the right-hand side of `->` inside a union) written directly in the alias body or in the body of a nested alias reached without passing through a type parameter, Pony leaves the tuple's element capabilities unchanged. When a capability and a modifier appear together on a type alias reference, Pony leaves that non-top-level tuple's element capabilities unchanged, expands that tuple, and applies aliasing (`!`) or ephemerality (`^`) to that tuple elementwise (the same as a modifier without a capability). When a capability (with or without a modifier) applies to a type parameter in the alias body, Pony applies that capability to the substituted type argument first (preserving any modifier already on that type argument) and then applies any modifier on that type parameter (written with the capability or kept from the alias body) by aliasing (`!`) or ephemerality (`^`). When that substituted type argument is a tuple, or when an enclosing type parameter is later instantiated with a tuple type argument (for example, `Id[X] val` in `class G[X]` instantiated as `G[(A, B)]`), Pony applies that capability first and then any modifier by aliasing (`!`) or ephemerality (`^`) to each element of the tuple.
  - **Enclosing type parameters**: After substituting the alias's type arguments, Pony rejects a capability set when that capability set applies to an enclosing type parameter remaining at the use site (for example, `Id[T] #read`, while `Id[String] #read` is valid). In a type parameter constraint or an `iftype` condition (including an `iftype` method specialization guard), outside type arguments of named types (such as `Array[Id[T] val]`) and lambda-type or bare-lambda-type parameter and return types, Pony rejects any capability from the alias reference or from a nested alias body when that capability applies to an enclosing type parameter remaining after expansion.
- **Privacy**: Any private type of a package that a public type alias of that package names (as its body, as a union, intersection, `&` type constraint, or tuple member, on the right-hand side of `->`, or through another type alias, not merely as a type argument) is accessible outside that package (see [Private types are published through public types](#private-types-are-published-through-public-types)).

#### A recursive type alias must pass through a type argument, have a base case, and have no expansive type-argument cycle

When a type alias's body (after expanding non-recursive aliases) refers to the alias, directly or through other recursive type aliases, that alias and any aliases mutually recursive with it form a recursive group. Three conditions must hold for each group:

- **Passing through a type argument**: Every recursive cycle through type aliases must pass through a type argument of a `class`, `actor`, `primitive`, `struct`, `trait`, or `interface` (such as `Array[Tree]`). A cycle that stays only in alias references (including type arguments of type aliases), unions, intersections, `&` type constraints (see [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member)), tuples, or viewpoint-adapted types (such as `box->T`) is a compile error. Expanding that cycle never reaches a finite type structure. A recursive cycle through a tuple also has no finite layout.
- **Base case**: At least one union in the expanded bodies of the group must include both a member that depends on the group and a member that does not. That union can appear at the top level of an alias body or inside a type argument (such as `(None | Array[Tree])` or `Array[(None | Tree)]`). A type parameter of an alias in the group counts as not depending on the group. Pony checks recursive type aliases from the alias declarations alone. Pony does not check whether a generic type such as `Array` can be empty.
- **No expansive type-argument cycle**: Pony rejects any recursive cycle in the group whose type arguments grow without bound. Pony builds a type-parameter dependency graph whose nodes are the type parameters of the aliases in the group. When an expanded body of an alias in the group refers to an alias in the group, Pony checks the type argument for each type parameter `Q` of the referenced alias. If that type argument is a type parameter `P` of the referring alias on its own (with or without a capability or modifier), Pony adds a plain edge from `P` to `Q`. Otherwise, for each type parameter `P` of the referring alias that appears in that type argument (such as in `Array[P]` or `(P | U8)`), Pony adds an expansive edge from `P` to `Q`. Any cycle in this graph that contains an expansive edge is a compile error. Permutations (such as `R[Y, X]` in `R[X, Y]`), type arguments with no type parameters (such as `L[U8]` in `L[X]`), and non-cyclic growth (such as `M[X, Array[X]]` in `M[X, Y]`) are valid.

`Tree` below is valid because its cycle passes through `Array`'s type argument, `None` is a base case, and `Tree` has no expansive type-argument cycle. `Bare`, `PairList`, `Infinite`, and `Grow` are compile errors:

```pony
type Tree is (None | Array[Tree])

// Compile errors:
// type Bare is (None | Bare)                           // no type argument
// type PairList is (None | (U32, PairList))            // cycle stays in a tuple
// type Infinite is Array[Infinite]                     // no union base case
// type Grow[X] is (None | Array[Grow[Array[X]]])       // expansive type-argument cycle
```

### Packages

#### Each directory is a package with one flat type namespace and file-scoped imports

Every directory of `.pony` source files is one package. A package directory can also contain C shim `.c` files that Pony compiles and links with the package. Each package has one flat type namespace across all files in its directory. Subdirectories are independent packages. Package imports apply per file, not across the entire package. Pony implicitly imports `builtin` without an alias (an unqualified import) into every file outside `builtin`. Pony reserves the bare package path `"builtin"` for the standard library, while qualified or relative paths such as `"sub/builtin"` or `"./builtin"` are allowed.

- **Unqualified imports (`use "pkg"`)**: With `use "pkg"` in a file, Pony imports `pkg`'s public types (excluding `Main`) into that file's scope. The name-collision rules in [Visible names in the same namespace cannot match or differ only by case](#visible-names-in-the-same-namespace-cannot-match-or-differ-only-by-case) apply to imported type names.
- **Aliased imports (`use a = "pkg"`)**: With `use a = "pkg"` in a file, Pony binds the package alias `a` in that file's scope. Code in that file names `pkg`'s public types (including `Main`) as `a.Type`. The name-collision rules in [Visible names in the same namespace cannot match or differ only by case](#visible-names-in-the-same-namespace-cannot-match-or-differ-only-by-case) apply to the package alias `a`.

#### FFI declarations apply across a package

FFI declarations (`use @name`) apply across the entire package that contains them, unlike file-scoped package imports. Pony never imports a package's FFI declarations into other packages. FFI declarations use exact C symbol names without case-folding (see [Visible names in the same namespace cannot match or differ only by case](#visible-names-in-the-same-namespace-cannot-match-or-differ-only-by-case)). A package can guard `use @name` declarations with `use ... if`. At each `@name` call site, every build configuration reachable under that call site's enclosing `ifdef` guards must resolve to the same single `use @name` declaration (neither zero nor multiple declarations).

### Privacy

#### Privacy has three tiers: public, package-private, and type-private

Privacy of types, methods, and fields in Pony depends on whether a declaration's name begins with an underscore (`_`) and on what kind of declaration it is:

- **Public (no leading `_`)**: Code in any package can name public types. Code in any package can read or assign public fields, call public methods, and call public constructors wherever the declaring type is accessible (see [Private types are published through public types](#private-types-are-published-through-public-types)).
- **Package-private (leading `_` on types and methods)**:
  - Code in other packages cannot name a private type (`_Type`). Code in other packages also cannot look up that type's public members unless a public type alias of its defining package publishes that type (see [A type alias is a transparent name for its body](#a-type-alias-is-a-transparent-name-for-its-body) and [Private types are published through public types](#private-types-are-published-through-public-types)).
  - Only code in the package of the type that holds a private method (`new _m`, `fun _m`, or `be _m`) can call or refer to that method. Each type holds every private method it provides, even when it inherits the method's default body from a trait in another package. Only code in a trait's package can call or refer to a private method through that trait's type (see [A trait's private methods can be provided outside its package](#a-traits-private-methods-can-be-provided-outside-its-package)).
- **Type-private (leading `_` on fields)**: Only code inside the type that declares a private field (`_field`) can read or assign that field, on `this` or on any other instance of that type. Code in other types in the same package cannot read or assign it. An object literal or lambda defines a separate anonymous type in the same package, so its methods cannot read or assign the enclosing type's private fields. A non-actor object literal's field initialisers and a lambda's capture values still run in the enclosing type. An actor object literal's field initialisers run asynchronously in the anonymous actor's `create`, and Pony captures any outer variables they reference by value where the literal is written (see [An object literal is a class that can capture variables](#an-object-literal-is-a-class-that-can-capture-variables) and [A lambda is an object literal with an apply method](#a-lambda-is-an-object-literal-with-an-apply-method)).

Interfaces cannot declare or inherit private methods, including private constructors (see [Interfaces and traits](#interfaces-and-traits)). Pony code cannot call or refer to the runtime lifecycle methods `_final` or a primitive's `_init`, not even inside the declaring type. Pony code also cannot call or refer to a trait's `fun box` or `fun val` `_init` with no parameters and no type parameters through that trait's type. This restriction applies to partial and non-partial functions with any return type, even when no primitive provides that trait. A primitive's `fun box _init(): None` can provide such a function when the trait function's return type is a supertype of `None`. Only the runtime calls a primitive's `_init`. Other `_init` declarations on a trait (bare `fun @` functions, functions with a `ref`, `trn`, `iso`, or `tag` receiver, `be` or `new` methods, and functions with parameters or type parameters) follow the normal package-private rules.

In the example below, `Vault.same` reads `other._secret` on another `Vault` instance. Code in `PeerInSamePackage` can call `v._helper()` (package-private) and `v.read()` (public). Reading `v._secret` (type-private) is a compile error:

```pony
class Vault
  let _secret: U64 = 42

  fun _helper(): U64 => _secret
  fun read(): U64 => _helper()
  fun same(other: Vault box): Bool => _secret == other._secret

class PeerInSamePackage
  fun check(v: Vault box): U64 =>
    // Compile error: only code inside Vault can read or assign _secret:
    // v._secret
    v._helper() + v.read()
```

#### Private types are published through public types

A type is accessible outside its package if it is public or if a public type alias of its package publishes it (see [A type alias is a transparent name for its body](#a-type-alias-is-a-transparent-name-for-its-body)). Code in any package can read or assign any public field or call any public method on a value whose type is accessible. Code in any package can also call any public constructor of an accessible type. To restrict creation of an accessible type to its own package, give the type's constructors private names. Publishing a private type exposes only its public members. Private methods and private fields still follow [Privacy has three tiers: public, package-private, and type-private](#privacy-has-three-tiers-public-package-private-and-type-private).

`_H` is private to `lib`, but the public alias `PubH` names it, so `main` can call `name()` on it. This compiles and prints "lib._H":

```pony
// lib/lib.pony
primitive _H
  fun name(): String => "lib._H"

type PubH is _H

primitive MakeH
  fun apply(): PubH => _H
```

```pony
// main.pony
use l = "lib"

actor Main
  new create(env: Env) =>
    let x: l.PubH = l.MakeH()
    env.out.print(x.name())
```

Without the alias, with `MakeH` returning `_H`, `main` can hold the value but can't call `name()` through its type. That call is a compile error: "can't lookup fields or methods on private types from other modules". `main` can still use the value through a public interface that `_H` satisfies, and call `name()` there:

```pony
// lib/lib.pony
interface HasName
  fun name(): String

primitive _H
  fun name(): String => "lib._H"

primitive MakeH
  fun apply(): _H => _H
```

```pony
// main.pony
use l = "lib"

actor Main
  new create(env: Env) =>
    let h: l.HasName val = l.MakeH()
    env.out.print(h.name())   // prints "lib._H"
    // l.MakeH().name() is an error: _H has no public name
```

#### A trait's private methods can be provided outside its package

A trait's private methods are part of what it requires of the types that provide it. A type in another package can implement or override them, and the trait's calls to them run that type's method. Privacy limits who can call a private method by name, not who can provide it.

This compiles and prints "main's _p":

```pony
// lib/lib.pony
trait T
  fun _p(): String => "lib's _p"
  fun q(): String => _p()
```

```pony
// main.pony
use l = "lib"

class C is l.T
  new create() => None
  fun _p(): String => "main's _p"

actor Main
  new create(env: Env) => env.out.print(C.q())
```

A library can rely on this to require a method that only its own code calls, as lori's `TCPConnectionActor` trait does with `fun ref _connection()`.

By [Privacy has three tiers: public, package-private, and type-private](#privacy-has-three-tiers-public-package-private-and-type-private), the type that provides a private method holds it, so code in that type's package can call it by name, even when the type takes the trait's body. If `C` above didn't define `_p`, `main` could still call `C._p()`, and it would run lib's body.

### Traits

#### Inherited code means what it means where it's written

A trait's code means the same thing in every type that provides the trait as it does in the trait. Inside a default method, `this` has the trait's type. So by the principles above, calls on `this` are typed by the trait's declarations, even in a type that overrides them with narrower ones. Names in the trait's code resolve where the trait is written, and calls in the trait's code are the trait's package's calls, so Pony checks privacy from the trait's package under [Privacy has three tiers: public, package-private, and type-private](#privacy-has-three-tiers-public-package-private-and-type-private). At runtime, calls still run the implementing type's method bodies.

The test: if a trait's code compiles in the trait, it compiles in every type that provides the trait. Nothing an implementer does, such as a legal narrower override, can make it fail.

This compiles and prints "ok":

```pony
trait Foo
  fun mk(): (U8 | None)
  fun f(): String =>
    var v = mk()
    v = None
    "ok"

class C is Foo
  new create() => None
  fun mk(): U8 => 3

actor Main
  new create(env: Env) =>
    env.out.print(C.f())
```

In `f()`, `mk()` has type `(U8 | None)` as `Foo` declares it, so `v` is `(U8 | None)` and `v = None` is allowed, even though `C`'s `mk()` returns `U8`.

Names and privacy work the same way. This program has two files and prints "lib's Helper" then "lib's private _Secret":

```pony
// lib/lib.pony
primitive Helper
  fun name(): String => "lib's Helper"

primitive _Secret
  fun value(): String => "lib's private _Secret"

trait Greeter
  fun helper(): String => Helper.name()
  fun secret(): String => _Secret.value()
```

```pony
// main.pony
use l = "lib"

primitive Wrap
  fun name(): String => "main's Wrap"

class Bar[Helper: Wrap val] is l.Greeter
  new create() => None

actor Main
  new create(env: Env) =>
    let b = Bar[Wrap]
    env.out.print(b.helper())
    env.out.print(b.secret())
```

`Helper` in `Greeter`'s `helper()` is the primitive from `lib`, not `Bar`'s type parameter named `Helper`. `_Secret` is private to `lib`, and the call to it is `lib`'s code, so `Bar` can run it.

#### A local method declaration overrides inherited default bodies

When a type has local declarations for a method, what it discards from inherited declarations depends on whether those local declarations include `iftype` specializations:

- **Single local unguarded declaration**: Overrides the inherited unguarded declaration and discards its default body, while keeping any remaining guarded (`undecided`) reachable inherited `iftype` specializations. A subtype does not inherit any supertype `iftype` specialization that enclosing type-argument substitution makes unreachable. When enclosing type-argument substitution makes a reachable supertype `iftype` specialization's guard evaluate to `true`, that specialization replaces the inherited unguarded declaration and discards later specializations and the original unguarded declaration. Because that specialization does not remain guarded, a single local unguarded declaration overrides that specialization (see [Pony evaluates `iftype` clauses using four-valued evaluation and constructive refutation](#pony-evaluates-iftype-clauses-using-four-valued-evaluation-and-constructive-refutation) and [Pony compares `iftype` method specialization guards for override matching and shadowing](#pony-compares-iftype-method-specialization-guards-for-override-matching-and-shadowing)).
- **Single local `iftype` specialization**: Keeps the effective inherited unguarded declaration and its default body (including one produced by a reachable supertype specialization whose substituted guard evaluates to `true`). The local specialization replaces a remaining guarded inherited `iftype` specialization with a matching guard at that guard's position (see [Pony compares `iftype` method specialization guards for override matching and shadowing](#pony-compares-iftype-method-specialization-guards-for-override-matching-and-shadowing)), or precedes remaining guarded inherited specializations otherwise. Declaring two or more local `iftype` specializations without a local unguarded declaration is a compile error.
- **Local unguarded declaration plus local `iftype` specializations**: Overrides both the inherited unguarded declaration and all inherited `iftype` specializations.

Pony evaluates inherited `iftype` specialization guards in declaration order under four-valued `iftype` evaluation (`true`, `false`, `undecided`, or `indeterminate`; see [Pony evaluates `iftype` clauses using four-valued evaluation and constructive refutation](#pony-evaluates-iftype-clauses-using-four-valued-evaluation-and-constructive-refutation)), stopping once a guard evaluates to `true`, and runs within-type shadowing and local-specialization matching over those evaluated inherited guards (as in **Guard simplification** in [Pony compares `iftype` method specialization guards for override matching and shadowing](#pony-compares-iftype-method-specialization-guards-for-override-matching-and-shadowing)). When a single local `iftype` specialization precedes remaining guarded inherited specializations, Pony checks declaration-level guard shadowing between that local specialization's written guard and each remaining inherited specialization's simplified (post-substitution) guard and rejects definite shadowing as a compile error. Pony reports a compile error whenever evaluating an inherited guard, checking shadowing among evaluated inherited guards, matching a local `iftype` specialization's guard against an evaluated inherited guard, or checking shadowing between a preceding local specialization and a remaining guarded inherited specialization finishes as `indeterminate` (see [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors)).

This rule applies even when a subtrait or subinterface declares an abstract method (one with no body). A concrete subtype does not inherit any discarded default body and must supply an implementation unless another provided trait or interface supplies one.

In the example below, `SubTrait` redeclares `name()` without a body, discarding `BaseTrait`'s default body, so `Broken` fails to compile without its own `name()`:

```pony
trait BaseTrait
  fun name(): String => "base"

trait SubTrait is BaseTrait
  fun name(): String

// Compile error: Broken must implement `name()`:
// class Broken is SubTrait
//   new create() => None
```

### Interfaces

#### Interfaces and traits

Trait and interface provides declarations (`is`) cannot form direct or indirect cycles. Interfaces behave like traits with three exceptions:

- Interfaces use structural typing for subtyping, whereas traits use nominal typing. A type must still nominally provide an interface with `is` to inherit default bodies. When direct structural checking against an interface finishes as `indeterminate` solely due to an expansive recursive cycle, Pony can also prove interface subtyping through a non-`struct` type's provides-list entries (`trait` or `interface` types declared with `is`), without overriding `definitely not a subtype` or an `indeterminate` outcome involving a cyclic non-monotone check (see [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors)).
- Interfaces cannot declare or inherit private methods (such as `_final`), including private constructors.
- Interfaces cannot declare or inherit `\noalloc\` methods.

### Object literals

#### Substitution of a named equivalent

Object literals should be swappable with the named equivalent with no change in behavior or performance, except where the written `primitive` named equivalent is stricter in `with` blocks and return-position auto-consume (described below).

When an object literal, regular lambda literal, or non-bare partial application carries one or more propagated enclosing `fun box` `this->` viewpoints, its named equivalent is a generic named type. Those viewpoints can come from contextual type inference, enclosing type-parameter constraints, enclosing `iftype` expression branches, or partial-application unbound parameter types, return types, default arguments, or type arguments (see **Propagated `this->`** in [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver)). That generic named type takes one type parameter `V` for each retained unsimplified enclosing `fun box` `this->` viewpoint and uses `V` as the viewpoint origin (`V->...`). Pony instantiates each `V` with its originating `fun box` method's `this->` viewpoint (such as `this->Any ref`). For a `fun box` method declared directly on a `primitive`, `V`'s constraint is `[V: (Any val | Any box)]`. Otherwise, `V`'s constraint is `[V: Any #read]`. For a `fun box` method declared directly on a `primitive`, that written `[V: (Any val | Any box)]` named equivalent is stricter in `with` blocks and return-position auto-consume. In those two positions, Pony widens that union constraint's capability to `#read`, whereas the propagated `primitive` `this->` stays `{val, box}` (see [Pony rejects `iso` and `trn` initializers in `with` blocks](#pony-rejects-iso-and-trn-initializers-in-with-blocks) and [Return-position auto-consume acts as an implicit `consume` in evaluation order](#return-position-auto-consume-acts-as-an-implicit-consume-in-evaluation-order)).

#### An object literal is a class that can capture variables

An object literal follows the rules for a class, with one difference. When a class reports a name as undefined, an object literal looks for the name where the literal is written. If a variable with that name is there, the literal captures that variable.

The literal gets the value of a captured variable where the literal is written. For a non-actor object literal, the field initialisers also run there. If a non-actor field initialiser consumes a variable, the variable is consumed at that point. For an actor object literal (one that declares or inherits a behaviour), the field initialisers run asynchronously inside the anonymous actor's `create` constructor, just like a named actor (see [An object literal defines an actor, a primitive, or a class](#an-object-literal-defines-an-actor-a-primitive-or-a-class)). Pony captures any outer variable that those field initialisers reference where the literal is written, with a sendable type.

For an object literal, written `this->` in a non-actor field initialiser resolves outward to the enclosing scope, while written `this->` in one of the literal's own `fun box` methods binds to that method's receiver. For the full rules on where Pony accepts or rejects written `this->`, how Pony keeps propagated enclosing `this->` bound to its originating `fun box` method, and unspecified anonymous-type fields carrying `this->`, see [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver).

This compiles and prints "hello 5":

```pony
actor Main
  new create(env: Env) =>
    let greeting = "hello"
    let o = object
      let env: Env = env
      let n: USize = greeting.size()
      fun show() => env.out.print(greeting + " " + n.string())
    end
    o.show()
```

The field `env` doesn't have a value in its own initialiser. A class reports `env` as undefined there. So the literal captures `env`, the parameter of `create`. In `show()`, the field `env` has a value, so `env` is the field. A class reports `greeting` as undefined in both places, so the literal captures `greeting`.

#### An object literal defines an actor, a primitive, or a class

While an object literal follows class name-resolution and capture rules above, its members and capability determine whether it defines an anonymous `actor`, `primitive`, or `class`:

- **Actor**: An object literal that declares or inherits a behaviour defines an anonymous `actor` with `tag` capability. It cannot have another written capability. Evaluating it allocates a new instance each time. Locally overriding a provided trait's or interface's behaviour with a compatible `fun tag` (including a local `iftype` specialization with a matching guard for each remaining guarded inherited specialization, when the inherited behaviour has any; see [Behaviours and functions can subtype each other](#behaviours-and-functions-can-subtype-each-other) and [A local method declaration overrides inherited default bodies](#a-local-method-declaration-overrides-inherited-default-bodies)) prevents inheriting that behaviour. If no declared or inherited behaviour remains, the `primitive` or `class` rule below applies.
- **Primitive**: An object literal with no declared or inherited behaviour, no declared or captured fields, and no written mutating capability (`ref`, `trn`, or `iso`) defines an anonymous `primitive` with `val` capability. This rule includes an object literal with a written `box` or `tag` capability. Each concrete anonymous `primitive` type has one instance (see the concrete-identity rule below and [`is`, `isnt`, and `digestof` depend on the runtime value, never on static type](#is-isnt-and-digestof-depend-on-the-runtime-value-never-on-static-type)). Like any other `primitive`, a user-written object literal or regular lambda literal that defines an anonymous `primitive` gets synthesized `eq` and `ne` methods when it does not declare or inherit them. Pony does not synthesize `create`, `eq`, or `ne` on partial applications (see [A partial application produces a lambda that wraps a target method and its bound arguments](#a-partial-application-produces-a-lambda-that-wraps-a-target-method-and-its-bound-arguments)).
- **Class**: Any other object literal defines an anonymous `class`. Evaluating it allocates a new instance each time. Its capability is its written capability, or `ref` when it has no written capability.

A regular lambda literal follows the same classification rule because a regular lambda literal is an object literal with an `apply` method (see [A lambda is an object literal with an apply method](#a-lambda-is-an-object-literal-with-an-apply-method)). Pony does not infer a capability from context for an object literal. When a regular lambda literal has no written trailing capability (after the closing brace), Pony can infer one from an expected regular lambda type or single-method interface, including through an outer viewpoint (see [Contextual type inference is local and flows from expected types](#contextual-type-inference-is-local-and-flows-from-expected-types)). For example, Pony infers `ref` from an unannotated regular lambda type such as `{(U64): U64}`. Pony treats that inferred capability as a written capability for both classification and the resulting `class`'s capability. When a regular lambda literal has neither a written nor an inferred trailing capability, it defines a `primitive` (`val`) with no captured fields and a `class` (`ref`) with captured fields. A non-bare partial application follows the same classification rule as a regular lambda literal without a written trailing capability. It defines an anonymous `primitive` (`val`, without synthesized `create`, `eq`, or `ne`) when it has no captured fields (an uncaptured type receiver and no bound arguments) and no inferred mutating capability (`ref`, `trn`, or `iso`), and an anonymous `class` otherwise. A bare-method partial application produces a bare lambda on a non-bare receiver, or yields the bare receiver unchanged on a bare receiver (see [A partial application produces a lambda that wraps a target method and its bound arguments](#a-partial-application-produces-a-lambda-that-wraps-a-target-method-and-its-bound-arguments)).

An anonymous `actor`, `primitive`, or `class` (from an object literal, regular lambda literal, or non-bare partial application) can retain one or more unsimplified enclosing `fun box` `this->` viewpoints at definition time. Each combination of its retained enclosing type arguments and dispatched `this` capabilities of its originating `fun box` methods produces a distinct concrete type. Each distinct concrete type has its own runtime type descriptor for `match` and `as`, and for an anonymous `primitive`, its own singleton instance for `is` (see [`match` and `as` test runtime type descriptors, never capabilities](#match-and-as-test-runtime-type-descriptors-never-capabilities) and **Anonymous type identity** in [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver)).

### Lambdas

#### A lambda is an object literal with an apply method

You can replace a regular lambda literal with an object literal without changing behavior or performance, with one exception. When Pony propagates an enclosing `fun box` method's `this->` through contextual type inference into a regular lambda literal's omitted parameter or return type, no direct `object ... end` literal can express that signature. Pony does not infer parameter or return types for object-literal methods, and written `this->` in an object-literal method either binds to that method's own `fun box` receiver or fails to compile (see [Substitution of a named equivalent](#substitution-of-a-named-equivalent) and [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver)).

- The lambda `{(params)(captures): R => body}` is an object literal with the method `apply(params): R => body` (or an explicit method name when written before the parameters).
- Each non-`_` capture is a `var` field of the literal. A non-`_` capture with a type, `x: T = expr`, is the field `var x: T = expr`. A non-`_` capture without a value, `x`, has value `x`. A non-`_` capture without a type (`x` or `x = expr`) gets its field type from its value alone, the same way a local declared without a type does. A value with no type of its own, such as `1` or `[1; 2]`, requires a capture type. A `_` capture (`_`, `_ = expr`, or `_: T = expr`) creates no field and has no sendable-type requirement. Bare `_` captures no outer variable. For `_ = expr` and `_: T = expr`, Pony evaluates `expr` in written order. For `_ = expr`, `expr` must have a type of its own. For `_: T = expr`, Pony checks `expr` against `T`.
- A capability before the parameters is the capability of `apply`. A capability after the closing brace is the capability of the literal.
- In a regular lambda literal, written `this->` in the lambda's own `fun box` `apply` method or `fun box` method with an explicit method name binds to that method's receiver. Pony rejects written `this->` in a non-`box` lambda method (whether that non-`box` capability is written or inferred) or in a non-`_` capture type. In a regular lambda type (regardless of its receiver capability), written `this->` resolves outward to the enclosing scope, so a callable type whose `this->` adapts through its own `apply` receiver requires a named `interface`. For the full rules on written and propagated `this->` in lambdas, capture values, and unspecified anonymous-type fields carrying `this->`, see [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver).

#### Bare lambdas combine as bare lambda types, not unions

A bare lambda literal (`@{(params): R => body}`) produces a bare lambda — a C-compatible function pointer with `val` capability. A bare lambda literal may declare an explicit public or private method name (defaulting to `apply`). A bare lambda has no receiver (`this` or receiver capability), no captures, and no type parameters. Unlike values of regular lambdas and regular lambda types, values of bare types carry no per-value runtime type information. Therefore, a bare type cannot be a member of a union or intersection type (see [Values of `struct` and bare types carry no per-value runtime type information](#values-of-struct-and-bare-types-carry-no-per-value-runtime-type-information)).

Pony rejects written `this->` in a bare lambda literal outside a nested object-literal `fun box` method or nested `fun box` regular lambda literal (including inside a regular or bare lambda type written there) because a bare lambda literal has no receiver. By contrast, written `this->` in a bare lambda type resolves outward to the enclosing scope. Any propagated enclosing `this->` in a bare lambda literal stays bound to its originating `fun box` method (see [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver)).

When a control-flow expression has at least one bare-type branch, it does not form a union:

- If all value-producing branches are bare lambdas instantiating the same bare lambda definition (such as `v` in `if cond then v else v end` or `if cond then v else error end`) with statically equivalent retained enclosing type arguments and matching retained originating `fun box` `this->` capabilities (see [Bare functions, bare lambdas, and `addressof` follow C ABI and capability rules](#bare-functions-bare-lambdas-and-addressof-follow-c-abi-and-capability-rules)), the expression keeps that bare lambda. Pony combines the same-definition, retained-`this->`-capability, and pairwise static-equivalence checks across all value-producing branches symmetrically under **Every sub-check must hold** (see [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors)). When those statically equivalent instantiations differ in retained type-argument syntax, Pony uses the context's target bare lambda if the context supplies one that is statically equivalent to those branch types, or the first value-producing branch's bare lambda otherwise. If checking static equivalence of retained enclosing type arguments (or context target-type equivalence checking) finishes as `indeterminate`, bare-lambda branch combination finishes as `indeterminate` (handled by the `iftype` fallback or compile-error rule below rather than widening to a bare lambda type).
- Otherwise (when the check above finishes as `definitely not a subtype`), a value-producing branch whose type is already a bare lambda type contributes that bare lambda type. A value-producing branch whose type is a bare lambda (whether written as a literal or held in a variable) with a public method name (an explicit public name or `apply`) contributes the bare lambda type of its method name and signature (such as `@{foo(U32): U32}` or `@{(U32): U32}`). Because bare lambda types cannot have private method names (see [Bare functions, bare lambdas, and `addressof` follow C ABI and capability rules](#bare-functions-bare-lambdas-and-addressof-follow-c-abi-and-capability-rules)), a bare lambda with a private method name has no bare lambda type. If every value-producing branch contributes a bare lambda type and every branch's contributed bare lambda type is statically equivalent to one bare lambda type (see [Statically equivalent types share one memory representation and unify in runtime type identity and descriptors](#statically-equivalent-types-share-one-memory-representation-and-unify-in-runtime-type-identity-and-descriptors)), the expression has that bare lambda type. Pony combines the bare-kind, public-method-name, and pairwise static-equivalence checks across all value-producing branches symmetrically under **Every sub-check must hold** (see [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors)). When those statically equivalent bare lambda types differ in syntax (such as distinct structurally identical interfaces in their signatures), Pony uses the context's target bare lambda type if the context supplies one that is statically equivalent to those branch types, or the first value-producing branch's bare lambda type otherwise.
- Otherwise, for an `iftype` expression with an expected type, Pony applies per-branch expected-type checking (see [Pony derives a valid Pony type for values leaving an `iftype` branch](#pony-derives-a-valid-pony-type-for-values-leaving-an-iftype-branch)). If bare-lambda branch combination (under either rule above) finishes as `indeterminate` for such an `iftype` expression, Pony combines that `indeterminate` outcome with **Per-branch expected-type checking** under **At least one sub-check must hold**.
- Otherwise, combining a bare lambda with a private method name with any non-equivalent branch type, combining branches whose bare lambda types are not statically equivalent, combining a bare type with another kind of type, or finishing bare-lambda branch combination (or context target-type equivalence checking) as `indeterminate` is a compile error.

#### A partial application produces a lambda that wraps a target method and its bound arguments

When Pony evaluates a partial application (`r~f(...)`), Pony evaluates the receiver and each bound argument where the partial application appears. Pony produces a lambda whose `apply` method calls the target method with those bound arguments and the remaining unbound parameters. Pony does not synthesize `create`, `eq`, or `ne` on partial applications. For a bare method on a non-bare receiver, a partial application takes no bound arguments and produces a bare lambda with method name `apply` (without capturing the receiver; if the receiver is a value expression rather than a type name, Pony still evaluates the receiver before producing the bare lambda). For a bare method on a bare receiver (a bare lambda or bare lambda type), a partial application takes no bound arguments and yields that bare receiver unchanged, keeping its existing bare type and method name. Pony calls the target method only when a caller calls the resulting lambda, not when Pony evaluates the partial application. Any propagated enclosing `this->` in a partial application stays bound to its originating `fun box` method's receiver. Pony does not yet specify any captured receiver or bound argument of a non-bare partial application whose resulting field type carries an enclosing `this->` (see **Unspecified anonymous-type fields** in [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver)).

### Generics and type inference

#### Type parameter constraints and `iftype` conditions require exact capability matching

When a constraint or `iftype` right-hand side specifies a concrete capability (`iso`, `trn`, `ref`, `val`, `box`, or `tag`), Pony requires the tested type to have that exact capability. Pony does not relax a concrete capability constraint through capability subtyping. Pony uses this **exact capability constraint matching** for type-parameter constraints (`[A: B]`), `iftype` expressions (`iftype L <: R`; see [Pony evaluates `iftype` expression conditions top to bottom at definition and instantiation](#pony-evaluates-iftype-expression-conditions-top-to-bottom-at-definition-and-instantiation)), `iftype` method specialization guards (`iftype L <: R`; see [Pony selects `iftype` method specializations in declaration order](#pony-selects-iftype-method-specializations-in-declaration-order)), method override constraint widening (see [An override may return a narrower type and accept wider ones](#an-override-may-return-a-narrower-type-and-accept-wider-ones)), `iftype` guard shadowing (see [Pony compares `iftype` method specialization guards for override matching and shadowing](#pony-compares-iftype-method-specialization-guards-for-override-matching-and-shadowing)), and `&` type constraints (see [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member)). For example, `String box` satisfies `[A: String box]` and `iftype A <: String box`, while `String ref`, `String val`, and `String trn` do not.

When a constraint or `iftype` right-hand side specifies a capability set (`#read` for `{ref, val, box}`, `#send` for `{iso, val, tag}`, `#share` for `{val, tag}`, `#alias` for `{ref, val, box, tag}`, or `#any` for `{iso, trn, ref, val, box, tag}`), Pony requires the tested type's capability to be in that set (or a subset capability set), subject to the ephemerality rules below. An unconstrained type parameter (`[A]`) has constraint capability `#any` with no `Any` upper bound. Unlike a type parameter constrained by `[A: Any #any]`, an unconstrained type parameter can take any type argument that Pony allows for its enclosing generic, even when that argument is not a subtype of `Any`. Those type arguments include `\nosupertype\` types, other unconstrained type parameters, and `struct` or bare types on the `builtin` generics that accept them (see [Values of `struct` and bare types carry no per-value runtime type information](#values-of-struct-and-bare-types-carry-no-per-value-runtime-type-information)).

Pony restricts which type forms can appear in a type parameter constraint or on an `iftype` right-hand side outside type arguments and lambda-type or bare-lambda-type parameter and return types (both when a programmer writes those type forms directly and after Pony expands transparent type aliases; see [A type alias is a transparent name for its body](#a-type-alias-is-a-transparent-name-for-its-body)). In a type parameter constraint, Pony forbids `^` (regardless of capability), tuple types, and viewpoint types (`->`). On an `iftype` right-hand side, Pony allows `^` (including `iso^`, `trn^`, `#send^`, `#any^`, and `T^`, ignoring `^` on capabilities and capability sets where ephemerality has no effect below) and tuple types, and still forbids written or alias-expanded viewpoint types (`->`). Substituting enclosing type parameters can still introduce viewpoints into a constraint or `iftype` right-hand side (for example, substituting `T` with `this->String ref`), which Pony evaluates under exact capability constraint matching.

When a constraint or `iftype` right-hand side is a type parameter `T` (rather than a named type with a capability set), a tested type `L` satisfies `T` if and only if `L` satisfies `T` under every valid instantiation of enclosing type parameters and `this->` viewpoints in the check's connected dependency component (see **Connected dependency component** in [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member), subject to the unspecified ephemerality boundary below). In each instantiation, every occurrence of the same type parameter takes the same type, and each `this->` takes one concrete capability from its originating `fun box` method's capability range. Occurrences of `this->` bound to the same `fun box` method's receiver take the same capability, while `this->` viewpoints bound to different methods vary independently — except when Pony aligns two compared `fun box` methods' own `this->` viewpoints during subtyping (see [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver)). For example, `T` and any `U: T` satisfy `T`. By contrast, for `T: String #read`, `String val` does not satisfy `T` because `T` can take `String ref`. `T^` can appear only on an `iftype` right-hand side (standalone or inside a union, tuple, or `&` type constraint). `T!` can appear in a type parameter constraint (standalone or inside a union or `&` type constraint) or on an `iftype` right-hand side (standalone or inside a union, tuple, or `&` type constraint). In each valid instantiation, `T` takes a valid Pony type that Pony allows as a type argument for `T`'s generic and that satisfies `T`'s constraint and any enclosing `iftype` bounds (see [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member)). Pony then applies `!` or `^` to that instantiated type. Pony does not distribute `!` or `^` over `T`'s constraint and enclosing `iftype` bounds separately. For `&` type constraints and distributed unions of `&` type constraints on `T`, Pony applies **Universal safety, validity, and subtyping checks** in [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member).

Before comparing capabilities, Pony resolves any alias modifier (`!`) using the aliasing rules in [Pony rejects `iso` and `trn` initializers in `with` blocks](#pony-rejects-iso-and-trn-initializers-in-with-blocks). Where Pony allows `^`, Pony ignores `^` on capabilities and capability sets where ephemerality has no effect (`ref`, `val`, `box`, `tag`, `#read`, `#share`, and `#alias`). On a capability set, `^` applies to each capability in the set where ephemerality has an effect: `#send^` denotes `{iso^, val, tag}`, and `#any^` denotes `{iso^, trn^, ref, val, box, tag}`. An ephemeral right-hand side (`iso^`, `trn^`, `#send^`, or `#any^`) requires any `iso` or `trn` capability on the left (including inside `#send` or `#any`) to be ephemeral (`iso^`, `trn^`, `#send^`, or `#any^`). A capability or capability set where ephemerality has no effect (`ref`, `val`, `box`, `tag`, `#read`, `#share`, and `#alias`) still matches `#send^` or `#any^` when it is in (or a subset of) the set. Pony does not yet specify whether an ephemeral `iso^`, `trn^`, `#send^`, or `#any^` satisfies a non-ephemeral `iso`, `trn`, `#send`, or `#any` right-hand side under exact capability constraint matching, or how `T!` matches when `T`'s non-ephemeral constraint permits `iso` or `trn`. That unspecified boundary also applies wherever Pony uses exact capability constraint matching to evaluate `iftype` expression conditions or to evaluate, simplify, or check shadowing of `iftype` specialization guards (see [Pony evaluates `iftype` clauses using four-valued evaluation and constructive refutation](#pony-evaluates-iftype-clauses-using-four-valued-evaluation-and-constructive-refutation) and [Pony compares `iftype` method specialization guards for override matching and shadowing](#pony-compares-iftype-method-specialization-guards-for-override-matching-and-shadowing)).

In **exact capability and exact ephemerality constraint matching**, ephemerality must match for both ephemeral and non-ephemeral right-hand sides. An ephemeral right-hand side requires any `iso` or `trn` capability on the left (including inside `#send` or `#any`) to be ephemeral. A non-ephemeral right-hand side requires any `iso` or `trn` capability on the left to be non-ephemeral. While Pony leaves ephemeral type arguments against non-ephemeral constraints unspecified, Pony also does not specify how `T!` matches under exact capability and exact ephemerality constraint matching when `T`'s non-ephemeral constraint permits `iso` or `trn`. Pony uses exact capability and exact ephemerality constraint matching mutually (testing each side against the other) for static equivalence (see [Statically equivalent types share one memory representation and unify in runtime type identity and descriptors](#statically-equivalent-types-share-one-memory-representation-and-unify-in-runtime-type-identity-and-descriptors)) and for override guard matching of `iftype` guard right-hand sides (see [Pony compares `iftype` method specialization guards for override matching and shadowing](#pony-compares-iftype-method-specialization-guards-for-override-matching-and-shadowing)). Pony also uses exact capability and exact ephemerality constraint matching for strict subsumption (checking both directions) and static-equivalence deduplication when collapsing redundant members of synthesized union types for method calls and partial applications (see [Pony synthesizes an order-independent signature for method calls on unions and intersections](#pony-synthesizes-an-order-independent-signature-for-method-calls-on-unions-and-intersections)), for environment constraint matching and active `iftype` bound matching or shadowing during cycle matching (see **Environment conditions** in [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors)), and when constructive refutation recurses into invariant type arguments or bare parameter and return types (see [Pony evaluates `iftype` clauses using four-valued evaluation and constructive refutation](#pony-evaluates-iftype-clauses-using-four-valued-evaluation-and-constructive-refutation)).

For compound types and interfaces, Pony uses the same structure as ordinary subtyping for both matching relations while comparing capabilities with the rules above rather than capability subtyping:

- **Unions and intersections**: Both matching relations follow [Union and intersection subtyping is order-independent, handles recursive interfaces, and does not distribute](#union-and-intersection-subtyping-is-order-independent-handles-recursive-interfaces-and-does-not-distribute), with one addition for capability sets. When a type on the left carries a capability set (such as `C #read`), Pony quantifies over the concrete capabilities in that set when testing against a union on the right (so `C #read` satisfies `(C ref | C val | C box)`, consistent with how Pony quantifies over concrete instantiations for `&` type constraints; see [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member)). Every member of a valid intersection type on the left is a trait or interface and shares one capability and ephemerality (see [An intersection type combines traits and interfaces with the same capability and ephemerality](#an-intersection-type-combines-traits-and-interfaces-with-the-same-capability-and-ephemerality)). For a class `Foo`, `(Foo val | Foo box)` does not satisfy `Foo box` because `Foo val` does not match `box`. `Foo ref` satisfies `(Foo ref | Foo box)` because `Foo ref` matches the `Foo ref` member, while `Foo ref` does not satisfy `Foo box`.
- **Tuples**: A tuple satisfies another tuple of the same arity when each element satisfies the corresponding element under the same matching relation. A tuple satisfies an empty-interface constraint when every element satisfies that constraint recursively (see [Tuple elements keep their own subtyping rules](#tuple-elements-keep-their-own-subtyping-rules)).
- **Interfaces**: For interface matching, Pony compares the outer capability and ephemerality under the rules above while checking methods under Pony's normal override rules (see [An override may return a narrower type and accept wider ones](#an-override-may-return-a-narrower-type-and-accept-wider-ones) and [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors)).

In the example below, `Exact[String box]` and `ReadOnly[String ref]` compile, `Exact[String ref]` is a compile error, and `Check.exact_box[String ref]()` takes the `else` branch because `String ref` does not satisfy `String box`:

```pony
class Exact[A: String box]
class ReadOnly[A: String #read]

primitive Check
  fun exact_box[A: Any #any](): U8 =>
    iftype A <: String box then 1 else 0 end

actor Main
  new create(env: Env) =>
    let a = Exact[String box]
    let b = ReadOnly[String ref]
    let n: U8 = Check.exact_box[String ref]() // 0, not 1
    // Compile error: String ref does not match exact constraint String box:
    // let c = Exact[String ref]
```

#### Combining type constraints requires a type to satisfy every member

An `&` type constraint combines two or more constraints in a type parameter constraint or on the right-hand side of `<:` in an `iftype` expression or `iftype` method specialization guard. Inside a type argument or inside a lambda-type or bare-lambda-type parameter or return type, `&` still forms an intersection type (see [An intersection type combines traits and interfaces with the same capability and ephemerality](#an-intersection-type-combines-traits-and-interfaces-with-the-same-capability-and-ephemerality)). Unlike an intersection type, an `&` type constraint can combine members with different capabilities or capability sets (such as `(Any #read & Any #send)`) and can contain concrete types, unions, or type parameters (such as `(UnsignedInteger[A] val & Unsigned)`). As with other constraints, `^` and tuples can appear in `&` type constraints only on an `iftype` right-hand side, and written or alias-expanded viewpoint types (`->`) cannot appear in constraints or `iftype` right-hand sides outside type arguments and lambda-type or bare-lambda-type parameter and return types. These restrictions apply both when a programmer writes a constraint directly and after Pony expands transparent type aliases (see [Type parameter constraints and `iftype` conditions require exact capability matching](#type-parameter-constraints-and-iftype-conditions-require-exact-capability-matching)).

After Pony expands type aliases, evaluates any viewpoints introduced by substituting enclosing type parameters, and flattens nested `&` type constraints, a valid Pony type satisfies an `&` type constraint if and only if that type satisfies every member of the `&` type constraint under exact capability constraint matching (see [Type parameter constraints and `iftype` conditions require exact capability matching](#type-parameter-constraints-and-iftype-conditions-require-exact-capability-matching)). A valid Pony type is any type that satisfies Pony's type-formation rules, including [An intersection type combines traits and interfaces with the same capability and ephemerality](#an-intersection-type-combines-traits-and-interfaces-with-the-same-capability-and-ephemerality) and [Values of `struct` and bare types carry no per-value runtime type information](#values-of-struct-and-bare-types-carry-no-per-value-runtime-type-information).

Pony applies this `&` type-constraint satisfaction rule wherever Pony checks satisfiability or tests an `&` type constraint on the left of exact capability constraint matching. Those contexts include validating a type parameter whose constraint or enclosing `iftype` bound is an `&` type constraint, method override constraint widening, `iftype` override guard matching, and `iftype` guard shadowing:

- **Connected dependency component**: Whenever Pony quantifies over enclosing type parameters and `this->` viewpoints for a check (including `&` type-constraint satisfiability, constraint matching, right-hand type-parameter matching, intersection-type formation, and `match` or `as` rules), Pony quantifies only over the **connected dependency component** of enclosing type parameters and `this->` viewpoints referenced by that check:
  - **Component closure**: To build that component, Pony starts from the enclosing type parameters and `this->` viewpoints appearing in the checked types or expression and repeatedly adds three kinds of items (matching the closure rule in **Alpha-equivalence renaming** in [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors)):
    - Any enclosing type parameter or `this->` viewpoint mentioned in the declared constraint of an item already in the component.
    - Any enclosing type parameter whose declared constraint mentions an item already in the component.
    - Any enclosing type parameter or `this->` viewpoint mentioned in an active `iftype` bound that mentions an item already in the component.
  - **Quantification range**: In that quantification, each enclosing type parameter (including unconstrained `[T]`) ranges only over valid Pony types that Pony allows as type arguments for that generic. Under that type-argument restriction, Pony excludes `struct` and bare types on every generic named type and generic method except the `builtin` generics listed in [Values of `struct` and bare types carry no per-value runtime type information](#values-of-struct-and-bare-types-carry-no-per-value-runtime-type-information).
- **Satisfiability**:
  - **Definition-time satisfiability**: Pony checks `&` type-constraint satisfiability after expanding transparent type aliases (including applying any capability written on the alias reference) and flattening nested `&` type constraints (for example, for `type Pair is (Any ref & Any val)`, Pony validates `iftype A <: Pair val` as `iftype A <: (Any val & Any val)`). (See **Mixed ephemeral and non-ephemeral constraints** below for the unspecified ephemerality boundary.)
    - **Witness rule**: An `&` type constraint is satisfiable when at least one valid Pony type satisfies every member of the `&` type constraint under at least one valid instantiation of enclosing type parameters and `this->` viewpoints in the `&` type constraint's connected dependency component (see **Connected dependency component** above). In each instantiation, each `this->` takes one concrete capability from its originating `fun box` method's capability range. Occurrences of `this->` bound to the same `fun box` method's receiver take the same capability, while `this->` viewpoints bound to different methods vary independently — except when Pony aligns two compared `fun box` methods' own `this->` viewpoints during subtyping (see **Subtyping alignment and independence** in [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver)). When Pony checks a type-parameter constraint on a generic, that satisfying type must also be a type argument that Pony allows for that generic.
    - **Unsatisfiable enclosing constraints**: When an `&` type constraint references enclosing type parameters or `this->` viewpoints whose own enclosing constraints and active `iftype` bounds in that connected dependency component are already definitely unsatisfiable together (for example, inside an `iftype` branch whose combined constraints are definitely unsatisfiable), Pony reports no vacuous satisfiability error on that `&` type constraint. Pony combines `&` type-constraint satisfiability with negated joint satisfiability of the connected dependency component's own enclosing constraints and active `iftype` bounds (evaluated under **Negation** in **Symmetric three-valued combination** in [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors)) under **At least one sub-check must hold**.
    - **Rejection and `indeterminate` propagation**: Otherwise, Pony rejects an `&` type constraint where it appears if no valid satisfying type exists for that constraint at that point (such as `(Any ref & Any val)` or `(Any ref & Any box)`). Pony never silently treats an `indeterminate` member check as making an `&` type constraint unsatisfiable. If checking satisfiability of an `&` type constraint finishes as `indeterminate` (see [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors)), Pony propagates `indeterminate` under the enclosing check's combination rule and reports a compile error at top level.
  - **Instantiation-time unsatisfiability and `indeterminate` errors**: When an `&` type constraint on a generic method's type parameter becomes definitely unsatisfiable only for a specific instantiation of the enclosing type, Pony accepts that enclosing instantiation and rejects calls to that method. Likewise, when an `&` type constraint in an `iftype` expression or specialization guard becomes definitely unsatisfiable only for a specific instantiation of the enclosing type, Pony accepts that enclosing instantiation and treats that `iftype` expression or guard as `false` at that instantiation. For example, for a method with `[U: (T & Any val)]` on `class C[T: Any #read]`, Pony accepts `C[Any ref]` and rejects calls to that method on `C[Any ref]`. When checking satisfiability of an `&` type constraint on a generic method's type parameter finishes as `indeterminate` only for a specific instantiation of the enclosing type, Pony accepts that enclosing instantiation when no check reaches that method under **Instantiation-time reachability** in [Pony type checks generic types and methods once at definition](#pony-type-checks-generic-types-and-methods-once-at-definition). When subtyping inspects that method instantiation, Pony propagates `indeterminate` symmetrically into the enclosing subtype check and reports a compile error only if the enclosing top-level check finishes as `indeterminate`. When code reaches that method instantiation under **Program reachability before full instantiation**, or when the program or runtime reaches it under **Whole-program full instantiation**, Pony reports the `indeterminate` compile error directly. At instantiation time, Pony does not run a separate standalone `&` type-constraint satisfiability check on `iftype` expression conditions or `iftype` specialization guards; four-valued `iftype` evaluation already checks their `&` type constraints symmetrically under [Pony evaluates `iftype` clauses using four-valued evaluation and constructive refutation](#pony-evaluates-iftype-clauses-using-four-valued-evaluation-and-constructive-refutation), [Pony selects `iftype` method specializations in declaration order](#pony-selects-iftype-method-specializations-in-declaration-order), and [Pony evaluates `iftype` expression conditions top to bottom at definition and instantiation](#pony-evaluates-iftype-expression-conditions-top-to-bottom-at-definition-and-instantiation).
- **Constraint matching**: When an `&` type constraint `K` appears on the left of exact capability constraint matching (or exact capability and exact ephemerality constraint matching) against a right-hand side `R`, Pony checks every valid instantiation of enclosing type parameters and `this->` viewpoints in the check's connected dependency component (see **Connected dependency component** above). `K` satisfies `R` if and only if, in every such instantiation, every valid Pony type that satisfies `K` also satisfies `R` under that same matching relation. Whenever Pony uses negated satisfiability of `K` or of a branch in a distributed union (see **Unions and tuples** below) during left-hand `&` type-constraint matching, Pony evaluates that negated satisfiability under **Non-monotone check boundary** in [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors). If checking left-hand `&` type-constraint matching finishes as `indeterminate`, Pony propagates `indeterminate` under the enclosing check's combination rule and reports a compile error at top level. When `K` constrains a type parameter on a generic, Pony quantifies only over types that Pony allows as type arguments for that generic. Constraint matching is subject to **Mixed ephemeral and non-ephemeral constraints** below. In each instantiation, every occurrence of the same type parameter takes the same type, and each `this->` follows the per-method capability range and independence rules in **Satisfiability** above. Because Pony requires a type to satisfy every member of `K`, the written order of `&` members and union alternatives never changes the result (see [Order of type declarations, methods, intersections, and unions doesn't change meaning](#order-of-type-declarations-methods-intersections-and-unions-doesnt-change-meaning)).
- **Type parameters with `!` or `^`**: When an `&` type constraint contains `T!` or `T^`, Pony applies the instantiation rules for `T!` and `T^` in [Type parameter constraints and `iftype` conditions require exact capability matching](#type-parameter-constraints-and-iftype-conditions-require-exact-capability-matching) (applying `!` or `^` after instantiating `T`, never distributing `!` or `^` over `T`'s constraint and enclosing `iftype` bounds separately).
- **Unions and tuples**: Because unions and tuples cannot be members of intersection types, every valid Pony type satisfying an `&` type constraint `((A | B) & C)` satisfies the **distributed union** `((A & C) | (B & C))`. Likewise, every valid Pony type satisfying an `&` type constraint `((A, B) & (C, D))` satisfies `((A & C), (B & D))`. Any definitely unsatisfiable branch in the distributed union drops out. For example, every valid Pony type satisfying `((A ref | B val) & Any #send)` satisfies `B val`. Both `((A ref | B val) & (C #read | D #send))` and `((C #read | D #send) & (A ref | B val))` satisfy `((A ref & C ref) | (B val & (C val | D val)))`.
- **`indeterminate` `&` type constraints and branches**: By contrast, Pony never silently drops an `&` type constraint or a branch in a distributed union of `&` type constraints whose satisfiability finishes as `indeterminate` (see [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors)):
  - **Distributed union satisfiability**: Pony combines branch satisfiability checks across all branches of a distributed union symmetrically under **At least one sub-check must hold**.
  - **Universal safety, validity, and subtyping checks**: For checks that must hold across every valid instantiation, Pony checks each branch by combining negated branch satisfiability (evaluated under **Non-monotone check boundary** in [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors)) with that branch's property check under **At least one sub-check must hold**. These checks include left-hand constraint matching, right-hand type-parameter constraint matching, concrete-to-type-parameter subtyping, `this->` simplification, `with` bindings, intersection-type formation, union and intersection `struct` and bare member rejection, generic `struct` and bare type-argument validation (including `NullablePointer`), direct bare `match` and `as` rejection, the per-branch `\noalloc\` `fun` check (combined with the single-concrete-type uniqueness check under **At least one sub-check must hold**), sendability, viewpoint adapted-capability validity over valid non-tuple and non-union branches, field writes, `recover` lifting, automatic recovery, automatic `recover iso` wrapping on array literals, short-circuiting `Bool` `and` and `or`, infix binary operator receiver aliasing (for receivers evaluated before right operands), `match` and `as` safety checks, and static `match` exhaustiveness and shortest covering prefixes. Pony combines those per-branch outcomes across all branches under **Every sub-check must hold**, propagates `indeterminate` under the enclosing check's combination rule, and reports a compile error at top level.
  - **Existential checks**: For checks that hold when at least one satisfiable branch satisfies a condition, Pony checks each branch by combining branch satisfiability with that branch's property check under **Every sub-check must hold**, and combines those per-branch outcomes across all branches under **At least one sub-check must hold**. Pony applies this formula to two checks. First, for return-position auto-consume, Pony checks whether a satisfiable branch loses capability when aliased (see [Return-position auto-consume acts as an implicit `consume` in evaluation order](#return-position-auto-consume-acts-as-an-implicit-consume-in-evaluation-order)). Second, for definition-time viewpoint-origin existence, Pony checks whether a satisfiable branch admits a valid non-tuple, non-union instantiation, and combines that result with the unsatisfiable-branch exemption (every branch definitely unsatisfiable, evaluated under **Non-monotone check boundary**) under **At least one sub-check must hold** (see [Viewpoint adaptation maps a member's capability through the origin's capability](#viewpoint-adaptation-maps-a-members-capability-through-the-origins-capability)). Pony reports a compile error if either check finishes as `indeterminate`.
  - **Uniqueness checks**: When Pony checks whether a unique result exists and which target type, match, or capability applies, Pony reports a compile error if the existence or choice of that unique result depends on an `&` type constraint or a branch in a distributed union of `&` type constraints whose satisfiability finishes as `indeterminate`. Pony applies this rule in seven contexts:
    - `_final` single-concrete-type receiver checks (see [`_final` cannot create actors or send messages](#_final-cannot-create-actors-or-send-messages)).
    - The single-concrete-type path of `\noalloc\` receiver checks, combined with the per-branch `\noalloc\` `fun` check under **At least one sub-check must hold** (see [A `\noalloc\` method body cannot allocate on the heap, create actors, send messages, call bare lambdas, make direct FFI calls, or reach unverified FFI calls](#a-noalloc-method-body-cannot-allocate-on-the-heap-create-actors-send-messages-call-bare-lambdas-make-direct-ffi-calls-or-reach-unverified-ffi-calls)).
    - Target-type selection for untyped numeric literals (see [Contextual type inference is local and flows from expected types](#contextual-type-inference-is-local-and-flows-from-expected-types)).
    - Target-type selection for array literals, regular or bare lambda literals, and non-bare partial applications (see [Contextual type inference is local and flows from expected types](#contextual-type-inference-is-local-and-flows-from-expected-types)).
    - Viewpoint-wrapped callable reference capability inference (see [Contextual type inference is local and flows from expected types](#contextual-type-inference-is-local-and-flows-from-expected-types)).
    - Call-site type-argument matching through a call argument's type-parameter constraint (see [Call-site type arguments are inferred locally from call arguments](#call-site-type-arguments-are-inferred-locally-from-call-arguments)).
    - Call-site capability widening (see [Call-site type arguments are inferred locally from call arguments](#call-site-type-arguments-are-inferred-locally-from-call-arguments)).
  - **Member lookup and call signature synthesis**: When a receiver is a type parameter constrained by an `&` type constraint or a distributed union of `&` type constraints, Pony reports a compile error if member lookup (for a method or field), receiver-capability or automatic-recovery checking, or the synthesized call signature depends on an `&` type constraint or distributed-union branch whose satisfiability finishes as `indeterminate` (see [Pony synthesizes an order-independent signature for method calls on unions and intersections](#pony-synthesizes-an-order-independent-signature-for-method-calls-on-unions-and-intersections)).
  - **Leaving an `iftype` branch**: When deriving a valid outside type for a value leaving an `iftype` branch, if checking an `&` type constraint or a branch in a distributed union of `&` type constraints finishes as `indeterminate`, deriving the outside type finishes as `indeterminate` (see [Pony derives a valid Pony type for values leaving an `iftype` branch](#pony-derives-a-valid-pony-type-for-values-leaving-an-iftype-branch)).
- **`struct` and bare types**: Neither a `struct` nor a bare type can be a member of an intersection type. Neither is a subtype of any trait or interface (including `Any`), and a bare type is not a subtype of `Pointer[None]`. Because a `struct` or a bare lambda has no strict subtypes, an `&` type constraint with a `struct` or bare-lambda member is satisfiable only when that single `struct` or bare lambda satisfies every member with matching capability and ephemerality. Because a bare lambda type has bare-lambda subtypes (see [Bare functions, bare lambdas, and `addressof` follow C ABI and capability rules](#bare-functions-bare-lambdas-and-addressof-follow-c-abi-and-capability-rules)), an `&` type constraint with a bare-lambda-type member is satisfiable when some bare type (that bare lambda type itself or a bare lambda satisfying it) satisfies every member with `val` capability. When Pony checks a type-parameter constraint on a generic, that satisfying `struct` or bare type must also be a type argument that Pony allows for that type parameter's generic. For example, `Pointer[None] val` satisfies `(Pointer[None] #read & Pointer[None] #send)` where Pony allows a `struct` type argument. By contrast, `(Pointer[None] ref & Pointer[None] val)`, `(@{(): None} & Pointer[None] val)`, `(Pointer[None] ref & Any val)`, and `(S val & Any val)` (for a `struct S`) are unsatisfiable. On a generic `class C[T]`, `(Pointer[None] val & T)` is also unsatisfiable because `C[T]` does not accept `struct` type arguments (see [Values of `struct` and bare types carry no per-value runtime type information](#values-of-struct-and-bare-types-carry-no-per-value-runtime-type-information)).
- **Unsatisfiable `&` type constraints**: When an `&` type constraint is definitely unsatisfiable in a context that reaches matching (such as after substituting enclosing type arguments as in **Satisfiability**, or when an enclosing `iftype` bound conflicts with a type parameter's constraint), that constraint vacuously satisfies any right-hand side (evaluated under **Non-monotone check boundary** in [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors)). Under mutual exact capability and exact ephemerality constraint matching, two definitely unsatisfiable `&` type constraints therefore match each other and match no satisfiable constraint (subject to **Mixed ephemeral and non-ephemeral constraints** below). Inside a satisfiable union right-hand side, a definitely unsatisfiable `&` member drops out. For `iftype` override guard matching, Pony exempts unreachable substituted supertype specializations and drops definitely unsatisfiable clauses from substituted `or` guards (see [Pony compares `iftype` method specialization guards for override matching and shadowing](#pony-compares-iftype-method-specialization-guards-for-override-matching-and-shadowing)).
- **Mixed ephemeral and non-ephemeral constraints**: Under exact capability constraint matching, Pony does not yet specify whether an ephemeral `iso^`, `trn^`, `#send^`, or `#any^` satisfies a non-ephemeral `iso`, `trn`, `#send`, or `#any` right-hand side (see [Type parameter constraints and `iftype` conditions require exact capability matching](#type-parameter-constraints-and-iftype-conditions-require-exact-capability-matching)). While Pony leaves this ephemerality rule unspecified, Pony also does not specify the behavior of any `&` type constraint whose satisfiability or matching depends on whether an ephemeral type argument satisfies a non-ephemeral constraint. Those unspecified cases include `&` type constraints combining an ephemeral member (`iso^`, `trn^`, `#send^`, or `#any^`) with a non-ephemeral `iso`, `trn`, `#send`, or `#any` member, as well as `&` type constraints containing `T!` where `T`'s non-ephemeral constraint permits `iso` or `trn`. In particular, Pony does not specify whether such a constraint is satisfiable, whether ephemeral `iso^` or `trn^` types satisfy it, or how it matches other constraints under exact capability and exact ephemerality constraint matching (such as in `iftype` override guard matching).

In the example below, `A`'s `&` type constraint `(Stringable #read & Any #send)` narrows `A` to `Stringable val`, so `A` satisfies `Stringable val` and `Join.format[String]("hi")` compiles, while `Join.format[String ref](String)` is a compile error:

```pony
primitive Join
  fun take_val[B: Stringable val](x: B): String => x.string()

  fun format[A: (Stringable #read & Any #send)](x: A): String =>
    take_val[A](x)

actor Main
  new create(env: Env) =>
    let s: String = Join.format[String]("hi")
    // Compile error: String ref does not satisfy Any #send:
    // Join.format[String ref](String)
```

#### Type arguments of nominal generic types are invariant

For a `class`, `actor`, `primitive`, `struct`, or `trait`, generic type arguments are invariant: two instantiations of the same generic type are subtypes only when their corresponding type arguments are statically equivalent (see [Statically equivalent types share one memory representation and unify in runtime type identity and descriptors](#statically-equivalent-types-share-one-memory-representation-and-unify-in-runtime-type-identity-and-descriptors)). Because static equivalence requires exact capability and exact ephemerality constraint matching mutually (see [Type parameter constraints and `iftype` conditions require exact capability matching](#type-parameter-constraints-and-iftype-conditions-require-exact-capability-matching)), instantiations whose type arguments are only subtypes of each other or differ in ephemerality are not subtypes of each other. For a class `Foo`, `Array[Foo box]` and `Array[(Foo val | Foo box)]` are not subtypes of each other. While Pony leaves ephemeral type arguments against non-ephemeral constraints unspecified, Pony also re-checks nominal generic invariance at each instantiation (see [Pony type checks generic types and methods once at definition](#pony-type-checks-generic-types-and-methods-once-at-definition)). For an interface, one instantiation is a subtype of another instantiation of the same interface when its outer capability and ephemerality satisfy the supertype's outer capability and ephemerality and at least one of two checks holds: every corresponding pair of type arguments is statically equivalent, or every instantiated method satisfies Pony's override rules. When direct structural checking finishes as `indeterminate` solely due to an expansive recursive cycle, Pony can also prove that the instantiation satisfies the supertype through the instantiation's provides-list entries (`trait` or `interface` types declared with `is`), without overriding `definitely not a subtype` or an `indeterminate` outcome involving a cyclic non-monotone check (see [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors), [Interfaces and traits](#interfaces-and-traits), and [An override may return a narrower type and accept wider ones](#an-override-may-return-a-narrower-type-and-accept-wider-ones)).

In the example below, assigning `Array[U8]` to `Array[(U8 | String)]` is a compile error because `Array` is a nominal generic class:

```pony
actor Main
  new create(env: Env) =>
    let xs: Array[U8] = [1; 2]
    // Compile error: Array[U8] is not a subtype of Array[(U8 | String)]:
    // let wide: Array[(U8 | String)] = xs
```

#### Type parameter constraints are upper bounds only

Type parameter constraints in Pony are upper bounds only; Pony has no lower-bound constraint syntax. A type parameter `B` constrained by another type parameter `A` (such as `B: A`) is a subtype of `A`. In particular, a trait `T[A: T[A] box]` does not guarantee `this <: A`, because a concrete type can provide `T` with another subtype as `A`.

A concrete named type (`class`, `actor`, `primitive`, or `struct`), a bare lambda (not a bare lambda type), or a tuple of concrete types (containing concrete named types and bare lambdas, with no traits, interfaces, unions, intersections, or bare lambda types) is a subtype of a type parameter `A` only when `A`'s constraint restricts `A` so every valid instantiation of `A` is a supertype of that type. This subtyping holds because no other named, intersection, or bare type subtypes a concrete named type or a bare lambda: no other type can inherit or implement a concrete named type, intersection types combine traits and interfaces only, a bare type is not a subtype of `Pointer[None]`, and a bare lambda type is never a subtype of a bare lambda (see [Bare functions, bare lambdas, and `addressof` follow C ABI and capability rules](#bare-functions-bare-lambdas-and-addressof-follow-c-abi-and-capability-rules), [An intersection type combines traits and interfaces with the same capability and ephemerality](#an-intersection-type-combines-traits-and-interfaces-with-the-same-capability-and-ephemerality), and [Values of `struct` and bare types carry no per-value runtime type information](#values-of-struct-and-bare-types-carry-no-per-value-runtime-type-information)). By contrast, a bare lambda type has strict subtypes (matching bare lambdas), so constraining `A` to a bare lambda type (or to a tuple containing a bare lambda type) never makes that bare lambda type or any bare lambda a subtype of `A`. In addition, under exact capability constraint matching, Pony requires the tested type's capability to subtype every concrete capability that `A`'s constraint permits (for example, `String iso^` subtypes `A: String #read`, while `String val` does not; `String ref` and `String box` subtype `A: String box`, while non-ephemeral `String iso` and `String tag` do not; and `String val` subtypes `A: String val`, while `String ref` does not; see [Type parameter constraints and `iftype` conditions require exact capability matching](#type-parameter-constraints-and-iftype-conditions-require-exact-capability-matching)). While Pony leaves ephemeral type arguments against non-ephemeral constraints unspecified, Pony also re-checks this concrete-constraint subtyping at each instantiation (see [Pony type checks generic types and methods once at definition](#pony-type-checks-generic-types-and-methods-once-at-definition)). The constraint can restrict `A` to that concrete named type, bare lambda, or concrete tuple directly, through an `&` type constraint (see [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member)), through a type alias, through a constraining type parameter, or inside an `iftype` narrowing scope. For `&` type constraints and distributed unions of `&` type constraints on `A`, Pony applies **Universal safety, validity, and subtyping checks** in [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member).

In the example below, `B` is a subtype of `A`, while `this` inside `SelfBound` is not a subtype of `A`:

```pony
trait SelfBound[A: SelfBound[A] box]
  fun box widen[B: A](b: B): A => b
  // Compile error: this (this->SelfBound[A] ref) is not a subtype of A:
  // fun box as_a(): A => this
```

#### Pony type checks generic types and methods once at definition

Pony type checks a generic type or method body once at its definition against its type-parameter constraints, not separately for each instantiation (except for the instantiation-time checks noted below). Code inside a generic body can use only operations that its type-parameter constraints and any enclosing `iftype` bounds guarantee, never properties of a specific instantiation. If a generic body fails type checking at definition, Pony rejects it even when no code instantiates it. Four kinds of instantiation-time checks apply across platform-independent type checking and post-type-checking **Whole-program full instantiation** below:

- **Viewpoint origins**: During platform-independent type checking (across every non-`compile_error` `ifdef` branch), when a generic uses a type parameter `T` on the left of `->`, Pony rejects instantiating `T` with a tuple or union at each instantiation of that generic (see [Viewpoint adaptation maps a member's capability through the origin's capability](#viewpoint-adaptation-maps-a-members-capability-through-the-origins-capability)).
- **Deferred `iftype` conditions and guards**: At whole-program full instantiation of a reachable method, declared field initializer, or omitted callee default argument expression (under **Whole-program full instantiation** below), Pony reports a compile error when a previously `undecided` `iftype` expression condition inside a selected outer `iftype` branch evaluates to `indeterminate` and no earlier condition in that `iftype` chain evaluates to `true`. At any instantiation reached under **Program reachability before full instantiation** or **Whole-program full instantiation**, Pony reports a compile error when a previously `undecided` `iftype` specialization guard on that method evaluates to `indeterminate` with no earlier guard already `true`. When subtyping inspects a method instantiation, Pony instead propagates `indeterminate` from specialization guards symmetrically under **Subtyping inspection** below. See [Pony evaluates `iftype` expression conditions top to bottom at definition and instantiation](#pony-evaluates-iftype-expression-conditions-top-to-bottom-at-definition-and-instantiation), [Pony selects `iftype` method specializations in declaration order](#pony-selects-iftype-method-specializations-in-declaration-order), and [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors).
- **Instantiation-time `&` type constraints**: When substituting enclosing type arguments makes a generic method's type-parameter `&` type constraint definitely unsatisfiable, Pony rejects calls to that method. When substituting enclosing type arguments makes checking satisfiability of a generic method's type-parameter `&` type constraint finish as `indeterminate`, Pony applies **Instantiation-time reachability** below and **Instantiation-time unsatisfiability and `indeterminate` errors** in [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member).
- **Temporary ephemerality re-checks**: During platform-independent type checking (across every non-`compile_error` `ifdef` branch), while Pony leaves ephemeral type arguments against non-ephemeral constraints unspecified (see [Type parameter constraints and `iftype` conditions require exact capability matching](#type-parameter-constraints-and-iftype-conditions-require-exact-capability-matching)), Pony also substitutes type arguments and re-checks substituted types at each instantiation (including inside another generic under any remaining enclosing type parameters) for every safety check whose soundness depends on non-ephemeral constraints. Those checks include capability, aliasing (`T!`), and ephemerality checks: general `T!` aliasing, return-position auto-consume, `recover`, infix binary operator receiver aliasing, `with` bindings, and `match` and `as` capability and ephemerality checks. Those re-checks also include intersection-type formation, static equivalence and bare-lambda subtyping, subtyping a type parameter constrained to a concrete type, nominal generic invariance, `this->` simplification (including single-method-interface `this->` inference, anonymous-type concrete identity, and bare-lambda identity), and inferring a callable's reference capability through outer viewpoints (see [Bare functions, bare lambdas, and `addressof` follow C ABI and capability rules](#bare-functions-bare-lambdas-and-addressof-follow-c-abi-and-capability-rules), [Every expression has one defined evaluation order](#every-expression-has-one-defined-evaluation-order), [Return-position auto-consume acts as an implicit `consume` in evaluation order](#return-position-auto-consume-acts-as-an-implicit-consume-in-evaluation-order), [Pony rejects `iso` and `trn` initializers in `with` blocks](#pony-rejects-iso-and-trn-initializers-in-with-blocks), [`match` and `as` test runtime type descriptors, never capabilities](#match-and-as-test-runtime-type-descriptors-never-capabilities), [Statically equivalent types share one memory representation and unify in runtime type identity and descriptors](#statically-equivalent-types-share-one-memory-representation-and-unify-in-runtime-type-identity-and-descriptors), [An intersection type combines traits and interfaces with the same capability and ephemerality](#an-intersection-type-combines-traits-and-interfaces-with-the-same-capability-and-ephemerality), [Type arguments of nominal generic types are invariant](#type-arguments-of-nominal-generic-types-are-invariant), [Type parameter constraints are upper bounds only](#type-parameter-constraints-are-upper-bounds-only), [Contextual type inference is local and flows from expected types](#contextual-type-inference-is-local-and-flows-from-expected-types), [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver), and [A `recover` expression establishes a lexical isolation boundary](#a-recover-expression-establishes-a-lexical-isolation-boundary)).

**Instantiation-time reachability**: Pony defines instantiation-time reachability for methods, declared field initializers, and omitted callee default argument expressions under two program-reachability phases and subtyping inspection:

- **Program reachability before full instantiation**: During definition-time type checking of any code, calling or referencing a method (including partial application or `addressof`) reaches that method instantiation for its method type-parameter `&` type constraints and `iftype` specialization guards. Because direct calls and references resolve a known target method's specialization guards and method type-parameter constraints during single-pass type checking, those checks run platform-independently across every non-`compile_error` `ifdef` branch; `iftype` expression selection and polymorphic dispatch require concrete program-wide instantiations and therefore run in **Whole-program full instantiation** below.
- **Whole-program full instantiation**: In this second phase of program reachability, Pony runs post-type-checking reachability for the active target platform as a platform-specific build check under [Type checking is platform-independent](#type-checking-is-platform-independent) (while every subtype cutoff that runs remains platform-independent under [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors)). Starting from `Main.create`, `Main.runtime_override_defaults`, `Env._create`, or a non-generic primitive's `_init` or `_final` (see [Program startup and shutdown follow a defined order](#program-startup-and-shutdown-follow-a-defined-order)), a method is reachable when reachable code calls or references it (including partial application or `addressof`) or dispatches to it polymorphically, or when the runtime invokes it as a special method (`_init`, `_final` on a constructed `class` or `actor` or on a non-generic `primitive`, or an `actor`'s `_event_notify` asynchronous event handler on a constructed `actor`). Evaluating a bare lambda literal (`@{...}`) or a non-bare-receiver bare-method partial application in reachable code also makes its bare method reachable (since evaluating the literal or partial application produces a raw C function pointer to that bare method). When a constructor (`new`) is reachable, that type's declared field initializers are also reachable; when a call or polymorphic dispatch is reachable, any omitted callee default argument expression is also reachable. During this traversal, Pony visits only the active target platform's selected branch of each reached `ifdef` expression, only the selected branch of each reached `iftype` expression, and only the selected `iftype` method specialization (or the unguarded method when no guard matches) for each concrete instantiation. For which types become independently reachable from that reachable code, see [Whole-program checking rejects indeterminate layout, dispatch, runtime type, and identity checks](#whole-program-checking-rejects-indeterminate-layout-dispatch-runtime-type-and-identity-checks).
- **Subtyping inspection**: Checking a method instantiation during subtyping evaluates its substituted method type-parameter `&` type constraints and `iftype` specialization guards without immediately reporting a compile error. Instead, Pony propagates `indeterminate` symmetrically into the enclosing subtype check (see [An override may return a narrower type and accept wider ones](#an-override-may-return-a-narrower-type-and-accept-wider-ones), [Pony compares `iftype` method specialization guards for override matching and shadowing](#pony-compares-iftype-method-specialization-guards-for-override-matching-and-shadowing), and [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors)), reporting a compile error only if the enclosing top-level check finishes as `indeterminate`.

#### Default type arguments resolve left to right

Pony resolves default type arguments left to right. A default type argument may refer to earlier type parameters in the same list. Pony substitutes already-resolved type arguments before checking the default against its constraint. Pony applies default type arguments at references that omit type arguments. When checking recursive type aliases (see [A recursive type alias must pass through a type argument, have a base case, and have no expansive type-argument cycle](#a-recursive-type-alias-must-pass-through-a-type-argument-have-a-base-case-and-have-no-expansive-type-argument-cycle)), Pony does not treat a type alias's own default type arguments as part of its body. Pony also does not substitute those defaults for the alias's own type parameters. A default type argument that depends on itself to resolve (such as `type G[X = G] is X` or `class C[X = C]`) is a compile error.

In the example below, Pony resolves `S` in `Boxed[U8]` to `Array[U8]`:

```pony
class Boxed[T: Stringable val, S: Seq[T] ref = Array[T]]
  fun inspect(s: S) => None

actor Main
  new create(env: Env) =>
    let xs: Array[U8] = [1; 2]
    Boxed[U8].inspect(xs)
```

#### Contextual type inference is local and flows from expected types

Pony performs local contextual type inference from expected types without inferring types backward from later uses in a function:

- **Expected-type propagation**: Pony propagates expected types top-down from known target types — typed assignments and bindings, parameter types (into default arguments and call arguments), typed lambda capture values, explicit array element types, and function return types. Expected types pass through sequences, `return`, `break`, `recover`, matching tuple elements, and control-flow branches. Untyped `let` or `var` bindings and untyped lambda captures do not supply an expected type.
- **Untyped numeric literals**: Untyped numeric literals propagate through wrapping arithmetic and bitwise operators (not `%%`, unsafe `~` operators, or partial `?` operators), sequences, tuples, arrays, `recover`, and control-flow branches (unifying with non-literal sibling branches). Untyped numeric literals do not propagate through comparison operators (`==`, `!=`, `<`, `<=`, `>`, `>=`, `is`, `isnt`). For those operators, Pony requires at least one typed operand and types an untyped literal operand from the other operand's type (or, for an operator method on a typed left operand, from that method's parameter type). An untyped numeric literal requires a single unambiguous numeric target type (or numeric type parameter); ambiguity is a compile error (see **`indeterminate` uniqueness checks** below). For `&` type constraints and distributed unions of `&` type constraints, Pony applies **Uniqueness checks** in [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member).
- **Array literals, lambdas, and non-bare partial applications**:
  - **Array literals**: Pony infers an omitted element type from the expected type when a unique matching target type exists. When the array literal has a known element type (written explicitly or inferred from the expected type), no `recover` appears between the literal and that expected type, and the array satisfies the expected type except for its `ref` capability, Pony automatically wraps the literal in `recover iso`. For that automatic `recover iso` check, Pony combines negated ordinary subtyping with capability-ignoring runtime type checking under **Every sub-check must hold** and reports a compile error if the combined check finishes as `indeterminate` (see [`match` and `as` test runtime type descriptors, never capabilities](#match-and-as-test-runtime-type-descriptors-never-capabilities) and [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors)). Within each of those two sub-checks, for `&` type constraints and distributed unions of `&` type constraints, Pony applies **Universal safety, validity, and subtyping checks** in [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member).
  - **Lambdas and non-bare partial applications**:
    - **Direct expected callable types**: For a regular or bare lambda literal, Pony infers omitted parameter types, return type, and capabilities from the expected type when a unique matching target type exists. For a non-bare partial application, Pony likewise infers the resulting lambda's reference capability from the expected type when a unique matching target type exists.
    - **Viewpoint-wrapped expected callable types**: When one or more outer viewpoints wrap an expected callable type (`L->Fn`, after expanding transparent type aliases and distributing outer viewpoints over tuples, unions, and intersections) and that viewpoint adaptation is valid (see [Viewpoint adaptation maps a member's capability through the origin's capability](#viewpoint-adaptation-maps-a-members-capability-through-the-origins-capability)), Pony unwraps those outer viewpoints to infer omitted parameter types, return type, and method receiver capability from `Fn`. For a regular lambda literal with no written trailing capability, or for a non-bare partial application, Pony infers the resulting lambda's reference capability as the concrete capability `C` whose ephemeral form `C^` is the unique weakest (most general in capability subtyping) among all `C^` that satisfy the resulting adapted reference capability of `L->Fn` (including any whole-type `!` or `^` modifier applied through a type alias) across every valid instantiation of the outer viewpoints. For example, Pony infers `val` from `val->ref` and `box` from `box->ref`. When `this->` binds to a `fun box` method not declared directly on a `primitive`, Pony infers `iso` from `this->iso`, `trn` from `this->trn` and `this->ref`, `val` from `this->box` and `this->val`, and `tag` from `this->tag`. When `this->` binds to a `fun box` method declared directly on a `primitive`, Pony infers `val` from `this->iso`, `this->trn`, `this->ref`, `this->box`, and `this->val`, and `tag` from `this->tag`. At a generic definition, Pony tracks per-capability ephemerality across each type parameter's constraint chain and enclosing `iftype` bounds (see [An intersection type combines traits and interfaces with the same capability and ephemerality](#an-intersection-type-combines-traits-and-interfaces-with-the-same-capability-and-ephemerality)). While Pony leaves ephemeral type arguments against non-ephemeral constraints unspecified, Pony does not specify this inference of a callable's reference capability through outer viewpoints when the result depends on whether an ephemeral type argument satisfies a non-ephemeral constraint (such as `T->Fn` or `T!->Fn` when `T`'s non-ephemeral constraint permits `iso` or `trn`). Pony also re-checks that inference at each instantiation (see [Pony type checks generic types and methods once at definition](#pony-type-checks-generic-types-and-methods-once-at-definition)). For `&` type constraints and distributed unions of `&` type constraints on an outer viewpoint origin, Pony applies **Uniqueness checks** in [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member).
    - **Inferred `this->` binding**: Pony keeps any enclosing `this->` in inferred parameter and return types bound to its originating `fun box` method's receiver. By contrast, an expected single-method interface can declare or inherit a `this->` directly in its method signature rather than through its type arguments. If that `this->` does not simplify away over `{ref, val, box}` after Pony substitutes the interface's type arguments, Pony binds that inferred `this->` to the regular lambda literal's own receiver. That receiver must be `fun box`, so Pony rejects inferring that `this->` into a regular lambda literal whose method is not `fun box` (such as `{tag(x) => x}`; see **Inferred `this->` from a single-method interface's own signature** in [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver)).
- **`indeterminate` uniqueness checks**: When Pony compares candidate target types (including numeric candidate types and numeric type parameters for an untyped numeric literal) or tests elements or signatures against candidates to find a unique matching target type for an untyped numeric literal, array literal, regular or bare lambda literal, or non-bare partial application, Pony never silently discards a candidate whose subtype check finishes as `indeterminate`. Pony reports a compile error if the existence or choice of a unique matching target type depends on that `indeterminate` subtype check (see [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors)). For `&` type constraints and distributed unions of `&` type constraints, Pony applies **Uniqueness checks** in [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member).

In the example below, Pony infers `Array[U8]` for `[1; 2]` from the annotation on `xs` and wraps it in `recover iso` to satisfy `Array[U8] val`:

```pony
actor Main
  new create(env: Env) =>
    let xs: Array[U8] val = [1; 2]
```

#### Pony evaluates `iftype` expression conditions top to bottom at definition and instantiation

Pony evaluates `iftype` and `elseif` expression conditions using four-valued `iftype` evaluation (`true`, `false`, `undecided`, or `indeterminate`; see [Pony evaluates `iftype` clauses using four-valued evaluation and constructive refutation](#pony-evaluates-iftype-clauses-using-four-valued-evaluation-and-constructive-refutation)). Each `iftype` or `elseif` expression condition is a single `L <: R` clause (compound `and` and `or` chains apply only to method specialization guards):

- **At definition time**: Pony evaluates `iftype` and `elseif` conditions top to bottom and stops evaluating later `elseif` conditions in that `iftype` chain for branch selection once a condition evaluates to `true`. When a condition evaluates to `false`, Pony skips that branch for selection and continues to the next `elseif` or `else`. When a condition evaluates to `undecided`, Pony leaves that branch eligible for selection at definition time and defers selection to full instantiation. When every condition evaluates to `false`, Pony selects `else`. When a condition evaluates to `indeterminate`, Pony reports a compile error. Pony still validates the types and `&` type-constraint satisfiability of every `iftype` and `elseif` condition in the chain (including skipped later `elseif` conditions). Even when Pony skips a branch for selection, every branch of an `iftype` expression stays statically reachable for variable state, implicit `else None`, and single-pass type checking, including any nested `iftype` expression inside a branch body (see [Variable state follows statically reachable control-flow paths](#variable-state-follows-statically-reachable-control-flow-paths), [Pony inserts an implicit `else None` only when the missing `else` path is statically reachable](#pony-inserts-an-implicit-else-none-only-when-the-missing-else-path-is-statically-reachable), and [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member)).
- **At full instantiation**: Pony evaluates remaining `undecided` `iftype` and `elseif` expression conditions top to bottom and stops at the first `true` condition (including any condition that evaluates to `true` at definition time once all earlier `undecided` conditions evaluate to `false`), skipping all later `elseif` conditions. If every condition evaluates to `false`, Pony selects `else`. When a condition evaluates to `indeterminate`, Pony reports a compile error. Pony runs these full-instantiation checks only for methods, declared field initializers, and omitted callee default argument expressions reachable under **Whole-program full instantiation** in [Pony type checks generic types and methods once at definition](#pony-type-checks-generic-types-and-methods-once-at-definition). Inside any such reachable method, declared field initializer, or omitted callee default argument expression, Pony skips nested `undecided` `iftype` expressions inside unselected outer `iftype` branches and evaluates nested `undecided` `iftype` conditions only inside the selected branch.

#### Pony derives a valid Pony type for values leaving an `iftype` branch

Inside a `then` or `elseif` branch of `iftype A <: B then ... end`, a value of type `A` satisfies both `A` and `B`, while `A` stays unnarrowed outside that branch (see [Pony does not have flow typing](#pony-does-not-have-flow-typing) and [Pony evaluates `iftype` expression conditions top to bottom at definition and instantiation](#pony-evaluates-iftype-expression-conditions-top-to-bottom-at-definition-and-instantiation)). When a value leaves a `then` or `elseif` branch, Pony determines its outside type in two steps. First, Pony rewrites direct occurrences of `A` — at top level, in tuple elements, in union members, or on viewpoint right-hand sides — to a valid narrowed Pony type. Second, Pony restores unnarrowed `A` inside type arguments and viewpoint origins while validating (and widening or rejecting when invalid outside the branch) any named type or viewpoint, whether standalone or inside a tuple, union, or intersection (such as a generic trait, generic interface, or viewpoint-adapted trait or interface). Pony applies five rules to leaving values:

- **Deriving a valid Pony type**: Pony starts from `A`'s narrowed constraint (combining `A`'s enclosing constraints and `B`). Pony resolves `&` type constraints first (for example, intersecting capability sets and constraints, combining `trait` and `interface` members as an intersection type, or taking a concrete member that satisfies every other member; see [An intersection type combines traits and interfaces with the same capability and ephemerality](#an-intersection-type-combines-traits-and-interfaces-with-the-same-capability-and-ephemerality) and [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member)). For `&` type constraints and distributed unions of `&` type constraints, Pony applies **Leaving an `iftype` branch** in [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member). If deriving the outside type finishes as `indeterminate`, Pony reports a compile error unless Pony accepts the expression under **Per-branch expected-type checking** below. Pony then replaces any remaining capability set with its weakest concrete capability (`box` for `#read`, and `tag` for `#send`, `#share`, `#alias`, and `#any`). Because a type parameter cannot appear in an intersection type, Pony never forms `(A & B)` outside the `iftype`.
- **Capability and ephemerality**: For a single-capability narrowed constraint, Pony resolves any `!` modifier on the leaving expression and preserves `^` only where ephemerality has an effect (`iso^` and `trn^`). If Pony gives the leaving expression an explicit capability (such as `tag` on an outer non-sendable binding inside `recover`, or `consume <cap>`), that explicit capability replaces the narrowed constraint's capability, except that when the narrowed type is a bare type, it keeps `val` for a compatible explicit capability (`val`, `box`, or `tag`), and Pony rejects an incompatible explicit capability. If the leaving expression still has a capability set, Pony replaces that capability set with its weakest concrete capability as in **Deriving a valid Pony type** above. When `A`'s narrowed constraint is a tuple or a mixed-capability union, if the leaving expression keeps `A`'s constraint capability (with optional `!` or `^`), Pony preserves each element's or member's own capability and applies `!` or `^` elementwise or memberwise. If Pony gives the leaving expression an explicit capability, Pony applies that explicit capability (after replacing any capability set with its weakest concrete capability) and any modifier elementwise or memberwise, except that bare-type elements in a tuple keep `val` for a compatible explicit capability (`val`, `box`, or `tag`), and Pony rejects an incompatible explicit capability.
- **Fallback to unnarrowed `A`**: If Pony cannot form a valid narrowed Pony type outside the `iftype`, Pony falls back to unnarrowed `A` (with the leaving expression's capability and ephemerality) for a direct leaving value of type `A`. This fallback occurs when `B` contains a constrained generic type whose type argument includes `A` (such as `Equatable[A] val`) and that type argument definitely fails the generic's constraint outside the branch. It also occurs when an `&` type constraint combines members that cannot form an intersection type (such as two distinct type parameters). If validating that type argument finishes as `indeterminate`, Pony does not fall back to unnarrowed `A`, and deriving the outside type finishes as `indeterminate` (which is a compile error unless Pony accepts the expression under **Per-branch expected-type checking** below).
- **Invalid leaving named types and viewpoints**: When a leaving value has a non-`struct` named type (`class`, `actor`, `primitive`, `trait`, or `interface`) whose type argument becomes definitely invalid once `A` returns to its unnarrowed constraint outside the branch, Pony widens that type to the valid intersection of its provided traits and interfaces while keeping its capability and ephemerality, when at least one valid provided type exists. Examples of such definitely invalid type arguments include a failed direct or nested constraint (like `Holder[A]` or `Array[Holder[A]]`), an invalid intersection, or an invalid viewpoint. Because a `struct` is not a subtype of any trait or interface, Pony does not widen a `struct` to its provided traits. If no valid provided type exists, if the leaving type is a `struct` with a definitely invalid type argument outside the branch, or if a leaving viewpoint has an invalid adapted capability outside the branch (such as `A->String ref` when `A` can be `tag` outside the branch), Pony rejects the leaving value unless Pony accepts the branch under per-branch expected-type checking. If validating a leaving named type's or viewpoint's type arguments, or checking a candidate provided type during widening, finishes as `indeterminate`, Pony does not treat that check as a definite failure (neither silently widening past the type nor skipping that provided type). Deriving the outside type then finishes as `indeterminate`, which is a compile error unless Pony accepts the expression under **Per-branch expected-type checking** below.
- **Per-branch expected-type checking**: When an `iftype` expression has an expected type (a known target type propagated from its context; see [Contextual type inference is local and flows from expected types](#contextual-type-inference-is-local-and-flows-from-expected-types)), Pony evaluates two checks and combines them under **At least one sub-check must hold** in [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors). First, Pony checks the branches' combined type against that expected type. That combined-type check yields `definitely not a subtype` when the branches cannot form a valid combined type (such as rejected leaving types or incompatible `struct` or bare-type branches), and yields `indeterminate` when deriving an outside type or combining branches finishes as `indeterminate`. Second, Pony runs per-branch expected-type checking, checking each non-jumping branch directly against that expected type. Inside each `then` or `elseif` branch, Pony checks that branch against the expected type with that branch's narrowing applied. Inside `else`, Pony checks that branch against the unnarrowed expected type. For per-branch expected-type checking, Pony combines the per-branch checks across all non-jumping branches under **Every sub-check must hold**. Pony reports a compile error if the combined outcome finishes as `indeterminate`.

#### Call-site type arguments are inferred locally from call arguments

When a method or constructor call omits its entire type argument list, Pony infers the omitted type arguments from call arguments only (not from the call's expected return type):

- Pony uses a parameter for inference when its written type — or an element of a top-level or nested tuple parameter, without expanding top-level type aliases (see [A type alias is a transparent name for its body](#a-type-alias-is-a-transparent-name-for-its-body)) — is an omitted type parameter or a generic named type (`class`, `actor`, `primitive`, `struct`, `trait`, or `interface`) whose type arguments include an omitted type parameter.
- During matching, Pony extracts type arguments through the type parameter itself, generic named type arguments, tuple elements, and nested type aliases (which Pony expands), never through a union, intersection, or viewpoint. Pony matches a call argument against a generic named type parameter when the argument's type (or an expanded type alias, intersection member, or type parameter constraint of its type) is that named type or explicitly provides that trait or interface. Structural interface conformance alone does not produce a match. For `&` type constraints and distributed unions of `&` type constraints on a call argument's type parameter, Pony applies **Uniqueness checks** in [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member).
- Pony defers untyped array literals (those without an explicit element type), lambdas with untyped parameters, and untyped numeric literals until after inference. Pony types object literals, typed array literals, and lambdas whose parameters all have types before inference, and matches them under the rules above.
- **Combining multiple matches for one type parameter**:
  - **Direct positions**: When multiple direct parameter positions match the same type parameter, Pony selects the unique greatest matched type (up to static equivalence without differing compile-time declarations or declared method signatures) across all direct positions regardless of argument order. A direct matched type qualifies as a greatest matched type when every other direct matched type is either a strict subtype of it (a subtype in one direction only) or [statically equivalent](#statically-equivalent-types-share-one-memory-representation-and-unify-in-runtime-type-identity-and-descriptors) to it without differing compile-time declarations or declared method signatures (whether directly or recursively inside compound types or generic type arguments). Within each pairwise comparison, Pony combines the strict-subtype check and the static-equivalence check (without differing compile-time declarations or declared method signatures) under **At least one sub-check must hold**. Pony combines each direct matched type's comparisons against the other direct matched types under **Every sub-check must hold**, and combines qualification across direct matched types under **At least one sub-check must hold** (see [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors)). When no unique greatest matched type qualifies, inference fails with a compile error (Pony does not synthesize a union or common supertype). Inference therefore fails when no single matched type covers the others, or when checking whether a direct matched type qualifies finishes as `indeterminate` and no other direct matched type qualifies. Inference also fails when the greatest matched types are mutual subtypes that are not statically equivalent (such as `String box` and `(String val | String box)`), or when the greatest matched types are distinct statically equivalent types whose compile-time declarations or declared method signatures differ (such as structurally identical interfaces with different parameter names).
  - **Nested positions**: For a nested position (inside a generic type argument or tuple), Pony requires an exact type that overrides direct matches. When multiple nested positions match the same type parameter, Pony requires those matched types to be statically equivalent without differing compile-time declarations or declared method signatures (directly or recursively). Pony reports a compile error if checking static equivalence between any pair of those matched types finishes as `indeterminate`.
- When Pony infers a type parameter solely from direct parameter positions (not a nested position) and the inferred type's capability does not satisfy the type parameter's capability constraint, Pony widens the inferred capability to the unique most specific capability in the constraint that the inferred capability subtypes. This widening applies to concrete capability constraints, capability-set constraints, and narrowed `&` type constraints (see [Type parameter constraints and `iftype` conditions require exact capability matching](#type-parameter-constraints-and-iftype-conditions-require-exact-capability-matching) and [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member)). If no unique most specific capability exists, inference fails with a compile error. For `&` type constraints and distributed unions of `&` type constraints, Pony applies **Uniqueness checks** in [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member). Pony does not widen capabilities from nested positions.
- Pony resolves omitted type arguments in declaration order and keeps a default type argument when every call argument satisfies it without conflicting matches. Pony combines the call-argument checks against a default type argument symmetrically under **Every sub-check must hold** (see [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors)). If any call argument definitely fails to satisfy the default type argument (even if checking another argument finishes as `indeterminate`), Pony discards the default. Pony reports a compile error only when the combined check finishes as `indeterminate`.

In the example below, Pony infers `A` as `Array[U8] ref` in `P.id(xs)` from the call argument `xs`:

```pony
primitive P
  fun id[A](x: A): A => x

actor Main
  new create(env: Env) =>
    let xs: Array[U8] = [1; 2]
    let ys = P.id(xs)
```

### Identity

#### `is`, `isnt`, and `digestof` depend on the runtime value, never on static type

`a is b` returns `true` if `a` and `b` are the same value and `false` otherwise. `a isnt b` returns `not (a is b)`. `digestof x` takes any expression (see [Expression positions accept any expression of the required type](#expression-positions-accept-any-expression-of-the-required-type)) and returns an unspecified `USize` digest. For any given object, `digestof` returns the same `USize` throughout that object's lifetime within one program run. When `a is b` is `true`, `digestof a == digestof b` must also be `true`. When `a isnt b` is `true`, `digestof a` and `digestof b` may still be equal. `HashIs`, `MapIs`, and `SetIs` in `collections` rely on this consistency because they hash keys with `digestof` and compare keys with `is`.

`is`, `isnt`, and `digestof` work on `tag` references. They do not read object fields or consume `iso` values. Typing a value as a different static type never changes the result of `is`, `isnt`, or `digestof`. This rule covers reference capability supertypes, type aliases, traits, interfaces, unions, intersections, type parameters, and tuples whose elements have any of those static types.

Identity depends on the kind of runtime value:

- **Classes (standalone and embedded), actors, and `struct` types other than `Pointer` and `NullablePointer`**: Except for distinct zero-sized embedded `struct` fields noted below, `a is b` returns `true` if and only if `a` and `b` refer to the same constructed instance. Compiler optimizations (such as stack allocation) must not change `is` or `isnt` results. When `a is b` is `true`, `digestof a == digestof b` must remain `true` after those optimizations. Pony does not specify whether equal `String` literals, or constant `val` `Array` literals with equal contents, share an instance across separate occurrences or evaluations. A zero-sized embedded `struct` field, embedded directly or nested inside another embedded field, has its C layout address (the enclosing object's address plus the field's offset). For zero-sized embedded `struct` fields `a` and `b` of the same concrete type, `a is b` returns `true` if and only if they have the same address (for example, when they are at the same offset in the same enclosing object).
- **`Bool` and integer primitives**: `a is b` returns `true` if and only if `a` and `b` have the same concrete type and the same value. For example, when two bindings have a shared supertype such as `Any val` or `(U32 | U64)` and hold `U32(0)` and `U64(0)`, `is` returns `false` and `isnt` returns `true` (see the example below).
- **Floating-point primitives (`F32`, `F64`)**: `a is b` returns `true` if and only if `a` and `b` have the same concrete type and the same IEEE-754 bit pattern. For values of the same concrete type, `a is b` returns `false` for `+0.0` and `-0.0`. `a is a` returns `true` even when `a` is `NaN`. For two `NaN` values of the same concrete type, `a is b` returns `true` if and only if their bit patterns match. For every `F32` or `F64` value (including `+0.0`, `-0.0`, and `NaN`), `is`, `isnt`, and `digestof` return the same result under every static type. When `a is b` is `true`, `digestof a == digestof b` is also `true`.
- **Other primitives**: Each of these concrete primitive types has one instance, so `a is b` returns `true` if and only if `a` and `b` have the same concrete type. Outer reference capability and ephemerality do not change concrete type identity. Type arguments that are not statically equivalent (including differences in type-argument capabilities or ephemerality; see [Statically equivalent types share one memory representation and unify in runtime type identity and descriptors](#statically-equivalent-types-share-one-memory-representation-and-unify-in-runtime-type-identity-and-descriptors)) produce distinct concrete types. These primitives include the anonymous `primitive` types that object literals, regular lambda literals, and non-bare partial applications define (see [An object literal defines an actor, a primitive, or a class](#an-object-literal-defines-an-actor-a-primitive-or-a-class)). For an anonymous `primitive` that retains an unsimplified enclosing `fun box` `this->` at definition time, distinct dispatched `this` capabilities on any originating `fun box` method also produce distinct concrete types (see **Anonymous type identity** in [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver)).
- **Tuples**: `a is b` returns `true` if and only if `a` and `b` have the same arity and `is` returns `true` for every pair of corresponding elements.
- **Bare types (bare lambdas and bare lambda types)**: `a is b` returns `true` if and only if `a` and `b` refer to the same function address.
- **Pointers (`Pointer`, `NullablePointer`)**: `a is b` returns `true` if and only if `a` and `b` have the same concrete pointer type and hold the same raw address. Outer reference capability and ephemerality do not change concrete pointer type identity. Type arguments that are not statically equivalent (including differences in type-argument capabilities or ephemerality) produce distinct concrete types (for example, `Pointer[String val] ref` and `Pointer[String val] tag` have the same concrete pointer type, while `Pointer[String val]` and `Pointer[String ref]` do not).

`a is b` returns `false` when `a` and `b` have distinct concrete primitive types, or belong to different kinds of runtime values (classes, actors, `struct` types other than `Pointer` and `NullablePointer`, primitives, tuples, bare types, and pointers). In particular, for a bare type and a `Pointer[None]`, `is` returns `false` and `isnt` returns `true`. The compiler may reject `is` or `isnt` comparisons whose result is statically fixed (see [The compiler may reject constructs that have no effect or cannot succeed](#the-compiler-may-reject-constructs-that-have-no-effect-or-cannot-succeed)).

The example below prints "true", "false", "true", "false", "true". `a is a` returns `true`. `a is b` returns `false` because `a` and `b` are distinct `Cell(1)` instances. `None` has one instance. `u32 is u64` returns `false` even though both `u32` and `u64` have static type `Any val`. `digestof u32` and `digestof n` return the same value:

```pony
class Cell
  let v: U64
  new create(v': U64) => v = v'

actor Main
  new create(env: Env) =>
    let a = Cell(1)
    let b = Cell(1)
    env.out.print((a is a).string()) // true
    env.out.print((a is b).string()) // false
    env.out.print((None is None).string()) // true
    let n: U32 = 0
    let u32: Any val = n
    let u64: Any val = U64(0)
    env.out.print((u32 is u64).string()) // false
    env.out.print(((digestof u32) == (digestof n)).string()) // true
```

### Program lifecycle

#### Program startup and shutdown follow a defined order

A Pony program runs in a defined startup order and shutdown order:

**Startup order:**

1. The runtime applies runtime options (program-level defaults first, then command-line options override them).
2. The runtime creates `Main` and initialises `Env`.
3. The runtime runs `_init` sequentially in an unspecified order for every non-generic primitive in the program's packages that declares or inherits `_init` (including primitives nothing else references), dispatching `this->` with `val` capability (see **Runtime-invoked lifecycle methods** in [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver)). An anonymous `primitive` retaining any enclosing type parameter or any unsimplified enclosing `fun box` `this->` is generic (see **Anonymous type identity** in [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver)).
4. The runtime runs `Main.create(env)`, and actors execute concurrently until quiescence (when no actor is running, no actor has pending messages, and no asynchronous event source keeps the program alive).

**Shutdown order:**

1. After quiescence, any actor and class instance `_final` methods that the runtime runs during shutdown complete (the runtime dispatches `this->` with `box` capability for them; see **Runtime-invoked lifecycle methods** in [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver)). Pony does not guarantee that every actor's or class instance's `_final` runs before exit.
2. After actor execution and any shutdown finalisation finish, the runtime runs `_final` sequentially in an unspecified order for every non-generic primitive in the program's packages that declares or inherits `_final` (including primitives nothing else references), dispatching `this->` with `val` capability.

#### `_final` cannot create actors or send messages

`_final` runs during garbage collection or shutdown (for class instances and actors) or during shutdown (for primitives). Because actors may already be terminating or part of a collected cycle, `_final` cannot create actors or send messages, directly or through any called method. Inside `_final` and any method it calls, Pony rejects calls whose receiver type (after substituting the type arguments of a generic receiver) does not identify a single concrete type. Rejected receiver types include traits, interfaces, bare lambda types, unions, intersections, and type parameters whose constraint does not identify a concrete type. For `&` type constraints and distributed unions of `&` type constraints on a receiver type parameter, Pony applies **Uniqueness checks** in [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member).

#### In a `class` or `trait` `_final`, `this` is `tag` except for direct reads of `primitive` and `Pointer` fields

Every `_final` method has the `fun _final()` signature (`fun box _final(): None`, with no type parameters, no parameters, and no `?`). A `struct`, a generic `primitive` (including an anonymous `primitive` retaining any enclosing type parameter or any unsimplified enclosing `fun box` `this->`; see [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver)), or an `interface` (see [Interfaces and traits](#interfaces-and-traits)) cannot declare or inherit `_final`. `class`, `trait`, `actor`, and non-generic `primitive` types share this `fun box` signature for `_final`. Because `_final` has a `fun box` signature (rather than `fun tag`, where `tag->R` is invalid), a `class`'s `_final` has a readable `fun box` receiver viewpoint for allowed direct field reads. On a `class` or `trait`, the rules below apply to every `_final` declaration, including `iftype` specializations on a generic `class` or `trait`.

When the runtime runs a class instance's `_final`, the runtime may already have freed another heap object reachable through that instance's fields, or another actor may still use that object. Therefore, in `_final` declared directly on a `class`, `this` has `tag` capability in expressions except for direct reads of `primitive` and `Pointer[A]` fields on `this` (described below). This rule also applies to an anonymous `class` (from an object literal, or from a regular lambda literal with explicit method name `_final` such as `{_final()(fd) => ...}`; see [An object literal defines an actor, a primitive, or a class](#an-object-literal-defines-an-actor-a-primitive-or-a-class)). Because a `class` can inherit a `trait`'s default `_final` and a `trait` declares no fields, `this` has `tag` capability in expressions throughout a `trait`'s default `_final` (see [Inherited code means what it means where it's written](#inherited-code-means-what-it-means-where-its-written)).

By contrast, an `actor`'s `_final` runs before the runtime frees that actor's heap or the heaps of other actors collected in the same cycle, and before the runtime releases that actor's references to live actors' heaps. Therefore, in `_final` declared directly on an `actor` `A` (including an anonymous `actor` from an object literal), `this` keeps its normal `fun box` type (`this->A ref`, readable as `box`; see [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver)) rather than `tag`. A `primitive` has no fields (and therefore no mutable state or field references to other heap objects), so `this` has `val` capability in expressions in every method declared directly on a `primitive`. Therefore, in `_final` declared directly on a non-generic `primitive` (including a non-generic anonymous `primitive` from an object literal or from a regular lambda literal with explicit method name `_final`), `this` has `val` capability. The runtime dispatches `_final`'s `this->` with `box` for classes and actors, and with `val` for primitives.

- **Allowed direct field reads on `this`**: Inside a `class`'s `_final`, code can read a field directly on `this` (through `f` or `this.f`) or through a chain of inline `embed` fields starting at `this` (such as `e.f`, `this.e.f`, or `this.e1.e2.f`; see [Pony stores an `embed` field inline and constructs it in place](#pony-stores-an-embed-field-inline-and-constructs-it-in-place)). Pony allows `this` or an intermediate `embed` field to appear alone in one or more pairs of parentheses (such as `(this).f`, `((this)).f`, `(e).f`, or `(this.e).f`) in these reads. Pony checks those reads under `fun _final()`'s `fun box` receiver viewpoint (`this->` over `{ref, val, box}`; see [Viewpoint adaptation maps a member's capability through the origin's capability](#viewpoint-adaptation-maps-a-members-capability-through-the-origins-capability) and [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver)). Each intermediate `embed` field (`class` or `struct`) must remain readable under that `fun box` receiver viewpoint. Pony rejects reading through an `embed` field whose adapted capability can be `tag` (such as `embed _e: Inner iso` directly on `this`, because `box->iso` is `tag`). Pony requires normal viewpoint adaptation of the final field under `fun _final()`'s `fun box` receiver viewpoint to succeed (so Pony rejects a field such as `T->I32 box` or `T->Pointer[U8] ref` when `T` can be `tag`). To check the final field's underlying type, Pony substitutes the type arguments of any enclosing generic `embed` fields. Pony then repeatedly expands type aliases (see [A type alias is a transparent name for its body](#a-type-alias-is-a-transparent-name-for-its-body)) and replaces any viewpoint arrow (`L->R`) with its right-hand side `R` until neither applies. That underlying type must be a `primitive` type or `Pointer[A]`:
  - **`primitive` fields**: Reading a `primitive` field (such as `I32`, `Bool`, `None`, or a user-defined `primitive`) produces the field's normal viewpoint-adapted type under `fun _final()`'s `fun box` receiver viewpoint. For example, for a `primitive` `P`, reading a default-capability `P` field produces `P val`, and reading a `P tag` field produces `P tag`. Reading a `P box` field produces `this->P box` directly on `this`, or `P val` through an `embed` `val` field. For a type parameter `T` constrained to `#read`, reading a `T->P box` field directly on `this` produces `this->T->P box`.
  - **`Pointer[A]` fields**: Because a `Pointer[A]` can point into Pony heap memory as well as foreign memory, reading an allowed `Pointer[A]` field (for any type argument `A`) produces `Pointer[A] tag`, regardless of the field's capability or viewpoint. Code can call `Pointer`'s `tag` methods (such as `is_null()`, `usize()`, and `offset()`) and pass the pointer to FFI calls whose parameter type is `Pointer[A] tag` or `Pointer[None]` with any capability (Pony allows passing any `Pointer[A]` to a `Pointer[None]` FFI parameter regardless of either pointer's capability). Pony rejects Pony operations and other FFI calls that require a non-`tag` capability on the pointer.
  - **Visibility, `digestof`, `addressof`, and `recover`**: Normal field visibility rules still apply (see [Privacy has three tiers: public, package-private, and type-private](#privacy-has-three-tiers-public-package-private-and-type-private)). Code can apply `digestof` to an allowed field read. On an allowed `var` field (directly on `this` or at the end of an `embed` chain starting at `this`), code can apply `addressof` under normal FFI rules (see [Bare functions, bare lambdas, and `addressof` follow C ABI and capability rules](#bare-functions-bare-lambdas-and-addressof-follow-c-abi-and-capability-rules)). That `addressof` produces `Pointer[T]` for that field read's type `T` (so `Pointer[Pointer[A] tag]` for a `var Pointer[A]` field). Inside `recover`, Pony still applies normal `recover` rules (see [A `recover` expression establishes a lexical isolation boundary](#a-recover-expression-establishes-a-lexical-isolation-boundary)), including sendability checks on each field read. Inside `recover`, Pony requires each intermediate `embed` field in an `embed` chain starting at `this` to have a sendable adapted type. For the final field read inside `recover`, Pony downgrades an allowed `Pointer[A]` field read to sendable `Pointer[A] tag` before the `recover` sendability check, so that read passes. For an allowed `primitive` field read inside `recover`, Pony accepts the read when its adapted type is sendable.
- **Rejected field accesses**: Inside a `class`'s `_final`, Pony rejects all field accesses on `this` (directly or through an `embed` chain starting at `this`) outside the allowed direct field reads above:
  - **Disallowed field types**: Pony rejects reading any field on `this` (directly or through an `embed` chain starting at `this`) other than an allowed `primitive` or `Pointer[A]` field. Rejected field types include classes, actors, structs other than `Pointer[A]` (including `NullablePointer[A]`), traits, interfaces, tuples, and bare types. Because Pony may heap-box `primitive` values in unions and intersections, Pony rejects unions (even unions of `primitive` types such as `(I32 | None)`) and intersections (even intersections that a `primitive` can satisfy, such as `(Stringable val & Any val)`). Pony also rejects type parameters (even type parameters constrained or `iftype`-narrowed to a `primitive` or `Pointer[A]`). Pony rejects applying `digestof` to any disallowed field and applying `addressof` to any disallowed `var` field on `this` or reached through an `embed` chain starting at `this`.
  - **Standalone `embed` fields**: Pony rejects reading any `embed` field on `this` (directly or nested in an `embed` chain starting at `this`) as a standalone value. Rejected uses of such an `embed` field include assigning it to a local, passing it as an argument, calling a method on it, comparing it with `is` or `isnt`, and applying `digestof` to it. Inside a `class`'s `_final`, such an `embed` field is valid only as an intermediate step in a direct field-read chain ending in an allowed `primitive` or `Pointer[A]` field.
  - **Field writes and `consume`**: Pony rejects field writes and `consume` on all fields of `this` and on all fields reached through an `embed` chain starting at `this` (including allowed `var` `primitive` and `Pointer[A]` fields).
- **Every other use of `this`**: Outside allowed direct field reads, `this` has `tag` capability in expressions. Code can use `this` in any operation that accepts `tag` or requires no receiver capability. Inside a `class`'s `_final`, examples include calling `fun tag` methods, bare functions, or constructors on `this` (subject to [`_final` cannot create actors or send messages](#_final-cannot-create-actors-or-send-messages)), applying `addressof` to `this.m` for a non-partial `fun tag` `m`, comparing `this` with `is` or `isnt`, applying `digestof` to `this`, and passing `this` as a `tag` value. Inside a `trait`'s default `_final`, Pony still rejects calls on `this` because a `trait` is not a single concrete type (see [`_final` cannot create actors or send messages](#_final-cannot-create-actors-or-send-messages)). Pony rejects any operation on `this` that requires a non-`tag` capability. Inside a `class` or `trait` `_final`, written type-level `this->` viewpoints bound to `fun _final()` still follow `fun _final()`'s `fun box` receiver viewpoint (`{ref, val, box}`), while any propagated enclosing `this->` keeps its originating `fun box` method's binding and capability range (see [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver)).
- **Object literal and regular lambda literal captures**: Inside a `class` or `trait` `_final`, Pony evaluates captures of an object literal or regular lambda literal at the literal site (see [An object literal is a class that can capture variables](#an-object-literal-is-a-class-that-can-capture-variables)). When code uses the enclosing `this` outside an allowed direct field read in a non-actor literal's field initialiser or explicit capture value (such as `{()(self = this) => ...}`), that `this` has `tag` capability. Inside a `class`'s `_final`, when an object literal or regular lambda literal captures an allowed field directly on `this`, Pony reads that field under the allowed direct field-read rules above. Pony does not yet specify any anonymous-type field whose resulting field type carries an enclosing `this->`, including a `P box` or `T->P box` field (for a `primitive` `P` and type parameter `T`) captured implicitly or through an untyped explicit capture (see [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver)). Capturing an `embed` field on `this` as a standalone value, or capturing any other disallowed field on `this`, is a compile error. In particular, for an `embed` field `e` and an allowed field `f`, when code writes `e.f` inside a literal's method body, the literal implicitly captures `e` as a standalone value, so Pony rejects that capture. By contrast, when code writes `this.f`, `e.f`, or `this.e.f` in a non-actor literal's field initialiser or explicit capture value (`{()(x = e.f) => x}`), Pony evaluates that read at the literal site. Pony accepts that expression when the resulting field type carries no `this->`, either because the read produces a type that carries no `this->` (such as `P val`, `P tag`, or `Pointer[A] tag`) or because the declared field or capture has an explicit type that carries no `this->`.
- **Anonymous classes declaring `_final`**: When an object literal declaring `_final`, or a regular lambda literal with explicit method name `_final`, defines an anonymous `class`, the literal's declared fields, implicit captures, and non-`_` explicit captures are fields of that anonymous `class`. Inside that anonymous `class`'s `_final`, those fields follow the `class` `_final` field-access rules above.

In `Handle` below, `_final` reads `_ctx` as `Pointer[U8] tag`, reads `_inner.fd` through `embed _inner`, and calls `tag_helper()`. Reading `_name`, reading `_inner` as a standalone value, typing `_ctx` as `Pointer[U8] box`, and calling `box_helper()` are compile errors:

```pony
use @close[I32](fd: I32)
use @free_ctx[None](ctx: Pointer[U8] tag)

class Inner
  let fd: I32
  new create(fd': I32) => fd = fd'

class Handle
  let _ctx: Pointer[U8] ref
  let _name: String
  embed _inner: Inner

  new create(ctx: Pointer[U8] ref, name: String, fd: I32) =>
    _ctx = ctx
    _name = name
    _inner = Inner(fd)

  fun _final() =>
    if not _ctx.is_null() then @free_ctx(_ctx) end
    if _inner.fd != -1 then @close(_inner.fd) end
    tag_helper()
    // Compile errors:
    // let n = _name
    // let i = _inner
    // let p_box: Pointer[U8] box = _ctx
    // box_helper()

  fun tag tag_helper() => None
  fun box box_helper() => None
```

#### Class and actor finalisation order is unspecified except for `embed` fields

Pony does not guarantee an order between different class instances' or actors' `_final` methods. The one exception is `embed` fields: each `embed` field's `_final` runs in field declaration order before the enclosing `class` or `actor`'s `_final` (even when the enclosing type has no `_final` of its own). Once the runtime collects a class instance or actor, no live actor can access it and the runtime delivers no further messages to that actor. An enclosing `class`'s `_final` can still read allowed `primitive` and `Pointer` fields through that `class`'s `embed` fields (see [In a `class` or `trait` `_final`, `this` is `tag` except for direct reads of `primitive` and `Pointer` fields](#in-a-class-or-trait-_final-this-is-tag-except-for-direct-reads-of-primitive-and-pointer-fields)). Otherwise, only an `actor`'s `_final` running during the same collection or shutdown may still access a collected class instance or actor, including after that instance's or actor's `_final` has run.

### Whole-program checking

#### Whole-program checking rejects indeterminate layout, dispatch, runtime type, and identity checks

Whole-program checking runs after platform-independent type checking in every build (unlike release-only whole-program `\noalloc\` checks in [`\noalloc\`](#noalloc)) as a platform-specific build check for the active target platform (see [Type checking is platform-independent](#type-checking-is-platform-independent)), over the code reachable under **Whole-program full instantiation** in [Pony type checks generic types and methods once at definition](#pony-type-checks-generic-types-and-methods-once-at-definition). From that reachable code, Pony determines which types are **independently reachable** under two rules:

- **What becomes independently reachable**: A type is independently reachable when the runtime constructs it or invokes a lifecycle method on it under **Whole-program full instantiation** (`Main`, `Env`, and every non-generic `primitive` declaring or inheriting `_init` or `_final`). A type is also independently reachable when reachable code constructs an instance of that type, holds or passes a value of that type directly (as a local, parameter, accessed field or field of a constructed type, return value, or expression type), dispatches a method on a receiver of that type, or uses that type as the operand, pattern, or target of `match` or `as`. When a tuple type is independently reachable, Pony recursively makes each element type of that tuple independently reachable (so when `(I1, String)` is independently reachable, `I1` is also independently reachable). Likewise, whenever an independently reachable union contains a tuple member (directly or nested inside unions or tuples), Pony recursively makes that tuple member and each element type of that tuple member independently reachable.
  - **Used versus discarded positions**: When a reached `ifdef` or `iftype` expression produces a used value and does not jump away, its expression type (the combined branch type, or the expected type under **Per-branch expected-type checking** in [Pony derives a valid Pony type for values leaving an `iftype` branch](#pony-derives-a-valid-pony-type-for-values-leaving-an-iftype-branch)) is independently reachable even though Pony traverses only the selected branch. An expression produces a used value everywhere except in a discarded position. Assignments such as `let _ = expr` and `_ = expr` still use the right-hand side's value, and `.>` discards only the chained method's return value (not the `.>` expression or its receiver). Discarded positions are:
    - A non-final expression in a sequence, other than an element of an array literal. Non-final expressions include the final written expression of a `fun` returning `None`, where Pony appends an implicit `None` (see [Return-position auto-consume acts as an implicit `consume` in evaluation order](#return-position-auto-consume-acts-as-an-implicit-consume-in-evaluation-order)).
    - The body of a `be`.
    - The body of any `new` other than a constructor of `Bool`, an integer primitive, or a floating-point primitive (whose body produces the constructed value).
    - A `try ... then` cleanup clause.
    - When inside an enclosing discarded position: the final expression of a sequence (including a parenthesized expression), the body of `recover` or `with`, a branch or body of a control-flow expression, or the value of a `break` targeting a loop in a discarded position.
- **Boundaries that do not propagate reachability**: When a union (such as `(I1 | I2)` or a mixed-capability union such as `(I1 ref | I2 val)`) or intersection (such as `(I1 & I2)`) is independently reachable, Pony tests independently reachable concrete named types against that union or intersection itself. Pony does not make a non-tuple member such as `I1` independently reachable unless reachable code uses `I1` directly under **What becomes independently reachable** above. Likewise, when a generic named-type instantiation (such as `Array[I1 ref]` or `ReadSeq[I1 ref]`) is independently reachable, Pony does not make its type arguments independently reachable unless reachable code uses those type arguments directly under **What becomes independently reachable** above (for example, as a field of a constructed type or an accessed field). When a bare lambda type (such as `@{(I1): None}`) is independently reachable, Pony does not make its parameter or return types independently reachable unless reachable code uses those types directly under **What becomes independently reachable** above. The same holds for an independently reachable bare lambda whose bare method is not reachable (for example, as the expression type of an `ifdef` or `iftype` whose selected branch does not evaluate that bare lambda). By contrast, evaluating a bare lambda in reachable code makes its bare method reachable under **Whole-program full instantiation**, which makes its parameter and return types independently reachable under **What becomes independently reachable** above.

Pony runs four whole-program checks across independently reachable types and reports a compile error whenever any check finishes as `indeterminate` (see [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors)):

1. **Union-to-concrete classification**: Pony checks whether a union is statically equivalent to a concrete named type or tuple type (see [`match` and `as` test runtime type descriptors, never capabilities](#match-and-as-test-runtime-type-descriptors-never-capabilities)). Pony runs this check for every union that is independently reachable or appears in a layout- or ABI-determining position of an independently reachable type. For example, for two interfaces `GrowI1` and `GrowI2` with growing recursive methods, Pony checks `(Array[GrowI1[U8]] | Array[GrowI2[U8]])` and `((U8, Array[GrowI1[U8]]) | (U8, Array[GrowI2[U8]]))`. After flattening nested unions, Pony classifies any union containing a trait, interface, or intersection member locally as polymorphic without recursive checks. For a flattened union whose members are all concrete named types or tuple types, the union is statically equivalent to a concrete named type or tuple type if and only if every member satisfies some member `M` of the union under exact capability and exact ephemerality constraint matching. For each candidate member `M`, Pony checks every member of the union against `M` under **Every sub-check must hold** (so any definite mismatch settles `M` as non-covering even if another member check finishes as `indeterminate`), and combines those candidate outcomes across all members under **At least one sub-check must hold** (classifying the union as concrete or tuple if any candidate succeeds, as polymorphic if every candidate fails, and as `indeterminate` otherwise). Checking a union in a layout- or ABI-determining position does not make that union or its members independently reachable for **Dispatch and runtime type checking**, **Runtime checking of tuples with bare elements**, or **Shared runtime type identity and tuple runtime type descriptors** below. Pony defines four recursive kinds of layout- or ABI-determining positions:
   - **Field layouts**: Field types (including `embed` fields) of any independently reachable `class`, `actor`, or `struct` (even if never constructed), or of any `struct` or embedded `class` reached in a layout- or ABI-determining position.
   - **Type arguments that affect element representation**: Type arguments of an independently reachable `Pointer[E]`, `NullablePointer[E]`, or `Array[E]` (or one reached in a layout- or ABI-determining position), or of any other `builtin` generic whose element buffer layout, stride, or garbage-collection tracing depends on whether that type argument has a concrete or polymorphic memory representation.
   - **C ABI signatures**: Parameter or return types of an independently reachable bare lambda or bare lambda type (or one reached in a layout- or ABI-determining position), or of a reachable FFI call (and its resolved `use @...` declaration).
   - **Compound and nested positions**: Components inside compound types (tuples, unions, or intersections) or nested layout- or ABI-determining positions reached through any of the positions above.
2. **Dispatch and runtime type checking**: Pony tests whether each independently reachable non-`struct` concrete named type (`class`, `actor`, or `primitive`) satisfies each independently reachable polymorphic type (`trait`, `interface`, union, or intersection) under capability-ignoring runtime type checking. For tuples and tuple members of unions, Pony checks concrete named-type elements under this check and **Shared runtime type identity and tuple runtime type descriptors** below, checks bare elements under **Runtime checking of tuples with bare elements** below, and checks nested tuples recursively through element reachability. For those tuples, Pony checks tuple membership in empty interfaces locally (confirming recursively that no element is a `struct`, bare type, or `\nosupertype\` type, without checking methods). Pony checks polymorphic element slots at runtime using each element value's own per-value runtime type information.
3. **Runtime checking of tuples with bare elements**: Pony runs this check for each ordered pair of independently reachable same-arity tuple types `(T1, T2)`, testing value tuple `T1` against target tuple `T2`. The check applies when each of `T1` and `T2` contains at least one bare element (a bare lambda or bare lambda type, directly or inside nested tuples or tuple members of unions). Pony checks whether a runtime tuple with `T1`'s tuple runtime type descriptor can match `T2`, propagating `indeterminate` symmetrically. On bare slots, Pony tests `T1`'s static bare type asymmetrically against `T2`'s bare slot (`E1 <: E2` under bare-lambda subtyping); on non-bare slots, Pony checks whether any runtime value whose elements have independently reachable concrete named types and tuple types matches both `T1` and `T2`. Pony checks corresponding element pairs `(E1, E2)` recursively by element kind under **Every sub-check must hold** (concrete named types versus tuples, bare types versus non-bare types, and different-arity tuples never match) and reports a compile error if the combined check for `(T1, T2)` finishes as `indeterminate`. Therefore, Pony settles an ordered pair `(T1, T2)` as non-matching whenever any corresponding element pair definitely fails to match (including non-bare concrete, nested tuple, or polymorphic element pairs), even if checking a bare element pair finishes as `indeterminate`:
   - **Bare versus bare**: `E1` matches `E2` if `E1` satisfies `E2` under bare-lambda subtyping (see [Bare functions, bare lambdas, and `addressof` follow C ABI and capability rules](#bare-functions-bare-lambdas-and-addressof-follow-c-abi-and-capability-rules)).
   - **Concrete named versus concrete named**: Two concrete named types match if both types share one runtime type identity.
   - **Nested tuple versus same-arity nested tuple**: Two same-arity nested tuples match recursively elementwise under **Every sub-check must hold**.
   - **Concrete named versus polymorphic (in either order)**: A concrete named type and a polymorphic type match if the concrete named type satisfies the polymorphic type under capability-ignoring runtime type checking.
   - **Nested tuple (left) versus polymorphic (right)**: A nested tuple never matches a `trait` or non-empty interface. A nested tuple matches an empty interface if every element of the nested tuple matches that empty interface under the element-pair rules of this check, combining elements under **Every sub-check must hold**. Pony rejects concrete `struct`, bare, and `\nosupertype\` elements locally, checks concrete named elements under **Concrete named versus polymorphic (in either order)**, recurses here for nested tuple elements, and checks polymorphic elements such as unions under **Polymorphic versus polymorphic**. A nested tuple matches an intersection if the nested tuple matches every member under **Every sub-check must hold**. A nested tuple matches a union if the nested tuple matches at least one member under **At least one sub-check must hold**. When a union member is a same-arity tuple, Pony recurses under **Nested tuple versus same-arity nested tuple** above, keeping the left tuple on the left and the union member on the right.
   - **Polymorphic (left) versus nested tuple (right)**: A polymorphic left element `E1` matches a nested tuple right element `E2` if at least one independently reachable same-arity tuple type `U` matches both `E1` and `E2`, skipping any `U` already active on the current recursive element-pair call stack as non-matching (because no finite runtime tuple contains itself). Pony checks `U` on the left against `E1` under **Nested tuple (left) versus polymorphic (right)** above, and checks `U` on the left against `E2` under **Nested tuple versus same-arity nested tuple** above. For each candidate `U`, Pony combines the `(U, E1)` check and the `(U, E2)` check under **Every sub-check must hold**. Pony combines those candidate checks across all independently reachable same-arity tuple types under **At least one sub-check must hold**.
   - **Polymorphic versus polymorphic**: Two polymorphic types `E1` and `E2` match if at least one independently reachable concrete named type `C` satisfies both `E1` and `E2` under capability-ignoring runtime type checking. They also match if at least one independently reachable tuple type `U` matches both `E1` and `E2` under **Nested tuple (left) versus polymorphic (right)** above (with `U` on the left against each of `E1` and `E2`), skipping any `U` already active on the current recursive element-pair call stack as non-matching. For each candidate `C` or `U`, Pony combines the `E1` check and the `E2` check under **Every sub-check must hold**. Pony combines those candidate checks across all independently reachable concrete named types and tuple types under **At least one sub-check must hold**.
4. **Shared runtime type identity and tuple runtime type descriptors**: Pony checks shared runtime type identity on concrete named types and shared tuple runtime type descriptors on same-arity tuple types (see [`match` and `as` test runtime type descriptors, never capabilities](#match-and-as-test-runtime-type-descriptors-never-capabilities)). For independently reachable concrete named types instantiating the same type definition (including instantiations of the same generic `struct`), Pony ignores their outer capability, ephemerality (`^`), and alias modifier (`!`). Pony checks whether their corresponding type arguments are statically equivalent at every nesting depth and combines those checks symmetrically under **Every sub-check must hold**. For independently reachable same-arity tuple types, Pony checks shared tuple runtime type descriptors recursively across corresponding slots under **Every sub-check must hold**. Polymorphic element slots must align, and mismatched element kinds never share a descriptor. Pony compares concrete named-type elements with the concrete named-type check above, recurses elementwise on nested tuple elements, and compares bare elements by static equivalence. Therefore, Pony settles two concrete named types or two tuple types as distinct whenever any type argument is definitely non-equivalent or any slot mismatches, even if checking another type argument or slot finishes as `indeterminate`. Pony skips pairwise checks for shared runtime type identity across standalone polymorphic types and across polymorphic element slots of tuple types outside concrete generic type arguments. Standalone polymorphic types have no runtime type descriptor, and Pony tests independently reachable concrete named types against each independently reachable polymorphic type directly under **Dispatch and runtime type checking** above.

### `\noalloc\`

#### A `\noalloc\` method body cannot allocate on the heap, create actors, send messages, call bare lambdas, make direct FFI calls, or reach unverified FFI calls

The `\noalloc\` annotation applies only to `fun`, `be`, and `new` declarations. A `\noalloc\` method body cannot allocate on the heap, create actors, send messages, or call bare lambdas (directly or through any called method), cannot contain a direct FFI call, and cannot reach an FFI call that Pony does not verify as allocation-free (verification is compiler-determined, not user-annotated).

- **Body versus call cost**: For `new`, `\noalloc\` covers declared field initialisers and the constructor body, not allocating the object or actor or sending the creation message at the caller. For `be`, `\noalloc\` covers the behaviour body, not allocating or sending the message at the caller. Calling a `be` (even a `be \noalloc\`) sends a message, so a `\noalloc\` method cannot call a `be`.
- **Non-concrete receivers**: Inside a `\noalloc\` method, a call (including a `.>` chain) whose receiver's static type does not identify a single concrete type is valid only if the method resolved on that static type is a `\noalloc\` `fun`. For a union receiver, every member's method must be a `\noalloc\` `fun`. Because interfaces cannot declare or inherit `\noalloc\` methods (see [Interfaces and traits](#interfaces-and-traits)), Pony rejects calls through interface receivers inside `\noalloc\` methods. For `&` type constraints and distributed unions of `&` type constraints on a receiver type parameter, Pony applies **Universal safety, validity, and subtyping checks** and **Uniqueness checks** in [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member).
- **`iftype` specializations**: When a method's unguarded declaration is `\noalloc\`, every `iftype` specialization of that method must also be `\noalloc\`. An `iftype` specialization may be `\noalloc\` when the unguarded declaration is not `\noalloc\`.
- **Verification**: Before code generation in every build, Pony checks annotation placement, interface restrictions, `iftype` specialization consistency, subtyping (see [An override may return a narrower type and accept wider ones](#an-override-may-return-a-narrower-type-and-accept-wider-ones)), direct FFI calls, direct bare-lambda calls, and non-concrete receiver calls. Whole-program `\noalloc\` checks run only in optimised release builds, after optimisations that place non-escaping local objects on the stack; non-optimised builds skip them. Whole-program `\noalloc\` checks inspect every reachable `\noalloc\` method (even if inlined into every caller) and skip unreachable ones. They reject heap allocation, actor creation, message sends, bare-lambda calls, unverified FFI calls, and dynamic-dispatch calls not resolved to allocation-free targets, whether directly in the method or in a called method.

### Capabilities and isolation

#### A type is sendable when its capability prevents data races across actors

A type is sendable when its capability is `iso`, `val`, `tag`, `#send`, or `#share`. A tuple is sendable if and only if every element is sendable, and a union or intersection is sendable if and only if every member is sendable. A viewpoint-adapted type (`L->R`) is sendable if and only if every concrete instantiation of its adapted capability is defined and sendable. For `&` type constraints and distributed unions of `&` type constraints, Pony applies **Universal safety, validity, and subtyping checks** in [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member).

#### Viewpoint adaptation maps a member's capability through the origin's capability

Reading a field adapts the field's capability through the origin's capability and ephemeral modifier alone, with one exception. Inside a `class`'s `_final`, reading an allowed `Pointer[A]` field on `this` (directly or through an `embed` chain starting at `this`) produces `Pointer[A] tag` instead of its viewpoint-adapted capability (see [In a `class` or `trait` `_final`, `this` is `tag` except for direct reads of `primitive` and `Pointer` fields](#in-a-class-or-trait-_final-this-is-tag-except-for-direct-reads-of-primitive-and-pointer-fields)). Code cannot read a field or viewpoint-adapt a member through `tag` (`tag->R` is invalid). For concrete origins and members, reading (`L->R`) maps capabilities as follows:

| Origin \ Member | `iso` | `trn` | `ref` | `val` | `box` | `tag` |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `iso^` | `iso^` | `iso^` | `iso^` | `val` | `val` | `tag` |
| `iso` | `iso` | `iso` | `iso` | `val` | `tag` | `tag` |
| `trn^` | `iso^` | `trn^` | `trn^` | `val` | `val` | `tag` |
| `trn` | `iso` | `trn` | `trn` | `val` | `box` | `tag` |
| `ref` | `iso` | `trn` | `ref` | `val` | `box` | `tag` |
| `val` | `val` | `val` | `val` | `val` | `val` | `tag` |
| `box` | `tag` | `box` | `box` | `val` | `box` | `tag` |

- **`this->` in `fun box`**: For how Pony binds `this->` to one `fun box` method's receiver, propagates `this->` into object literals, lambdas, and partial applications, determines its capability range, and instantiates `this->` at call sites, see [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver).
- **Modifiers on the right-hand side (`L->R!` and `L->R^`)**: In a written viewpoint `L->R`, a trailing `!` or `^` attaches to `R`. For `L->R!`, Pony resolves `!` on `R` using the aliasing rules in [Pony rejects `iso` and `trn` initializers in `with` blocks](#pony-rejects-iso-and-trn-initializers-in-with-blocks) before adapting through `L` (for example, `val->iso!` adapts as `val->tag = tag`, and `iso->iso!` adapts as `iso->tag = tag`). For `L->R^`, Pony ignores `^` on capabilities where ephemerality has no effect (`ref`, `val`, `box`, and `tag`). When `L` is ephemeral (`iso^` or `trn^`), `L->R^` produces the same result as `L->R` in the table above. When `L` is non-ephemeral and `R` is `iso^` or `trn^`, Pony keeps `^` if and only if adapting `R` through `L` leaves `R`'s capability unchanged (`iso->iso^ = iso^`, `trn->iso^ = iso^`, `ref->iso^ = iso^`, `trn->trn^ = trn^`, and `ref->trn^ = trn^`). Pony drops `^` whenever adapting `R` through non-ephemeral `L` changes `R`'s capability (`iso->trn^ = iso`, `val->iso^ = val`, `val->trn^ = val`, `box->iso^ = tag`, and `box->trn^ = box`).
- **Whole-type operations**: By contrast, expression-level operations on a value of type `L->R` apply to the adapted capability `(L->R)` as a whole, never to `R` alone. Those operations are aliasing a binding, consuming (`consume`), recovering (`recover`), chaining (`.>`), and sendability checks (see [A type is sendable when its capability prevents data races across actors](#a-type-is-sendable-when-its-capability-prevents-data-races-across-actors)). A `!` or `^` modifier without a capability on a type alias expanding to `L->R` also applies to `(L->R)` as a whole (see [A type alias is a transparent name for its body](#a-type-alias-is-a-transparent-name-for-its-body)).
- **Viewpoint origins**: In a written viewpoint (`L->R`), `L` can be a concrete capability, `this`, or a type parameter (including through a transparent type alias whose body is a type parameter). Tuples and unions cannot appear on the left of `->`. When Pony instantiates a type parameter `T` used on the left of `->`, Pony accepts only valid non-tuple, non-union origins (after expanding transparent type aliases): named types, valid intersection types (using the intersection's shared capability and ephemerality; see [An intersection type combines traits and interfaces with the same capability and ephemerality](#an-intersection-type-combines-traits-and-interfaces-with-the-same-capability-and-ephemerality)), viewpoint-adapted types (`L1->L2` where `L2` is itself a valid non-tuple, non-union origin), and type parameters whose instantiations follow this same rule. Pony adapts nested left-hand viewpoints (`(L1->L2)->R`) left to right, never by reassociating to `L1->(L2->R)`: Pony first computes the adapted capability and ephemerality of `L1->L2`, rejects the viewpoint if `L1->L2` adapts to `tag` or is undefined, and then adapts `R` through that result. When `T`'s combined constraints are satisfiable and `T` has no valid non-tuple, non-union instantiation (for example, `iftype T <: (U8, U8)`), Pony rejects `T->R` at definition (in an `iftype` branch whose combined constraints are definitely unsatisfiable, Pony reports no origin error). For `&` type constraints and distributed unions of `&` type constraints, Pony applies **Universal safety, validity, and subtyping checks** and **Existential checks** in [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member). Pony also rejects instantiating `T` with a tuple or union (see [Pony type checks generic types and methods once at definition](#pony-type-checks-generic-types-and-methods-once-at-definition)).
- **Generic viewpoints**: Subtyping, sendability, exact capability constraint matching, static equivalence, and `&` type-constraint matching for generic viewpoints (`this->` or constrained type parameters) hold if and only if they hold for every valid combination of concrete capabilities those viewpoints can take. In each combination, occurrences bound to the same method or type parameter share one capability, while occurrences bound to different methods or type parameters vary independently — except that during subtyping (override checking, structural interface matching, and `iftype` override guard matching), Pony aligns the two compared `fun box` methods' own `this->` viewpoints (see **Subtyping alignment and independence** in [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver)). By contrast, `&` type-constraint satisfiability requires only at least one valid combination (see [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member)), and pre-instantiation `iftype` guard evaluation uses four-valued `iftype` evaluation (see [Pony evaluates `iftype` clauses using four-valued evaluation and constructive refutation](#pony-evaluates-iftype-clauses-using-four-valued-evaluation-and-constructive-refutation)).
- **Field writes**: Writing to a field requires an unaliased mutable origin (`iso`, `trn`, or `ref`). Pony checks the right-hand side against the field's unadapted type. Either the aliased right-hand side or the unadapted field type must be safe to write into the origin: sendable for `iso`, sendable or `trn` for `trn`, and any capability for `ref`. For `&` type constraints and distributed unions of `&` type constraints, Pony applies **Universal safety, validity, and subtyping checks** in [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member).
- **Destructive field reads**: A field assignment (`origin.f = rhs`) returns the field's previous value using extracting viewpoint adaptation, not by consuming the non-extracting read type. When `origin` is non-ephemeral `iso` or `trn`, other fields of `origin` can still alias the previous value of `origin.f`. For those origins, Pony adapts `iso` with `trn` to `val`, `iso` with `ref` to `tag`, `trn` with `trn` to `val`, and `trn` with `ref` to `box`. For concrete mutable origins and fields, destructive field reads map capabilities as follows:

| Origin \ Field | `iso` | `trn` | `ref` | `val` | `box` | `tag` |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `iso^` | `iso^` | `iso^` | `iso^` | `val` | `val` | `tag` |
| `iso` | `iso^` | `val` | `tag` | `val` | `tag` | `tag` |
| `trn^` | `iso^` | `trn^` | `trn^` | `val` | `val` | `tag` |
| `trn` | `iso^` | `val` | `box` | `val` | `box` | `tag` |
| `ref` | `iso^` | `trn^` | `ref` | `val` | `box` | `tag` |

In the example below, `read_s()` adapts `String ref` to `String val` on `Boxed val`, and writing `recover iso String end` into `i.s` is safe for `iso`:

```pony
class Boxed
  var s: String ref = String

  fun box read_s(): this->String ref => s

actor Main
  new create(env: Env) =>
    let v: Boxed val = recover val Boxed end
    let sv: String val = v.read_s()
    let i: Boxed iso = recover iso Boxed end
    i.s = recover iso String end
```

#### Each `this->` viewpoint binds to one `fun box` method's receiver

Each `this->` viewpoint binds to one `fun box` method's receiver, whether a programmer writes it directly, an expression produces it from `this` or a field read on `this`, Pony infers it from an expected single-method interface's own signature, or Pony propagates it from an enclosing `fun box` method. For how Pony adapts capabilities through concrete and generic origins, see [Viewpoint adaptation maps a member's capability through the origin's capability](#viewpoint-adaptation-maps-a-members-capability-through-the-origins-capability).

- **Written `this->` binding**: Starting from a written `this->`, Pony walks outward through enclosing constructs and skips transparent ones until reaching the first non-transparent enclosing construct (the *first non-transparent enclosing boundary*). If the first non-transparent enclosing boundary is a `fun box` method, written `this->` binds to that method's receiver. Otherwise, Pony rejects written `this->`:
  - **Allowed positions**: This outward-binding rule applies wherever Pony allows a written `->` viewpoint: at top level, inside compound types, inside type arguments, and in default type arguments. In type-parameter constraints (on methods, regular lambda literals, or regular lambda types) and in `iftype` right-hand sides, Pony allows a written `this->` viewpoint only inside type arguments or inside parameter and return types of regular lambda types and bare lambda types (see [Type parameter constraints and `iftype` conditions require exact capability matching](#type-parameter-constraints-and-iftype-conditions-require-exact-capability-matching)).
  - **Transparent enclosing constructs**: Regular lambda types (`{(...): R}`, including their own type parameters, regardless of their own receiver capability), bare lambda types (`@{(...): R}`), non-actor object-literal field initialisers, regular lambda literal capture values, and typed `_` lambda captures (such as `_: this->T = expr`). Written `this->` in a non-actor object-literal field initialiser, a regular lambda literal capture value, or a typed `_` lambda capture resolves outward to the enclosing scope where the literal is written, never to the literal's own methods. Because a regular lambda type is transparent for written `this->`, a callable type whose `this->` adapts through its own `apply` receiver requires a named `interface`.
  - **Boundaries where Pony accepts written `this->`**: A named type's or object literal's `fun box` method (in its signature, type parameters, `iftype` specialization guard, default arguments, or body, whether `box` is written or defaulted) and a regular lambda literal's own `fun box` `apply` method or `fun box` method with an explicit method name (in its signature, type parameters, default arguments, or body, whether `box` is written, defaulted, or inferred). Written `this->` inside a nested `fun box` regular lambda literal or object-literal `fun box` method therefore binds to that method's own receiver, even when that literal or method appears inside a method other than `fun box`, a field initialiser, or a bare lambda literal.
  - **Boundaries where Pony rejects written `this->`**: Any method other than `fun box`, including a constructor `new` (even `new box`), a behaviour `be`, a non-`box` `fun`, a bare function `fun @...`, or a regular lambda literal's own `apply` method or method with an explicit method name when it is not `fun box` (in its signature, type parameters, default arguments, or body, whether that non-`box` capability is written or inferred). Pony also rejects written `this->` whose first non-transparent enclosing boundary is a bare lambda literal (`@{...}`), a field type, a non-`_` lambda capture type, a provides list (on a named type or object literal), a named-type or actor object-literal field initialiser, a type parameter of a type declaration, a type alias declaration, or an FFI `use @...` declaration.
- **Capability range**: Each `this->` keeps its originating `fun box` method's capability range regardless of where Pony propagates it. A `this->` bound to a `fun box` method declared on a `trait` (even when inherited by a `primitive`) or on any non-`primitive` type ranges over `{ref, val, box}` in every static context. For a `fun box` method declared directly on a `primitive` (named or anonymous), no non-FFI Pony code can produce a `ref`, `trn`, or `iso` reference to a `primitive`, so any call to that method on a `ref`, `trn`, or `iso` receiver is unreachable without FFI (see [Using the FFI can violate Pony's safety guarantees](#using-the-ffi-can-violate-ponys-safety-guarantees)). Pony evaluates the `this->` of a `fun box` method declared directly on a `primitive` across five contexts:
  - **Body, signature, and same-type `iftype` specialization checks**: `{val, box}` (never `ref`), including checking an `iftype` specialization against the unguarded method on the same type.
  - **Everywhere propagated**: `{val, box}` when propagated into an anonymous `class`, `actor`, `primitive`, or bare lambda, including during structural and method subtyping comparisons. For example, inside a `fun box` method declared directly on a `primitive`, `{(): String val => "hello"}` satisfies `{(): this->String ref}` because `{(): this->String ref}` carries the enclosing `primitive` method's `this->` (not the lambda's own `apply` `this->`), and an inferred regular lambda literal `{(x) => None}` typed as `{(this->String ref): None}` keeps that propagated `this->` at `{val, box}` so it satisfies `{(String val): None}`.
  - **Declaration-level `iftype` guard checks**: `{ref, val, box}` for definition-time guard evaluation, guard `&` type-constraint satisfiability, and declaration-level guard shadowing (matching supertype comparisons below, so a `primitive` can declare the `iftype` specializations required to override a `trait` or implement an `interface`; see [Pony selects `iftype` method specializations in declaration order](#pony-selects-iftype-method-specializations-in-declaration-order) and [Pony compares `iftype` method specialization guards for override matching and shadowing](#pony-compares-iftype-method-specialization-guards-for-override-matching-and-shadowing)).
  - **Supertype comparisons (`trait` or `interface`)**: `{ref, val, box}` for that `primitive` method's own `this->` during override checking, structural interface matching, and `iftype` override guard matching (see **Subtyping alignment and independence** below), while any enclosing `primitive` `this->` (whether propagated into an anonymous type or appearing in a transparent regular lambda type) stays at `{val, box}`.
  - **Runtime-invoked `_init` and `_final`**: The runtime dispatches `this->` with `val` for `primitive` `_init` and `primitive` `_final` (see **Call-site and runtime instantiation** below).
- **Expression-produced `this->` and simplification**:
  - **`this` and field reads**: In a `fun box` method declared on a type `C` other than a `primitive`, `this` has type `this->C ref` (outside a `class` or `trait` `_final` and wherever `recover` does not downgrade `this` to `tag`). In a `fun box` method declared directly on a `primitive`, `this` has `val` capability in expressions. To determine whether reading a field on `this` produces a type carrying `this->`, Pony expands transparent type aliases, resolves any `!` on concrete capabilities, and distributes `this->` across tuples, unions, and intersections. That field read produces a type carrying `this->` whenever any resulting component retains `this->` under **When `this->` simplifies away** below (except reading a `Pointer[A]` field in a `class`'s `_final`, which produces `Pointer[A] tag`).
  - **When `this->` simplifies away**:
    - **Invariance rule**: Pony first expands transparent type aliases (such as `AlwaysVal[this->String ref]` expanding to `String val`), resolves any alias modifier (`!`) on concrete capabilities (such as non-ephemeral `iso!` resolving to `tag`), and distributes `->` across tuples, unions, and intersections. After those steps, a `this->` viewpoint simplifies away if and only if, for each valid instantiation of enclosing type parameters and other `this->` viewpoints in the check's connected dependency component (see **Connected dependency component** in [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member)), every capability in its originating `fun box` method's active capability range produces the exact same adapted type (the same capability and ephemerality). That active capability range (from **Capability range** above) is `{val, box}` or `{ref, val, box}` for a `primitive` method according to context, and `{ref, val, box}` for every other `fun box` method (including single-method `interface` inference below even when the regular lambda literal defines an anonymous `primitive`). When enclosing type-parameter constraints or enclosing `iftype` bounds form an `&` type constraint or a distributed union of `&` type constraints, Pony applies **Universal safety, validity, and subtyping checks** in [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member). Pony reports a compile error if simplification finishes as `indeterminate`, including for single-method-interface `this->` inference, anonymous-type concrete identity, bare-lambda identity, singleton `is` identity, and anonymous-primitive `_init` and `_final` eligibility when any of those checks depends on simplification.
    - **Examples**: `this->String val`, `this->String tag`, `this->String iso!`, `this->T` (for `T: Any val`, `T: Any tag`, or `T: Any #share`), `val->(this->String ref)`, and field reads of `(String val, U8)` or `(String val | Foo tag)` simplify away and retain no `this->`. By contrast, `this->String ref`, `this->A` (for `A: Any #read`), `val->(this->String iso)` (which adapts to `val` for `ref` and `val`, and to `tag` for `box`), and a field read of `(String ref, U8)` (which distributes to `(this->String ref, U8)`) retain `this->`.
    - **Ephemerality boundary**: At a generic definition, Pony tracks per-capability ephemerality across each type parameter's constraint chain and enclosing `iftype` bounds (see [An intersection type combines traits and interfaces with the same capability and ephemerality](#an-intersection-type-combines-traits-and-interfaces-with-the-same-capability-and-ephemerality)). While Pony leaves ephemeral type arguments against non-ephemeral constraints unspecified, Pony does not specify `this->` simplification (or single-method-interface `this->` inference, anonymous-type concrete identity, and bare-lambda identity that depend on it) when simplification depends on whether an ephemeral type argument satisfies a non-ephemeral constraint (such as `this->T!` or `val->(this->T!)` when `T`'s non-ephemeral constraint permits `iso`). Pony also re-checks simplification at each instantiation (see [Pony type checks generic types and methods once at definition](#pony-type-checks-generic-types-and-methods-once-at-definition)).
- **Propagated `this->`**: Pony propagates an enclosing `fun box` method's `this->` viewpoint into an anonymous type from an object literal (including its bare functions), a regular lambda literal, or a non-bare partial application, or into a bare lambda (from a bare lambda literal or a non-bare-receiver bare-method partial application), across arbitrary nesting depth. A propagated `this->` stays bound to its originating `fun box` method's receiver, even inside a method other than `fun box`, an actor object-literal field initialiser, a bare lambda, or an anonymous `primitive`. A propagated `this->` varies independently of every other method's `this->`. Pony propagates an enclosing `fun box` `this->` through three channels:
  - **Expected-type inference**: Inferred parameter or return types of a regular or bare lambda literal from an expected regular or bare lambda type, or from a generic single-method interface's type arguments (including after unwrapping outer viewpoints `L->Fn`; see [Contextual type inference is local and flows from expected types](#contextual-type-inference-is-local-and-flows-from-expected-types)).
  - **Enclosing constraints and `iftype` expression branches**: Enclosing type-parameter constraints (including constraints from enclosing `iftype` method specialization guards) and narrowed types from enclosing `iftype` expression branches.
  - **Partial applications**: Unbound parameter types, the target method's default-argument expressions on unbound parameters, return types, and type arguments of a target method or of an uncaptured target receiver (such as a type receiver in `Holder[this->String ref]~create()` or the target receiver of a non-bare-receiver bare-method partial application).
- **Inferred `this->` from a single-method interface's own signature**: An expected single-method interface can declare or inherit a `this->` directly in its method signature rather than through its type arguments. If that `this->` does not simplify away under **Expression-produced `this->` and simplification** above after Pony substitutes the interface's type arguments (evaluated over `{ref, val, box}`), Pony binds that inferred `this->` in the regular lambda literal's parameter or return type to the regular lambda literal's own receiver. An example is `interface SelfAdapter` with `fun box apply(x: this->String ref): this->String ref`. By contrast, in `interface Mix[A]` with `fun box apply(x: this->A): this->A`, substituting `A = String val` or `A = T` (for `T: Any #share`) simplifies `this->A` away, whereas substituting `A = String ref` keeps `this->String ref`. When a `this->` remains, the regular lambda literal's receiver must be `fun box`, so Pony rejects inferring that `this->` into a regular lambda literal whose method is not `fun box` (such as `{tag(x) => x}`). When an expected single-method interface has both a `this->` written in its method signature and a `this->` substituted through a type argument (such as `interface Both[A]` with `fun box apply(x: A): this->String ref`, instantiated as `Both[this->String ref]`), each `this->` keeps its own binding.
- **Unspecified anonymous-type fields and non-bare `addressof` carrying `this->`**:
  - **Unspecified anonymous-type fields**: While Pony rejects *written* `this->` in a field type or non-`_` lambda capture type above, Pony does not yet specify any anonymous-type field whose *inferred, captured, or `iftype`-derived* field type carries an enclosing `this->`. This unspecified boundary covers declared fields of an object literal, captured fields of an object literal or regular lambda literal, and captured receivers or bound arguments of a non-bare partial application. Therefore, these unspecified fields include any field whose type comes from capturing an outer value or initialising from an expression whose type carries `this->` (such as a value of type `Array[this->String ref]`, a `this->`-retaining field read on `this`, or `this` itself). Examples include `{()(a = Array[this->String ref]) => a}`, `this~m(...)`, `r~m(...)` for `r: I[this->String ref] box`, and `P~id(Array[this->String ref])`. These unspecified fields also include any declared field or capture (including a typed non-`_` capture) inside an `iftype` expression branch when its derived outside field type carries an enclosing `this->`.
  - **Unspecified non-bare `addressof`**: Pony also does not yet specify `addressof r.m` for a non-bare method `m` when `r`'s type carries `this->` — such as `addressof this.m` inside a non-`primitive` `fun box` or `addressof r.m` for `r: Holder[this->String ref]` (see [Bare functions, bare lambdas, and `addressof` follow C ABI and capability rules](#bare-functions-bare-lambdas-and-addressof-follow-c-abi-and-capability-rules)).
  - **Specified anonymous-type fields**: By contrast, any anonymous-type field whose resulting field type carries no enclosing `this->` remains specified. One example is a typed non-`_` capture or non-actor object-literal declared field that has an explicit type carrying no `this->` (such as `{()(self: C box = this) => ...}` or `object let self: C box = this end`), when Pony derives no narrowed outside type carrying `this->` from an enclosing `iftype` expression branch. Another example is capturing a local variable, parameter, or other binding `x` whose type at the capture site is a type parameter `X` (not a `this->`-retaining field read on `this`) when no enclosing `iftype` expression branch narrows `x`. Even if `X`'s constraint carries `this->` (from an enclosing `fun box` type parameter, an enclosing `iftype` method specialization guard, or a propagated constraint on an enclosing anonymous type), Pony gives that captured field type `X`, `X!`, or `X tag` under normal capture aliasing and `recover` rules rather than a `this->`-adapted type.
- **Subtyping alignment and independence**:
  - **Same-method binding**: Across all static type checks (subtyping, sendability, exact capability constraint matching, static equivalence, `iftype` guard checks, `&` type constraints, and capability checks), occurrences of `this->` bound to the same `fun box` method's receiver take the same capability. Declarations in one `fun box` method group on the same type share that method's own `this->` binding over its active range from **Capability range** above.
  - **Supertype method comparison**: When Pony compares a subtype `fun box` method against a supertype `fun box` method during subtyping (override checking, structural interface matching, or `iftype` override guard matching, where every supertype is a `trait` or `interface`), Pony aligns the two compared methods' own `this->` viewpoints so they take the same capability over `{ref, val, box}`. When Pony compares a `fun box` method declared directly on a `primitive` against a non-`box` method on a supertype, that `primitive` method's own `this->` likewise ranges over `{ref, val, box}` (while the non-`box` supertype method has no `this->` of its own).
  - **Independence across distinct methods**: All other `this->` viewpoints bound to different methods (such as a compared method's own `this->` versus a `this->` bound to an enclosing `fun box` method, or `this->` viewpoints bound to two distinct enclosing methods) vary independently while keeping each originating method's capability range.
- **Call-site and runtime instantiation**:
  - **Propagated `this->` preservation**: At every call site (including `fun box`, non-`box` `fun`, `be`, and bare lambda calls), any propagated enclosing `this->` stays bound to its originating `fun box` method until Pony instantiates that `this->` at a call site or runtime invocation of that originating method.
  - **Non-union receivers**: At a call site of a `fun box` method on a non-union receiver with a concrete capability (after expanding transparent type aliases and resolving any `!` on concrete capabilities, such as `iso!` to `tag` and `trn!` to `box`, including a `trait`, `interface`, or intersection receiver whose members share one capability and ephemerality), Pony instantiates only that method's own `this->` with one dispatched `this` capability in `{ref, val, box}`. Pony uses `ref` for a `ref` receiver, an unaliased `iso` receiver undergoing automatic receiver recovery (see [Automatic recovery lifts isolated calls and constructors when only safe values cross the boundary](#automatic-recovery-lifts-isolated-calls-and-constructors-when-only-safe-values-cross-the-boundary)), an `iso^` receiver (`.` or `.>`), or a non-chained `trn^` receiver. Pony uses `val` for a `val` receiver. Pony uses `box` for a `box` receiver, a non-ephemeral `trn` receiver (`.` or `.>`), or a `.>`-chained `trn^` receiver. (No non-FFI Pony code can produce a `ref`, `trn`, or `iso` receiver for a `primitive`; see **Capability range** above.)
  - **Union receivers**: On a union receiver `(A | B)` whose members all have concrete capabilities (after expanding transparent type aliases, resolving any `!` on concrete capabilities such as `iso!` to `tag` and `trn!` to `box`, and flattening nested unions), whenever any member declares or inherits the called method as `fun box`, Pony first computes one merged dispatched `this` capability in `{ref, val, box}` across all members before instantiating `this->`, selecting `iftype` specializations, or checking automatic receiver recovery sendability:
    - **Per-member contribution**: Any member (non-intersection or intersection) with capability `tag` contributes `box`. Any other non-intersection member contributes its dispatched `this` capability from **Non-union receivers** above, except that a non-ephemeral `iso` member contributes `ref` if its resolved method is `fun ref` or `fun box` and `box` otherwise (per-member receiver-capability checks reject non-callable `fun iso`, `fun trn`, or `fun val` on non-ephemeral `iso`). Any other intersection member contributes the dispatched `this` capability of its shared capability and ephemerality from **Non-union receivers** above, except that when its shared capability is non-ephemeral `iso`, it contributes `ref` if any member of that intersection declaring or inheriting the method is `fun ref` or `fun box` and `box` otherwise.
    - **Merged capability**: The merged dispatched `this` capability is `ref` if every member contributes `ref`, `val` if every member contributes `val`, and `box` otherwise (whenever members mix `ref` and `val`, or any member contributes `box`).
    - **Instantiation and per-member checks**: Pony then uses that merged dispatched `this` capability to instantiate each `fun box` member's own `this->` and evaluate its `iftype` specialization guards. Pony checks each member's receiver capability and automatic receiver recovery sendability rules individually (see [Pony synthesizes an order-independent signature for method calls on unions and intersections](#pony-synthesizes-an-order-independent-signature-for-method-calls-on-unions-and-intersections)).
  - **Open receivers**: Whenever a non-union receiver or any member of a union receiver is an open type parameter (such as `T`) or has an open viewpoint origin (such as `T->C ref` or `this->C ref`), Pony treats the call's dispatched `this` capability as an open viewpoint correlated with those enclosing type parameters and enclosing `this->` viewpoints. For each valid concrete instantiation of enclosing type parameters and enclosing `this->` viewpoints in the check's connected dependency component (see **Connected dependency component** in [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member)), that open viewpoint takes the capability in `{ref, val, box}` that Pony computes under **Non-union receivers** or **Union receivers** above for the resulting instantiated receiver (including when a type-parameter receiver instantiates to a union).
  - **Runtime-invoked lifecycle methods**: For runtime-invoked `fun box` lifecycle methods (declared directly or inherited; see [Program startup and shutdown follow a defined order](#program-startup-and-shutdown-follow-a-defined-order) and [In a `class` or `trait` `_final`, `this` is `tag` except for direct reads of `primitive` and `Pointer` fields](#in-a-class-or-trait-_final-this-is-tag-except-for-direct-reads-of-primitive-and-pointer-fields)), the runtime dispatches `this->` with `box` for `class` and `actor` `_final`, and with `val` for `primitive` `_init` and `primitive` `_final`. Inside a `class` or `trait` `_final`, `this` in expressions remains `tag` outside allowed direct `primitive` and `Pointer[A]` field reads.
- **Anonymous type identity**:
  - **Concrete type key**: An anonymous type (`class`, `actor`, or `primitive` — from an object literal, regular lambda literal, or non-bare partial application) can retain one or more unsimplified enclosing `fun box` `this->` viewpoints at definition time in its members or in the constraint of any enclosing type parameter it transitively retains (through its members or provides list). When it does, its concrete type identity depends on both its retained enclosing type arguments and the dispatched `this` capabilities of its originating `fun box` methods. A `this->` that simplifies away under **Expression-produced `this->` and simplification** above does not make concrete type identity depend on its originating `fun box` method's dispatched `this` capability. Each distinct combination of an anonymous type's retained enclosing type arguments and dispatched `this` capabilities of its originating `fun box` methods produces a distinct concrete type with its own runtime type descriptor for `match` and `as` (see [`match` and `as` test runtime type descriptors, never capabilities](#match-and-as-test-runtime-type-descriptors-never-capabilities) and [Substitution of a named equivalent](#substitution-of-a-named-equivalent)).
  - **Singleton `is` identity**: Pony also applies this rule to singleton `is` identity for an anonymous `primitive` (see [An object literal defines an actor, a primitive, or a class](#an-object-literal-defines-an-actor-a-primitive-or-a-class)). Two evaluations of that anonymous `primitive` share one singleton instance (comparing `true` under `is`) when Pony dispatches each originating `fun box` method with the same retained enclosing type arguments and the same `this` capability. Two evaluations produce distinct instances (comparing `false` under `is`) when Pony dispatches any originating `fun box` method with a different `this` capability (such as `ref` versus `val`, or `val` versus `box`; see [`is`, `isnt`, and `digestof` depend on the runtime value, never on static type](#is-isnt-and-digestof-depend-on-the-runtime-value-never-on-static-type)).
  - **Generic anonymous `primitive` lifecycle**: Because its named equivalent is a generic named type, an anonymous `primitive` retaining any enclosing type parameter or any unsimplified enclosing `fun box` `this->` is a generic `primitive`: it cannot declare or inherit `_init` or `_final`, and the runtime does not invoke it during non-generic primitive startup or shutdown.
- **Bare-lambda identity**: Each written bare lambda literal and each non-bare-receiver bare-method partial-application site defines one bare lambda definition (see [Bare functions, bare lambdas, and `addressof` follow C ABI and capability rules](#bare-functions-bare-lambdas-and-addressof-follow-c-abi-and-capability-rules)). A bare lambda (from a bare lambda literal or a non-bare-receiver bare-method partial application) retains at definition time any enclosing type parameters and any unsimplified enclosing `fun box` `this->` viewpoints appearing in its bare method (signature or body) or transitively in the constraints of its retained enclosing type parameters. Those retained enclosing type arguments and dispatched `this` capabilities of its originating `fun box` methods govern bare-lambda subtyping, constructive refutation, bare-element tuple runtime type descriptors, and `builtin` generic instantiations, while bare types keep neither a standalone runtime type identity nor a standalone runtime type descriptor (see [Bare functions, bare lambdas, and `addressof` follow C ABI and capability rules](#bare-functions-bare-lambdas-and-addressof-follow-c-abi-and-capability-rules) and [`match` and `as` test runtime type descriptors, never capabilities](#match-and-as-test-runtime-type-descriptors-never-capabilities)).

In the example below, in `make_id`, Pony propagates `Boxed.make_id`'s `this->` into `{(x) => x}` through the transparent regular lambda type. In `make_reader`, Pony binds written `this->` inside the nested `fun box` regular lambda literal to that lambda's own `apply` receiver, even inside `fun ref`. Writing `this->` in `fun ref` is a compile error:

```pony
interface ReadSelf
  fun box apply(): this->String ref

class Boxed
  fun box make_id(): {(this->String ref): this->String ref} =>
    // Valid: inferred from the expected regular lambda type, so `this->`
    // stays bound to `Boxed.make_id`:
    {(x) => x}

  fun ref make_reader(): ReadSelf ref =>
    // Valid: written `this->` binds to the nested `fun box` lambda's own
    // receiver, even inside `fun ref`:
    {box()(s: String ref = String): this->String ref => s}

  // Compile error: `fun ref` cannot bind written `this->`:
  // fun ref bad(x: this->String ref) => None
```

#### A `recover` expression establishes a lexical isolation boundary

Inside `recover`, code can use sendable outer variables (see [A type is sendable when its capability prevents data races across actors](#a-type-is-sendable-when-its-capability-prevents-data-races-across-actors)), but cannot leak non-sendable aliases of outer locals, parameters, `match` captures, or `this`:

- Using a non-sendable outer variable or `this` as a value (or as the result of `.>`) downgrades it to `tag`. Code cannot reassign a non-sendable outer `var`.
- On a non-sendable outer receiver, code can read sendable fields (never assign fields), call `tag` methods, or call methods whose arguments and return type are all sendable. On incomplete `this` during construction or on `this` in a `class` or `trait` `_final`, the restricted-`this` rules still apply inside `recover`, and in a `class`'s `_final`, Pony downgrades an allowed `Pointer[A]` field read to sendable `Pointer[A] tag` before the `recover` sendability check (see [Incomplete `this` during construction is `tag` except for direct field access](#incomplete-this-during-construction-is-tag-except-for-direct-field-access) and [In a `class` or `trait` `_final`, `this` is `tag` except for direct reads of `primitive` and `Pointer` fields](#in-a-class-or-trait-_final-this-is-tag-except-for-direct-reads-of-primitive-and-pointer-fields)).

When `recover` finishes, Pony resolves any alias modifier (`!`) using the aliasing rules in [Pony rejects `iso` and `trn` initializers in `with` blocks](#pony-rejects-iso-and-trn-initializers-in-with-blocks) (stripping `^` without weakening ephemeral `iso^`, `trn^`, `#send^`, and `#any^`, and weakening non-ephemeral `iso!` to `tag`, `trn!` to `box`, `#send!` to `#share`, and `#any!` to `#alias`). While Pony leaves ephemeral type arguments against non-ephemeral constraints unspecified, Pony also re-checks `recover` results at each instantiation (see [Pony type checks generic types and methods once at definition](#pony-type-checks-generic-types-and-methods-once-at-definition)). Pony then lifts eligible result capabilities as follows:

- `ref` and unaliased `trn` (including `trn^`) lift to `iso^` by default, or convert to any written target (`iso` and `trn` targets become `iso^` and `trn^`).
- `box` and `#read` lift to `val` by default, or convert to `val`, `box`, or `tag`.
- Other capabilities do not lift. `iso^` converts to any target (with `iso` and `trn` targets staying ephemeral). `val` stays `val` or weakens to `box` or `tag`. Unaliased `iso` stays `iso` or weakens to `tag`. `tag`, `#send`, `#share`, `#alias`, and `#any` stay unchanged or weaken to `tag`.
- In a tuple result, at most one element may lift to `iso` or `trn` (and never alongside another lifted element). Multiple elements may lift to `val`. Sendable non-lifted elements may appear alongside a lifted element, while `#alias` and `#any` cannot.

For `&` type constraints and distributed unions of `&` type constraints during `recover` lifting, Pony applies **Universal safety, validity, and subtyping checks** in [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member).

In the example below, `outer` downgrades to `Cell tag` as a value, Pony allows `outer.bump()` because its arguments and return type are sendable, and `local` lifts from `Cell ref` to `Cell iso^`:

```pony
class Cell
  var n: U8 = 0
  fun tag id(): U8 => 1
  fun ref bump(): U8 => n = n + 1

actor Main
  new create(env: Env) =>
    let outer: Cell ref = Cell
    let c: Cell iso = recover iso
      let t: Cell tag = outer
      let k: U8 = outer.bump()
      let local: Cell ref = Cell
      local.n = k + t.id()
      local
    end
```

#### Automatic recovery lifts isolated calls and constructors when only safe values cross the boundary

Pony automatically recovers isolated calls and constructors without an explicit `recover`:

- **Receiver recovery**: On an unaliased non-ephemeral `iso` receiver (calling `ref` or `box`) or `trn` receiver (calling `ref`), Pony temporarily treats the receiver as `ref` when two conditions hold. First, every argument's aliased type must be safe to write into the receiver (sendable for `iso`, and sendable or `trn` for `trn`). Second, any used result must be safe to extract (sendable for `iso`, and sendable or `box` for `trn`). Pony does not recover a `box` call on `trn` because `trn` already satisfies `box`. Pony does not recover aliased receivers (`iso!`, `trn!`) or adapted receivers that are not unaliased `iso` or `trn`.
- **Chaining ephemeral receivers**: On a `.>` chain from `iso^` (to `ref` or `box`) or `trn^` (to `ref`), Pony discards the return value and preserves `iso^` or `trn^` when every argument's aliased type is safe to write into the receiver. Otherwise, Pony weakens the chain to `ref` or `box`. On `.>` from `trn^` to `box`, or from `iso^` or `trn^` to `tag` or `be`, Pony preserves `iso^` or `trn^` without checking arguments.
- **Constructor recovery**: Pony recovers a direct constructor call into a single named target (`class`, `actor`, `primitive`, `struct`, `trait`, or `interface`, directly or through a type alias). Pony does not recover into a union, intersection, tuple, type parameter, or viewpoint. Recovery applies when the constructor's capability can lift to the target capability and every argument's aliased type is safe to write into the target (sendable for `iso`, and sendable or `trn` for `trn` or `val`).

Across all three automatic-recovery rules, for `&` type constraints and distributed unions of `&` type constraints, Pony applies **Universal safety, validity, and subtyping checks** in [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member).

In the example below, Pony automatically recovers `Boxed("hi")` to `Boxed iso`, `b.append("!")` on `iso`, and `t.get_box()` on `trn`:

```pony
class Boxed
  var inner: String ref = String
  new ref create(s: String box) => None
  fun ref append(s: String val) => inner.append(s)
  fun ref get_box(): String box => inner

actor Main
  new create(env: Env) =>
    let b: Boxed iso = Boxed("hi")
    b.append("!")
    let t: Boxed trn = recover trn Boxed("hi") end
    let r: String box = t.get_box()
```

### Actors and behaviours

#### Only sendable values can cross actor boundaries

An actor's default capability is `tag`. Every actor constructor returns `tag`. Inside an actor's constructor and behaviours, `this` has `ref` capability. Actor constructors and behaviours require sendable parameters (see [A type is sendable when its capability prevents data races across actors](#a-type-is-sendable-when-its-capability-prevents-data-races-across-actors)).

#### Each actor runs one message at a time in the order received

Calling an actor constructor or behaviour enqueues a message and returns immediately (the `tag` reference for a constructor, `None` for a behaviour). Each actor runs one message at a time in the order received, without interleaving. Because calling an actor constructor enqueues the creation message before returning the actor reference, every actor finishes construction before running any behaviour message it receives. By contrast, actor `fun` methods run synchronously in the caller without enqueuing a message or requiring sendable parameters.

### Construction and embedded fields

#### Incomplete `this` during construction is `tag` except for direct field access

During construction (in declared field initializers of a `class`, `actor`, `struct`, or actor object literal, and in any constructor body), `this` is incomplete while any field of `this` is not definitely assigned or is consumed. In a non-actor object literal, field initializers run in the enclosing scope, where `this` is the enclosing receiver rather than the literal (see [An object literal is a class that can capture variables](#an-object-literal-is-a-class-that-can-capture-variables)). A partial constructor can exit with an error while `this` is still incomplete (see [Variable state follows statically reachable control-flow paths](#variable-state-follows-statically-reachable-control-flow-paths)). If a partial constructor exits with an error, `_final` does not run on the enclosing object or its `embed` fields.

- **Direct field access on incomplete `this`**: `this` has `ref` capability for direct field access (through `f` or `this.f`, not through a method call on `this`). Code can assign fields of `this`. Code can also call a constructor on an unassigned or consumed field by bare name (such as `f = f.create()`) because Pony uses the field's declared type without reading the field. For a field that is definitely assigned and not consumed, code can read the field or apply `digestof` to it. For a `var` field that is definitely assigned and not consumed, code can apply `addressof` to the field or use its previous value in a destructive read (`let old = (x = new_val)`). Code can also consume a `var` field that is definitely assigned and not consumed when the same assignment expression reassigns that field (such as `x = f(consume x)`). That assignment expression cannot contain an uncaught error point or use the consumed field before reassigning it (see [Every error point is marked where it is written](#every-error-point-is-marked-where-it-is-written) and [Variable state follows statically reachable control-flow paths](#variable-state-follows-statically-reachable-control-flow-paths)).
- **Every other use of incomplete `this`**: `this` has `tag` capability. Code can use `this` in any operation that accepts `tag`, such as calling `fun tag` or `be` methods, comparing `this` with `is` or `isnt`, applying `digestof` to `this`, or passing `this` as a `tag` value. Pony rejects any operation on incomplete `this` that requires a non-`tag` capability.
- **Complete `this`**: While every field is definitely assigned and not consumed, `this` has `ref` capability in classes, actors, and structs regardless of the constructor's capability. Primitives have no fields, so `this` is never incomplete in a primitive and always has `val` capability.

In `Widget` below, `create` calls `tag_helper()` and reads `this.a` while `this` is incomplete. After `create` assigns `b`, `create` calls `setup()`. Calling `setup()` before assigning `b` is a compile error:

```pony
class Widget
  let a: U8
  let b: U8

  new create() =>
    a = 1
    tag_helper()
    // Compile error: `this` is still incomplete (`tag`), so Pony rejects `setup()`:
    // setup()
    b = this.a + 1
    setup()

  fun tag tag_helper() => None
  fun ref setup() => None
```

#### Actor constructors and `iso`, `trn`, and `val` constructors require sendable parameters

Every parameter of a `new iso`, `new trn`, or `new val` constructor on a `class` or `struct` must be sendable so Pony can recover `this` from `ref` to the constructor's capability when construction finishes (see [A type is sendable when its capability prevents data races across actors](#a-type-is-sendable-when-its-capability-prevents-data-races-across-actors)). Every parameter of an `actor` constructor must be sendable because Pony sends the arguments asynchronously in the actor's creation message (see [Only sendable values can cross actor boundaries](#only-sendable-values-can-cross-actor-boundaries)).

#### Pony stores an `embed` field inline and constructs it in place

Pony stores an `embed` field's object inline inside its enclosing `class`, `actor`, `struct`, or object literal (see [Substitution of a named equivalent](#substitution-of-a-named-equivalent) and [An object literal defines an actor, a primitive, or a class](#an-object-literal-defines-an-actor-a-primitive-or-a-class)). Code cannot declare a local variable with `embed`.

- **Type**: After Pony expands type aliases (see [A type alias is a transparent name for its body](#a-type-alias-is-a-transparent-name-for-its-body)), an `embed` field's type must be a non-`tag` `class` or `struct` other than `Pointer` or `NullablePointer`. An `embed` field cannot form a direct or indirect recursive `embed` cycle.
- **Initialization**: Code can assign an `embed` field at most once along any statically reachable path and cannot assign an `embed` field in a loop condition or body (see [Variable state follows statically reachable control-flow paths](#variable-state-follows-statically-reachable-control-flow-paths) and [`break`, `continue`, and iteration rules apply to a loop's condition and body, not its `else` clause](#break-continue-and-iteration-rules-apply-to-a-loops-condition-and-body-not-its-else-clause)). Every value-producing path of an `embed` field's initializer or assignment must end in a direct constructor call or an array literal so Pony constructs the embedded object in place (jumping paths produce no value; see [Jumps produce no value](#jumps-produce-no-value)). Pony checks value-producing paths through the final expression of a sequence (including a parenthesized expression); the `then`, `elseif`, and `else` branches of `if`, `ifdef`, and `iftype`; the case bodies and `else` of `match`; the `break` values and `else` clause of a loop (`while`, `repeat`, or `for`); the body of `with`; the body of `recover`; and the corresponding element of a tuple literal in a tuple assignment. Pony rejects loop bodies, `try` expressions, and any other expression form (including `.>` chains, local variables, and function calls) on a value-producing path of an `embed` field's initializer or assignment.
- **Access and operations**: Reading an `embed` field returns a reference to the inline object under normal field capability and viewpoint rules. Code cannot consume an `embed` field or apply `addressof` to it. Code can apply `digestof` to an `embed` field. Inside a `class`'s `_final`, Pony rejects reading any `embed` field on `this` (directly or nested in an `embed` chain starting at `this`) as a standalone value or applying `digestof` to that field. Inside a `class`'s `_final`, such an `embed` field is valid only as an intermediate step in an allowed direct field-read chain (see [In a `class` or `trait` `_final`, `this` is `tag` except for direct reads of `primitive` and `Pointer` fields](#in-a-class-or-trait-_final-this-is-tag-except-for-direct-reads-of-primitive-and-pointer-fields)).
- **Finalisers**: A `struct` cannot embed a type that has `_final` (directly or through nested `embed` fields). When finalising a constructed `class`, `actor`, or object literal, Pony finalises each `embed` field in declaration order — finishing a field's nested `embed` fields and that field's own `_final` before moving to the next `embed` field — even when the enclosing type has no `_final` (see [Class and actor finalisation order is unspecified except for `embed` fields](#class-and-actor-finalisation-order-is-unspecified-except-for-embed-fields)). When the enclosing type also has `_final`, Pony runs the enclosing type's `_final` after every `embed` field's `_final`. If a partial constructor exits with an error, `_final` does not run on the enclosing object or its `embed` fields.

In `Holder` below, Pony stores `counter` inline and constructs `counter` in place from `Counter(10)`. Initializing `counter` from a function call instead of a direct constructor call is a compile error:

```pony
class Counter
  var count: U64
  new create(start: U64) => count = start

class Holder
  embed counter: Counter
  new create() =>
    counter = Counter(10)

  // Compile error: Pony rejects initializing an `embed` field from a function call:
  // new from_call() =>
  //   counter = make_counter()

  fun tag make_counter(): Counter => Counter(10)
```

### Arithmetic

#### Builtin arithmetic has default, unsafe, partial, and checked operations

Builtin numeric types have four groups of operations:

- **Default operations**: These include `+`, `-`, `*`, `/`, `%`, `%%`, `<<`, `>>`, unary `-`, comparisons `==`, `!=`, `<`, `<=`, `>=`, `>`, their named methods `add`, `sub`, `mul`, `div`, `rem`, `mod`, `shl`, `shr`, `neg`, `eq`, `ne`, `lt`, `le`, `ge`, `gt`, plus `fld`, `divrem`, `clz`, `ctz`, `sqrt`, and numeric conversion methods such as `u8` and `f64`. Integer bitwise operations without unsafe variants (`and`, `or`, `xor`, `not`, `rotl`, `rotr`, `popcount`, `bit_reverse`, `bswap`) exist only as default operations. Default operations always produce a defined result without raising an error, crashing, or causing undefined behavior.
  - Integer `+`, `-`, `*`, and unary `-` wrap in two's complement. For divisor `0`, integer `/`, `%`, `fld`, and `%%` return `0`. For divisor `0`, integer `divrem` returns `(0, 0)`. For the signed minimum value divided by `-1`, `/` and `fld` wrap to the minimum value. For that input, `%` and `%%` return `0`, and `divrem` returns a tuple of the minimum value and `0`. For integer `0`, `clz` and `ctz` return the type's bit width.
  - Shift counts have the unsigned integer type of the same width as the shifted value (for example, `U64` for `U64` and `I64`, and `USize` for `USize` and `ISize`). Runtime integer shifts (`<<`, `>>`) clamp the runtime shift count to one less than the type's bit width. On signed integers, `>>` performs an arithmetic shift. On unsigned integers, `>>` performs a logical shift. On a concrete integer type, an integer literal shift count greater than or equal to the type's bit width is a compile error for both default and unsafe shifts. For platform-sized integers (`USize`, `ISize`, `ULong`, `ILong`), Pony checks integer literal shift counts against the smallest width across the active data models (see [Platform-sized integer width follows the active data models](#platform-sized-integer-width-follows-the-active-data-models)). On a type parameter, Pony does not require a compile-time literal shift-count check; shifts clamp at runtime for default shifts and follow runtime undefined-behavior rules for unsafe shifts. Later compiler passes may still reject other constant-folded shift counts against the target platform's width (see [Type checking is platform-independent](#type-checking-is-platform-independent)).
  - Default floating-point arithmetic operations follow IEEE-754. Default floating-point comparisons (`==`, `!=`, `<`, `<=`, `>=`, `>`) are ordered: every comparison with `NaN`, including `!=`, returns `false`. Floating-point `%` (`rem`) computes the truncated remainder with the sign of the dividend. Floating-point `fld` and `%%` (`mod`) compute floored division and the modulo with the sign of the divisor. For negative inputs, `sqrt` returns `NaN`.
  - Conversions from floating-point types to integer types saturate. In-range values truncate toward zero. These conversions map `NaN` to `0`, and clamp out-of-range values to the target type's minimum or maximum. When narrowing, integer-to-integer conversions truncate. At equal width, they keep the bit pattern. When widening, they sign-extend signed sources and zero-extend unsigned sources. Conversions to floating-point types follow IEEE-754 rounding.
- **Unsafe operations**: These include `+~`, `-~`, `*~`, `/~`, `%~`, `%%~`, `<<~`, `>>~`, unary `-~`, floating-point comparisons `==~`, `!=~`, `<~`, `<=~`, `>=~`, `>~`, the corresponding `*_unsafe` methods such as `add_unsafe`, plus `fld_unsafe`, `divrem_unsafe`, `clz_unsafe`, `ctz_unsafe`, `sqrt_unsafe`, and `*_unsafe` numeric conversion methods such as `u8_unsafe`. Programmers opt into unsafe operations for performance (see [The Pony Philosophy](ENGINEERING.md#the-pony-philosophy)). Unsafe operations can violate Pony's safety and no-crash guarantees when preconditions fail (see [Safety and diagnostics](ENGINEERING.md#safety-and-diagnostics)). Unsafe operations omit shift clamping. They also omit runtime checks for integer division by zero, signed division, remainder, or modulo of the minimum value by `-1`, negative inputs to `sqrt_unsafe`, and `0` inputs to `clz_unsafe` and `ctz_unsafe`. All numeric types have `*_unsafe` conversion methods. Floating-point-to-integer `*_unsafe` conversions omit saturation and `NaN` checks. `F64.f32_unsafe()` omits `NaN` canonicalization and follows IEEE-754 rounding. Widening and same-type floating-point `*_unsafe` conversions, integer-to-integer `*_unsafe` conversions, and integer-to-floating-point `*_unsafe` conversions match the default conversions. For unsafe floating-point operations, the compiler may apply optimizations that do not follow IEEE-754 rules, such as reassociation. Unsafe operations cause undefined behavior in these cases:
  - Integer overflow, integer division, remainder, or modulo with divisor `0`, signed integer division, remainder, or modulo of the minimum value by `-1`, or a `0` input to `clz_unsafe` or `ctz_unsafe`.
  - A runtime shift count greater than or equal to the type's bit width, `<<~` shifting out non-zero bits (unsigned) or bits differing from the resulting sign bit (signed), or `>>~` shifting out non-zero bits. As in default shifts, an out-of-range integer literal shift count on a concrete integer type is a compile error.
  - A negative input to `sqrt_unsafe`, an out-of-range or non-finite (`NaN` or infinity) input to a floating-point-to-integer `*_unsafe` conversion, a non-finite input or output in unsafe floating-point arithmetic (`+~`, `-~`, `*~`, `/~`, `%~`, `%%~`, unary `-~`, `fld_unsafe`, `divrem_unsafe`), or a non-finite input in an unsafe floating-point comparison.
- **Partial integer operations**: These include `+?`, `-?`, `*?`, `/?`, `%?`, `%%?`, the corresponding `*_partial` methods `add_partial`, `sub_partial`, `mul_partial`, `div_partial`, `rem_partial`, and `mod_partial`, plus `fld_partial` and `divrem_partial`. Partial integer operations raise an error on overflow, on division, remainder, or modulo with divisor `0`, or on signed division, remainder, or modulo of the minimum value by `-1`. Floating-point types do not have partial operations.
- **Checked integer operations**: These include `addc`, `subc`, `mulc`, `divc`, `remc`, `fldc`, and `modc`. Checked integer operations exist only as methods. They have no infix operators. Each method returns a tuple of the default operation's result and a `Bool`. That `Bool` is `true` on overflow, on division, remainder, or modulo with divisor `0`, or on signed division, remainder, or modulo of the minimum value by `-1`. Floating-point types do not have checked operations.

In the example below, default `+` wraps `U8(255) + 1` to `0`. Unsafe `U8(10) +~ 20` computes `30`. Partial `U8(255) +? 1` raises an error, and the `else` branch produces `99`. Checked `U8(255).addc(1)` returns `(0, true)`. The example prints "0 30 99 0 true":

```pony
actor Main
  new create(env: Env) =>
    let wrapped: U8 = U8(255) + 1
    let unsafe_sum: U8 = U8(10) +~ 20
    let partial_sum: U8 =
      try
        U8(255) +? 1
      else
        99
      end
    (let sum, let overflowed) = U8(255).addc(1)
    env.out.print(wrapped.string() + " " + unsafe_sum.string() + " " +
      partial_sum.string() + " " + sum.string() + " " + overflowed.string())
```

## Implications

An implication describes a consequence of one or more language design principles. When recording an implication, link to each principle you rely on. Explain why the result follows and which principle an alternative would violate.

### Object literal identity

#### An object literal written once is one type

An object literal written once in a trait's code is one type in every type that provides the trait, unless it depends on enclosing type arguments or enclosing `fun box` `this->` viewpoints. The same holds for a regular lambda literal or a non-bare partial application, each of which defines an anonymous type like an object literal (likewise, a bare lambda literal or a non-bare-receiver bare-method partial application written once in a trait's code defines one bare lambda definition per written site across all providers of the trait, subject to retained enclosing type arguments and retained originating `fun box` `this->` capabilities, while a bare-method partial application on a bare receiver yields that bare receiver unchanged; see [Bare functions, bare lambdas, and `addressof` follow C ABI and capability rules](#bare-functions-bare-lambdas-and-addressof-follow-c-abi-and-capability-rules), [A partial application produces a lambda that wraps a target method and its bound arguments](#a-partial-application-produces-a-lambda-that-wraps-a-target-method-and-its-bound-arguments), and [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver)).

This follows from [Inherited code means what it means where it's written](#inherited-code-means-what-it-means-where-its-written), [Substitution of a named equivalent](#substitution-of-a-named-equivalent), [A lambda is an object literal with an apply method](#a-lambda-is-an-object-literal-with-an-apply-method), [A partial application produces a lambda that wraps a target method and its bound arguments](#a-partial-application-produces-a-lambda-that-wraps-a-target-method-and-its-bound-arguments), [Bare functions, bare lambdas, and `addressof` follow C ABI and capability rules](#bare-functions-bare-lambdas-and-addressof-follow-c-abi-and-capability-rules), and [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver). A trait's code means the same thing in every type that provides the trait as it does in the trait. You can swap an object literal, regular lambda literal, or non-bare partial application for the named type it stands for, and a named type declared once is one type. Giving each type that provides the trait a separate concrete type would violate [Inherited code means what it means where it's written](#inherited-code-means-what-it-means-where-its-written) and [Substitution of a named equivalent](#substitution-of-a-named-equivalent). Likewise, each written bare lambda literal or non-bare-receiver bare-method partial-application site defines one bare lambda definition across all providers of the trait (subject to retained enclosing type arguments and retained originating `fun box` `this->` capabilities), and giving each provider a separate bare lambda definition would violate [Inherited code means what it means where it's written](#inherited-code-means-what-it-means-where-its-written) and [Bare functions, bare lambdas, and `addressof` follow C ABI and capability rules](#bare-functions-bare-lambdas-and-addressof-follow-c-abi-and-capability-rules).

When an object literal, regular lambda literal, or non-bare partial application in a trait's code (or any method) mentions enclosing type parameters or retains one or more unsimplified enclosing `fun box` `this->` viewpoints at definition time, it is one concrete type for each combination of retained enclosing type arguments and dispatched `this` capabilities of its originating `fun box` methods. For every type that provides the trait with the same type arguments, calls that dispatch each originating `fun box` method with the same `this` capability use the same concrete type. Dispatching with different `this` capabilities (for example, calling a trait's `fun box` method on `primitive P is T` directly as `val` versus through `T box`) produces distinct concrete types. This follows from [Inherited code means what it means where it's written](#inherited-code-means-what-it-means-where-its-written), [Substitution of a named equivalent](#substitution-of-a-named-equivalent), [A lambda is an object literal with an apply method](#a-lambda-is-an-object-literal-with-an-apply-method), [A partial application produces a lambda that wraps a target method and its bound arguments](#a-partial-application-produces-a-lambda-that-wraps-a-target-method-and-its-bound-arguments), and [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver). By the named-equivalent rules, that object literal, regular lambda literal, or non-bare partial application stands for a generic named type taking those enclosing type parameters and a type parameter for each retained enclosing `fun box` `this->`, and a generic type is one concrete type for each combination of type arguments. Merging distinct combinations of retained enclosing type arguments or dispatched `this` capabilities into one concrete type would violate [Substitution of a named equivalent](#substitution-of-a-named-equivalent), [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver), and [`match` and `as` test runtime type descriptors, never capabilities](#match-and-as-test-runtime-type-descriptors-never-capabilities).

By [An object literal defines an actor, a primitive, or a class](#an-object-literal-defines-an-actor-a-primitive-or-a-class), [`match` and `as` test runtime type descriptors, never capabilities](#match-and-as-test-runtime-type-descriptors-never-capabilities), and the [Identity principle](#is-isnt-and-digestof-depend-on-the-runtime-value-never-on-static-type), each concrete `primitive` type that an object literal, regular lambda literal, or non-bare partial application defines has one instance. Therefore, `is` returns `true` across calls that share the same retained enclosing type arguments and the same dispatched `this` capabilities of that anonymous `primitive`'s originating `fun box` methods, and returns `false` when those arguments or dispatched `this` capabilities differ. Any other object literal, regular lambda literal, or non-bare partial application defines an anonymous `actor` or `class`. Evaluating it allocates a new instance each time, so `is` returns `false` between two calls even within one type. For an anonymous `actor` or `class`, being one concrete type does not affect `is` identity, though distinct concrete types (from different retained enclosing type arguments or different dispatched `this` capabilities of that anonymous type's originating `fun box` methods) still have distinct runtime type descriptors for `match` and `as`.

This prints "true". Both calls evaluate the object literal written once in `T`, so they return the same instance:

```pony
trait T
  fun m(): T val => object val is T end

class C1 is T
  new create() => None

class C2 is T
  new create() => None

actor Main
  new create(env: Env) =>
    env.out.print((C1.m() is C2.m()).string())
```

A lambda works the same way. This prints "true":

```pony
trait L
  fun app(f: {(U64): U64} val): {(U64): U64} val => f
  fun g(): {(U64): U64} val => app({(x) => x + 1})

class D1 is L
  new create() => None

class D2 is L
  new create() => None

actor Main
  new create(env: Env) =>
    env.out.print((D1.g() is D2.g()).string())
```

### Object literal captures

#### Code after an object literal can't use a variable that the literal consumes

If a field initialiser of a non-actor object literal consumes a variable, code after the literal can't use that variable.

The field initialiser of a non-actor object literal runs where the literal is written, by [An object literal is a class that can capture variables](#an-object-literal-is-a-class-that-can-capture-variables). A named class gives the same result, by [Substitution of a named equivalent](#substitution-of-a-named-equivalent). The literal acts like a call to the constructor of that class, with the consumed variable as an argument. Code after the call can't use a consumed argument. (An actor object literal runs its field initialisers asynchronously in `create`, and consumes any outer variable only if an implicit capture consumes it at the literal site.)

`ponyc` reports "can't use a consumed local or field in an expression" at `s.append("after")`:

```pony
actor Sink
  be take(s: String iso) => None

actor Main
  new create(env: Env) =>
    let s: String iso = recover String end
    let o = object
      let sent: None = Sink.take(consume s)
    end
    s.append("after")
```

Without this error, `Main` and the `Sink` would both hold the same `iso` string.

#### A method of an object literal uses its own local, not an outer variable with the same name

A method of an object literal can declare a local or parameter with the same name as a variable outside the literal. In the method, the name means the local or parameter. The literal doesn't capture the outer variable.

A method of a class finds its own locals and parameters, so a class doesn't report the name as undefined. The literal captures a name only where a class reports it as undefined, by [An object literal is a class that can capture variables](#an-object-literal-is-a-class-that-can-capture-variables). By [A lambda is an object literal with an apply method](#a-lambda-is-an-object-literal-with-an-apply-method), this also applies to the parameters of a lambda and the locals in its body. A rule against the local would make the literal different from its class.

This compiles and prints "1 9":

```pony
actor Main
  new create(env: Env) =>
    let t: U8 = 9
    let o = object
      fun get(): U8 =>
        let t: U8 = 1
        t
    end
    env.out.print(o.get().string() + " " + t.string())
```

Without `let t: U8 = 1`, a class reports `t` in `get()` as undefined. Then the literal captures the outer `t`, and `get()` returns 9.

#### Nested object literals and lambdas capture outer variables across arbitrary nesting depth

An object literal or regular lambda captures outer variables across any number of nesting levels. Two forms trigger outward capture from a literal: (1) an unresolved name in the body of a regular lambda, in the body of an object literal's `be` or non-bare `fun`, or in an actor object literal's field initialiser; or (2) a non-`_` explicit capture without a value on a regular lambda (such as `{()(x) => ...}`). A bare `_` explicit capture (`{()(_) => None}`) creates no field and triggers no outward capture (see [A lambda is an object literal with an apply method](#a-lambda-is-an-object-literal-with-an-apply-method)). For either triggering form, Pony walks outward through enclosing scopes until it finds a defining scope or reaches a non-capturing construct:

- **Body of an enclosing regular lambda, body of an enclosing object literal's `be` or non-bare `fun`, or field initialiser of an enclosing actor object literal**: Pony checks that enclosing scope first (and earlier declared fields for an actor object literal's field initialiser). If the name is undefined there, that enclosing literal captures the name outward under this same rule.
- **Enclosing non-actor literal's field initialiser or explicit capture value**: Pony checks locals in scope within that initialiser or capture value, and then checks earlier declared fields or non-`_` explicit captures of that literal (see [An object literal's field initialisers resolve earlier fields before outer variables](#an-object-literals-field-initialisers-resolve-earlier-fields-before-outer-variables)). If the name is still unresolved, Pony continues resolving where that literal is written and adds no captured field to that literal.
- **Non-capturing construct**: A bare lambda (`@{...}`), a bare method (`fun @...`), or a parameter default argument does not capture outer variables or pass outer captures through. Pony checks only bindings accessible inside that construct's own scope and stops: locals declared inside a default argument, and parameters and locals in a bare lambda or bare method. Pony does not yet specify whether an object literal can declare `new` constructors. If an object literal declares a `new` constructor, that constructor does not capture outer variables or pass outer captures through. Pony checks only that constructor's parameters, its locals, and the literal's fields, and stops (each field must still be definitely assigned and unconsumed at the capture evaluation point).

If no reachable enclosing scope defines an accessible binding for the name, Pony rejects the reference unless the literal itself synthesizes `eq` or `ne` for form (1) as described below. If the nearest defining enclosing scope defines a method (including an inherited or synthesized method), a file-level `use` package alias, or another non-variable binding, Pony stops and rejects capturing it, except when the literal itself synthesizes `eq` or `ne` for form (1) as described below.

Conditional synthesis of `eq` or `ne` on an object literal or lambda applies only when the literal has no declared or captured fields, no behaviours, no mutating capability (`ref`, `trn`, or `iso`), and no declared or inherited method of that name. When resolving a triggering `eq` or `ne` (form (1) or form (2)), Pony ignores conditional `eq` and `ne` synthesis on capturing literals while walking outward through reachable enclosing scopes under the rules above (checking only the bindings accessible inside the first non-capturing construct, if any, and stopping there):

- If the nearest defining enclosing scope reached by that walk defines a variable named `eq` or `ne`, conditional `eq` or `ne` synthesis does not block capturing that variable at any capturing literal along the chain. Capturing it gives each such literal a captured field, so none of those literals synthesizes `eq` or `ne`.
- Otherwise (no reachable enclosing scope defines `eq` or `ne`, or the nearest defining enclosing scope reached by that walk defines a non-variable binding), no outer `eq` or `ne` variable is capturable:
  - If the literal has no declared or captured fields, no behaviours, and no mutating capability, that literal is a `primitive` and synthesizes `eq` and `ne` (where not declared or inherited). Those synthesized methods still follow [Compiler-synthesized methods follow the same name-collision rules as written methods](#compiler-synthesized-methods-follow-the-same-name-collision-rules-as-written-methods). If a visible file-level `use` package alias, or a member, parameter, or local of the literal, matches a synthesized `eq` or `ne` ignoring case, Pony still rejects the literal.
  - Otherwise, an unqualified `eq` or `ne` in a non-bare `fun` or regular lambda body of that literal (form (1)) resolves to that literal's own synthesized `eq` or `ne`.
  - An explicit capture such as `{()(eq) => ...}` (form (2)) declares a field, so the literal is not fieldless and does not synthesize `eq` or `ne`. Pony rejects the capture.
  - For an inner literal that does not synthesize `eq` or `ne`, Pony stops at an enclosing fieldless `primitive` literal's synthesized `eq` or `ne` as a blocking method and rejects the capture.

By contrast, synthesized `create`, a lambda's synthesized `apply` (when the lambda omits a method name), `Main`'s synthesized `runtime_override_defaults`, declared or inherited methods, and a named `primitive`'s `eq` and `ne` are never conditional and always block capturing.

Pony evaluates each capturing literal's capture at that literal's own capture evaluation point. For a non-`_` explicit capture without a value, that point is the capture's position in the capture list. For an implicit capture, that point is after the literal's declared field initialisers or explicit captures (or at the literal site before enqueuing `create`, for an actor object literal).

At each capturing literal's capture evaluation point, Pony checks that the variable from the enclosing scope precedes that point in scope, is accessible, is definitely assigned, and is unconsumed. When that variable is a field accessed through `this` (including every captured field passed from an enclosing capturing literal), Pony also checks that `this` is in scope and unconsumed, and that code can read that field through `this` at that point. When that variable is an earlier declared field or non-`_` explicit capture of an enclosing non-actor literal accessed from that enclosing literal's field initialiser or explicit capture value, that variable is not a field of the enclosing `this`. Therefore, for that read, Pony does not require an enclosing `this` to be in scope or unconsumed, and does not check whether code can read fields through that enclosing `this`. Each capturing literal along the chain then captures that variable under Pony's readability, variable-state, capability, and name-collision rules. Pony does not yet specify any anonymous-type field whose resulting field type carries an enclosing `this->`, including fields read through `this` whose adapted types carry `this->` (see [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver)).

A non-actor literal's own field initialiser or explicit capture value (such as `y = expr` or `y: T = expr`) does not trigger implicit capture on that literal. Pony resolves names there under [An object literal's field initialisers resolve earlier fields before outer variables](#an-object-literals-field-initialisers-resolve-earlier-fields-before-outer-variables), and then resolves any remaining name where the literal is written. If that remaining name resolves outward into the body of an enclosing regular lambda, into the body of an enclosing object literal's `be` or non-bare `fun`, or into an enclosing actor object literal's field initialiser, and is undefined there, that enclosing literal captures the name outward under the rules above.

This follows from [An object literal is a class that can capture variables](#an-object-literal-is-a-class-that-can-capture-variables), [An object literal defines an actor, a primitive, or a class](#an-object-literal-defines-an-actor-a-primitive-or-a-class), [A lambda is an object literal with an apply method](#a-lambda-is-an-object-literal-with-an-apply-method), [Substitution of a named equivalent](#substitution-of-a-named-equivalent), [Bare lambdas combine as bare lambda types, not unions](#bare-lambdas-combine-as-bare-lambda-types-not-unions), [Every expression has one defined evaluation order](#every-expression-has-one-defined-evaluation-order), [Variable state follows statically reachable control-flow paths](#variable-state-follows-statically-reachable-control-flow-paths), [A local declared in a sub-expression is visible only in that sub-expression](#a-local-declared-in-a-sub-expression-is-visible-only-in-that-sub-expression), [Visible names in the same namespace cannot match or differ only by case](#visible-names-in-the-same-namespace-cannot-match-or-differ-only-by-case), [Incomplete `this` during construction is `tag` except for direct field access](#incomplete-this-during-construction-is-tag-except-for-direct-field-access), [In a `class` or `trait` `_final`, `this` is `tag` except for direct reads of `primitive` and `Pointer` fields](#in-a-class-or-trait-_final-this-is-tag-except-for-direct-reads-of-primitive-and-pointer-fields), [Compiler-synthesized methods follow the same name-collision rules as written methods](#compiler-synthesized-methods-follow-the-same-name-collision-rules-as-written-methods), [An object literal's field initialisers resolve earlier fields before outer variables](#an-object-literals-field-initialisers-resolve-earlier-fields-before-outer-variables), and type safety and memory safety in [Safety and diagnostics](ENGINEERING.md#safety-and-diagnostics). Applying the object-literal capture rule at every nesting level makes Pony look outward only where the literal's equivalent class or actor reports a name as undefined. In a `be`, non-bare `fun`, regular lambda body, or actor object literal's field initialiser, Pony stops at any binding that equivalent type defines. When the name is undefined there, Pony walks outward and captures through that enclosing literal. For each capturing literal, Pony reads the variable from the enclosing scope at that literal's own capture evaluation point and stores the value in a captured field on that literal's `this`.

Alternatives would violate these principles:

- Rejecting captures beyond one nesting level, or skipping past a method or non-variable binding to capture a shadowed variable, would violate the object-literal, lambda, and named-equivalent principles.
- Letting conditional `eq` or `ne` synthesis block capturing an outer `eq` or `ne`, or rejecting an unqualified `eq` or `ne` in a non-bare `fun` or regular lambda body of a fieldless `primitive` literal (form (1)) when no outer `eq` or `ne` variable is capturable and Pony does not reject the literal for a name collision, would violate the synthesized-methods implication and the object-literal, lambda, and named-equivalent principles. Skipping past synthesized `create`, a lambda's synthesized `apply` (when the lambda omits a method name), `Main`'s synthesized `runtime_override_defaults`, or a named `primitive`'s `eq` or `ne` would violate those same rules.
- Allowing a captured field along the nesting chain to match (ignoring case) a member, parameter, local, or visible file-level `use` package alias on a literal would violate the name-collision principle.
- Checking variable or `this` state at a point other than each capturing literal's own capture evaluation point, or skipping the `this` check when an inner literal reads an intermediate literal's captured field, would violate the evaluation-order, variable-state, incomplete-`this`, and `class` `_final` principles, as well as type safety and memory safety.
- Allowing a bare lambda to capture or pass captures through would violate the bare-lambda principle because a bare lambda has no receiver or captures.
- An object literal stores captures in fields on `this`. Bare methods and default arguments have no value-level `this`, and captured fields start unassigned in a declared `new` constructor on an object literal. Non-actor field initialisers and capture values run once where the literal is written, where outer variables are already in scope. Allowing bare methods, default arguments, or declared `new` constructors on an object literal to capture outer variables or pass outer captures through would violate the object-literal, named-equivalent, variable-state, and incomplete-`this` principles. Adding a captured field for a variable used only in a non-actor literal's own field initialiser or capture value would violate the object-literal, named-equivalent, and earlier-field-initialiser rules.

In the example below, the inner lambda implicitly captures `env` through the outer lambda, and calling `f()` prints "hi":

```pony
actor Main
  new create(env: Env) =>
    let f = {() =>
      let g = {() => env.out.print("hi")}
      g()
    }
    f()
```

### Object literal fields

#### An object literal's field initialisers resolve earlier fields before outer variables

Inside a non-actor object literal's field initialisers and a regular lambda literal's capture values:

- Pony evaluates initialisers and capture values where the literal is written, in declaration order. Inside them, `this` refers to the `this` in scope where the literal is written (when one is in scope), not to the literal itself, and the literal's methods are inaccessible. Written `this->` in a non-actor field initialiser or regular lambda literal capture value resolves outward to the enclosing scope (for written `this->` and unspecified fields or captures carrying an enclosing `this->`, see [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver)).
- Pony resolves each name against locals in scope within that initialiser or capture value. If Pony does not find the name there, Pony checks earlier declared fields of the literal (or earlier non-`_` explicit captures of the lambda), and then resolves the name in the enclosing scope. Because the current and later fields or captures are not yet defined and the literal's methods are inaccessible, Pony resolves their names in the enclosing scope.
- During initialisation, Pony checks each earlier declared field or non-`_` explicit capture as in a constructor of the new literal (`ref` receiver capability):
  - That earlier field or capture keeps its field type, is readable, and (if `var`) is assignable even on `iso`, `trn`, `val`, `box`, or `tag` literals.
  - It follows Pony's normal field capability, mutability, definite-assignment, single-assignment, and field consume rules. Code can consume an earlier `var` field or non-`_` explicit capture only when the same assignment expression reassigns it, so every earlier field remains assigned and unconsumed when initialisation finishes.
  - Inside a `recover` expression in a later field initialiser or capture value, an earlier declared field or non-`_` explicit capture follows named-class field rules: code can read a sendable earlier field or capture, cannot read a non-sendable earlier field or capture (even as `tag`), and cannot reassign an earlier `var` field or capture.
  - Code cannot apply `addressof` to an earlier `var` field or non-`_` explicit capture in a later field initialiser or capture value, because Pony evaluates field initialisers and capture values before allocating the anonymous object.
  - That earlier field or capture is not a field of the enclosing `this`, so Pony does not viewpoint-adapt it through the enclosing `this`, does not require an enclosing `this` to be in scope or unconsumed, and does not check whether code can read fields through the enclosing `this`.
- A local declared in a field initialiser or capture value stays visible only in that initialiser or capture value. That local collides (ignoring case) with same-scope and enclosing locals in that initialiser or capture value, with `this`, with the literal's fields (declared and captured), with the literal's methods (including inherited and synthesized methods), and with visible file-level `use` package aliases. It does not collide with other names outside the literal.

On an `iso`, `trn`, or `val` non-actor object literal (or regular lambda literal), every declared field, implicit capture, and non-`_` explicit capture must have a sendable type, matching the sendable-parameter rule of `new iso`, `new trn`, and `new val` constructors. A `_` explicit capture creates no field and has no sendable-type requirement (see [A lambda is an object literal with an apply method](#a-lambda-is-an-object-literal-with-an-apply-method)).

On an actor object literal (one that declares or inherits a behaviour), field initialisers run asynchronously in declaration order inside the anonymous actor's `create` constructor, matching a named `actor`. Inside those initialisers, `this` is the incomplete anonymous actor (see [Incomplete `this` during construction is `tag` except for direct field access](#incomplete-this-during-construction-is-tag-except-for-direct-field-access)), and Pony rejects written `this->` (for written `this->` and unspecified fields or captures carrying an enclosing `this->`, see [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver)). Pony still resolves earlier declared fields before outer variables. Pony captures any outer variable that a field initialiser or method references where the literal is written, with a sendable type (matching [Actor constructors and `iso`, `trn`, and `val` constructors require sendable parameters](#actor-constructors-and-iso-trn-and-val-constructors-require-sendable-parameters)). Because the field initialisers run inside the new actor's `create`, declared fields of an actor object literal can have non-sendable types (such as `ref`, `trn`, or `box`). Their initialisers allocate on the new actor's heap and cannot contain uncaught error points (`?`).

This follows from [An object literal is a class that can capture variables](#an-object-literal-is-a-class-that-can-capture-variables), [An object literal defines an actor, a primitive, or a class](#an-object-literal-defines-an-actor-a-primitive-or-a-class), [A lambda is an object literal with an apply method](#a-lambda-is-an-object-literal-with-an-apply-method), [Substitution of a named equivalent](#substitution-of-a-named-equivalent), [Every expression has one defined evaluation order](#every-expression-has-one-defined-evaluation-order), [Every error point is marked where it is written](#every-error-point-is-marked-where-it-is-written), [Variable state follows statically reachable control-flow paths](#variable-state-follows-statically-reachable-control-flow-paths), [A local declared in a sub-expression is visible only in that sub-expression](#a-local-declared-in-a-sub-expression-is-visible-only-in-that-sub-expression), [Visible names in the same namespace cannot match or differ only by case](#visible-names-in-the-same-namespace-cannot-match-or-differ-only-by-case), [Incomplete `this` during construction is `tag` except for direct field access](#incomplete-this-during-construction-is-tag-except-for-direct-field-access), [In a `class` or `trait` `_final`, `this` is `tag` except for direct reads of `primitive` and `Pointer` fields](#in-a-class-or-trait-_final-this-is-tag-except-for-direct-reads-of-primitive-and-pointer-fields), [Actor constructors and `iso`, `trn`, and `val` constructors require sendable parameters](#actor-constructors-and-iso-trn-and-val-constructors-require-sendable-parameters), [Only sendable values can cross actor boundaries](#only-sendable-values-can-cross-actor-boundaries), [Each actor runs one message at a time in the order received](#each-actor-runs-one-message-at-a-time-in-the-order-received), [Compiler-synthesized methods follow the same name-collision rules as written methods](#compiler-synthesized-methods-follow-the-same-name-collision-rules-as-written-methods), [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver), and type safety, memory safety, and no crashes in [Safety and diagnostics](ENGINEERING.md#safety-and-diagnostics). For a non-actor object literal, field initialisers run where the literal is written before the literal exists as a receiver, so `this` refers to the `this` in scope where the literal is written (when one is in scope), written `this->` resolves outward to that enclosing scope, and the literal's methods are inaccessible. An object literal looks outside only where a class reports a name as undefined, and a class defines fields in declaration order. Therefore, references to earlier fields resolve before outer variables, while references to current and later fields resolve outside. Pony checks each resolved earlier field under the new literal's constructor receiver capability (`ref`) and constructor variable-state rules. Because each earlier field or non-`_` explicit capture belongs to the new literal rather than the enclosing `this`, reading it does not trigger field-read restrictions on the enclosing `this` (such as inside a `class`'s `_final` or while the enclosing `this` is incomplete). For `iso`, `trn`, and `val` non-actor literals, declared field initialisers and explicit capture values run where the literal is written rather than inside an isolated constructor body, so declared fields, implicit captures, and non-`_` explicit captures act like parameters to their named-equivalent constructors and require sendable types. By contrast, a `_` explicit capture creates no field and requires no parameter. For an actor object literal, running field initialisers asynchronously inside `create` keeps the named-actor mental model and actor heap locality, requires sendable types only on captured outer variables sent into `create`, and forbids uncaught error points in field initialisers because an asynchronous actor constructor cannot raise an error back to the caller. Because those field initialisers run inside `create` (a constructor rather than a `fun box` method), Pony rejects written `this->` in them.

Alternatives would violate these principles:

- Making `this` refer to a non-actor literal in its field initialisers, resolving earlier fields to outer variables, applying the enclosing `this`'s field-read restrictions (such as inside a `class`'s `_final` or while incomplete) to an earlier field or capture, or giving lambda capture values different scoping or evaluation order would violate the object-literal, named-equivalent, lambda, evaluation-order, incomplete-`this`, and `class` `_final` principles.
- Binding written `this->` in a non-actor field initialiser or regular lambda literal capture value to the literal itself, or accepting written `this->` inside an actor object-literal field initialiser, would violate [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver) and [Substitution of a named equivalent](#substitution-of-a-named-equivalent).
- Running actor object-literal field initialisers synchronously in the creating actor, or allowing uncaught error points in them, would violate the named-equivalent, error-point, and actor execution principles as well as actor heap locality.
- Allowing a later initialiser to violate definite-assignment, single-assignment, or field consume rules on an earlier field (including consuming an earlier `var` field or non-`_` explicit capture without reassigning it in the same assignment expression) would violate the variable-state and incomplete-`this` principles, as well as type and memory safety.
- Applying local `recover` rules instead of named-class field `recover` rules to an earlier field or capture would violate the object-literal and named-equivalent principles.
- Allowing `addressof` on an earlier `var` field or capture before Pony allocates a non-actor anonymous object would take the address of a temporary slot that dangles after initialisation, violating memory safety and no crashes.
- Allowing non-sendable declared fields, implicit captures, or non-`_` explicit captures on an `iso`, `trn`, or `val` non-actor literal, or non-sendable captures on an actor literal, would violate the named-equivalent, constructor-parameter-sendability, and actor-boundary principles, as well as type and memory safety.
- Letting a local declared in a field initialiser or capture value leak past that initialiser or capture value would violate sub-expression scoping. Accepting a local that matches (ignoring case) a same-scope or enclosing local in that initialiser or capture value, `this`, a visible file-level `use` package alias, or a member (including a synthesized method) of the literal would violate the name-collision and synthesized-methods rules.

In the example below, Pony resolves `a` in `b`'s initialiser to the literal's own earlier field `a` (`1`), not the outer `a` (`7`), so `o.b` is `2` and the program prints "2":

```pony
actor Main
  new create(env: Env) =>
    let a: U8 = 7
    let o = object
      let a: U8 = 1
      let b: U8 = a + 1
    end
    env.out.print(o.b.string())
```

#### An object literal supports `embed` fields inline

An object literal can declare initialised `embed` fields under the same rules as its named equivalent (`class` or `actor`). Pony constructs each embedded `class` or `struct` inline inside the anonymous type's storage:

- **Non-actor object literal**: Pony evaluates each `embed` field's initialiser where the literal is written, in declaration order alongside other declared field initialisers and before implicit captures, following [An object literal's field initialisers resolve earlier fields before outer variables](#an-object-literals-field-initialisers-resolve-earlier-fields-before-outer-variables). On an `object iso`, `object trn`, or `object val`, each `embed` field's declared type must be sendable (`iso` or `val`, since an `embed` field cannot be `tag`), matching `let` and `var` fields on `iso`, `trn`, and `val` object literals.
- **Actor object literal**: Pony evaluates each `embed` field's initialiser asynchronously inside the anonymous actor's `create` constructor, on the new actor's heap, in declaration order alongside the actor literal's other declared field initialisers. Pony captures any outer variable that the initialiser references where the literal is written, with a sendable type. Because Pony constructs the `embed` field inside the new actor's `create`, its declared type can be non-sendable (such as `ref`), and its initialiser cannot contain uncaught error points (`?`).

This follows from [An object literal is a class that can capture variables](#an-object-literal-is-a-class-that-can-capture-variables), [An object literal defines an actor, a primitive, or a class](#an-object-literal-defines-an-actor-a-primitive-or-a-class), [Substitution of a named equivalent](#substitution-of-a-named-equivalent), [Every expression has one defined evaluation order](#every-expression-has-one-defined-evaluation-order), [Every error point is marked where it is written](#every-error-point-is-marked-where-it-is-written), [Incomplete `this` during construction is `tag` except for direct field access](#incomplete-this-during-construction-is-tag-except-for-direct-field-access), [Actor constructors and `iso`, `trn`, and `val` constructors require sendable parameters](#actor-constructors-and-iso-trn-and-val-constructors-require-sendable-parameters), [Only sendable values can cross actor boundaries](#only-sendable-values-can-cross-actor-boundaries), [Each actor runs one message at a time in the order received](#each-actor-runs-one-message-at-a-time-in-the-order-received), [Pony stores an `embed` field inline and constructs it in place](#pony-stores-an-embed-field-inline-and-constructs-it-in-place), [An object literal's field initialisers resolve earlier fields before outer variables](#an-object-literals-field-initialisers-resolve-earlier-fields-before-outer-variables), and type safety and memory safety in [Safety and diagnostics](ENGINEERING.md#safety-and-diagnostics). A non-actor object literal stands for a named `class`, and an actor object literal stands for a named `actor`. Both support inline `embed` fields initialised in declaration order alongside their other fields. On an `iso`, `trn`, or `val` non-actor object literal, field initialisers run where the literal is written rather than inside an isolated constructor body, so requiring sendable (`iso` or `val`) `embed` field types prevents non-sendable references from entering or escaping the literal. On an actor object literal, constructing `embed` fields asynchronously inside `create` preserves actor heap locality, matches a named `actor`, and forbids uncaught error points because an asynchronous actor constructor cannot raise an error back to the caller.

Rejecting `embed` fields in an object literal, or heap-allocating them instead of storing them inline, would violate the object-literal, named-equivalent, and `embed` principles on behavior and performance. Running `embed` initialisers out of declaration order would violate the evaluation-order principle. Allowing non-sendable `embed` fields on `object iso`, `object trn`, or `object val`, allowing uncaught error points in an actor literal's `embed` initialiser, or constructing an actor literal's `embed` field synchronously on the creating actor's thread would violate the named-equivalent, error-point, constructor-parameter-sendability, and actor-boundary and actor-execution principles, as well as type and memory safety.

In the example below, `o` embeds `Counter` inline and the program prints "1":

```pony
class Counter
  var n: U64 = 1

actor Main
  new create(env: Env) =>
    let o = object
      embed c: Counter = Counter
    end
    env.out.print(o.c.n.string())
```

### Literals

#### A literal typed by a trait's type parameter isn't checked against each type argument

A numeric literal in a trait's default method whose type is the trait's type parameter is checked once, in the trait, against the parameter's constraint. A type that provides the trait with a narrower type argument runs the same code, so a literal out of range for that argument isn't an error. Its value wraps, as it does in a generic function called with that type argument.

This follows from [Inherited code means what it means where it's written](#inherited-code-means-what-it-means-where-its-written). A trait's code means the same thing in every type that provides the trait as it does in the trait, and if it compiles in the trait, it compiles in every type that provides the trait. In the trait, `A` can be `U64`, so `300` is a valid literal there.

This prints "44 300 44":

```pony
trait T[A: (Real[A] val & Number)]
  fun f(): A => 300

class C is T[U8]
  new create() => None

class D is T[U64]
  new create() => None

primitive G
  fun g[A: (Real[A] val & Number)](): A => 300

actor Main
  new create(env: Env) =>
    env.out.print(C.f().string() + " " + D.f().string() + " " + G.g[U8]().string())
```

#### Platform-sized integer literals must fit the smallest supported width unless inside an enclosing `ifdef`

When an untyped integer literal resolves to a platform-sized integer type (`USize`, `ISize`, `ULong`, or `ILong`, such as `let x: USize = 4294967296` or `USize(4294967296)`), Pony checks its range against the smallest width that type has across the active data models (`ilp32`, `llp64`, `lp64`) for that expression. Without an enclosing `ifdef` data-model guard, that smallest width is 32 bits.

This follows from [Type checking is platform-independent](#type-checking-is-platform-independent), [Platform-sized integer width follows the active data models](#platform-sized-integer-width-follows-the-active-data-models), and [The Pony Philosophy](ENGINEERING.md#the-pony-philosophy) (Correctness). Checking every `ifdef` branch on every build platform using only the written data-model `ifdef` conditions preserves platform-independent type checking, because every build platform accepts or rejects the same program. Checking a literal against the build platform's width would violate platform-independent type checking. For example, `let x: USize = 4294967296` would compile on 64-bit platforms and fail on 32-bit platforms. Checking against 64 bits or skipping range checks would violate Correctness by silently wrapping out-of-range literals of concrete platform-sized integer types on platforms where the type is 32 bits wide (`ilp32` for all four types, and `llp64` for `ULong` and `ILong`).

In the example below, `big_usize` compiles because Pony selects the `ifdef not ilp32` branch only on `llp64` and `lp64` platforms, where `USize` is 64 bits. Inside `ifdef not ilp32`, `ULong` is still 32 bits on `llp64`, so `big_ulong` requires `ifdef lp64`. A `4294967296` with type `USize` outside an enclosing `ifdef` is a compile error:

```pony
actor Main
  new create(env: Env) =>
    // Compile error: exceeds 32-bit `USize` width without an enclosing `ifdef`:
    // let bad_usize: USize = 4294967296
    ifdef not ilp32 then
      let big_usize: USize = 4294967296
      // Compile error: `ULong` is 32 bits on `llp64`:
      // let bad_ulong: ULong = 4294967296
      env.out.print(big_usize.string())
    end
    ifdef lp64 then
      let big_ulong: ULong = 4294967296
      env.out.print(big_ulong.string())
    end
```

### Structs

#### A struct can take a trait's default method only if the method uses `this` only to call methods on it or to compare it

A struct that provides a trait can take a default method whose body uses `this` only as the receiver of a call, or compares it with `is`, `isnt`, or `digestof`. The value of a chain on `this`, such as `this.>g()`, counts as `this`. A local bound to `this`, `let` or `var`, holds the struct as a value of the trait's type, so binding `this` to a local is a use the struct can't make. A body that uses `this` any other way can't be taken by a struct: one that returns it, stores it, passes it as an argument, or partially applies a method on it (`this~g()`). The struct has to define that method itself.

This follows from [Inherited code means what it means where it's written](#inherited-code-means-what-it-means-where-its-written), [A local method declaration overrides inherited default bodies](#a-local-method-declaration-overrides-inherited-default-bodies), the [`let` and `var` principle](#let-and-var-locals-differ-only-in-rebinding), [Values of `struct` and bare types carry no per-value runtime type information](#values-of-struct-and-bare-types-carry-no-per-value-runtime-type-information), and the [Identity principle](#is-isnt-and-digestof-depend-on-the-runtime-value-never-on-static-type). A trait's code means the same thing in every type that provides the trait as it does in the trait, where `this` is a value of the trait's type. A struct is not a subtype of the traits it provides, so a struct value can't be a value of the trait's type. Defining the method locally on the struct discards the trait's default body instead of inheriting it. A local bound to `this` is a value of the trait's type: a `var` has to be, since it can be assigned any value of the trait, and by the `let` and `var` principle a `let` has the same type. Calling a method on `this` or comparing its identity doesn't need it to be one. Every other use does.

This compiles and prints "n true":

```pony
trait T
  fun n(): String => "n"
  fun f(): String =>
    this.n() + " " + (this is this).string()

struct S is T
  new create() => None

actor Main
  new create(env: Env) => env.out.print(S.f())
```

This is rejected with "a struct can't inherit a method that uses 'this' as a value":

```pony
trait T
  fun g(): U8 => 7
  fun ref f(): U8 =>
    let l = this~g()
    l()

struct S is T
  new create() => None

actor Main
  new create(env: Env) => env.out.print(S.f().string())
```

### `iftype`

#### A value from an `iftype` branch keeps its narrowed type, the same as a `match` case

Inside `iftype A <: B then ... end`, a value of type `A` leaves the `then` branch with a valid narrowed Pony type, or with unnarrowed `A` when Pony cannot form a valid narrowed type outside the `iftype`. However, deriving the outside type finishes as `indeterminate` if any of four checks finishes as `indeterminate`: resolving a narrowed `&` type constraint or distributed-union branch, validating a constrained generic type argument (such as `Equatable[A] val`), validating a leaving named type's or viewpoint's type arguments, or checking a candidate provided type during widening. In those cases, Pony does not fall back to unnarrowed `A`, widen past the type, or skip that provided type. When the branches cannot form a valid combined type (including when deriving an outside type finishes as `indeterminate`) or the combined branch type does not satisfy an expected type, Pony checks each non-jumping branch against that expected type. When a lambda, object literal, or partial application leaves `then`, it carries its narrowed capture and signature types, just as one leaving a `match` case carries the matched type. If a capture's type depends on `B` and Pony cannot form a valid narrowed capture type outside the `iftype` (or deriving it finishes as `indeterminate`), Pony rejects the lambda, object literal, or partial application rather than falling back to unnarrowed `A`. Pony does not yet specify any declared field or capture (including a typed non-`_` capture) inside an `iftype` expression branch when its derived outside field type carries an enclosing `this->` (see [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver)). Inside lambdas and object literals in `then`, Pony expands transparent type aliases that refer to `A`. Pony also infers partial-application method type arguments from narrowed values. Because `A` stays unnarrowed outside the `iftype`, Pony rejects forms inside a lambda or object literal that require `A` to satisfy `B` in a nominal generic type argument (such as `Array[A]` or a constrained generic type `Holder[A]`), in a provides list, or as a static receiver.

This follows from [Pony derives a valid Pony type for values leaving an `iftype` branch](#pony-derives-a-valid-pony-type-for-values-leaving-an-iftype-branch), [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member), [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors), [Pony does not have flow typing](#pony-does-not-have-flow-typing), [Substitution of a named equivalent](#substitution-of-a-named-equivalent), [A lambda is an object literal with an apply method](#a-lambda-is-an-object-literal-with-an-apply-method), [A partial application produces a lambda that wraps a target method and its bound arguments](#a-partial-application-produces-a-lambda-that-wraps-a-target-method-and-its-bound-arguments), [Contextual type inference is local and flows from expected types](#contextual-type-inference-is-local-and-flows-from-expected-types), [Call-site type arguments are inferred locally from call arguments](#call-site-type-arguments-are-inferred-locally-from-call-arguments), [A type alias is a transparent name for its body](#a-type-alias-is-a-transparent-name-for-its-body), [Type arguments of nominal generic types are invariant](#type-arguments-of-nominal-generic-types-are-invariant), [Pony type checks generic types and methods once at definition](#pony-type-checks-generic-types-and-methods-once-at-definition), and type safety in [Safety and diagnostics](ENGINEERING.md#safety-and-diagnostics). Because Pony keeps `A` unnarrowed outside `then` while deriving valid narrowed types for leaving values (see [Pony derives a valid Pony type for values leaving an `iftype` branch](#pony-derives-a-valid-pony-type-for-values-leaving-an-iftype-branch)), every leaving lambda, object literal, or partial application captures values at valid outside types. Each leaving literal therefore has an equivalent named type outside the `iftype` that type checks for every valid instantiation of `A`. Allowing a capture whose type depends on `B` to fall back to unnarrowed `A`, or leaving `A` narrowed outside `then`, would violate the flow-typing, named-equivalent, and once-at-definition principles (and type safety when a caller instantiates `A` with a type that fails `B`). Likewise, falling back to unnarrowed `A`, widening past a leaving type, skipping a candidate provided type, or silently dropping a narrowed `&` type constraint or distributed-union branch when any of those checks finishes as `indeterminate` would violate [Pony derives a valid Pony type for values leaving an `iftype` branch](#pony-derives-a-valid-pony-type-for-values-leaving-an-iftype-branch), [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member), and [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors) by suppressing an `indeterminate` compile error, discarding a potentially satisfiable branch, or producing the wrong outside type. Accepting forms inside a lambda or object literal that require `A <: B` in nominal generic type arguments, provides lists, or static receivers would violate those same principles.

In the example below, the first lambda captures `a` as `Bar val`, not as the unnarrowed type parameter `A`. Its equivalent named type takes `Bar val`, so `g` has a valid type for every `A`, including types that are not `Bar`:

```pony
interface val Bar
  fun bar(): String

primitive P
  fun f[A: Any val](a: A): String =>
    let g = iftype A <: Bar then
      {(): String => a.bar()} val
    else
      {(): String => "no"} val
    end
    g()
```

#### An untyped literal in an `iftype` branch unifies with the types the other branches produce outside the `iftype`

When one branch of an `iftype` produces an untyped literal and another branch produces a non-literal value, Pony unifies the literal with the type that other branch produces outside the `iftype`. This works the same way `if` unifies a literal with its other branch. Inside `elseif` and `else`, the failed condition does not narrow a type parameter. The `then` branch's narrowing does not apply in `elseif` or `else`.

This follows from [Pony does not have flow typing](#pony-does-not-have-flow-typing), [Pony derives a valid Pony type for values leaving an `iftype` branch](#pony-derives-a-valid-pony-type-for-values-leaving-an-iftype-branch), and [A value from an `iftype` branch keeps its narrowed type, the same as a `match` case](#a-value-from-an-iftype-branch-keeps-its-narrowed-type-the-same-as-a-match-case). For `iftype A <: B`, typing an `else` literal as `A` under the `then` branch's bound `A <: B` violates [Pony does not have flow typing](#pony-does-not-have-flow-typing) by applying `A <: B` outside `then`. Typing the literal as `A` under that bound is also unsound when a caller instantiates `A` with a type that fails `A <: B`. For example, checking `1.5` as `A` under `A <: F32` builds a float literal as a `U8` when a caller instantiates `A` as `U8`. Typing an `else` literal using the remaining members of `A`'s constraint also violates [Pony does not have flow typing](#pony-does-not-have-flow-typing), because Pony has no negative subtype constraints.

In `P.f` below, `a` leaves the `then` branch with the narrowed type `U8`, so `250 + 10` in `else` unifies as `U8`. `P.f[U16](0)` takes the `else` branch and returns `"4"`:

```pony
primitive P
  fun f[A: (U8 | U16)](a: A): String =>
    (iftype A <: U8 then a else 250 + 10 end).string()
```

In `Q.f` below, `a` leaves the `then` branch with the narrowed type `F32`, so `1.5` in `else` unifies as `F32`. Because `F32` is not a subtype of the unnarrowed return type `A`, and checking the `else` branch directly against unnarrowed `A: (U8 | F32)` under per-branch expected-type checking also fails (because `A` can be `U8`), Pony rejects `Q.f`:

```pony
primitive Q
  fun f[A: (U8 | F32)](a: A): A =>
    iftype A <: F32 then a else 1.5 end
```

#### Static safety checks apply across every reachable `iftype` specialization and unguarded method

When a call targets a method with `iftype` specializations, Pony applies `_final`, consumed-field, and pre-instantiation `\noalloc\` checks to every statically reachable specialization and, when reachable, the unguarded method. Pony skips any specialization whose guard evaluates to `false`, and skips all later specializations and the unguarded method after a guard evaluates to `true`. Pony reports a compile error if any guard evaluated before a `true` guard evaluates to `indeterminate` (see [Pony evaluates `iftype` clauses using four-valued evaluation and constructive refutation](#pony-evaluates-iftype-clauses-using-four-valued-evaluation-and-constructive-refutation), [Pony selects `iftype` method specializations in declaration order](#pony-selects-iftype-method-specializations-in-declaration-order), and [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors)). For whole-program `\noalloc\` checks, Pony checks the specialization or unguarded method selected for each concrete instantiation and every method it calls.

This follows from [Pony evaluates `iftype` clauses using four-valued evaluation and constructive refutation](#pony-evaluates-iftype-clauses-using-four-valued-evaluation-and-constructive-refutation), [Pony selects `iftype` method specializations in declaration order](#pony-selects-iftype-method-specializations-in-declaration-order), [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors), [`_final` cannot create actors or send messages](#_final-cannot-create-actors-or-send-messages), [A `\noalloc\` method body cannot allocate on the heap, create actors, send messages, call bare lambdas, make direct FFI calls, or reach unverified FFI calls](#a-noalloc-method-body-cannot-allocate-on-the-heap-create-actors-send-messages-call-bare-lambdas-make-direct-ffi-calls-or-reach-unverified-ffi-calls), [Variable state follows statically reachable control-flow paths](#variable-state-follows-statically-reachable-control-flow-paths), and type safety, memory safety, and no crashes in [Safety and diagnostics](ENGINEERING.md#safety-and-diagnostics). Before instantiation, Pony selects `iftype` specializations in declaration order using four-valued `iftype` evaluation (`true`, `false`, `undecided`, or `indeterminate`, reporting a compile error on `indeterminate`). Therefore, every specialization with an `undecided` guard before the first `true` guard, the first specialization with a `true` guard (if any), and the unguarded method (when no guard evaluates to `true`) can run for some valid instantiation. For whole-program `\noalloc\` checks, Pony inspects the concrete specialization selected for each instantiation. Checking only the unguarded method, or skipping an `undecided` specialization before instantiation, would miss a safety violation in a specialization that Pony can select for a concrete instantiation, violating the `_final`, `\noalloc\`, variable-state, and `Safety and diagnostics` principles. Likewise, silently skipping a specialization whose guard evaluates to `indeterminate` (treating `indeterminate` as `false`) would violate [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors) and miss a safety violation in a reachable specialization. Conversely, checking a specialization whose guard evaluates to `false`, or checking a later specialization or unguarded method after a `true` guard, would reject valid calls based on unreachable code, violating [Pony selects `iftype` method specializations in declaration order](#pony-selects-iftype-method-specializations-in-declaration-order).

In the example below, for `Helper.maybe_send[U8](_p)`, Pony selects the `iftype T <: U8` specialization. That specialization sends a message to `Ping`, so Pony rejects `HasFinal._final()`. With `Helper.maybe_send[U16](_p)` instead, Pony skips that specialization, selects the unguarded method, and accepts `HasFinal._final()`:

```pony
actor Ping
  be ping() => None

primitive Helper
  fun maybe_send[T: Any val](p: Ping) iftype T <: U8 => p.ping()
  fun maybe_send[T: Any val](p: Ping) => None

actor HasFinal
  let _p: Ping
  new create(p: Ping) => _p = p
  fun _final() =>
    Helper.maybe_send[U8](_p)
```

#### An earlier overlapping `iftype` specialization in a subtype must satisfy the supertype's specialization or unguarded signature

When a subtype implements or provides a supertype method, an `iftype` specialization in the subtype can appear earlier in declaration order than the subtype's matching specialization or unguarded method. If Pony can select that earlier specialization on the subtype for an instantiation where Pony selects a different specialization or the unguarded method on the supertype, that earlier specialization must satisfy Pony's override rules against the supertype's selected signature. That earlier specialization cannot return a wider type, add partiality (`?`) when the supertype signature is non-partial, drop `\noalloc\` when the supertype signature is `\noalloc\`, or narrow parameter types. A subtype specialization does not need to satisfy Pony's override rules against a different supertype specialization that Pony never selects for any instantiation where Pony selects that subtype specialization. For example, when a subtype inherits a trait's method and its `iftype` specializations unchanged, Pony selects the same specialization on both types. In that case, an earlier specialization does not need to satisfy Pony's override rules against a later specialization. To check an earlier subtype specialization, Pony splits an `or` guard into its individual `or` alternatives and treats a single `L <: R` guard or an `and` guard as one alternative. Either the earlier subtype specialization satisfies Pony's override rules against the supertype's selected signature, or every alternative of its simplified guard satisfies one of two conditions: an earlier unambiguously reachable supertype specialization shadows that alternative, or (when Pony selects a guarded specialization on the supertype) that alternative is disjoint from the supertype's selected specialization guard under [Pony compares `iftype` method specialization guards for override matching and shadowing](#pony-compares-iftype-method-specialization-guards-for-override-matching-and-shadowing). Pony combines those checks symmetrically and propagates `indeterminate` into the override check (see [Pony compares `iftype` method specialization guards for override matching and shadowing](#pony-compares-iftype-method-specialization-guards-for-override-matching-and-shadowing) and [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors)).

This follows from [Pony selects `iftype` method specializations in declaration order](#pony-selects-iftype-method-specializations-in-declaration-order), [Pony compares `iftype` method specialization guards for override matching and shadowing](#pony-compares-iftype-method-specialization-guards-for-override-matching-and-shadowing), [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors), [Order of type declarations, methods, intersections, and unions doesn't change meaning](#order-of-type-declarations-methods-intersections-and-unions-doesnt-change-meaning), [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member), [Which body runs is decided at runtime, but the types are not](#which-body-runs-is-decided-at-runtime-but-the-types-are-not), [A call is typed by the receiver's static type](#a-call-is-typed-by-the-receivers-static-type), [An override may return a narrower type and accept wider ones](#an-override-may-return-a-narrower-type-and-accept-wider-ones), and type safety, memory safety, and no crashes in [Safety and diagnostics](ENGINEERING.md#safety-and-diagnostics). For an instantiation where Pony selects a specialization (or the unguarded method) on the supertype and an earlier specialization in declaration order on the subtype, Pony types a call through the supertype using the supertype's signature. At runtime, dispatch runs the subtype's earlier specialization. Allowing that earlier specialization to return a wider type, add `?`, drop `\noalloc\`, or narrow parameter types violates Pony's override rules and breaks type safety, memory safety, no crashes, or `\noalloc\`. If Pony silently treated an `indeterminate` `&` type-constraint satisfiability check as unsatisfiable, Pony could mark overlapping guards disjoint and skip an unsafe override, violating [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member), [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors), and [Safety and diagnostics](ENGINEERING.md#safety-and-diagnostics). Conversely, if Pony silently treated an `indeterminate` coverage, disjointness, or signature check as `definitely not a subtype`, or stopped before checking remaining sub-checks, Pony would reject valid programs or make compilation depend on declaration order, violating [Order of type declarations, methods, intersections, and unions doesn't change meaning](#order-of-type-declarations-methods-intersections-and-unions-doesnt-change-meaning) and [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors). Changing dispatch to skip the subtype's earlier specialization for calls through the supertype would violate [Which body runs is decided at runtime, but the types are not](#which-body-runs-is-decided-at-runtime-but-the-types-are-not).

In the example below, for `[U8, U16]`, Pony selects `T`'s `iftype M <: U8` specialization on `T` and `C`'s earlier `iftype N <: U16` specialization on `C`. Because `C`'s earlier specialization returns a wider type `(U8 | String)`, Pony rejects `C is T`:

```pony
trait val T
  fun f[M: Any val, N: Any val](m: M, n: N): U8 iftype M <: U8
  fun f[M: Any val, N: Any val](m: M, n: N): (U8 | String)

// Compile error: for `[U8, U16]`, Pony selects `iftype N <: U16` on `C` with wider return type than `T`'s `iftype M <: U8`:
primitive C is T
  fun f[M: Any val, N: Any val](m: M, n: N): (U8 | String) iftype N <: U16 => "oops"
  fun f[M: Any val, N: Any val](m: M, n: N): U8 iftype M <: U8 => 42
  fun f[M: Any val, N: Any val](m: M, n: N): (U8 | String) => "default"
```

### Loop conditions

#### `break` and `continue` in a `while` or `repeat` condition target that construct

Inside a `while` or `repeat` condition, a conditional `break` or `continue` is valid and targets that construct, whether it is at the top level of a method or nested inside another loop construct. An unconditional `break` or `continue` directly as the condition is rejected because it produces no value (not `Bool`). Any outer variable consumed in the condition must be reassigned before the condition ends and before any `break` or `continue`. A valueless `break` enters the `else` clause with every variable in its jump-point definedness and consume state (not the end-of-condition state), and code after the construct gets the state that exits the `else` clause. A `break` with a value skips `else`, leaves every variable in its jump-point state for code after the construct, contributes to that construct's type, and uses that construct's expected type for contextual type inference. A `continue` returns to the start of the condition with the jump-point state and no carried body value.

This follows from [Jumps produce no value](#jumps-produce-no-value), [Expression positions accept any expression of the required type](#expression-positions-accept-any-expression-of-the-required-type), [Variable state follows statically reachable control-flow paths](#variable-state-follows-statically-reachable-control-flow-paths), [Pony inserts an implicit `else None` only when the missing `else` path is statically reachable](#pony-inserts-an-implicit-else-none-only-when-the-missing-else-path-is-statically-reachable), [`break`, `continue`, and iteration rules apply to a loop's condition and body, not its `else` clause](#break-continue-and-iteration-rules-apply-to-a-loops-condition-and-body-not-its-else-clause), [A loop's `else` clause supplies the value when the loop exits without one](#a-loops-else-clause-supplies-the-value-when-the-loop-exits-without-one), and [Contextual type inference is local and flows from expected types](#contextual-type-inference-is-local-and-flows-from-expected-types). Treating the condition as belonging to an enclosing loop construct would violate the first Loops principle above by misdirecting jumps or rejecting them at the top level.

In the example below, `y` is consumed before the `while` construct, and `break` can leave before `y` is reassigned. Because no `else` clause reassigns `y`, code after the `while` cannot use `y`, so `ponyc` rejects this:

```pony
class H
  var keep: String val = ""

  fun ref g(c: Bool) =>
    var y: String iso = recover String .> append("orig") end
    keep = consume y
    while (if c then break end; y = recover String end; false) do
      None
    end
    y.append("-mutated")
```

In the example below, `n = 1` runs the body (`"from-body"`), `n = 2` runs `continue` in the condition and restarts the condition without a carried value, and `n = 3` exits, so `f()` returns `"from-else"`:

```pony
primitive P
  fun f(): String =>
    var n: USize = 0
    while
      n = n + 1
      if n == 2 then continue end
      n == 1
    do
      "from-body"
    else
      "from-else"
    end
```

### Finalisers

#### A trait's default `_final` is checked in the trait, not in each provider

A `_final` method cannot create actors or send messages. When a trait defines a default `_final`, Pony checks it once in the trait, where `this` has that trait's type with `tag` capability. A provider can implement or override any method on a trait to create an actor or send a message. Inside a trait's default `_final`, Pony rejects any call on `this`, just as it rejects calls on other trait or interface values. Pony checks calls on concrete types directly. A provider that needs `_final` to call methods on `this` must define its own `_final`. That local `_final` still follows the `_final` rules for that provider (`class`, `actor`, or `primitive`), so a `class` provider cannot call `fun box` or other methods on `this` that require a non-`tag` capability. Interfaces cannot declare or inherit `_final` because `_final` is a private method (see [Interfaces and traits](#interfaces-and-traits)).

This follows from [Inherited code means what it means where it's written](#inherited-code-means-what-it-means-where-its-written), [`_final` cannot create actors or send messages](#_final-cannot-create-actors-or-send-messages), [In a `class` or `trait` `_final`, `this` is `tag` except for direct reads of `primitive` and `Pointer` fields](#in-a-class-or-trait-_final-this-is-tag-except-for-direct-reads-of-primitive-and-pointer-fields), [A local method declaration overrides inherited default bodies](#a-local-method-declaration-overrides-inherited-default-bodies), and [Behaviours and functions can subtype each other](#behaviours-and-functions-can-subtype-each-other). If a trait's default `_final` compiles in the trait, no legal implementation or override in a provider can make the `_final` check fail. In particular, a provider can legally override a trait's `fun` with a `be` that sends a message. Checking `this` with `tag` capability ensures that the default body remains valid when a `class` inherits it. A provider that needs `_final` to call methods on `this` (within the capabilities allowed for that provider's `_final`) can define a local `_final` to discard the trait's default body. Checking `_final` only per provider would let a library author ship a trait whose default `_final` fails to compile when a user implements or overrides a called method to create an actor or send a message. Giving `this` `box` capability in a trait's default `_final`, or checking the capability of `this` only per provider, would violate [Inherited code means what it means where it's written](#inherited-code-means-what-it-means-where-its-written) and [In a `class` or `trait` `_final`, `this` is `tag` except for direct reads of `primitive` and `Pointer` fields](#in-a-class-or-trait-_final-this-is-tag-except-for-direct-reads-of-primitive-and-pointer-fields) when a `class` inherits that default body.

Pony rejects `Fu` below at the trait itself, even though `Res.close()` sends nothing and `res()` is `fun tag`, because a provider can legally implement `res()` to create an actor or send a message:

```pony
class Res
  fun close() => None

trait Fu
  fun tag res(): Res box
  fun _final() =>
    res().close()
```

### Object literal and lambda errors

#### Errors in a literal's methods belong to those methods, not the enclosing expression

An error raised inside an object literal's method or a lambda's body (including a bare lambda) belongs to that method or lambda, not to the expression where the literal is written. An error raised in a non-actor object literal's field initialiser or a lambda's capture value belongs to the expression where the literal is written, because those expressions run there. An actor object literal's field initialisers run asynchronously inside the anonymous actor's `create` constructor and cannot be partial (see [An object literal is a class that can capture variables](#an-object-literal-is-a-class-that-can-capture-variables)).

This follows from [Every error point is marked where it is written](#every-error-point-is-marked-where-it-is-written), [Substitution of a named equivalent](#substitution-of-a-named-equivalent), [An object literal is a class that can capture variables](#an-object-literal-is-a-class-that-can-capture-variables), [An object literal defines an actor, a primitive, or a class](#an-object-literal-defines-an-actor-a-primitive-or-a-class), [A lambda is an object literal with an apply method](#a-lambda-is-an-object-literal-with-an-apply-method), and [Bare lambdas combine as bare lambda types, not unions](#bare-lambdas-combine-as-bare-lambda-types-not-unions). Constructing a named class runs only its field initialisers, not its methods, and forming a bare lambda produces a function pointer without calling its body. Constructing a named actor enqueues `create` asynchronously, so an actor constructor cannot raise an error back to the caller. Treating an error point inside a literal's method or lambda body as an error point of the enclosing expression would violate [Substitution of a named equivalent](#substitution-of-a-named-equivalent), because a named class's methods are separate from its constructor call. It would also violate [Every error point is marked where it is written](#every-error-point-is-marked-where-it-is-written), because evaluating the literal cannot raise that error. Allowing partial field initialisers on an actor object literal would violate [Substitution of a named equivalent](#substitution-of-a-named-equivalent) and [Every error point is marked where it is written](#every-error-point-is-marked-where-it-is-written), because an actor's asynchronous `create` constructor cannot be partial.

In the example below, `error` belongs to `g()`, not to the enclosing `try`. Because `x` is consumed only after `P.p()?`, `x` is still available in `else` and Pony accepts this:

```pony
primitive P
  fun p() ? => if false then error end

actor Main
  new create(env: Env) =>
    let x: String iso = recover String end
    try
      P.p()?
      let y: String iso = consume x
      let o = object fun g(): U8 ? => error end
      env.out.print("t")
    else
      env.out.print(x.size().string())
    end
```

### Partial applications

#### Pony rejects `?` on a partial application

Pony rejects `?` on any partial application (such as `r~f()?`). This rule applies when the target method is a function, a bare method (`fun @...`), a constructor, or a behaviour. It applies whether or not the target method is partial. It also applies when the partial application binds every parameter of the target method. Evaluating a partial application produces a lambda (or, for a bare method, a bare lambda on a non-bare receiver or the bare receiver unchanged on a bare receiver) without calling the target method. If the target method is partial, that result is also partial. Callers write `?` when they call that result. Forming the partial application itself cannot raise an error. Pony evaluates the bound argument expressions and receiver expression where the partial application appears (see [Every expression has one defined evaluation order](#every-expression-has-one-defined-evaluation-order)). Any error point inside those sub-expressions belongs to the enclosing expression and keeps its own mark at that error point.

This follows from [Every error point is marked where it is written](#every-error-point-is-marked-where-it-is-written), [Every expression has one defined evaluation order](#every-expression-has-one-defined-evaluation-order), [A partial application produces a lambda that wraps a target method and its bound arguments](#a-partial-application-produces-a-lambda-that-wraps-a-target-method-and-its-bound-arguments), [A lambda is an object literal with an apply method](#a-lambda-is-an-object-literal-with-an-apply-method), [Bare lambdas combine as bare lambda types, not unions](#bare-lambdas-combine-as-bare-lambda-types-not-unions), and [Errors in a literal's methods belong to those methods, not the enclosing expression](#errors-in-a-literals-methods-belong-to-those-methods-not-the-enclosing-expression). Pony evaluates only the bound argument expressions and receiver expression where the partial application appears. Forming the partial application constructs the generated lambda (an object literal whose `apply` method holds the call to the target method and whose captures hold the bound values) or produces a function pointer for a bare method, without evaluating omitted default arguments or calling the target method. Allowing a trailing `?` on `r~f()?` to mark that the result is partial would violate [Every error point is marked where it is written](#every-error-point-is-marked-where-it-is-written). Unlike `?` in a lambda literal (`{() ? => ...}`) or method signature, a trailing `?` on a call-shaped expression (`r.f()?`) is a call-site error mark. If Pony allowed `?` on `r~f()?`, a reader scanning a block would see a call-site error mark where forming the partial application cannot raise an error. Treating `?` on a partial application as an error point of the enclosing expression would violate [Every error point is marked where it is written](#every-error-point-is-marked-where-it-is-written) and [Errors in a literal's methods belong to those methods, not the enclosing expression](#errors-in-a-literals-methods-belong-to-those-methods-not-the-enclosing-expression). The call to the target method runs when a caller calls the resulting lambda or bare type, not when Pony evaluates the partial application.

In the example below, `c~p()` and `c~p(1)` each produce a partial lambda without calling `p`. The calls `k(1)?`, `k0()?`, and `c~p()(1)?` each require `?`. In `c~h(c.p(1)?)`, the bound argument `c.p(1)?` has its own `?` in the enclosing `try`, and `c~h(...)` has no `?`. Pony rejects `c~h()?`, `c~p()?`, `c~p(1)?`, and `c~p()?(1)?` because each has `?` on a partial application:

```pony
class C
  fun h(x: U8) => None
  fun p(x: U8): U8 ? =>
    if x == 0 then error end
    x

actor Main
  new create(env: Env) =>
    let c: C ref = C
    let k = c~p()
    try k(1)? end
    let k0 = c~p(1)
    try k0()? end
    try c~p()(1)? end
    try let k1 = c~h(c.p(1)?) end
    // Compile errors:
    // let bad1 = c~h()?
    // let bad2 = c~p()?
    // let bad3 = c~p(1)?
    // try c~p()?(1)? end
```

### Synthesized methods

#### Compiler-synthesized methods follow the same name-collision rules as written methods

Pony synthesizes default methods in these cases:

- `create` on a declared concrete type (`class`, `actor`, `primitive`, or `struct`) that declares no constructor and no `create` member.
- `eq` on a `primitive` with no declared or inherited `eq` member.
- `ne` on a `primitive` with no declared or inherited `ne` member.
- `runtime_override_defaults` on `Main` when `Main` declares no `runtime_override_defaults` member.
- `create` unconditionally on a user-written object literal's or regular lambda's anonymous type, and `apply` on a user-written regular or bare lambda (or regular or bare lambda type) that has no explicit method name (see [A lambda is an object literal with an apply method](#a-lambda-is-an-object-literal-with-an-apply-method) and [Bare lambdas combine as bare lambda types, not unions](#bare-lambdas-combine-as-bare-lambda-types-not-unions)). A user-written object literal or regular lambda that defines a `primitive` also gets `eq` and `ne` under the rules above (see [An object literal defines an actor, a primitive, or a class](#an-object-literal-defines-an-actor-a-primitive-or-a-class)).

Each synthesized method is a regular member of its type. Once the conditions above trigger synthesis, the synthesized method collides with any visible name in the same namespace that matches its name or differs from it only by case. That includes another member of the type (declared or inherited, except when the synthesized method legally overrides an inherited method under [An override may return a narrower type and accept wider ones](#an-override-may-return-a-narrower-type-and-accept-wider-ones), [Constructors subtype only constructors](#constructors-subtype-only-constructors), and [Behaviours and functions can subtype each other](#behaviours-and-functions-can-subtype-each-other)), a visible file-level `use` package alias, or a parameter or local in a method declared by that type or in a field initializer of that type. Pony rejects the type rather than skipping synthesis.

This follows from [Visible names in the same namespace cannot match or differ only by case](#visible-names-in-the-same-namespace-cannot-match-or-differ-only-by-case), [A lambda is an object literal with an apply method](#a-lambda-is-an-object-literal-with-an-apply-method), and [An object literal defines an actor, a primitive, or a class](#an-object-literal-defines-an-actor-a-primitive-or-a-class). Writing `fun eq(other: P): Bool => this is other` explicitly alongside `fun eQ(other: P): Bool => false`, `use eq = "collections"`, or a parameter `eq: U8` fails as a name collision. Skipping synthesis on a collision would violate [Visible names in the same namespace cannot match or differ only by case](#visible-names-in-the-same-namespace-cannot-match-or-differ-only-by-case) and leave the type without the default method it would otherwise have.

Pony rejects `P` below because its synthesized `eq` collides with `eQ`:

```pony
primitive P
  fun eQ(other: P): Bool => false
```

#### Compiler-invented parameters and locals use hygienic internal names

Pony gives every compiler-invented parameter or local a hygienic internal name rather than a source-level identifier. Even when generated documentation or language-server hover tooltips display a readable name such as `that`, `rto`, or `p1`, that displayed name is not a source-level identifier. Hygienic internal names never collide with declared or inherited members, locals, parameters, or file-level `use` package aliases. Callers cannot pass arguments to compiler-invented parameters using `where` named arguments.

Compiler-invented parameters and locals include:

- The parameter of a `primitive`'s synthesized `eq` or `ne`.
- The parameter of `Main`'s synthesized `runtime_override_defaults`.
- The field and capture parameters of an object literal's or regular lambda's synthesized `create`.
- The parameters of every regular or bare lambda type's method. This covers lambda types that a programmer writes with synthesized `apply` or an explicit method name (such as `{foo(U8): None}` or `@{foo(U8): None}`), and bare lambda types that Pony produces from `addressof` or bare-lambda branch combination.
- Internal temporaries that Pony introduces during desugaring.

User-written parameters and locals inside a regular or bare lambda literal, or in a declared or inherited `eq`, `ne`, `create`, or `runtime_override_defaults` method, follow normal name-collision and `where` named-argument rules. Partial applications keep the target method's user-written parameter names on unbound parameters for `where` named-argument calls. Those unbound user-written parameter names do not collide with `apply` or file-level `use` package aliases, while any unbound compiler-invented target parameter keeps its hygienic internal name and rejects `where` named arguments (see [Pony does not synthesize `create`, `eq`, or `ne` or cause internal name collisions for bare lambdas, `__loc`, and partial applications](#pony-does-not-synthesize-create-eq-or-ne-or-cause-internal-name-collisions-for-bare-lambdas-__loc-and-partial-applications)).

This follows from [Visible names in the same namespace cannot match or differ only by case](#visible-names-in-the-same-namespace-cannot-match-or-differ-only-by-case), [A call is typed by the receiver's static type](#a-call-is-typed-by-the-receivers-static-type), [Bare functions, bare lambdas, and `addressof` follow C ABI and capability rules](#bare-functions-bare-lambdas-and-addressof-follow-c-abi-and-capability-rules), [An object literal is a class that can capture variables](#an-object-literal-is-a-class-that-can-capture-variables), [An object literal defines an actor, a primitive, or a class](#an-object-literal-defines-an-actor-a-primitive-or-a-class), [A lambda is an object literal with an apply method](#a-lambda-is-an-object-literal-with-an-apply-method), [Bare lambdas combine as bare lambda types, not unions](#bare-lambdas-combine-as-bare-lambda-types-not-unions), [A partial application produces a lambda that wraps a target method and its bound arguments](#a-partial-application-produces-a-lambda-that-wraps-a-target-method-and-its-bound-arguments), and No ambiguity, Fully defined semantics, and Minimal impact on other code in [Reading and writing Pony](ENGINEERING.md#reading-and-writing-pony). Under the object-literal, lambda, bare-lambda, and `addressof` principles, Pony generates `create` parameters for object literals and regular lambdas and generates unnamed method parameters for regular and bare lambda types (including bare lambda types formed by `addressof` or bare-lambda branch combination), whereas partial applications wrap a target method's own parameters and calls through a lambda type use that lambda type's static signature rather than the underlying lambda literal's parameter names. Rejecting valid code for a collision with a hygienic internal name would violate [Visible names in the same namespace cannot match or differ only by case](#visible-names-in-the-same-namespace-cannot-match-or-differ-only-by-case) and Minimal impact on other code in [Reading and writing Pony](ENGINEERING.md#reading-and-writing-pony), because the programmer never wrote that name. Allowing callers to pass `where` named arguments to compiler-invented parameters would violate [Visible names in the same namespace cannot match or differ only by case](#visible-names-in-the-same-namespace-cannot-match-or-differ-only-by-case) and No ambiguity and Fully defined semantics in [Reading and writing Pony](ENGINEERING.md#reading-and-writing-pony) by turning hygienic internal names into part of the callable source-level API.

In the example below, `use that = "builtin"`, `use rto = "builtin"`, and `use p1 = "builtin"` compile alongside `Ok`'s synthesized `eq` and `ne`, `Main`'s synthesized `runtime_override_defaults`, and the regular and bare lambda types `f` and `g`. Calls through `f` and `g` use their static lambda types rather than the underlying literals' parameter name `x`. Pony rejects calling `Ok.eq`, `f`, or `g` with `where that = ...`, `where p1 = ...`, or `where x = ...`:

```pony
use that = "builtin"
use rto = "builtin"
use p1 = "builtin"

primitive Ok

actor Main
  new create(env: Env) =>
    let f: {(U8): None} = {(x: U8): None => None}
    let g: @{(U8): None} = @{(x: U8): None => None}
    f(1)
    g(1)
    // Compile errors: callers cannot pass arguments to compiler-invented parameters using `where`:
    // Ok.eq(where that = Ok)
    // f(where p1 = 1)
    // f(where x = 1)
    // g(where p1 = 1)
```

#### Pony does not synthesize `create`, `eq`, or `ne` or cause internal name collisions for bare lambdas, `__loc`, and partial applications

Bare lambdas (`@{...}`), source-location expressions (`__loc`), and partial applications (`r~f(...)`) are not user-written `primitive` declarations, object literals, or regular lambdas:

- **Bare lambdas**: A bare lambda is a receiverless C-compatible function pointer, not an object literal or a `primitive`, so Pony does not synthesize `create`, `eq`, or `ne` on it. Its parameters and locals can have the names `create`, `eq`, or `ne`. The bare lambda does not collide with file-level `use` aliases matching or differing only by case from `create`, `eq`, or `ne`. Its explicit method name, or its synthesized `apply` when it has no explicit method name, still follows the method name-collision rule.
- **`__loc`**: `__loc` evaluates to a `SourceLoc` value and is not a user type declared in the enclosing file. Pony does not synthesize `create`, `eq`, or `ne` on `__loc`. `__loc` (including through a default argument such as `loc: SourceLoc = __loc`) does not collide with file-level `use` aliases such as `eq`, `ne`, `create`, `file`, `line`, `pos`, `type_name`, or `method_name`.
- **Partial applications**: Pony does not synthesize `create`, `eq`, or `ne` on a partial application, even when it has no captured fields. A partial application does not collide with file-level `use` aliases such as `eq`, `ne`, `create`, or `apply`. Its internal capture fields for bound arguments do not expose the target method's parameter names in the generated scope. Its unbound parameters keep the target method's user-written parameter names for `where` named-argument calls on the resulting lambda (or bare type), without colliding with `apply` or the caller file's `use` package aliases. Any unbound compiler-invented target parameter keeps its hygienic internal name and rejects `where` named arguments (see [Compiler-invented parameters and locals use hygienic internal names](#compiler-invented-parameters-and-locals-use-hygienic-internal-names)).

This follows from [Visible names in the same namespace cannot match or differ only by case](#visible-names-in-the-same-namespace-cannot-match-or-differ-only-by-case), [Bare lambdas combine as bare lambda types, not unions](#bare-lambdas-combine-as-bare-lambda-types-not-unions), [A partial application produces a lambda that wraps a target method and its bound arguments](#a-partial-application-produces-a-lambda-that-wraps-a-target-method-and-its-bound-arguments), [An object literal defines an actor, a primitive, or a class](#an-object-literal-defines-an-actor-a-primitive-or-a-class), and [Compiler-synthesized methods follow the same name-collision rules as written methods](#compiler-synthesized-methods-follow-the-same-name-collision-rules-as-written-methods). Those rules limit `create` synthesis to declared concrete types, user-written object literals, and regular lambdas. They limit `eq` and `ne` synthesis to declared `primitive` types and to object literals or regular lambdas that define a `primitive`. Synthesizing `create`, `eq`, or `ne` on a bare lambda would violate the bare-lambda principle because a bare lambda has no receiver. Rejecting `__loc` or a partial application because of internal desugaring names would violate the name-collision principle by creating collisions with names the caller never declared in that namespace. Rejecting a partial application because a target method's unbound parameter name matches or differs only by case from `apply` or a caller file's `use` alias would violate the name-collision principle for the same reason.

In the example below, `use ne = "builtin"` is active in the file while `C.create` and the bare lambda each declare a parameter named `eq`. The partial application `C~create()`, `__loc`, and the bare lambda all compile without name collisions:

```pony
use ne = "builtin"

class C
  new create(eq: U8) => None

actor Main
  new create(env: Env) =>
    let f = C~create()
    let l: SourceLoc = __loc
    let g = @{(eq: U32): U32 => eq}
```

### Exhaustive match

#### An exhaustive `match` has no `else` path for variable state

When a `match` is statically exhaustive — with or without the `\exhaustive\` annotation — no `else` path exists. Writing an `else` clause on an exhaustive `match` is a compile error, and omitting `else` leaves no implicit `else` path. After an exhaustive `match`, Pony merges variable state across only its non-jumping cases. If every case jumps away, the `match` itself jumps away.

This follows from [Pony inserts an implicit `else None` only when the missing `else` path is statically reachable](#pony-inserts-an-implicit-else-none-only-when-the-missing-else-path-is-statically-reachable), [Variable state follows statically reachable control-flow paths](#variable-state-follows-statically-reachable-control-flow-paths), and [Jumps produce no value](#jumps-produce-no-value). Treating an omitted `else` as a reachable path would violate the implicit-`else None` and variable-state principles. Pony forbids writing an `else` clause on an exhaustive `match`, so code cannot assign a local variable or field or restore a consumed `var` local in `else`. If Pony still treated an omitted `else` as reachable, no exhaustive `match` could definitely assign a local variable or field or restore a consumed `var` local.

In the example below, the `match` covers every member of `(U64 | String)`, so no `else` path exists. Because both cases restore `buf` before the next iteration, Pony accepts this:

```pony
actor Main
  new create(env: Env) =>
    var buf: String iso = recover String end
    let items: Array[(U64 | String)] = [as (U64 | String): U64(1); "a"]
    for item in items.values() do
      let old: String val = consume buf
      env.out.print(old)
      match item
      | let n: U64 => buf = recover String .> append(n.string()) end
      | let s: String => buf = recover String .> append(s) end
      end
    end
```

### Evaluation order

#### Pony aliases an infix binary operator's receiver unless the receiver is an unmodified local, parameter, or `this`

Because Pony evaluates an infix binary operator's resolved receiver before its right operand, Pony type checks the call as if it bound the resolved receiver to an anonymous `let` before the right operand and consumed that temporary. Ephemeral capabilities (including ephemeral components of compound types) stay ephemeral. Non-ephemeral capabilities alias: `iso` becomes `tag`, `trn` becomes `box`, `#send` becomes `#share`, `#any` becomes `#alias`, a type parameter `A` becomes `A!` (following the aliasing rules in [Pony rejects `iso` and `trn` initializers in `with` blocks](#pony-rejects-iso-and-trn-initializers-in-with-blocks)), and a viewpoint-adapted type aliases its instantiated capability. While Pony leaves ephemeral type arguments against non-ephemeral constraints unspecified, Pony also re-checks infix binary operator receiver aliasing at each instantiation (see [Pony type checks generic types and methods once at definition](#pony-type-checks-generic-types-and-methods-once-at-definition)). For `&` type constraints and distributed unions of `&` type constraints, Pony applies **Universal safety, validity, and subtyping checks** in [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member).

Pony keeps the unaliased receiver type only when two conditions hold: the resolved receiver (ignoring enclosing parentheses) is a reference to a local variable, parameter, or `this`, and the right operand (including every element of a tuple right operand) does not consume, reassign, or take the address of that local variable, parameter, or `this`. When a receiver aliases (such as a field `b.s` or `b.add`) and its aliased capability does not satisfy the operator method's receiver capability, a caller can use an explicit method call (`b.s.eq("hi")` or `b.add.apply(c)`) or supply an ephemeral value by destructive read or `consume`.

This follows from [Every expression has one defined evaluation order](#every-expression-has-one-defined-evaluation-order), [Pony rejects `iso` and `trn` initializers in `with` blocks](#pony-rejects-iso-and-trn-initializers-in-with-blocks), [Pony type checks generic types and methods once at definition](#pony-type-checks-generic-types-and-methods-once-at-definition), [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member), [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors), and Pony's type and memory safety guarantees (see [Safety and diagnostics](ENGINEERING.md#safety-and-diagnostics)). When Pony evaluates the resolved receiver before the right operand, that value stays live while the right operand runs, so Pony aliases the receiver using Pony's `!` aliasing rules (and runs the temporary instantiation-time re-check while Pony leaves ephemeral type arguments against non-ephemeral constraints unspecified). Treating a non-local receiver (such as a field `b.s` or a field `b.add` implementing `+`) as unaliased would violate type and memory safety because the right operand can overwrite that field by destructive read and mutate or send the previous object while the pending call still refers to it. Treating a local variable, parameter, or `this` as unaliased when the right operand consumes, reassigns, or takes its address would violate type and memory safety for the same reason. If Pony silently dropped an `&` type constraint or distributed-union branch whose satisfiability finishes as `indeterminate`, Pony could treat an `iso` or `trn` receiver as keeping its capability on aliasing, violating [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member), [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors), and type and memory safety. When the right operand does none of those to a local variable, parameter, or `this`, that binding still refers to the same object with the same capability after the right operand runs, so keeping that binding unaliased is safe. In contrast, in explicit method calls (`b.s.eq("hi")`), Pony evaluates arguments before the receiver, so Pony keeps unaliased receiver capabilities on non-local receivers without restricting argument expressions. Under that order, Pony also keeps automatic receiver recovery, `.>` chains, and `this->` signatures valid.

In `Holder` below, replacing `s.eq(...)` with `s == ...` fails because `s` is a field and aliases from `String iso` to `String tag` before the right operand runs. The explicit method call compiles because Pony evaluates the argument before reading `s`:

```pony
class Holder
  var s: String iso = recover String .> append("a") end

  fun ref compare(): Bool =>
    // Pony evaluates the argument before reading `s`, so `s` stays
    // `String iso`; with sendable argument and return types, Pony uses
    // automatic receiver recovery to call `String.eq` (`box` receiver):
    s.eq(
      (let old: String iso = (s = recover String end)
      old.append("b")
      consume old))
```

#### Pony evaluates outer arguments before inner calls in chained calls

In chained calls such as `r.>f(a).>g(b)` or `r.f(a).g(b)`, Pony evaluates outer arguments before inner calls. For `r.>f(a).>g(b)`, Pony evaluates `b`, then `a`, then `r`, then calls `f`, and then calls `g`.

This follows from [Every expression has one defined evaluation order](#every-expression-has-one-defined-evaluation-order). Because `.` and `.>` associate left to right, the receiver of `g(b)` is the inner call `r.>f(a)`. Evaluating `r.>f(a)` before `b` would violate [Every expression has one defined evaluation order](#every-expression-has-one-defined-evaluation-order), because Pony evaluates a method call's provided arguments before its receiver (and omitted callee defaults after the receiver).

In the example below, Pony evaluates `expr_c()` before the inner `f` call, and evaluates each omitted callee default after its call's receiver:

```pony
primitive P
  fun def_b(): U64 => 0
  fun expr_a(): U64 => 0
  fun expr_c(): U64 => 0
  fun make_p(): P => P

  fun f(a: U64, b: U64 = P.def_b()) => None

  fun run() =>
    // `expr_c()`, then `expr_a()`, then `make_p()`,
    // then `P.def_b()` for the inner `f`, then inner `f`,
    // then `P.def_b()` for the outer `f`, then outer `f`:
    make_p().>f(expr_a()).>f(expr_c())
```

### Statically equivalent types

#### Instantiations of a concrete nominal generic type with statically equivalent type arguments share one memory representation and one runtime type identity

By [Type arguments of nominal generic types are invariant](#type-arguments-of-nominal-generic-types-are-invariant) and [Statically equivalent types share one memory representation and unify in runtime type identity and descriptors](#statically-equivalent-types-share-one-memory-representation-and-unify-in-runtime-type-identity-and-descriptors), two instantiations of the same nominal generic type (`class`, `actor`, `primitive`, `struct`, or `trait`) are statically equivalent if and only if they have the same capability and ephemerality and statically equivalent type arguments. Two instantiations of a generic interface can be statically equivalent even when their type arguments are not statically equivalent.

Instantiations of a nominal generic type with statically equivalent type arguments and the same capability and ephemerality share one memory representation. For a concrete nominal generic type (`class`, `actor`, `primitive`, or `struct`), those statically equivalent instantiations also share one runtime type identity. (A generic `trait` is a standalone polymorphic type with neither a runtime type identity nor a runtime type descriptor of its own; Pony unifies statically equivalent generic `trait` instantiations inside concrete generic type arguments under [`match` and `as` test runtime type descriptors, never capabilities](#match-and-as-test-runtime-type-descriptors-never-capabilities).) A program can pass a value of one instantiation as the other without conversion. For a concrete nominal generic type, Pony uses that shared runtime type identity in runtime type checks such as `match` and `as` and in polymorphic identity operations (`is`, `isnt`, and `digestof`). For a generic `struct`, Pony uses that shared runtime type identity statically on standalone values (and `struct` elements of standalone tuples) in `match` and `as`, and at runtime through a containing type whose values carry per-value runtime type information (see [`match` and `as` test runtime type descriptors, never capabilities](#match-and-as-test-runtime-type-descriptors-never-capabilities)). Those rules also apply to instantiations of any concrete nominal generic type whose type arguments are tuples containing bare elements (such as `Box[(@{(): None}, U8)]` for a generic class `Box[T]`) and to instantiations of the concrete `builtin` generic types that accept direct bare type arguments (`Array[A]`, `Pointer[A]`, `ArrayKeys[A, B]`, `ArrayValues[A, B]`, and `ArrayPairs[A, B]`) when their bare types are statically equivalent. Statically equivalent instantiations of `Pointer` or `NullablePointer` share concrete pointer type identity for `is` (both directly and inside tuples held under a polymorphic static type, such as a union of tuples). For a generic `primitive`, statically equivalent instantiations also share one singleton object. Comparing values of those instantiations with `is` returns `true`. With a generic class `Box[T]` that has a field of type `T`, traits or interfaces `T1` and `T2` and an empty interface `Empty` with the same capability and ephemerality, and structurally identical interfaces `E1` and `E2` with the same capability and ephemerality, a program can:

- Match or pass a `Box[T1]` as `Box[(T1 & Empty)]`.
- Match or pass a `Box[(T1 & T2)]` as `Box[(T2 & T1)]`.
- Match or pass a `Box[(U8 | None)]` as `Box[(None | U8)]`.
- Match or pass a `Box[E1]` as `Box[E2]`.

This follows from [Statically equivalent types share one memory representation and unify in runtime type identity and descriptors](#statically-equivalent-types-share-one-memory-representation-and-unify-in-runtime-type-identity-and-descriptors), [`match` and `as` test runtime type descriptors, never capabilities](#match-and-as-test-runtime-type-descriptors-never-capabilities), [Static `match` exhaustiveness comes from unguarded type-covering cases](#static-match-exhaustiveness-comes-from-unguarded-type-covering-cases), [Bare functions, bare lambdas, and `addressof` follow C ABI and capability rules](#bare-functions-bare-lambdas-and-addressof-follow-c-abi-and-capability-rules), [Type arguments of nominal generic types are invariant](#type-arguments-of-nominal-generic-types-are-invariant), [Type parameter constraints and `iftype` conditions require exact capability matching](#type-parameter-constraints-and-iftype-conditions-require-exact-capability-matching), [An intersection type combines traits and interfaces with the same capability and ephemerality](#an-intersection-type-combines-traits-and-interfaces-with-the-same-capability-and-ephemerality), [Pony selects `iftype` method specializations in declaration order](#pony-selects-iftype-method-specializations-in-declaration-order), [Values of `struct` and bare types carry no per-value runtime type information](#values-of-struct-and-bare-types-carry-no-per-value-runtime-type-information), [Order of type declarations, methods, intersections, and unions doesn't change meaning](#order-of-type-declarations-methods-intersections-and-unions-doesnt-change-meaning), [Union and intersection subtyping is order-independent, handles recursive interfaces, and does not distribute](#union-and-intersection-subtyping-is-order-independent-handles-recursive-interfaces-and-does-not-distribute), [Interfaces and traits](#interfaces-and-traits), [`is`, `isnt`, and `digestof` depend on the runtime value, never on static type](#is-isnt-and-digestof-depend-on-the-runtime-value-never-on-static-type), and type safety and memory safety in [Safety and diagnostics](ENGINEERING.md#safety-and-diagnostics). By those principles, each pair of type arguments in the list above is statically equivalent. Because two instantiations of the same nominal generic type with the same capability and ephemerality satisfy each other under exact capability and exact ephemerality constraint matching whenever their corresponding type arguments are statically equivalent, instantiations such as `Box[T1]` and `Box[(T1 & Empty)]` are statically equivalent too. By contrast, instantiations whose type arguments are only subtypes of each other or differ in ephemerality (such as `Box[C box]` and `Box[(C val | C box)]` for a class `C`) are not statically equivalent and do not share a runtime type identity. Therefore, statically equivalent instantiations of a concrete nominal generic type share one memory representation and one runtime type identity, while statically equivalent instantiations of a generic `trait` share one memory representation, and Pony unifies those generic `trait` instantiations inside concrete generic type arguments. Values of a generic `struct` carry no per-value runtime type information, so Pony applies the standalone static checks and containing-type runtime checks in [`match` and `as` test runtime type descriptors, never capabilities](#match-and-as-test-runtime-type-descriptors-never-capabilities) (including for `Pointer`). Likewise, because bare-lambda subtyping is exact (nominal between bare lambdas) and asymmetric between bare lambdas and bare lambda types — so a bare lambda and a bare lambda type, or two distinct bare lambdas, are not statically equivalent — two instantiations of a concrete `builtin` generic type (such as `Array` or `Pointer`) with statically equivalent direct bare type arguments share one memory representation and one runtime type identity. The same holds for two instantiations of any concrete nominal generic type whose type arguments are tuples containing statically equivalent bare elements. For a generic `primitive`, statically equivalent instantiations also share one singleton object, so comparing values of those instantiations with `is` returns `true`.

Giving statically equivalent instantiations of a concrete nominal generic type distinct runtime type identities or mismatched memory representations would violate the language design principles above and break type safety and memory safety. In an exhaustive `match`, the compiler can skip the runtime type check on the last remaining case. If Pony gave statically equivalent instantiations distinct runtime type identities, the runtime check on the case for the equivalent type would fail, and the program could enter another case with a value of the wrong runtime type. Giving distinct runtime type identities to statically equivalent instantiations of a generic `struct` would violate [`match` and `as` test runtime type descriptors, never capabilities](#match-and-as-test-runtime-type-descriptors-never-capabilities), [Statically equivalent types share one memory representation and unify in runtime type identity and descriptors](#statically-equivalent-types-share-one-memory-representation-and-unify-in-runtime-type-identity-and-descriptors), and [`is`, `isnt`, and `digestof` depend on the runtime value, never on static type](#is-isnt-and-digestof-depend-on-the-runtime-value-never-on-static-type). Giving distinct runtime type identities to instantiations of a concrete `builtin` generic type with statically equivalent bare type arguments would also violate [Bare functions, bare lambdas, and `addressof` follow C ABI and capability rules](#bare-functions-bare-lambdas-and-addressof-follow-c-abi-and-capability-rules). Giving statically equivalent instantiations of a generic `primitive` distinct singleton objects would make `is` return `false`. Distinguishing `Box[(U8 | None)]` from `Box[(None | U8)]` or `Box[(T1 & T2)]` from `Box[(T2 & T1)]` would make union or intersection member order change program meaning. Distinguishing `Box[E1]` from `Box[E2]` would violate structural subtyping for interfaces. Treating `Box[C box]` and `Box[(C val | C box)]` as statically equivalent would violate [Type parameter constraints and `iftype` conditions require exact capability matching](#type-parameter-constraints-and-iftype-conditions-require-exact-capability-matching) and [Pony selects `iftype` method specializations in declaration order](#pony-selects-iftype-method-specializations-in-declaration-order). It would also break type safety and memory safety in [Safety and diagnostics](ENGINEERING.md#safety-and-diagnostics) because Pony can select different `iftype` branches for those instantiations and return incompatible types.

In the example below, `Empty` is an empty interface with the same default capability (`ref`) as `T1`, so `T1` and `(T1 & Empty)` are statically equivalent. `Box[T1]` and `Box[(T1 & Empty)]` share one runtime type identity. The first case matches and the program prints "matched":

```pony
interface Empty

trait T1

class C is T1

class Box[T]
  let value: T

  new create(v: T) =>
    value = consume v

class Other
  let s: String = "other"

actor Main
  new create(env: Env) =>
    let v: (Other | Box[T1]) = Box[T1](C)
    match v
    | let x: Box[(T1 & Empty)] => env.out.print("matched")
    | let o: Other => env.out.print(o.s)
    end
```

### Recursive type aliases

#### Factoring a recursive type alias through a helper alias does not change whether the recursive alias is valid

Factoring part of a valid recursive type alias through one or more non-recursive generic helper aliases keeps the recursive alias valid. Factoring part of an invalid recursive type alias through helper aliases keeps the recursive alias invalid. Whether the recursive alias satisfies every condition (passing through a type argument, having a base case, and having no expansive type-argument cycle) depends only on its expanded body, not on how many helper aliases appear in the declaration.

This follows from [A type alias is a transparent name for its body](#a-type-alias-is-a-transparent-name-for-its-body) and [A recursive type alias must pass through a type argument, have a base case, and have no expansive type-argument cycle](#a-recursive-type-alias-must-pass-through-a-type-argument-have-a-base-case-and-have-no-expansive-type-argument-cycle). Rejecting a recursive type alias when a type argument appears inside a helper alias's body would violate [A type alias is a transparent name for its body](#a-type-alias-is-a-transparent-name-for-its-body), because expanding the helper alias would change whether the program compiles. Treating a helper alias's type parameter as a base case before substituting the type argument for that parameter would violate both [A type alias is a transparent name for its body](#a-type-alias-is-a-transparent-name-for-its-body) and [A recursive type alias must pass through a type argument, have a base case, and have no expansive type-argument cycle](#a-recursive-type-alias-must-pass-through-a-type-argument-have-a-base-case-and-have-no-expansive-type-argument-cycle). Treating an unexpanded helper alias (such as `type Id[X] is X`) as expansive, or treating an unexpanded helper alias whose body wraps a type parameter in a larger type as non-expansive, would also violate both principles.

In the example below, `T` expands through two chained helper aliases (`G` and `W`) to `(None | Array[(T | U32)])`. `T`'s recursive cycle passes through `Array`'s type argument and includes base cases (`None` at the top level and `U32` inside `Array`'s type argument), so `T` is valid. `Loop` is a valid non-recursive helper alias. `Bad` expands to `Array[(Bad | Array[Bad])]`. `Bad`'s recursive cycle has no base case, so `Bad` is a compile error:

```pony
type W[X] is (X | U32)

type G[X] is Array[W[X]]

type T is (None | G[T])

type Loop[X] is (X | Array[X])

// Compile error (no base case after expanding Loop):
// type Bad is Array[Loop[Bad]]
```

### Return-position auto-consume

#### Pony rejects any use of an auto-consumed variable while it remains consumed

When Pony auto-consumes a variable at a reference, Pony marks that variable consumed at that point in evaluation order. Code cannot read that variable, consume it again, or use its previous value in an assignment at any later point unless every statically reachable path from the auto-consume to that point reassigns that variable (for a `var` local). In particular:

- Returning two distinct auto-consumed variables in a tuple such as `(x, y)` compiles without explicit `consume`. Like `(consume x, consume x)`, returning the same auto-consumed variable twice in a tuple such as `(x, x)` without reassigning it is a compile error. This compile error applies even when the function's return type has compatible capabilities such as `(String val, String val)` or `(String tag, String tag)`.
- Returning an auto-consumed variable from a `try` body, a `try`'s `else` clause, a `with` body, or an early `return` compiles without explicit `consume` when no crossed `try ... then` clause or `with` disposal clause uses that variable while it remains consumed. Returning an outer auto-consumed variable across a `with` block compiles because `with` disposal calls `dispose()` only on `with` bindings. Pony rejects `with` initializers whose types lose capability when aliased, and under exact capability constraint matching Pony prevents `iftype` from narrowing a non-ephemeral `with` binding to `iso` or `trn`. While Pony leaves ephemeral type arguments against non-ephemeral constraints unspecified, Pony also re-checks both cases at each instantiation (see [Pony type checks generic types and methods once at definition](#pony-type-checks-generic-types-and-methods-once-at-definition)). If a `with` binding's type contains an aliased type parameter (`A!` or `this->A!`) and an inner `iftype` adds an ephemeral bound so that returning that binding auto-consumes it at definition time, Pony rejects that return against `with` disposal. Likewise, if a crossed `try ... then` clause or an enclosing `try`'s `else` clause reached after the auto-consume uses that variable while it remains consumed, that use is a compile error.
- Like explicit `consume`, auto-consuming an outer variable in a loop's condition or body is a compile error unless every statically reachable path from the auto-consume reassigns that variable before the condition or body ends and before any `break` or `continue`. A `return` path that exits the function does not reach the end of the condition or body or a `break` or `continue`. A path after an auto-consume in a loop condition or before `break` or `continue` can still stay inside the loop if, for example, an inner `try` catches an error raised after the auto-consume in a `return` tuple or a crossed `then` clause executes `break` or `continue`.

This follows from [Return-position auto-consume acts as an implicit `consume` in evaluation order](#return-position-auto-consume-acts-as-an-implicit-consume-in-evaluation-order), [Every expression has one defined evaluation order](#every-expression-has-one-defined-evaluation-order), [Variable state follows statically reachable control-flow paths](#variable-state-follows-statically-reachable-control-flow-paths), [`break`, `continue`, and iteration rules apply to a loop's condition and body, not its `else` clause](#break-continue-and-iteration-rules-apply-to-a-loops-condition-and-body-not-its-else-clause), [Variable state in a `try` comes from the paths that reach each clause](#variable-state-in-a-try-comes-from-the-paths-that-reach-each-clause), [Pony rejects `iso` and `trn` initializers in `with` blocks](#pony-rejects-iso-and-trn-initializers-in-with-blocks), [Type parameter constraints and `iftype` conditions require exact capability matching](#type-parameter-constraints-and-iftype-conditions-require-exact-capability-matching), [Pony type checks generic types and methods once at definition](#pony-type-checks-generic-types-and-methods-once-at-definition), and type safety and memory safety in [Safety and diagnostics](ENGINEERING.md#safety-and-diagnostics).

Pony evaluates tuple elements left to right, so a later tuple element runs after Pony auto-consumes a variable in an earlier element. Crossed `try ... then` clauses run after the returned expression, and `with` disposal runs `dispose()` on each `with` binding after the returned expression. That `dispose()` call never conflicts with returning an outer variable. It conflicts with returning a `with` binding itself only if an inner ephemeral `iftype` bound makes `A!` or `this->A!` auto-consume while ephemeral type arguments against non-ephemeral constraints remain unspecified. When an expression raises an error after an auto-consume (such as in a later tuple element or a crossed inner `then` clause), the enclosing `try` runs its `else` clause. A loop's condition and body can run more than once. The loop-iteration principle requires reassigning any outer consumed variable before the condition or body ends and before any `break` or `continue`.

Treating return-position auto-consume differently from explicit `consume` in any of these cases violates the auto-consume and variable-state principles, together with the rules below:

- Returning `(x, x)` for compatible capabilities such as `(String val, String val)` or `(String tag, String tag)` also violates the evaluation-order principle. Returning `(x, x)` for incompatible aliases (such as `(String iso^, String iso^)` or `(String iso^, String val)`) also violates type safety and memory safety.
- Letting a crossed `try ... then` clause or `with` disposal clause use an auto-consumed variable while it remains consumed also violates the `try`, `with`, and evaluation-order principles, as well as type safety and memory safety (the `then` or `dispose()` call accesses the object after ownership has moved out of the variable).
- Letting an enclosing `try`'s `else` clause use an auto-consumed variable while it remains consumed also violates the `try` and evaluation-order principles.
- Letting a loop's condition, body, `break`, or `continue` path leave an outer auto-consumed variable consumed without reassignment also violates the loop-iteration principle. Allowing a loop body to complete without reassigning an outer auto-consumed variable also violates type safety and memory safety (a subsequent iteration can read or consume the already-moved value again).

In the example below, `pair` compiles without explicit `consume`, while `dup_iso`, `dup_val`, `then_use`, and `loop_use` are compile errors. To return two `val` aliases, consume `x` into a `val` local first, as in `explicit_val`:

```pony
primitive P
  fun pair(x: String iso, y: String iso): (String iso^, String iso^) =>
    (x, y)

  fun explicit_val(x: String iso): (String val, String val) =>
    let v: String val = consume x
    (v, v)

  // Compile errors: Pony auto-consumes `x` at the first element:
  // fun dup_iso(x: String iso): (String iso^, String iso^) => (x, x)
  // fun dup_val(x: String iso): (String val, String val) => (x, x)
  //
  // Compile error: `then` uses `x` after Pony auto-consumes `x` in `try`:
  // fun then_use(x: String iso): String iso^ =>
  //   try x then x.size() end
  //
  // Compile error: loop body finishes without reassigning outer `x`:
  // fun loop_use(cond: Bool, x: String iso): (String iso^ | None) =>
  //   while cond do x end
```

### Method-kind subtyping

#### A `be` and a compatible `fun` can satisfy each other with runtime dispatch

Every `be` has receiver capability `tag`, returns `None`, is non-partial, and is non-bare. When the supertype method is uncallable under [An override may return a narrower type and accept wider ones](#an-override-may-return-a-narrower-type-and-accept-wider-ones), Pony still enforces method-level structural requirements (receiver capability, method type-parameter count, parameter count, default arguments, and bare-method status) and treats parameter types, return types, method type-parameter constraint widening, partiality (`?`), `\noalloc\`, and `iftype` specializations as vacuously satisfied. When two methods satisfy those applicable override rules:

- For a callable supertype method, a `be` subtypes any non-bare `fun` whose return type is `None` (or a supertype of `None`), whether partial or non-partial. For an uncallable supertype method, a `be` subtypes any non-bare `fun` regardless of return type or partiality.
- For a callable supertype method, a non-partial, non-bare `fun tag` returning `None` (or a subtype of `None`) subtypes a `be`. For an uncallable supertype method, any non-bare `fun tag` subtypes a `be` regardless of return type or partiality (a non-`tag` `fun` still fails the receiver-capability requirement).

On a polymorphic receiver (trait, interface, union, intersection, or type parameter), Pony runs the method synchronously when the runtime type implements a `fun` and sends an asynchronous message when the runtime type implements a `be`. Call-site signature checks still use the receiver's static method signature.

This follows from [Behaviours and functions can subtype each other](#behaviours-and-functions-can-subtype-each-other), [An override may return a narrower type and accept wider ones](#an-override-may-return-a-narrower-type-and-accept-wider-ones), [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member), [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors), [A call is typed by the receiver's static type](#a-call-is-typed-by-the-receivers-static-type), [Pony synthesizes an order-independent signature for method calls on unions and intersections](#pony-synthesizes-an-order-independent-signature-for-method-calls-on-unions-and-intersections), [Each actor runs one message at a time in the order received](#each-actor-runs-one-message-at-a-time-in-the-order-received), [Which body runs is decided at runtime, but the types are not](#which-body-runs-is-decided-at-runtime-but-the-types-are-not), [Every error point is marked where it is written](#every-error-point-is-marked-where-it-is-written), and type safety and memory safety in [Safety and diagnostics](ENGINEERING.md#safety-and-diagnostics). A `be` widens any receiver capability to `tag` and omits `?`, so it satisfies a callable non-bare `fun` returning `None` or a supertype of `None`. Conversely, a non-partial, non-bare `fun tag` returning `None` matches every requirement of a callable `be`. When the supertype method's substituted type-parameter constraints are definitely unsatisfiable together, no caller can invoke that method, so treating return types and `?` as vacuously satisfied while still enforcing receiver capability and the other method-level structural requirements stays safe. Silently treating an `indeterminate` joint-satisfiability check as uncallable would violate [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member), [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors), and type safety and memory safety in [Safety and diagnostics](ENGINEERING.md#safety-and-diagnostics) by skipping override checks on a callable method. Dispatching synchronously or asynchronously by runtime type while checking the call against the static signature preserves both runtime dispatch and static call typing. Requiring the call site's static type to specify whether the runtime target is a `fun` or a `be` would violate [Which body runs is decided at runtime, but the types are not](#which-body-runs-is-decided-at-runtime-but-the-types-are-not).

In the example below, `Main` calls `run()` through `Task tag`. The call runs synchronously on `SyncTask` and asynchronously on `AsyncTask`:

```pony
trait tag Task
  fun tag run()

class tag SyncTask is Task
  fun tag run() => None

actor AsyncTask is Task
  be run() => None

actor Main
  new create(env: Env) =>
    let t1: Task tag = SyncTask
    let t2: Task tag = AsyncTask
    t1.run()
    t2.run()
```

#### A non-actor type must override any inherited `be` with a local `fun tag`

When a `class`, `primitive`, or `struct` would otherwise inherit a `be` from a provided trait or interface, it must declare a compatible local `fun tag`. If the inherited `be` still has reachable guarded (`undecided`) `iftype` specializations after enclosing type-argument substitution, that non-actor type must declare both a local unguarded `fun tag` and local `iftype` specializations matching each remaining guard so it does not inherit any `be` specialization.

This follows from [Behaviours and functions can subtype each other](#behaviours-and-functions-can-subtype-each-other), [An override may return a narrower type and accept wider ones](#an-override-may-return-a-narrower-type-and-accept-wider-ones), [Pony compares `iftype` method specialization guards for override matching and shadowing](#pony-compares-iftype-method-specialization-guards-for-override-matching-and-shadowing), and [A local method declaration overrides inherited default bodies](#a-local-method-declaration-overrides-inherited-default-bodies). Because only actors can have behaviours, a non-actor cannot inherit any `be` declaration or `iftype` specialization. A single local unguarded `fun tag` overrides the effective inherited unguarded declaration (including one produced by an inherited specialization whose substituted guard evaluates to `true`), while keeping any remaining guarded inherited `iftype` specializations. Overriding such a `be` on a non-actor therefore requires local `iftype` specializations too. Allowing a non-actor to inherit a `be` declaration or specialization would violate [Behaviours and functions can subtype each other](#behaviours-and-functions-can-subtype-each-other) by giving a non-actor an asynchronous behaviour.

In the example below, `GoodClass` provides `Ping` by declaring a local `fun tag ping`, while `BadClass` fails to compile because it would inherit `Ping`'s `be ping`:

```pony
trait tag Ping
  be ping() => None

class tag GoodClass is Ping
  fun tag ping() => None

// Compile error: class cannot inherit behaviour `ping`:
// class tag BadClass is Ping
```

### Value identity across static types

#### Tuple supertypes, tuple element supertypes, and intersections do not change `is`, `isnt`, or `digestof`

For a tuple typed as a supertype (such as `Any val`) or a tuple with one or more supertype elements (such as `(Any val, U8)`), `is`, `isnt`, and `digestof` return the same result as for the tuple's concrete type. For a value typed as an intersection type (such as `(Stringable val & Equatable[String] val)` or `(Stringable val & Any val)`), `is`, `isnt`, and `digestof` also return the same result as for the value's concrete type.

This follows from [`is`, `isnt`, and `digestof` depend on the runtime value, never on static type](#is-isnt-and-digestof-depend-on-the-runtime-value-never-on-static-type). The runtime may box a tuple typed as `Any val`, box a supertype element of `(Any val, U8)`, or box a primitive value such as `U64` typed as an intersection such as `(Stringable val & Any val)`. A heap-allocated object such as `String` can also have an intersection type such as `(Stringable val & Equatable[String] val)`. Under every representation and static type, `is` compares the underlying tuple elements or value, and `digestof` computes the same digest. Comparing or hashing the box address of a boxed tuple, boxed element, or boxed primitive would violate the Identity principle above. Treating an intersection type such as `(Stringable val & Equatable[String] val)` as distinct from the underlying value's concrete type would also violate it. In each case, `is` could return `false` or `digestof` could return a different value depending on static type.

In the example below, the tuple checks compare `t0` (`(U64, U8)`), `t1` (`(Any val, U8)`), and `t2` (`Any val`) with `is` and `digestof`. The string checks compare `(Stringable val & Equatable[String] val)` against `String` with `is` and `digestof`. The integer checks compare `(Stringable val & Any val)` against `U64` with `is` and `digestof`. They also compare two `(Stringable val & Any val)` values with `is`. Every check prints "true":

```pony
actor Main
  new create(env: Env) =>
    let t0: (U64, U8) = (7, 1)
    let t1: (Any val, U8) = t0
    let t2: Any val = t0
    env.out.print((t0 is t1).string())
    env.out.print((t0 is t2).string())
    env.out.print((t1 is t2).string())
    env.out.print(((digestof t0) == (digestof t1)).string())
    env.out.print(((digestof t0) == (digestof t2)).string())

    let s: String = "a"
    let ts: (Stringable val & Equatable[String] val) = s
    env.out.print((ts is s).string())
    env.out.print(((digestof ts) == (digestof s)).string())

    let x: (Stringable val & Any val) = U64(7)
    let y: (Stringable val & Any val) = U64(7)
    let u: U64 = 7
    env.out.print((x is y).string())
    env.out.print((x is u).string())
    env.out.print(((digestof x) == (digestof u)).string())
```

### Try expressions

#### A `try ... then` without `else` has no implicit `else None` when its body cannot raise an error

When a `try ... then` omits `else` and its body has no statically reachable error point that no inner `try` catches, no `else` path exists. If the body has type `T`, the `try` expression has type `T` (not `(T | None)`), including when `T` is a `struct` or bare type. If the body jumps away, the `try` expression jumps away. If every path of the body reaching `then` leaves a variable assigned and unconsumed, that variable is available in `then`. If every path that finishes the body and `then` normally leaves a variable assigned and unconsumed, that variable is available after the `try`.

This follows from [Pony inserts an implicit `else None` only when the missing `else` path is statically reachable](#pony-inserts-an-implicit-else-none-only-when-the-missing-else-path-is-statically-reachable), [Variable state follows statically reachable control-flow paths](#variable-state-follows-statically-reachable-control-flow-paths), [Variable state in a `try` comes from the paths that reach each clause](#variable-state-in-a-try-comes-from-the-paths-that-reach-each-clause), [Jumps produce no value](#jumps-produce-no-value), and [Values of `struct` and bare types carry no per-value runtime type information](#values-of-struct-and-bare-types-carry-no-per-value-runtime-type-information). Because no statically reachable error point in the body can enter `else`, the body is the only branch that can produce a value or reach `then`. Therefore, when the body jumps away, the `try` expression jumps away. A `struct` or bare type also forms no union with `None`. Inserting an implicit `else None` would violate the implicit-`else None` and variable-state principles by adding an unreachable `None` branch to the expression's type and variable state.

In the example below, the `try` in `value()` has type `U32`, and the `try` in `early()` jumps away:

```pony
primitive P
  fun cleanup() => None

  fun value(): U32 =>
    try U32(1) then cleanup() end

  fun early(): U32 =>
    try return U32(1) then cleanup() end
```

#### Conditional `break`, `continue`, and `return` leaving a `then` clause replace the pending exit

Inside a `try`'s `then` clause, a conditional `break`, `continue`, or `return` is valid. A `then` clause whose statically reachable paths all jump away is a compile error. Jumps inside an object literal's method, an actor object literal's field initializers, or a lambda's body or default arguments (including a bare lambda) belong to that method, constructor, or lambda, not to `then`. Jumps in a non-actor object literal's field initializers or a lambda's capture values run where the literal is written and belong to `then`.

A `break` or `continue` leaving `then` (not targeting a loop inside `then`) targets the innermost enclosing loop whose condition or body contains the `try`, never a loop inside the `try`'s body or `else` clause, and fails to compile if no such enclosing loop exists. A `return` leaving `then` targets the enclosing method body, and fails to compile if no enclosing method body exists. Executing a `break`, `continue`, or `return` leaving `then` discards any pending result, jump, or error from the body or `else` clause and runs each crossed enclosing `try`'s `then` clause (when the jump leaves that `try`'s body or `else` clause) and each crossed enclosing `with`'s disposal clause (when the jump leaves that `with`'s body) on the way to its target.

Before a conditional `break` or `continue` leaving `then`, code must reassign every outer variable consumed inside the target loop (before the `try`, on any path entering `then`, or earlier in `then`). If a crossed enclosing `then` clause inside the target loop consumes an outer variable, code must reassign that variable before control reaches the target loop. A `break` with a value leaving `then` skips the target loop's `else` clause, contributes to the loop's type, and uses the loop's expected type. A valueless `break` enters the target loop's `else` clause. A `continue` restarts the loop's continuation check with no carried body value. On a `repeat` loop, a statically reachable valueless `break` or `continue` leaving `then` makes the `repeat` loop's `else` clause reachable.

This follows from [Variable state in a `try` comes from the paths that reach each clause](#variable-state-in-a-try-comes-from-the-paths-that-reach-each-clause), [Variable state follows statically reachable control-flow paths](#variable-state-follows-statically-reachable-control-flow-paths), [`break`, `continue`, and iteration rules apply to a loop's condition and body, not its `else` clause](#break-continue-and-iteration-rules-apply-to-a-loops-condition-and-body-not-its-else-clause), [A loop's `else` clause supplies the value when the loop exits without one](#a-loops-else-clause-supplies-the-value-when-the-loop-exits-without-one), [Pony inserts an implicit `else None` only when the missing `else` path is statically reachable](#pony-inserts-an-implicit-else-none-only-when-the-missing-else-path-is-statically-reachable), [Contextual type inference is local and flows from expected types](#contextual-type-inference-is-local-and-flows-from-expected-types), [The compiler may reject constructs that have no effect or cannot succeed](#the-compiler-may-reject-constructs-that-have-no-effect-or-cannot-succeed), [Substitution of a named equivalent](#substitution-of-a-named-equivalent), [An object literal is a class that can capture variables](#an-object-literal-is-a-class-that-can-capture-variables), [A lambda is an object literal with an apply method](#a-lambda-is-an-object-literal-with-an-apply-method), and [Bare lambdas combine as bare lambda types, not unions](#bare-lambdas-combine-as-bare-lambda-types-not-unions). Under the `try` and variable-state principles, `then` starts from the combined state of all entering paths and a conditional jump carries its jump-point state to its target. Under the loop-iteration, loop-`else`, implicit-`else None`, and contextual-inference principles, a `try` inside a loop's condition or body places its `then` inside that loop's iterating part. Therefore, `break` and `continue` leaving `then` target that loop, require reassigning outer consumed variables, propagate the loop's expected type through `break` values, supply the loop's value or trigger its `else` clause, and make a `repeat` loop's `else` clause reachable. Under the object-literal, lambda, and bare-lambda principles, methods, actor object-literal field initializers, and lambda bodies (including default arguments) belong to separate types, asynchronous constructors, or function pointers, while non-actor field initializers and capture values run in place.

Letting `break` or `continue` leaving `then` target a loop inside the body or `else` clause would violate [`break`, `continue`, and iteration rules apply to a loop's condition and body, not its `else` clause](#break-continue-and-iteration-rules-apply-to-a-loops-condition-and-body-not-its-else-clause) because `then` is outside that inner loop. Allowing a `then` clause whose statically reachable paths all jump away would leave the `try`'s own exit unreachable under [The compiler may reject constructs that have no effect or cannot succeed](#the-compiler-may-reject-constructs-that-have-no-effect-or-cannot-succeed).

In the example below, `break` inside `then` targets the outer `while` loop, replacing the inner `return` when `outer < 100`. Calling `run(true)` on a `Runner` pushes `"then"` once to `log` and returns `"fell"`:

```pony
class Runner
  embed log: Array[String] = Array[String]

  fun ref run(c: Bool): String =>
    var outer: USize = 0
    while outer < 3 do
      outer = outer + 1
      try
        while true do
          if c then return "from-return" end
          break
        end
      then
        log.push("then")
        if outer < 100 then break end
      end
    end
    "fell"
```

### Actors

#### `fun iso`, `fun trn`, and `fun val` on an actor are unreachable without FFI

No non-FFI code can produce an `iso`, `trn`, or `val` reference to an actor. No `ref` or `box` reference to an actor can leave that actor. Therefore, `fun iso`, `fun trn`, and `fun val` methods declared on or inherited by an actor are unreachable without FFI.

This follows from [A type is sendable when its capability prevents data races across actors](#a-type-is-sendable-when-its-capability-prevents-data-races-across-actors), [Only sendable values can cross actor boundaries](#only-sendable-values-can-cross-actor-boundaries), [Each actor runs one message at a time in the order received](#each-actor-runs-one-message-at-a-time-in-the-order-received), and [Using the FFI can violate Pony's safety guarantees](#using-the-ffi-can-violate-ponys-safety-guarantees). Actor constructors return `tag`. Inside reachable actor code, `this` has only `ref`, `box`, or `tag` capability. Because `ref` and `box` are not sendable, code cannot send `ref` or `box` references across actor boundaries. Because `iso` and `val` are sendable (and `trn` converts to `val`), if non-FFI code produced an `iso`, `trn`, or `val` reference to an actor, or sent a `ref` or `box` reference across actor boundaries, another actor could hold a non-`tag` reference and access fields while a behaviour or constructor runs. That would violate [Only sendable values can cross actor boundaries](#only-sendable-values-can-cross-actor-boundaries) and [Each actor runs one message at a time in the order received](#each-actor-runs-one-message-at-a-time-in-the-order-received).

In `Worker` below, `run()` calls `_bump()` through `this: Worker ref`, and `Main` calls `id()` through `Worker tag`. `read_val()` is unreachable without FFI because no non-FFI code produces a `Worker val` reference:

```pony
actor Worker
  var _count: U64 = 0

  be run() => _bump()
  fun ref _bump() => _count = _count + 1
  fun tag id(): USize => digestof this
  fun val read_val(): U64 => _count

actor Main
  new create(env: Env) =>
    let w: Worker tag = Worker
    w.run()
    env.out.print(w.id().string())
    // Compile error: Worker tag is not a subtype of Worker val:
    // w.read_val()
```

### Matching and casting

#### Pony proves capability and ephemerality safety statically in `match` and `as`

Because runtime checks never test a reference's capability or ephemerality, Pony proves capability and ephemerality safety statically across every runtime-matching alternative of the operand's static type.

The rules below use **pairwise alias-compatible** capabilities as defined under **Direct capability and ephemerality safety** in [`match` and `as` test runtime type descriptors, never capabilities](#match-and-as-test-runtime-type-descriptors-never-capabilities). (Members of an intersection type on one reference can share `iso` or `trn`, whereas two distinct references cannot.)

Pony enforces three static rules across every valid instantiation of enclosing type parameters and `this->` viewpoints in the check's connected dependency component (within their constraints and any enclosing `iftype` bounds; see **Connected dependency component** in [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member)). For each instantiation, Pony first expands type aliases, distributes unions over tuples, and resolves viewpoints and alias modifiers (`!`). In each instantiation, every occurrence of the same type parameter takes the same type, and each `this->` takes one concrete capability from its originating `fun box` method's capability range. Occurrences of `this->` bound to the same `fun box` method's receiver take the same capability, while `this->` viewpoints bound to different methods vary independently (see [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver)). While Pony leaves ephemeral type arguments against non-ephemeral constraints unspecified, Pony also re-checks all three static rules below at each instantiation (see [Pony type checks generic types and methods once at definition](#pony-type-checks-generic-types-and-methods-once-at-definition)). Across all three static rules, for `&` type constraints and distributed unions of `&` type constraints, Pony applies **Universal safety, validity, and subtyping checks** in [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member).

For any operand alternative `A` that is an intersection, `A` has the shared capability and ephemerality of its members. For a tuple, each element position has that element's capability and ephemerality. When an empty interface (or an intersection whose members are all empty interfaces) matches a tuple — whether on the operand side or on the pattern or target side — its capability and ephemerality apply recursively to every element position of that tuple.

- **Capabilities and ephemerality of `match` captures and `eq()` parameters**:
  - A `match` capture or value-pattern `eq()` parameter type `P` cannot produce ephemeral `iso^` or `trn^` outside type arguments. This applies whether `iso^` or `trn^` appears directly or inside a tuple element, union or intersection member, or viewpoint-adapted component. At a generic definition, Pony tests `P` across all valid instantiations in which every enclosing type parameter takes a type with no ephemeral `iso^` or `trn^` component outside type arguments, except where an enclosing `iftype` bound (directly or transitively) requires or explicitly permits one. Pony rejects `P` if `P` produces `iso^` or `trn^` outside type arguments under any such instantiation. Pony therefore rejects top-level `iso^` or `trn^`, ephemeral components in tuples, unions, intersections, or viewpoints, and type parameters or substituted type arguments (such as `B^` or `iftype`-constrained `B`) that produce `iso^` or `trn^` outside type arguments.
  - For each valid instantiation that satisfies the ephemeral rule above, Pony checks each runtime-matching operand alternative `A` against `P` under the three-way non-overlap, direct capability and ephemerality safety, and union-member coverage check in [`match` and `as` test runtime type descriptors, never capabilities](#match-and-as-test-runtime-type-descriptors-never-capabilities). For each valid Pony type `R` that matches both `A` and `P` under capability-ignoring runtime type checking (unless direct capability and ephemerality safety already holds on a member without testing overlap), applying `A`'s capability and ephemerality to `R` (elementwise when `R` is a tuple) must yield a type that is both a subtype of `P` and assignable to a `let` binding or parameter of type `P`. Under those rules, `A` must be ephemeral whenever the capture or parameter capability changes on aliasing, or when the `match` converts `iso` or `trn` to a capability that requires `iso^` or `trn^`.
- **Cross-case fallthrough on ephemeral operands**:
  - An earlier `match` case `C1` can expose an ephemeral (`iso^` or `trn^`) operand or tuple element and still fall through to a later case `C2`.
  - Pony checks static pattern reachability for a value `v` (ranging over values of all valid Pony types matching a runtime-matching operand alternative, not only concrete types reachable in the current program, with trait, interface, and intersection overlap matching **Non-overlap** in [`match` and `as` test runtime type descriptors, never capabilities](#match-and-as-test-runtime-type-descriptors-never-capabilities)) without evaluating guards or non-qualifying value-pattern expressions:
    - **Reaching a case's guard or body**: `v` can reach a case's guard or body when `v` matches that case's full pattern. For full patterns, Pony distinguishes `true` from `false`, distinct runtime types, and qualifying `primitive` patterns from other types.
    - **Reaching a value pattern `V` at position `p`**: `v` can reach `V` when `v` passes three checks. First, `v` must match the tuple structure and arity of every enclosing tuple of `p`. Second, `v` must match every pattern element strictly before `p` in left-to-right order (distinguishing `true` from `false`, distinct runtime types, and qualifying `primitive` patterns from other types). Third, `v` must match `V`'s `eq()` parameter runtime type at `p` under capability-ignoring runtime type checking (without distinguishing `true` from `false` or narrowing a wider `eq()` parameter type to a `primitive`). Pony treats pattern elements strictly after `p` as unchecked (`_`).
  - An exposing point `E` in `C1` is `C1`'s guard when that guard references a capture from an ephemeral operand or tuple element. `E` can also be a value pattern `V1` at position `p1` in `C1` that passes an ephemeral operand or tuple element to `V1`'s `eq()` parameter, or whose expression references an earlier capture from an ephemeral operand or tuple element.
  - When `E` is `C1`'s guard, `C1` can always fall through after `E`. When `E` is `V1` at `p1`, `C1` can fall through on `v` if `C1` has a guard, if `V1` or any pattern element strictly after `p1` (at any nesting depth) is a non-qualifying value pattern, or if `v` does not match `C1`'s full pattern. For example, `v` fails to match `C1`'s full pattern when `v` has the opposite `Bool` value at `p1`, fails a qualifying `primitive`'s identity check at `p1` (when `eq()` accepts a wider type), or fails any check strictly after `p1`.
  - A use point `U` in a later case `C2` is `C2`'s guard, `C2`'s body, or a value pattern `V2` at position `p2` in `C2`. `C2`'s guard or body uses every capability `C2` captures or passes to `eq()`. `V2` uses every capability `V2` passes to `eq()` or references through earlier captures in `C2`.
  - When some `v` can reach `E` in `C1`, fall through `C1`, and reach `U` in `C2`, every capability that `E` passes to `eq()` or references through a capture from an ephemeral operand or tuple element must be pairwise alias-compatible with every capability that `U` uses from that same ephemeral operand or tuple element. Pony checks pairwise alias compatibility whether those capabilities come directly, through an enclosing tuple or empty interface, or through an extracted element.
- **Capability and ephemerality preservation in `expr as T`**: For every runtime-matching operand alternative `A` of `expr`, Pony checks `A` against `T` under the three-way non-overlap, direct capability and ephemerality safety, and union-member coverage check in [`match` and `as` test runtime type descriptors, never capabilities](#match-and-as-test-runtime-type-descriptors-never-capabilities). For every valid Pony type `R` that matches both `A` and `T` under capability-ignoring runtime type checking (unless direct capability and ephemerality safety already holds on a member without testing overlap), applying `A`'s capability and ephemerality to `R` (elementwise when `R` is a tuple) must yield a subtype of `T`. Under that rule, `A` must be ephemeral whenever `T` is ephemeral, or when the `as` cast converts `iso` or `trn` to a capability that requires `iso^` or `trn^`. When the operand's runtime-matching alternatives already satisfy `T`'s capability and ephemerality under every valid instantiation and viewpoint (including when a matching alternative and `T` become ephemeral together), `expr as T` requires no `consume`.

Across all three static rules above, Pony combines checks over union operand alternatives and static cross-case fallthrough paths for ephemeral operands symmetrically under **Every sub-check must hold**. For each cross-case fallthrough path, Pony negates static reachability-and-fallthrough overlap under **Negation** and combines that result with pairwise alias compatibility under **At least one sub-check must hold**. For each operand alternative, Pony evaluates the three-way non-overlap, direct capability and ephemerality safety, and union-member coverage check over all valid Pony types under **Negation**, **Every sub-check must hold**, and **At least one sub-check must hold** as specified in [`match` and `as` test runtime type descriptors, never capabilities](#match-and-as-test-runtime-type-descriptors-never-capabilities). Pony reports a compile error at top level if any combined check finishes as `indeterminate` (see [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors)). Pony never accepts a `match` or `as` based on a safe operand alternative when checking another operand alternative finishes as `indeterminate`.

This follows from [`match` and `as` test runtime type descriptors, never capabilities](#match-and-as-test-runtime-type-descriptors-never-capabilities), [Static `match` exhaustiveness comes from unguarded type-covering cases](#static-match-exhaustiveness-comes-from-unguarded-type-covering-cases), [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors), [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member), [Tuple elements keep their own subtyping rules](#tuple-elements-keep-their-own-subtyping-rules), [Variable state follows statically reachable control-flow paths](#variable-state-follows-statically-reachable-control-flow-paths), [Every expression has one defined evaluation order](#every-expression-has-one-defined-evaluation-order), [A value pattern is an expression](#a-value-pattern-is-an-expression), [An intersection type combines traits and interfaces with the same capability and ephemerality](#an-intersection-type-combines-traits-and-interfaces-with-the-same-capability-and-ephemerality), [A type alias is a transparent name for its body](#a-type-alias-is-a-transparent-name-for-its-body), [Type parameter constraints and `iftype` conditions require exact capability matching](#type-parameter-constraints-and-iftype-conditions-require-exact-capability-matching), [Pony type checks generic types and methods once at definition](#pony-type-checks-generic-types-and-methods-once-at-definition), [Viewpoint adaptation maps a member's capability through the origin's capability](#viewpoint-adaptation-maps-a-members-capability-through-the-origins-capability), [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver), and type safety and memory safety in [Safety and diagnostics](ENGINEERING.md#safety-and-diagnostics). Because `match` and `as` test runtime type descriptors without testing capabilities, Pony must prove capability and ephemerality safety statically across every runtime-matching alternative after expanding transparent type aliases, using each intersection's shared capability and ephemerality, and resolving tuple capabilities elementwise. Because `match` captures bind `let` locals and value patterns pass operands to `eq()` parameters (whereas `expr as T` preserves `T`'s ephemerality), Pony forbids ephemeral `iso^` and `trn^` in captures and `eq()` parameters and requires assignability and aliasing safety. While Pony leaves ephemeral type arguments against non-ephemeral constraints unspecified, Pony also runs the temporary instantiation-time re-check for all three static rules. Because `match` tests cases top-to-bottom and tuple elements left-to-right without evaluating guards or non-qualifying value patterns statically, static reachability (using the same distinctions as static exhaustiveness) determines when an earlier case can expose an ephemeral operand and fall through to a later case. Pony also propagates `indeterminate` outcomes across union alternatives, `&` type-constraint branches, and static cross-case fallthrough checks under **Every sub-check must hold**, so Pony never silently drops a constraint, branch, alternative, or fallthrough path whose check finishes as `indeterminate`. Silently dropping one would skip capability and ephemerality checks on a matching runtime value, violating [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member), [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors), and type and memory safety. Checking capabilities against only one alternative of a union, or skipping instantiation or viewpoint checks, would violate type and memory safety by creating invalid mutable or `val` aliases. Ignoring static cross-case fallthrough on ephemeral operands, or skipping aliasing or ephemerality checks on `match` captures, `eq()` parameters, or `as` targets, would likewise violate type and memory safety by duplicating `iso` or `trn` references or creating incompatible aliases.

In the example below, `cast_ref` needs no `consume` and `take_val` consumes `s` so `String iso^` converts safely to `String val`. Matching non-ephemeral `s` against `String val`, or exposing `consume s` as `String box` in a guarded case before capturing `String iso` in a later case, is a compile error:

```pony
primitive MatchAsExample
  fun cast_ref(x: (String ref | None)): String ref ? =>
    x as String ref

  fun take_val(s: String iso): String val =>
    match consume s
    | let v: String val => v
    end

  // Compile error: non-ephemeral `String iso` cannot bind to `String val`:
  // fun bad_alias(s: String iso): String val =>
  //   match s | let v: String val => v else "" end

  // Compile error: `box` exposed in the guarded case is pairwise alias-incompatible with `iso`:
  // fun bad_fallthrough(s: String iso): String iso^ =>
  //   match consume s
  //   | let a: String box if a.size() > 0 => recover String end
  //   | let b: String iso => consume b
  //   end
```

#### Extracting a tuple from an empty interface excludes opaque `tag` and requires element safety and pairwise alias compatibility

Pony applies empty-interface tuple extraction rules to a `match` or `as` across every valid instantiation of enclosing type parameters and `this->` viewpoints in the check's connected dependency component (within their constraints and any enclosing `iftype` bounds; see **Connected dependency component** in [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member)). These rules apply whenever a runtime-matching operand alternative (at top level or at a matching tuple position) is an empty interface and the corresponding part of the `match` pattern or `as` target matches a tuple against it. In each instantiation, every occurrence of the same type parameter takes the same type, and each `this->` takes one concrete capability from its originating `fun box` method's capability range. Occurrences of `this->` bound to the same `fun box` method's receiver take the same capability, while `this->` viewpoints bound to different methods vary independently (see [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver)). While Pony leaves ephemeral type arguments against non-ephemeral constraints unspecified, Pony also re-checks all three rules below at each instantiation (see [Pony type checks generic types and methods once at definition](#pony-type-checks-generic-types-and-methods-once-at-definition)).

For every such instantiation, Pony first expands type aliases, distributes unions over tuples, and resolves viewpoints and alias modifiers (`!`). On the operand side, these rules apply to empty interfaces appearing directly or inside a tuple, union, type alias, viewpoint, or type parameter. They also apply to any operand intersection alternative whose every member is an empty interface under that instantiation. On such an operand intersection, Pony uses the shared capability and ephemerality of its members.

On the pattern or target side, these rules apply to tuple patterns, tuple types (in captures, `as` targets, or value-pattern `eq()` parameters), and type parameters that can take a tuple type argument, whether directly or inside a tuple, union, type alias, or viewpoint. Each value pattern contributes its `eq()` parameter type (including all leaf elements when that parameter type is a tuple or a type parameter bound to a tuple), not the value-pattern expression's own type. For a union on the pattern or target side, Pony exempts a matching operand alternative `A` from failing a tuple member `M` under **Union-member coverage** in [`match` and `as` test runtime type descriptors, never capabilities](#match-and-as-test-runtime-type-descriptors-never-capabilities) when some non-union member `M'` of that union (whether a non-tuple member or a safe tuple member, after expanding transparent type aliases and distributing unions over tuples) satisfies two conditions. First, `M'` satisfies **Direct capability and ephemerality safety** on `(A, M')` (including the three rules below when `M'` is a tuple). Second, `M'` covers every valid Pony type `R` matching both `A` and `M` under capability-ignoring runtime type checking.

Pony enforces three rules:

- **Opaque `tag` exclusion**: Pony rejects any matching instantiation where the operand empty interface's capability is `tag`. A `tag` reference is opaque, and garbage collection does not trace fields or tuple elements through it, so reading tuple elements through `tag` risks use-after-free.
- **Element capability safety**: Under every matching instantiation, Pony checks every leaf element other than untyped `_` across all nesting depths, including `let _: T` captures and value-pattern `eq()` parameter leaves. For each such leaf, the operand empty interface's capability and ephemerality must satisfy the static capability rules in [Pony proves capability and ephemerality safety statically in `match` and `as`](#pony-proves-capability-and-ephemerality-safety-statically-in-match-and-as) against that leaf's type.
- **Pairwise alias compatibility**: Pony applies this rule whenever the operand empty interface's capability is `iso`, `iso^`, `trn`, or `trn^`:
  - Pony checks every pair of distinct leaf positions other than untyped `_` across all nesting depths in that matched part of the pattern or target, including `let _: T` captures and value-pattern `eq()` parameter leaves. Every such pair must be pairwise alias-compatible (as defined under **Direct capability and ephemerality safety** in [`match` and `as` test runtime type descriptors, never capabilities](#match-and-as-test-runtime-type-descriptors-never-capabilities)).
  - Pony checks pairwise alias compatibility across every matching instantiation, viewpoint, and union alternative (including repeated or mixed type parameters).
  - When a matching instantiation binds a pattern-side or target-side type parameter `T` to a tuple (whether `T` appears directly or inside a compound type, type alias, viewpoint, or `eq()` parameter), Pony treats `T`'s leaf elements (after any viewpoint adaptation) as distinct leaf positions. Pony checks those leaf positions for pairwise alias compatibility both internally and against every other distinct leaf position other than untyped `_` in that matched part of the pattern or target. When the instantiation binds `T` to a non-tuple type, Pony treats `T` as a single leaf position and checks it against sibling leaf positions.

Across all three rules above, Pony combines checks across union operand alternatives under **Every sub-check must hold**. For `&` type constraints and distributed unions of `&` type constraints, Pony applies **Universal safety, validity, and subtyping checks** in [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member). For each operand alternative `A` and each tuple member `M` of the pattern or target (including inside a union pattern or target), Pony applies the three-way **Non-overlap**, **Direct capability and ephemerality safety** (the three tuple-extraction rules above), and **Union-member coverage** check under **Negation**, **Every sub-check must hold**, and **At least one sub-check must hold** as specified in [`match` and `as` test runtime type descriptors, never capabilities](#match-and-as-test-runtime-type-descriptors-never-capabilities). When **Non-overlap** holds, when all three tuple-extraction rules pass directly, or when a safe covering member `M'` (non-tuple or tuple) satisfies **Union-member coverage**, the check succeeds. When **Non-overlap** and the three tuple-extraction rules fail while **Union-member coverage** finishes as `indeterminate` (or when **Non-overlap** finishes as `indeterminate` while the other two checks fail), the combined check finishes as `indeterminate` and Pony rejects the `match` or `as` with a compile error (see [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors)).

This follows from [`match` and `as` test runtime type descriptors, never capabilities](#match-and-as-test-runtime-type-descriptors-never-capabilities), [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors), [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member), [Tuple elements keep their own subtyping rules](#tuple-elements-keep-their-own-subtyping-rules), [An intersection type combines traits and interfaces with the same capability and ephemerality](#an-intersection-type-combines-traits-and-interfaces-with-the-same-capability-and-ephemerality), [A type alias is a transparent name for its body](#a-type-alias-is-a-transparent-name-for-its-body), [Type parameter constraints and `iftype` conditions require exact capability matching](#type-parameter-constraints-and-iftype-conditions-require-exact-capability-matching), [Pony type checks generic types and methods once at definition](#pony-type-checks-generic-types-and-methods-once-at-definition), [Viewpoint adaptation maps a member's capability through the origin's capability](#viewpoint-adaptation-maps-a-members-capability-through-the-origins-capability), [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver), [Pony proves capability and ephemerality safety statically in `match` and `as`](#pony-proves-capability-and-ephemerality-safety-statically-in-match-and-as), and type safety, memory safety, and no crashes in [Safety and diagnostics](ENGINEERING.md#safety-and-diagnostics). Because a tuple subtypes an empty interface when every element subtypes that interface with the same capability, an empty-interface operand guarantees each element satisfies that capability individually (after expanding type aliases and resolving intersection capabilities), not that distinct elements are unaliased. Because runtime checks never test capabilities, Pony must check element capability safety statically; because `iso` and `trn` empty interfaces can wrap aliased elements, Pony must enforce pairwise alias compatibility; and because `tag` is opaque to garbage collection, Pony cannot read tuple elements through `tag`. While Pony leaves ephemeral type arguments against non-ephemeral constraints unspecified, Pony also runs the temporary instantiation-time re-check for all three rules (for example, so `T!` instantiated with `String iso^` cannot split `Any iso^` into `(String iso, String iso)`). Reading tuple elements from an opaque `tag` reference violates memory safety and can crash by dereferencing garbage-collected elements. Skipping element capability checks upgrades or converts tuple elements (such as `tag` or `box` to `ref`, or `val` to `ref`), violating type and memory safety. Skipping pairwise alias compatibility checks splits an aliased object or shared object graph inside `Any iso` or `Any trn` into incompatible aliases such as `(String iso, String iso)` or `(String ref, String val)`, violating type and memory safety. Silently dropping a union operand alternative or `&` type-constraint branch whose check finishes as `indeterminate`, or treating an `indeterminate` union-member coverage check as exempting an operand alternative that fails the tuple-extraction rules, would skip the tuple-extraction checks on a matching runtime value, violating [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors), [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member), and type and memory safety in [Safety and diagnostics](ENGINEERING.md#safety-and-diagnostics).

In the example below, `extract_val` safely extracts two `String val` elements from `Any val`. Extracting a tuple from `Any tag`, upgrading `Any box` to `String ref`, or splitting `Any iso^` into `(String iso, String iso)` is a compile error:

```pony
primitive EmptyInterfaceTupleExample
  fun extract_val(x: Any val): String val =>
    match x
    | (let a: String val, let b: String val) => a + b
    else
      ""
    end

  // Compile error: opaque `Any tag` cannot match a tuple:
  // fun bad_tag(x: Any tag) => match x | (let a: String tag, let b: String tag) => None end

  // Compile error: `Any box` cannot provide `String ref`:
  // fun bad_elem(x: Any box) => match x | (let a: String ref, let b: String box) => None end

  // Compile error: `(String iso, String iso)` is pairwise alias-incompatible:
  // fun bad_iso(x: Any iso) => match consume x | (let a: String iso, let b: String iso) => None end
```

### Compiler-generated calls

#### Pony applies the same static safety checks to compiler-generated calls as to explicit method calls

Pony applies the same static safety checks to compiler-generated calls as to explicit method calls. Compiler-generated calls include `eq()` in a `match` value pattern, `has_next()` and `next()` in a `for` loop, `dispose()` in a `with` block, `Array.create()` and `push()` in an array literal, implicit `create()` and `apply()` calls, operator calls, index reads, and `update()` in index updates. Pony applies three static safety checks to these calls: `_final`, `\noalloc\`, and the consumed-field check (an expression reassigning a consumed `var` field cannot use that consumed field).

This follows from [`_final` cannot create actors or send messages](#_final-cannot-create-actors-or-send-messages), [A `\noalloc\` method body cannot allocate on the heap, create actors, send messages, call bare lambdas, make direct FFI calls, or reach unverified FFI calls](#a-noalloc-method-body-cannot-allocate-on-the-heap-create-actors-send-messages-call-bare-lambdas-make-direct-ffi-calls-or-reach-unverified-ffi-calls), [Every expression has one defined evaluation order](#every-expression-has-one-defined-evaluation-order), [Variable state follows statically reachable control-flow paths](#variable-state-follows-statically-reachable-control-flow-paths), and type safety, memory safety, and no crashes in [Safety and diagnostics](ENGINEERING.md#safety-and-diagnostics). Each compiler-generated call runs its underlying method at runtime just as an explicit method call does. Skipping `_final`, `\noalloc\`, or consumed-field checks on compiler-generated calls would allow code to bypass the safety rules that Pony enforces on the equivalent explicit call.

In the example below, `Notifier.eq()` sends a message to `Ping`, so Pony rejects matching `_n` against `_n` inside `HasFinal._final()` just as Pony rejects `_n.eq(_n)`:

```pony
actor Ping
  be ping() => None

class Notifier
  let _p: Ping
  new create(p: Ping) => _p = p
  fun box eq(that: Notifier box): Bool =>
    _p.ping()
    true

actor HasFinal
  let _n: Notifier
  new create(p: Ping) => _n = Notifier(p)
  fun _final() =>
    match _n
    | _n => None
    end
```

### Viewpoint and recovery

#### Captures without a value and implicit captures inside `recover` downgrade non-sendable outer variables to `tag`

Inside `recover`, a non-sendable outer local, parameter, or `match` capture downgrades to `tag` in `{()(x) => ...}`, implicit lambda captures, and implicit object literal captures — matching `{()(x = x) => ...}` and `let y = x`. (When the downgraded `tag` type still carries an enclosing `this->` — such as `Array[this->String ref] tag` — capturing it falls under **Unspecified anonymous-type fields** in [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver).)

This follows from [A `recover` expression establishes a lexical isolation boundary](#a-recover-expression-establishes-a-lexical-isolation-boundary), [An object literal is a class that can capture variables](#an-object-literal-is-a-class-that-can-capture-variables), [A lambda is an object literal with an apply method](#a-lambda-is-an-object-literal-with-an-apply-method), and type safety and memory safety in [Safety and diagnostics](ENGINEERING.md#safety-and-diagnostics). Pony evaluates each capture where the literal is written (inside `recover`), so every capture form downgrades non-sendable outer variables to `tag`. Keeping `x`'s outer non-sendable capability in `{()(x) => ...}` or an implicit capture would leak a non-sendable alias across the `recover` boundary, violating [A `recover` expression establishes a lexical isolation boundary](#a-recover-expression-establishes-a-lexical-isolation-boundary) and type and memory safety. Treating `{()(x) => ...}` or implicit captures differently from `{()(x = x) => ...}` would violate [An object literal is a class that can capture variables](#an-object-literal-is-a-class-that-can-capture-variables) and [A lambda is an object literal with an apply method](#a-lambda-is-an-object-literal-with-an-apply-method).

In the example below, `x` downgrades to `C tag` in all three lambdas (`f1`, `f2`, and `f3`):

```pony
class C
  fun tag id(): U8 => 1

actor Main
  new create(env: Env) =>
    let x: C ref = C
    let f1: {(): U8} val = recover val {()(x = x): U8 => x.id()} val end
    let f2: {(): U8} val = recover val {()(x): U8 => x.id()} val end
    let f3: {(): U8} val = recover val {(): U8 => x.id()} val end
```

#### Calling a `box` method on a non-ephemeral `trn` or `.>`-chained `trn^` receiver adapts `this->` with `box`, not `ref` or `trn`

Pony does not apply automatic receiver recovery when calling `fun box` on a non-ephemeral `trn` receiver or a `.>`-chained `trn^` receiver. Pony adapts `this->` with `box`, so `this->Array[U8] ref` becomes `Array[U8] box`.

This follows from [A call is typed by the receiver's static type](#a-call-is-typed-by-the-receivers-static-type), [Viewpoint adaptation maps a member's capability through the origin's capability](#viewpoint-adaptation-maps-a-members-capability-through-the-origins-capability), [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver), [Automatic recovery lifts isolated calls and constructors when only safe values cross the boundary](#automatic-recovery-lifts-isolated-calls-and-constructors-when-only-safe-values-cross-the-boundary), and Pony's type safety and memory safety guarantees (see [Safety and diagnostics](ENGINEERING.md#safety-and-diagnostics)). Adapting `this->` with `ref` would leak a `ref` alias that survives converting `trn` to `val`. Switching between `ref` and `box` based on arguments would break call typing and subtyping monotonicity. Adapting `this->` with `trn` is also unsound because Pony checks `fun box` only for `{ref, val, box}`, where `this->T ref` aliases as itself (unlike `trn`). Under `trn` adaptation, code could store an unconsumed alias of a `ref` field as `T trn` in a mutable `Array[this->T ref] ref` parameter.

In the example below, `h.get()` returns `Array[U8] box`, and assigning it to `Array[U8] ref` is a compile error:

```pony
class Holder
  let arr: Array[U8] ref = Array[U8]
  fun box get(): this->Array[U8] ref => arr

actor Main
  new create(env: Env) =>
    let h: Holder trn = recover trn Holder end
    let ok: Array[U8] box = h.get()
    // Compile error: `box->Array[U8] ref` is `Array[U8] box`, not `ref`:
    // let bad: Array[U8] ref = h.get()
```

#### Written `this->` in a regular lambda literal binds to the lambda's receiver, while propagated `this->` keeps its originating receiver

In a `fun box` method, `{box(x: this->String ref): this->String ref => x}` does not satisfy the expected regular lambda type `{(this->String ref): this->String ref}`. The expected regular lambda type's `this->` belongs to the enclosing `fun box` method rather than to the lambda type's own `apply` method, so the two `this->` viewpoints do not align during structural subtyping and vary independently. Omitting the parameter and return annotations (`{(x) => x}`) keeps the enclosing `fun box` method's `this->` through contextual type inference. Under that inference rule, inferred regular lambda literals match the callback parameter of `List.filter` or `List.map[B]` called on a `this->List[A] ref` receiver (such as a `List[A] ref` field read inside a `fun box`, or `this` inside a `fun box` on `List[A]`), where the expected callback type is `{(this->A!): Bool} box` or `{(this->A!): B^} box`. (If the callback also captures `this` or a `this->`-retaining field, that capture falls under **Unspecified anonymous-type fields** in [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver).)

By contrast, `{box()(s: String ref = String): this->String ref => s}` adapts its captured field `s` through the regular lambda literal's own `apply` receiver, whether called directly or through a named interface such as `interface Getter` with `fun box apply(): this->String ref`. During structural subtyping, `Getter.apply`'s own `this->` aligns with the regular lambda literal's own `apply` method's `this->`. Because a regular lambda type is transparent for written `this->`, a callable type whose `this->` adapts through its own `apply` receiver requires a named `interface` such as `Getter`.

Likewise, an inferred bare lambda literal (`@{(x) => None}`) matching a bare lambda type (`@{(this->String ref): None}`) keeps the enclosing `this->`. By contrast, Pony rejects written `this->` whose first non-transparent enclosing boundary is a bare lambda literal because a bare lambda literal has no receiver.

When a non-bare partial application or object literal appears inside a generic `fun box` whose type-parameter constraint carries `this->` (such as `[X: I[this->String ref] #read](x: X)` with `x~get()`), that propagated `this->` stays bound to the enclosing `fun box` method's receiver instead of rebinding to the anonymous type's own receiver. Keeping the originating binding prevents `val`-to-`ref` aliasing when a caller calls the enclosing `fun box` on a `val` receiver and calls the resulting `ref` lambda. In `Holder.partial` below, `x` has type `X` rather than `I[this->String ref] box` because Pony does not yet specify capturing a value whose own type at the capture site carries `this->` (see **Unspecified anonymous-type fields** in [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver)). Capturing `x: X` gives the captured field type `X`, and Pony propagates `this->` through `X`'s constraint.

This follows from [Interfaces and traits](#interfaces-and-traits), [Bare functions, bare lambdas, and `addressof` follow C ABI and capability rules](#bare-functions-bare-lambdas-and-addressof-follow-c-abi-and-capability-rules), [Substitution of a named equivalent](#substitution-of-a-named-equivalent), [An object literal is a class that can capture variables](#an-object-literal-is-a-class-that-can-capture-variables), [An object literal defines an actor, a primitive, or a class](#an-object-literal-defines-an-actor-a-primitive-or-a-class), [A lambda is an object literal with an apply method](#a-lambda-is-an-object-literal-with-an-apply-method), [Bare lambdas combine as bare lambda types, not unions](#bare-lambdas-combine-as-bare-lambda-types-not-unions), [A partial application produces a lambda that wraps a target method and its bound arguments](#a-partial-application-produces-a-lambda-that-wraps-a-target-method-and-its-bound-arguments), [Contextual type inference is local and flows from expected types](#contextual-type-inference-is-local-and-flows-from-expected-types), [Viewpoint adaptation maps a member's capability through the origin's capability](#viewpoint-adaptation-maps-a-members-capability-through-the-origins-capability), [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver), [The Pony Philosophy](ENGINEERING.md#the-pony-philosophy), and type safety and memory safety in [Safety and diagnostics](ENGINEERING.md#safety-and-diagnostics). A regular lambda literal is an object literal with an `apply` method, and a programmer can replace an object literal with a named equivalent without changing behavior, subject to the exceptions in [Substitution of a named equivalent](#substitution-of-a-named-equivalent) and [A lambda is an object literal with an apply method](#a-lambda-is-an-object-literal-with-an-apply-method). Therefore, written `this->` whose first non-transparent enclosing boundary is a regular lambda literal's `fun box` `apply` method binds to that `apply` method's own receiver. By contrast, a regular lambda type or bare lambda type is a type expression in its enclosing scope, so written `this->` there resolves outward to the enclosing `fun box` method, and Pony propagates that enclosing `this->` through contextual type inference into an inferred regular or bare lambda literal. For any object literal, regular lambda literal, or non-bare partial application carrying one or more propagated enclosing `fun box` `this->` viewpoints, its named equivalent is a generic named type. That generic named type takes one type parameter `V` for each retained unsimplified `this->` and uses `V` as the viewpoint origin (`V->...`). Pony instantiates each `V` with its originating `fun box` method's `this->` viewpoint.

Alternatives would violate these principles:

- **Binding written `this->` inside a regular lambda literal's `fun box` `apply` to the enclosing `fun box`**: Violates [A lambda is an object literal with an apply method](#a-lambda-is-an-object-literal-with-an-apply-method) and [Substitution of a named equivalent](#substitution-of-a-named-equivalent).
- **Binding written `this->` inside a regular lambda type to that lambda type's own `apply` receiver**: Violates [Each `this->` viewpoint binds to one `fun box` method's receiver](#each-this--viewpoint-binds-to-one-fun-box-methods-receiver) (transparent type-expression scoping), makes written `this->` inside `{...}` change meaning by receiver capability (conflicting with **No ambiguity** in [Reading and writing Pony](ENGINEERING.md#reading-and-writing-pony) and **Simplicity** in [The Pony Philosophy](ENGINEERING.md#the-pony-philosophy)), and prevents enclosing-`this->` callback parameters such as `List.filter` (`{(this->A!): Bool} box`) and `List.map` (`{(this->A!): B^} box`).
- **Accepting written `this->` whose first non-transparent enclosing boundary is a bare lambda literal**: Violates [Bare functions, bare lambdas, and `addressof` follow C ABI and capability rules](#bare-functions-bare-lambdas-and-addressof-follow-c-abi-and-capability-rules) and [Bare lambdas combine as bare lambda types, not unions](#bare-lambdas-combine-as-bare-lambda-types-not-unions), because a bare lambda literal has no receiver.
- **Rebinding a propagated `this->` to the anonymous type's own receiver**: Violates type and memory safety. A capturing regular lambda literal or non-bare partial application defines an anonymous `class` with `ref` capability (see [An object literal defines an actor, a primitive, or a class](#an-object-literal-defines-an-actor-a-primitive-or-a-class)). When a caller calls the enclosing `fun box` method on a `val` receiver, rebinding would cause Pony to adapt `this->String ref` through that anonymous `class`'s `ref` receiver as `ref->String ref` (`String ref`), aliasing `val` data as `ref`.

As a consequence, a programmer cannot repeat an enclosing `fun box` method's `this->` explicitly in a regular or bare lambda literal (signature or body) or in an object literal's methods. A programmer also cannot replace an inferred regular lambda literal carrying a propagated enclosing `this->` directly with an `object ... end` literal. Under [The Pony Philosophy](ENGINEERING.md#the-pony-philosophy), Correctness (keeping propagated `this->` bound to its originating receiver) takes precedence over Explicit forms in [Reading and writing Pony](ENGINEERING.md#reading-and-writing-pony). Simplicity and Consistency (preserving [A lambda is an object literal with an apply method](#a-lambda-is-an-object-literal-with-an-apply-method) and [Substitution of a named equivalent](#substitution-of-a-named-equivalent) without adding separate syntax for an enclosing method's `this->`) likewise take precedence over Explicit forms.

In the example below, Pony propagates `Holder.make_id`'s `this->` into `{(x) => x}` through inference. In `make_getter`, the returned regular lambda literal adapts its captured field `s` through its own `apply` receiver. In `partial`, the propagated `this->` on `x~get()` stays bound to `Holder.partial`, so `bad_ref` fails to compile while `h_val.partial(ValBox)` returns `{(): String val}`. In `make_bad`, returning `{box(x: this->String ref): this->String ref => x}` as `{(this->String ref): this->String ref}` is also a compile error because the lambda's own `this->` does not align with `make_bad`'s `this->`:

```pony
interface Getter
  fun box apply(): this->String ref

interface I[A]
  fun box get(): A

class ValBox is I[String val]
  fun box get(): String val => "ok"

class Holder
  fun box make_id(): {(this->String ref): this->String ref} =>
    // Valid: Pony propagates `Holder.make_id`'s `this->` through inference:
    {(x) => x}

  fun box make_getter(): Getter ref =>
    // Valid: written `this->` binds to the lambda's own `apply` receiver:
    {box()(s: String ref = String): this->String ref => s}

  fun box partial[X: I[this->String ref] #read](x: X): {(): this->String ref} =>
    // Compile error: `x~get()()` has type `this->String ref`, not `String ref`:
    // let bad_ref: String ref = x~get()()
    // Valid: propagated `this->` in `X`'s constraint stays bound to `Holder.partial`:
    x~get()

  // Compile error: the lambda's own `this->` varies independently of `make_bad`'s `this->`:
  // fun box make_bad(): {(this->String ref): this->String ref} =>
  //   {box(x: this->String ref): this->String ref => x}

actor Main
  new create(env: Env) =>
    let h_val: Holder val = recover val Holder end
    let id_val: {(String val): String val} = h_val.make_id()
    let get_val: {(): String val} = h_val.partial(ValBox)
    let sv: String val = get_val()
    let g_ref: Getter ref = Holder.make_getter()
    let s_ref: String ref = g_ref()
    let g_box: Getter box = g_ref
    let s_box: String box = g_box()
```

### Type argument inference

#### Call-site inference widens a direct argument's capability to match a capability constraint when unique

When a generic method or constructor call omits its type arguments and Pony infers a type parameter solely from direct parameter positions, Pony widens an inferred capability that does not satisfy the constraint. Pony selects the unique most specific capability that the inferred capability subtypes in the constraint's allowed capability set, including a capability set narrowed by an `&` type constraint. For a concrete capability constraint such as `[A: String box]` (whose allowed capability set is `{box}`), Pony infers `A = String box` when the caller passes a `String ref` or `String iso^`. Passing a non-ephemeral `String iso` is a compile error because `iso` does not subtype `box`. For a capability-set constraint such as `[A: String #read]` (`{ref, val, box}`), Pony infers `A = String box` when the caller passes a `String trn`. Passing a `String iso^` is a compile error because `iso^` subtypes both `ref` and `val` with no unique most specific capability. Likewise, for a narrowed `&` type constraint such as `[A: (String #read & Any #send)]` (whose allowed capability set is `{val}`), Pony infers `A = String val` when the caller passes a `String iso^`. (For whether an ephemeral `iso^` or `trn^` already satisfies a non-ephemeral `iso`, `trn`, `#send`, or `#any` constraint before widening, see [Type parameter constraints and `iftype` conditions require exact capability matching](#type-parameter-constraints-and-iftype-conditions-require-exact-capability-matching).) When Pony infers `A` from a nested position (such as `Array[A]`), Pony does not widen the capability. For `&` type constraints and distributed unions of `&` type constraints, Pony applies **Uniqueness checks** in [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member).

This follows from [Call-site type arguments are inferred locally from call arguments](#call-site-type-arguments-are-inferred-locally-from-call-arguments), [Type parameter constraints and `iftype` conditions require exact capability matching](#type-parameter-constraints-and-iftype-conditions-require-exact-capability-matching), [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member), [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors), [Type arguments of nominal generic types are invariant](#type-arguments-of-nominal-generic-types-are-invariant), and type safety and memory safety in [Safety and diagnostics](ENGINEERING.md#safety-and-diagnostics). Because concrete capability constraints, capability-set constraints, and narrowed `&` type constraints require an exact capability match, instantiating `A` as `String ref` for `[A: String box]` or as `String iso^` for `[A: (String #read & Any #send)]` violates the constraint. Widening `A` to `String box` or `String val` at a direct parameter position produces the same valid instantiation as writing `[String box]` or `[String val]` explicitly. If Pony silently dropped an `&` type constraint or distributed-union branch whose satisfiability finishes as `indeterminate`, Pony could widen to a capability that violates a satisfiable constraint branch or widen despite an ambiguity, violating [Combining type constraints requires a type to satisfy every member](#combining-type-constraints-requires-a-type-to-satisfy-every-member), [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors), and type and memory safety. Leaving nested positions without widening preserves nominal generic invariance.

In the example below, Pony infers `A = String box` in `P.take_box(r)` and `P.take_read(t)`, and `A = String val` in `P.take_val(recover iso String end)`. Both `P.take_arr(arr)` and `P.take_read(consume i)` are compile errors:

```pony
primitive P
  fun take_box[A: String box](s: A): USize => s.size()
  fun take_read[A: String #read](s: A): USize => s.size()
  fun take_val[A: (String #read & Any #send)](s: A): USize => s.size()
  fun take_arr[A: String box](xs: Array[A]): USize => xs.size()

actor Main
  new create(env: Env) =>
    let r: String ref = String
    let t: String trn = recover trn String end
    let i: String iso = recover iso String end
    let arr: Array[String ref] = Array[String ref]
    P.take_box(r)
    P.take_read(t)
    P.take_val(recover iso String end)
    // Compile error: Pony does not widen capabilities from nested positions:
    // P.take_arr(arr)
    // Compile error: `iso^` subtypes both `ref` and `val` in `#read` (ambiguous):
    // P.take_read(consume i)
```

### Recursive subtyping

#### Whole-program checks reject indeterminate subtyping across unrelated packages

Under [Whole-program checking rejects indeterminate layout, dispatch, runtime type, and identity checks](#whole-program-checking-rejects-indeterminate-layout-dispatch-runtime-type-and-identity-checks), Pony runs all four whole-program checks across independently reachable types even when no expression converts one type to another directly and even when the types appear in unrelated packages. For example, when `match x | let i: I => ...` tests an `Any ref` value, Pony checks every independently reachable concrete named type against `I` across packages. Pony also classifies unions appearing in layout- or ABI-determining positions, checks ordered pairs of independently reachable tuples with bare elements across packages, and checks shared runtime type identities and tuple runtime type descriptors across independently reachable concrete named types and same-arity tuple types. If any of those four checks finishes as `indeterminate`, Pony reports a compile error.

Pony bounds cross-package impact through symmetric combination and the independent-reachability rules in [Whole-program checking rejects indeterminate layout, dispatch, runtime type, and identity checks](#whole-program-checking-rejects-indeterminate-layout-dispatch-runtime-type-and-identity-checks). When checking an independently reachable concrete named type `C` against an interface `A`, if any method check finishes as `definitely not a subtype` (for example, because `C` lacks that method or declares an incompatible signature), `C <: A` finishes as `definitely not a subtype` even if another method check finishes as `indeterminate`. Pony reports no compile error for that pair. Likewise, when a union such as `(I1 | I2)` is independently reachable, Pony does not make non-tuple members such as `I1` independently reachable. Therefore, `let u: (I1 | I2) = C` still compiles when `C <: I2` holds even if `C <: I1` finishes as `indeterminate`. Pony also does not make the type arguments of an independently reachable generic instantiation such as `Array[I1 ref]`, or the parameter or return types of an independently reachable bare lambda type (or of a bare lambda whose bare method is not reachable), independently reachable. By contrast, evaluating a bare lambda in reachable code makes its bare method — and therefore its parameter and return types — reachable, and when a tuple or a tuple member of a union is independently reachable, Pony makes its element types independently reachable because Pony tests each element's runtime type directly during runtime tuple `match` and `as`. Pony also skips pairwise checks for shared runtime type identity across standalone polymorphic types and across polymorphic element slots of tuple types outside concrete generic type arguments, because standalone polymorphic types have neither a runtime type identity nor a runtime type descriptor of their own.

This follows from [Whole-program checking rejects indeterminate layout, dispatch, runtime type, and identity checks](#whole-program-checking-rejects-indeterminate-layout-dispatch-runtime-type-and-identity-checks), [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors), [Pony type checks generic types and methods once at definition](#pony-type-checks-generic-types-and-methods-once-at-definition), [Type checking is platform-independent](#type-checking-is-platform-independent), [Union and intersection subtyping is order-independent, handles recursive interfaces, and does not distribute](#union-and-intersection-subtyping-is-order-independent-handles-recursive-interfaces-and-does-not-distribute), [Order of type declarations, methods, intersections, and unions doesn't change meaning](#order-of-type-declarations-methods-intersections-and-unions-doesnt-change-meaning), [Which body runs is decided at runtime, but the types are not](#which-body-runs-is-decided-at-runtime-but-the-types-are-not), [`match` and `as` test runtime type descriptors, never capabilities](#match-and-as-test-runtime-type-descriptors-never-capabilities), [Statically equivalent types share one memory representation and unify in runtime type identity and descriptors](#statically-equivalent-types-share-one-memory-representation-and-unify-in-runtime-type-identity-and-descriptors), [Bare functions, bare lambdas, and `addressof` follow C ABI and capability rules](#bare-functions-bare-lambdas-and-addressof-follow-c-abi-and-capability-rules), [Values of `struct` and bare types carry no per-value runtime type information](#values-of-struct-and-bare-types-carry-no-per-value-runtime-type-information), [Interfaces and traits](#interfaces-and-traits), Correctness in [The Pony Philosophy](ENGINEERING.md#the-pony-philosophy), Minimal impact on other code in [Reading and writing Pony](ENGINEERING.md#reading-and-writing-pony), Third-party libraries in [Building, upgrading, and using libraries](ENGINEERING.md#building-upgrading-and-using-libraries), and All code known at compile time, type safety, memory safety, and no crashes in [Safety and diagnostics](ENGINEERING.md#safety-and-diagnostics). Pony requires the full set of independently reachable concrete subtypes for every independently reachable polymorphic type, consistent layout and C ABI classification for layout- or ABI-determining unions, accurate runtime matching for tuples with bare elements, and consistent descriptors across independently reachable concrete named types and tuple types.

Alternatives would violate these principles:

- **Silently resolving `indeterminate` union-to-concrete classification**: Assigning the wrong memory layout, element size, or C ABI violates [Statically equivalent types share one memory representation and unify in runtime type identity and descriptors](#statically-equivalent-types-share-one-memory-representation-and-unify-in-runtime-type-identity-and-descriptors), [Bare functions, bare lambdas, and `addressof` follow C ABI and capability rules](#bare-functions-bare-lambdas-and-addressof-follow-c-abi-and-capability-rules), [Values of `struct` and bare types carry no per-value runtime type information](#values-of-struct-and-bare-types-carry-no-per-value-runtime-type-information), and [Safety and diagnostics](ENGINEERING.md#safety-and-diagnostics).
- **Treating `indeterminate` dispatch or runtime type checks as `definitely not a subtype`**: Omitting an independently reachable concrete subtype from runtime dispatch or a `match` test for a polymorphic type causes wrong method dispatch or memory corruption at runtime, violating [Which body runs is decided at runtime, but the types are not](#which-body-runs-is-decided-at-runtime-but-the-types-are-not), [`match` and `as` test runtime type descriptors, never capabilities](#match-and-as-test-runtime-type-descriptors-never-capabilities), and [Safety and diagnostics](ENGINEERING.md#safety-and-diagnostics).
- **Treating `indeterminate` runtime checks on tuples with bare elements as non-matching**: Producing wrong runtime `match` or `as` results on tuples with bare elements violates [`match` and `as` test runtime type descriptors, never capabilities](#match-and-as-test-runtime-type-descriptors-never-capabilities), [Bare functions, bare lambdas, and `addressof` follow C ABI and capability rules](#bare-functions-bare-lambdas-and-addressof-follow-c-abi-and-capability-rules), and [Values of `struct` and bare types carry no per-value runtime type information](#values-of-struct-and-bare-types-carry-no-per-value-runtime-type-information).
- **Treating `indeterminate` checks for shared runtime type identity or shared tuple runtime type descriptors as non-equivalent**: Assigning distinct runtime type descriptors or memory representations to equivalent concrete named types or same-arity tuple types violates [`match` and `as` test runtime type descriptors, never capabilities](#match-and-as-test-runtime-type-descriptors-never-capabilities) and [Statically equivalent types share one memory representation and unify in runtime type identity and descriptors](#statically-equivalent-types-share-one-memory-representation-and-unify-in-runtime-type-identity-and-descriptors).
- **Stopping at the first `indeterminate` method check**: Rejecting independently reachable unrelated types based on method declaration order violates [Order of type declarations, methods, intersections, and unions doesn't change meaning](#order-of-type-declarations-methods-intersections-and-unions-doesnt-change-meaning) and [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors).

Reporting whole-program `indeterminate` errors across unrelated packages follows Correctness in [The Pony Philosophy](ENGINEERING.md#the-pony-philosophy), which takes precedence over Minimal impact on other code in [Reading and writing Pony](ENGINEERING.md#reading-and-writing-pony) and Third-party libraries in [Building, upgrading, and using libraries](ENGINEERING.md#building-upgrading-and-using-libraries). Pony keeps cross-package impact minimal through declaration validity (see [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors)), symmetric combination, and the independent-reachability boundaries above (see [Whole-program checking rejects indeterminate layout, dispatch, runtime type, and identity checks](#whole-program-checking-rejects-indeterminate-layout-dispatch-runtime-type-and-identity-checks)). When using types from two third-party packages produces a whole-program `indeterminate` conflict in an application, Pony rejects the build rather than silently treating the `indeterminate` check as `definitely not a subtype`, non-matching, or non-equivalent. The application author must avoid making both conflicting types independently reachable together or update one of the packages (for example, by adding a distinguishing method to break the structural overlap, using a nominal `trait` when the types are unrelated, or adding a provides-list entry when the author intends one type to implement the other). Programmers writing portable code must also avoid relying on finitely settling expansive recursive cycles across implementations or compiler versions, though two conforming implementations never both compile a program with different runtime behavior (see **Priority rationale** in [Finite recursive subtyping terminates without an arbitrary depth limit, and indeterminate checks are compile errors](#finite-recursive-subtyping-terminates-without-an-arbitrary-depth-limit-and-indeterminate-checks-are-compile-errors)).

In the example below, `GrowBare[U8]` lacks `bar()`, so checking `GrowBare[U8] <: NeedBar` finishes as `definitely not a subtype` and matching `x: Any ref` against `NeedBar` compiles. By contrast, no method check of `LoopI` finishes as `definitely not a subtype` for `GrowBare[U8]` and `GrowBare[U8]` provides no type satisfying `LoopI`, so matching `x: Any ref` against `LoopI` is a compile error:

```pony
class W[X]

interface LoopI
  fun f(): LoopI

interface NeedBar
  fun f(): NeedBar
  fun bar(): U32

class GrowBare[X]
  fun f(): GrowBare[W[X]] => GrowBare[W[X]]

actor Main
  new create(env: Env) =>
    let x: Any ref = GrowBare[U8]
    match x
    | let b: NeedBar => b.bar()
    else None
    end
    // Compile error: `GrowBare[U8]` and `LoopI` are both independently reachable,
    // and checking `GrowBare[U8] <: LoopI` finishes as `indeterminate`:
    // match x
    // | let i: LoopI => i.f()
    // else None
    // end
```
