// A type parameter's `^` in an object literal's text stays. In T, the iftype
// narrows only A, so `B^` is left as written. In K, the narrowing of A is
// written as A, because Tr[A] breaks Tr's constraint outside the iftype.
// Expects "ok" and "ok".
trait T[A, B: Any iso]
  fun go(a: A, b: B): B^ =>
    iftype A <: Stringable then
      let o = object
        fun take(x: B): B^ => consume x
      end
      let r: B = o.take(consume b)
      consume r
    else
      consume b
    end

class C is T[U8, String iso]

trait Tr[X: Tr[X] iso]
  fun ref tick() => None

class Item is Tr[Item iso]

class K[A: Any iso]
  fun go(a: A): A^ =>
    iftype A <: Tr[A] iso then
      let o = object
        fun take(x: A): A^ => consume x
      end
      let r: A = o.take(consume a)
      consume r
    else
      consume a
    end

actor Main
  new create(env: Env) =>
    let s: String iso = C.go(3, recover String end)
    env.out.print("ok")
    let i: Item iso = K[Item iso].go(recover Item end)
    env.out.print("ok")
