class W[A]
interface GrowTwo[A]
  fun f(): GrowTwo[W[A]]
interface GrowThree[A]
  fun f(): GrowThree[W[A]]
class Impl
  fun f(): GrowThree[W[U8]] => f()
class K
trait T2
class Foo[A]
type Un is ((Impl val & GrowTwo[U8] val) | K ref)
type Sat is (Impl val & GrowTwo[U8] val)
class C[A: Sat]
  fun f(x: A val): A val => x
actor Main
  new create(env: Env) => None
