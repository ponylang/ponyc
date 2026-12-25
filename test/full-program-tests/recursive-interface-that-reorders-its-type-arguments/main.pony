// The type checker compares each class with T for type parameters that are all
// the same. The calls then give three different types, in every order and with
// some of them twice. That takes more steps, and the sizes of the types differ.
// A G3 without the methods of T would crash.

class val W[E]

interface val L[A: Any val, B: Any val, C: Any val]
  fun push[Y: Any val](): (T[Y, A, B] | L[Y, A, B])
  fun name(): String

class val G0[A: Any val, B: Any val, C: Any val]
  new val create() => None
  fun push[Y: Any val](): G1[Y, A, B] => G1[Y, A, B]
  fun name(): String => "G0"

class val G1[A: Any val, B: Any val, C: Any val]
  new val create() => None
  fun push[Y: Any val](): G2[Y, A, B] => G2[Y, A, B]
  fun name(): String => "G1"

class val G2[A: Any val, B: Any val, C: Any val]
  new val create() => None
  fun push[Y: Any val](): G3[Y, A, B] => G3[Y, A, B]
  fun name(): String => "G2"

interface val T[A: Any val, B: Any val, C: Any val]
  fun m0(): T[B, C, A]
  fun m1(): T[B, A, C]
  fun m2(): T[A, A, C]
  fun name(): String

class val G3[A: Any val, B: Any val, C: Any val]
  new val create() => None
  fun m0(): G3[B, C, A] => G3[B, C, A]
  fun m1(): G3[B, A, C] => G3[B, A, C]
  fun m2(): G3[A, A, C] => G3[A, A, C]
  fun name(): String => "G3"

actor Main
  new create(env: Env) =>
    let t0: L[None, None, None] = G0[None, None, None]
    match t0.push[W[U8]]()
    | let t1: L[W[U8], None, None] =>
      match t1.push[W[W[W[U8]]]]()
      | let t2: L[W[W[W[U8]]], W[U8], None] =>
        let u = t2.push[W[W[W[W[W[W[U8]]]]]]]()
        env.out.print(u.name())

        match u
        | let t: T[W[W[W[W[W[W[U8]]]]]], W[W[W[U8]]], W[U8]] =>
          env.out.print(t.m0().m1().m2().name())
        else
          env.out.print("not a T")
        end
      else
        env.out.print("not an L (2)")
      end
    else
      env.out.print("not an L (1)")
    end
