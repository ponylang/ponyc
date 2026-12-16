"""
Regression test for https://github.com/ponylang/ponyc/issues/2227

Tuple literals assigned to a union-of-tuples type produced incorrect
match results because inner tuple elements were stored inline instead
of being boxed as union values.
"""
use @pony_os_stdout[Pointer[None]]()
use @fprintf[I32](stream: Pointer[None], fmt: Pointer[U8] tag, ...)
use @exit[None](status: I32)

type TimeStamp is (I64, I64)
type Principal is String

primitive NOP
primitive Dependency

primitive Link
primitive Unlink
primitive Spawn

type ID is String

type DependencyOp is ((Link, ID) | (Unlink, ID) | Spawn)

type Change is (
  ( TimeStamp , Principal , NOP        , None           )
  | ( TimeStamp , Principal , Dependency , DependencyOp   )
)

type OuterChange is (Change | None)

type WrappedChange is (((U64, DependencyOp), U64) | None)

primitive CheckChange
  fun check(cc: Change): Bool =>
    match cc
    | (let t: TimeStamp, let p: Principal, let a: Dependency,
       let v: DependencyOp) =>
      match v
      | (Link, let vw: ID) => true
      | (Unlink, let vw: ID) => false
      | Spawn => false
      end
    else
      false
    end

  fun check_outer(oc: OuterChange): Bool =>
    match oc
    | let cc: Change => check(cc)
    | None => false
    end

  fun check_pair(pair: (Change, U64)): Bool =>
    check(pair._1)

  fun check_with_tag(cc: Change, n: U64): Bool =>
    (n == 1) and check(cc)

  fun check_tag_first(n: U64, cc: Change): Bool =>
    (n == 1) and check(cc)

  fun check_wrapped(w: WrappedChange): Bool =>
    match w
    | ((let n: U64, let v: DependencyOp), let k: U64) =>
      (k == 2) and (n == 1) and
        match v
        | (Link, let vw: ID) => true
        | (Unlink, let vw: ID) => false
        | Spawn => false
        end
    else
      false
    end

actor Main
  new create(env: Env) =>
    // Test 1: Tuple literal assigned to union (the bug).
    let cc1: Change = ((0, 0), "bob", Dependency, (Link, "123"))
    if not CheckChange.check(cc1) then
      @fprintf(@pony_os_stdout(), "FAIL: literal tuple\n".cstring())
      @exit(1)
    end

    // Test 2: Tuple constructed via intermediate variable (always worked).
    let vv: DependencyOp = (Link, "456")
    let cc2: Change = ((0, 0), "bob", Dependency, vv)
    if not CheckChange.check(cc2) then
      @fprintf(@pony_os_stdout(), "FAIL: constructed tuple\n".cstring())
      @exit(1)
    end

    // Test 3: Tuple literal passed directly as function argument.
    if not CheckChange.check(((1, 2), "alice", Dependency, (Link, "789"))) then
      @fprintf(@pony_os_stdout(), "FAIL: argument tuple\n".cstring())
      @exit(1)
    end

    // Test 4: Recover block producing a tuple element whose type gets widened.
    // Exercises whether the type widening interacts correctly with AST nodes
    // that were transformed during earlier passes (recover creates scope
    // changes that sugar/refer process before expr).
    let cc4: Change = ((0, 0), "bob", Dependency, (Link,
      recover val
        let s: String = "abc"
        s + "def"
      end))
    if not CheckChange.check(cc4) then
      @fprintf(@pony_os_stdout(), "FAIL: recover in tuple element\n".cstring())
      @exit(1)
    end

    // Test 5: Lambda inside a recover block producing a tuple element.
    // Lambdas are desugared into object literals during the sugar pass and
    // require pass catchup. If the type widening conflicts with the caught-up
    // AST, this will fail at compile time or produce wrong results.
    let cc5: Change = ((0, 0), "bob", Dependency, (Link,
      recover val
        let f = {(s: String): String => s + "!" }
        f("123")
      end))
    if not CheckChange.check(cc5) then
      @fprintf(@pony_os_stdout(), "FAIL: lambda in tuple element\n".cstring())
      @exit(1)
    end

    // Test 6: Object literal producing a tuple element.
    // Object literals, like lambdas, create new type definitions during expr
    // and require pass catchup on the generated AST.
    let cc6: Change = ((0, 0), "bob", Dependency, (Link,
      object val is Stringable
        fun string(): String => "obj"
      end.string()))
    if not CheckChange.check(cc6) then
      @fprintf(@pony_os_stdout(), "FAIL: object literal in tuple element\n".cstring())
      @exit(1)
    end

    // Test 7: Destructuring assignment with a union-of-tuples element.
    var cc7: Change = ((0, 0), "bob", NOP, None)
    (cc7, _) = (((0, 0), "bob", Dependency, (Link, "destr")), "")
    if not CheckChange.check(cc7) then
      @fprintf(@pony_os_stdout(), "FAIL: destructuring tuple\n".cstring())
      @exit(1)
    end

    // Test 8: Plain tuple variable and call argument with a union element.
    let pair: (Change, U64) = (((0, 0), "bob", Dependency, (Link, "pair")), 1)
    if not CheckChange.check_pair(pair) then
      @fprintf(@pony_os_stdout(), "FAIL: plain tuple variable\n".cstring())
      @exit(1)
    end
    if not CheckChange.check_pair(
      (((0, 0), "bob", Dependency, (Link, "arg")), 2))
    then
      @fprintf(@pony_os_stdout(), "FAIL: plain tuple argument\n".cstring())
      @exit(1)
    end

    // Test 9: Doubly parenthesized assignment and parenthesized call argument.
    let cc9: Change = ((((0, 0), "bob", Dependency, (Link, "paren-assign"))))
    if not CheckChange.check(cc9) then
      @fprintf(@pony_os_stdout(), "FAIL: parenthesized assignment\n".cstring())
      @exit(1)
    end
    if not CheckChange.check(
      (((0, 0), "bob", Dependency, (Link, "paren-arg"))))
    then
      @fprintf(@pony_os_stdout(), "FAIL: parenthesized argument\n".cstring())
      @exit(1)
    end

    // Test 10: Nested union type alias.
    let cc10: OuterChange = ((0, 0), "bob", Dependency, (Link, "nested-alias"))
    if not CheckChange.check_outer(cc10) then
      @fprintf(@pony_os_stdout(), "FAIL: nested union alias\n".cstring())
      @exit(1)
    end

    // Test 11: Partial application capturing a tuple for a union parameter.
    let check_partial = CheckChange~check_with_tag(
      ((0, 0), "bob", Dependency, (Link, "partial")))
    if not check_partial(1) then
      @fprintf(@pony_os_stdout(), "FAIL: partial application\n".cstring())
      @exit(1)
    end

    // Test 12: Plain tuple nested inside a union variant (literal and var).
    let w1: WrappedChange = ((U64(1), (Link, "nested")), U64(2))
    if not CheckChange.check_wrapped(w1) then
      @fprintf(@pony_os_stdout(), "FAIL: wrapped tuple literal\n".cstring())
      @exit(1)
    end
    let inner_var: (U64, (Link, ID)) = (U64(1), (Link, "nested-var"))
    let w2: WrappedChange = (inner_var, U64(2))
    if not CheckChange.check_wrapped(w2) then
      @fprintf(@pony_os_stdout(), "FAIL: wrapped tuple variable\n".cstring())
      @exit(1)
    end

    // Test 13: Partial application binding a trailing named union parameter.
    let check_named = CheckChange~check_tag_first(
      where cc = ((0, 0), "bob", Dependency, (Link, "named-partial")))
    if not check_named(1) then
      @fprintf(@pony_os_stdout(), "FAIL: named partial application\n".cstring())
      @exit(1)
    end
