// Only the capability of the type argument stops Sums from taking it. The body
// of its method isn't compiled with it, because it can't read a tag.
trait val Sums
  fun f[A: Array[U8] #read](a: A): U8 =>
    var total: U8 = 0
    for x in a.values() do total = total + x end
    total

trait val TakesTag
  fun f[A: Array[U8] #any](a: A): U8

type Tag is Array[U8] tag

class val OnlySums is Sums

class val Both is (TakesTag & Sums)
  fun f[A: Array[U8] #any](a: A): U8 => 7

primitive Consumes
  fun apply[A: Array[U8] #any](a: A, both: (TakesTag & Sums)): U8 =>
    both.f[A^](consume a)

actor Main
  new create(env: Env) =>
    let only: Sums = OnlySums
    let both: (TakesTag & Sums) = Both
    env.out.print(only.f[Array[U8]]([1; 2]).string())
    env.out.print(both.f[Array[U8] tag](Array[U8]).string())
    env.out.print(Consumes[Array[U8] tag](Array[U8], both).string())
    env.out.print(both.f[Tag](Array[U8]).string())
