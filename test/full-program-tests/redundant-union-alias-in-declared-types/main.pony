"""
Both members of the unions in Pair and Opt are the same tuple as a value, so the
value isn't boxed. A field, a parameter, a result, a local, a capture, and a type
argument that name the alias all have to use the same layout as an expression.
"""

class C
  var x: U64
  new create(x': U64) => x = x'

type Pair is ((U64, C ref) | (U64, C box))
type Opt[A] is ((U64, A) | (U64, C box))

trait T
  fun f(p: Pair): Pair
  fun g(p: Pair): Pair => (p._1 + 10, p._2)

class K is T
  let p1: Pair = (1, C(2))
  var p2: Opt[C ref] = (3, C(4))
  fun f(p: Pair): Pair => (p._1, p._2)
  fun h(): Pair => p1
  fun ref s(p: Opt[C ref]): Opt[C ref]^ => p2 = p

interface I
  fun f(p: (U64, C box)): (U64, C box)

class G[A]
  var a: A
  new create(a': A) => a = consume a'
  fun ref swap(b: A): A^ => a = consume b
  fun peek(): this->A! => a

actor Main
  let _env: Env
  new create(env: Env) =>
    _env = env
    let k: K = K
    let t: T = k
    let i: I = k
    let p: Pair = (5, C(6))
    show(p)
    show(t.f(p))
    show(t.g(p))
    show(i.f(p))
    show(k.h())
    show(k.s((7, C(8))))
    show(k.p2)
    var v: Pair = p
    v = (9, C(10))
    show(v)
    let g = G[Pair](p)
    show(g.swap(v))
    show(g.peek())
    let l = {(q: Pair): Pair => q }
    show(l(p))
    let m: (Pair | None) = p
    match m
    | let q: Pair => show(q)
    | None => _env.out.print("none")
    end
    (let n: U64, let c: C box) = p
    show((n, c))
    let o = object is T
      let q: Pair = (11, C(12))
      fun f(p: Pair): Pair => q
    end
    show(o.f(p))
    let part = k~f(p)
    show(part())
    let arr: Array[Pair] = [p; v]
    for e in arr.values() do show(e) end

  fun show(p: Pair) =>
    _env.out.print(p._1.string() + " " + p._2.x.string())
