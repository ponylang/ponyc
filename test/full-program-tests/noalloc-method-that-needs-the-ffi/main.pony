// Without the FFI, no primitive is a ref when the program runs, and no actor is
// a val. So the check of \noalloc\ methods skips the versions of a method for
// these receivers. Only they allocate here.
class X

primitive AllocatesIf
  fun is_ref[A: X #read](n: USize): USize =>
    iftype A <: X ref then allocate(n) else n end

  fun is_val[A: X #read](n: USize): USize =>
    iftype A <: X val then allocate(n) else n end

  fun allocate(n: USize): USize =>
    let array = Array[USize](n)
    array.push(n)
    array.size() + 100

interface I
  fun calls_own(n: USize): USize

trait J
  fun \noalloc\ calls_own(n: USize): USize

trait T
  fun \noalloc\ calls_own(n: USize): USize => this.own(n)
  fun \noalloc\ own(n: USize): USize => n + 10

primitive P is (T & J)
  fun \noalloc, inline\ own(n: USize): USize =>
    AllocatesIf.is_ref[this->X ref](n)

class C is (T & J)

trait U
  fun calls_own(n: USize): USize => this.own(n)
  fun own(n: USize): USize

primitive Q is U
  fun own(n: USize): USize => AllocatesIf.is_ref[this->X ref](n)

class D is U
  fun own(n: USize): USize => n

// A call on a Many ref has too many targets to become direct calls. The check
// can't follow it, so each method that it can run must be \noalloc\.
trait Many
  fun \noalloc\ get(n: USize): USize

primitive ManyP is Many
  fun \noalloc\ get(n: USize): USize => AllocatesIf.is_ref[this->X ref](n)

class Many1 is Many
  fun \noalloc\ get(n: USize): USize => n + 1

class Many2 is Many
  fun \noalloc\ get(n: USize): USize => n + 2

class Many3 is Many
  fun \noalloc\ get(n: USize): USize => n + 3

class Many4 is Many
  fun \noalloc\ get(n: USize): USize => n + 4

class Many5 is Many
  fun \noalloc\ get(n: USize): USize => n + 5

primitive Call
  // This becomes direct calls to the methods of P and C.
  fun \noalloc, noinline\ directly(j: J ref, n: USize): USize =>
    j.calls_own(n)

  fun \noalloc, noinline\ virtually(many: Many ref, n: USize): USize =>
    many.get(n)

  // Q's methods aren't \noalloc\. The match can't give a Q ref.
  fun \noalloc, noinline\ in_match(u: U ref, n: USize): USize =>
    match u
    | let q: Q ref => q.calls_own(n)
    else
      n
    end

actor Main
  new create(env: Env) =>
    let n = env.args.size()
    let i: I ref = C
    env.out.print(i.calls_own(n).string())
    env.out.print(P.calls_own(n).string())
    env.out.print(Call.directly(C, n).string())
    env.out.print(own(n).string())
    env.out.print(Call.in_match(D, n).string())

    let box': Many box = ManyP
    env.out.print(box'.get(n).string())
    let all = [as Many ref: Many1; Many2; Many3; Many4; Many5]
    for many in all.values() do
      env.out.print(Call.virtually(many, n).string())
    end

  fun \noalloc\ own(n: USize): USize => AllocatesIf.is_val[this->X ref](n)
