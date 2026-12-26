use @printf[I32](fmt: Pointer[U8] tag, ...)
use @call_void[None](receiver: Any tag, f: Pointer[None] tag)
use @call_pointer[Any val](receiver: Any tag, f: Pointer[None] tag)

// C calls methods that return None. C gets a function that returns nothing if
// the static type of the result is None, and one that returns an object if it
// is wider. Each line is printed by the method that C called.
trait T
  fun ref ping()
  fun ref wide(): Any val => "x"

class C is T
  var n: U32 = 0
  fun ref ping() => n = n + 1; @printf("C %d\n".cstring(), n)
  fun ref wide() => @printf("C wide\n".cstring())

class D is T
  fun ref ping() => @printf("D\n".cstring())

// Its ping has the vtable name of T's ping.
trait WidePing
  fun ref ping(): Any val

class E is WidePing
  fun ref ping() => @printf("E\n".cstring())

trait Go
  fun box go()

primitive P is Go
  fun box go() => @printf("P\n".cstring())

class Union
  fun box go(): (None val | None box) => @printf("union\n".cstring()); None

actor Main
  new create(env: Env) =>
    let c: C ref = C
    @call_void(c, addressof c.ping)
    @call_void(c, addressof c.wide)

    let t: T ref = c
    @call_void(t, addressof t.ping)
    let d: T ref = D
    @call_void(d, addressof d.ping)

    match @call_pointer(t, addressof t.wide)
    | None => @printf("None\n".cstring())
    else @printf("not None\n".cstring())
    end

    let e: WidePing ref = E

    match @call_pointer(e, addressof e.ping)
    | None => @printf("None\n".cstring())
    else @printf("not None\n".cstring())
    end

    let p: Go box = P
    @call_void(p, addressof p.go)
    let u: Union ref = Union
    @call_void(u, addressof u.go)

    let me: Main = this
    @call_void(me, addressof me.later)

  be later() => @printf("later\n".cstring())
