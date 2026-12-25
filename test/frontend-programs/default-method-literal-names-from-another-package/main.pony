// The names in object literals and lambdas in a trait's default methods and
// default arguments mean what they mean in the trait's package: private types,
// types named through the `use` aliases of the trait's file, type aliases,
// default type arguments and lambda types. Here the inheriting package has its
// own `Helper`, `_Secret` and `Box`.
use l = "lib"

primitive Helper
  fun name(): String => "main's Helper"

primitive _Secret
  fun name(): String => "main's _Secret"

class Box
  fun name(): String => "main's Box"

trait T2 is l.T

class C is l.T
  new create() => None

class D is T2
  new create() => None

actor Main
  new create(env: Env) =>
    env.out.print(C.all())
    env.out.print(D.all())
    env.out.print(C.default_argument())
    env.out.print(D.default_argument())
    env.out.print(D.pair())
