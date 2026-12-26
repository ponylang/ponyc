// As result-without-default-argument-in-code-shared-by-ephemeral-form. The last
// case of the match has no test at run time, so a C must not get there.
class Cell[A: Any #any]

interface val I
  fun f(x: U8 = 1): U8

interface val J
  fun f(x: U8): U8

interface val Has
  fun get(): I val

trait val HasJ
  fun get(): J val

trait val W[A: Any #any] is HasJ
  fun get(): J val
  fun get(): I val iftype A <: Cell[String iso] ref

class val K1 is I
  new val create() => None
  fun f(x: U8 = 5): U8 => x + 10

class val C is J
  new val create() => None
  fun f(x: U8): U8 => x + 30

class val W1 is W[Cell[String iso] ref]
  new val create() => None
  fun get(): I val => K1

class val W2 is W[Cell[String iso^] ref]
  new val create() => None
  fun get(): J val => C

primitive P
  fun nested[X: HasJ val](x: X): USize =>
    iftype X <: Has val then
      let h: Has val = x
      let u: (I val | Array[U8] val) = h.get()
      match u
      | let i: I val => i.f(6).usize()
      | let a: Array[U8] val => a.size()
      end
    else
      0
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.nested[W[Cell[String iso^] ref] val](W2).string())
    env.out.print(P.nested[W[Cell[String iso] ref] val](W1).string())
