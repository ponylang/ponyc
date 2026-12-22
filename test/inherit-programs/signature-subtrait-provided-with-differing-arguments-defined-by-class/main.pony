// Sub gets Gen's methods under two sets of type arguments and defines neither.
// Resolved defines both, and TakesMiddle gets both from Middle. Expects those
// methods, also in calls through Sub, Gen[U8] and Gen[String]. A call through
// a trait uses that trait's default argument.
trait Gen[A: Any val]
  fun label(x: U8 = 3): String => "gen" + x.string()
  fun grouped[T: Any val](): String => "gen"
  fun grouped[T: Any val](): String iftype T <: U8 => "gen8"

trait Sub is (Gen[U8] & Gen[String])

class Resolved is Sub
  new create() => None
  fun label(x: U8 = 4): String => "class" + x.string()
  fun grouped[T: Any val](): String => "class"
  fun grouped[T: Any val](): String iftype T <: U8 => "class8"

trait Middle is Sub
  fun label(x: U8 = 5): String => "middle" + x.string()
  fun grouped[T: Any val](): String => "middle"
  fun grouped[T: Any val](): String iftype T <: U8 => "middle8"

primitive TakesMiddle is Middle

// Pair[U8, U8] makes both sets the same, but the object literal still has to
// define label.
trait Pair[A: Any val, B: Any val] is (Labels[A] & Labels[B])
trait Labels[A: Any val]
  fun label(x: U8 = 3): String => "labels" + x.string()

actor Main
  new create(env: Env) =>
    let c = Resolved
    let sub: Sub = c
    let gen_u8: Gen[U8] = c
    let gen_string: Gen[String] = c
    env.out.print(c.label() + " " + sub.label() + " " + gen_u8.label() + " " +
      gen_string.label())
    env.out.print(sub.grouped[U8]() + " " + sub.grouped[U16]())
    env.out.print(TakesMiddle.label() + " " + TakesMiddle.grouped[U8]())

    let pair =
      object is Pair[U8, U8]
        fun label(x: U8 = 6): String => "object" + x.string()
      end
    env.out.print(pair.label())
