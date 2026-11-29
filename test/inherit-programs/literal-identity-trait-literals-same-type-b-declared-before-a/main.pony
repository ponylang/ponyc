// T.a and T.b each return an object literal of T with no fields; each literal
// makes one class. b() reached through a(), through a().a(), and through two
// b() calls gives the same object each time, so all three `is` checks print
// true. T declares b before a; only trait literals appear.
trait T
  fun name(): String => "T"
  fun val b(): T val => object val is T fun name(): String => "B" end
  fun val a(): T val => object val is T fun name(): String => "A" end
class val C is T
  new val create() => None
actor Main
  new create(env: Env) =>
    let x = C.a().a().b()   // $1.b()
    let y = C.a().b()       // b() on a()'s literal
    let z = C.a().a().b().b()
    env.out.print(x.name() + " " + (x is y).string() + " " + (y is z).string() + " " + (x is z).string())
