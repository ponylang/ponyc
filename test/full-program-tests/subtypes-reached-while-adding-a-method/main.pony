// Adding `f` to the subtypes of `T` adds more subtypes of `T`. A loop over the
// hash map of subtypes that also adds to it can miss one, depending on the
// class names. With these names, such a loop misses one in a 64-bit ponyc, so
// don't change them. Reachability analysis goes over a body from its end, so
// the `push` calls must also come after the call to `f`.
trait val T
  fun val f(): T
  fun name(): String

class val Ecaj is T
  fun val f(): Ahoa => Ahoa
  fun name(): String => "Ecaj"

class val Ahoa is T
  fun val f(): Ahoa => Ahoa
  fun name(): String => "Ahoa"

class val Gmle is T
  fun val f(): Bcpn => Bcpn
  fun name(): String => "Gmle"

class val Bcpn is T
  fun val f(): Bcpn => Bcpn
  fun name(): String => "Bcpn"

class val Mgio is T
  fun val f(): Anlb => Anlb
  fun name(): String => "Mgio"

class val Anlb is T
  fun val f(): Anlb => Anlb
  fun name(): String => "Anlb"

actor Main
  new create(env: Env) =>
    let ts = Array[T]
    var i: U8 = 0
    while i < 2 do
      for t in ts.values() do
        env.out.print(t.f().name())
      end
      if i == 0 then
        ts.push(Ecaj)
        ts.push(Gmle)
        ts.push(Mgio)
      end
      i = i + 1
    end
