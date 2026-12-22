// A generic class that provides no trait: mk returns (Get[A] & Marker), and f
// calls string() on mk().get() inside iftype A <: Stringable val.
// Q[(U8 | None)] must print 7 and the Array[U8] version must print "other".
interface val Get[A: Any val]
  fun get(): A
interface val Marker

class val V[A: Any val] is Get[A]
  let _v: A
  new val create(v: A) => _v = v
  fun get(): A => _v

class Q[A: Any val]
  let _b: (Get[A] & Marker)
  new create(b: (Get[A] & Marker)) => _b = b
  fun mk(): (Get[A] & Marker) => _b
  fun f(): String =>
    iftype A <: Stringable val then mk().get().string() else "other" end

actor Main
  new create(env: Env) =>
    env.out.print(Q[(U8 | None)](V[(U8 | None)](U8(7))).f())
    env.out.print(Q[(Array[U8] val | None)](
      V[(Array[U8] val | None)]([as U8: 1])).f())
