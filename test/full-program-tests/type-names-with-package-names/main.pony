// Each package here has a name that can make two different types, or two
// different lists of type arguments, look the same in ponyc's internal names.
use u2 = "u2"
use i2 = "i2"
use t2 = "t2"
use foo = "foo"
use other = "foo_"
use one_dash = "1-"
use one_underscore = "1_"
use llvm = "llvm"

class val Foo
class val Bar
class val Baz

trait val TraitFoo
trait val TraitBar
trait val TraitBaz
class val BothTraits is (TraitFoo & i2.TraitBar)

primitive Which
  fun apply[A: Any val, B: Any val](a: Any val): U8 =>
    match a
    | let x: A => 1
    | let x: B => 2
    else 0
    end

class val WhichClass[A: Any val, B: Any val]
  fun apply(a: Any val): U8 =>
    match a
    | let x: A => 1
    | let x: B => 2
    else 0
    end

actor Main
  new create(env: Env) =>
    if unions() and union_in_class() and intersections() and tuples() and
      private_type() and directories()
    then
      env.exitcode(1)
    end

  fun unions(): Bool =>
    (Which[(Foo | u2.Bar), Baz](Foo) == 1) and
      (Which[u2.Foo, (Bar | Baz)](Foo) == 0) and
      (Which[u2.Foo, (Bar | Baz)](Bar) == 2)

  fun union_in_class(): Bool =>
    (WhichClass[(Foo | u2.Bar), Baz](Foo) == 1) and
      (WhichClass[u2.Foo, (Bar | Baz)](Foo) == 0) and
      (WhichClass[u2.Foo, (Bar | Baz)](Bar) == 2)

  fun intersections(): Bool =>
    (Which[(TraitFoo & i2.TraitBar), TraitBaz](BothTraits) == 1) and
      (Which[i2.TraitFoo, (TraitBar & TraitBaz)](BothTraits) == 0)

  fun tuples(): Bool =>
    (Which[(Foo, t2.Bar), Baz]((Foo, t2.Bar)) == 1) and
      (Which[t2.Foo, (Bar, Baz)]((Foo, t2.Bar)) == 0) and
      (Which[t2.Foo, (Bar, Baz)]((Bar, Baz)) == 2)

  fun private_type(): Bool =>
    // `_C` in the package `foo`, and `C` in the package `foo_`
    (foo.PrivateC() == 3) and (other.C() == 4)

  fun directories(): Bool =>
    // `1-` and `1_` both turn into the symbol `_1_`, so ponyc adds a number to
    // the second one. LLVM reserves names that start with `llvm.`.
    (one_dash.C() == 5) and (one_underscore.C() == 6) and (llvm.C() == 7)
