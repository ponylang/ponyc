class S1

interface A1
  fun val m(x: U8): Any box
  fun box one() => None

interface B1
  fun box m(x: String): Any box
  fun box two() => None

class C1
  new create() => None
  fun box m(x: (U8 | String)): Array[this->S1] box => Array[this->S1]
  fun box one() => None
  fun box two() => None

primitive P1
  fun r(x: (A1 ref & B1 ref)): String => Show(x.m("a"))
  fun v(x: (A1 val & B1 val)): String => Show(x.m(1))

primitive Show
  fun apply(x: Any box): String =>
    match x
    | let _: Array[S1 ref] box => "ref"
    | let _: Array[S1 val] box => "val"
    | let _: Array[S1 box] box => "box"
    else
      "other"
    end

class S2

interface A2
  fun tag view(): Any tag
  fun box one() => None

interface B2
  fun box view(): (this->S2 | None)
  fun box two() => None

class C2
  new create() => None
  fun tag view(): None => None
  fun box one() => None
  fun box two() => None

primitive P2
  fun f(x: (A2 tag & B2 tag)) => x.view()
  fun g(x: (B2 tag & A2 tag)) => x.view()

actor Main
  new create(env: Env) =>
    env.out.print(P1.r(C1))
    env.out.print(P1.v(recover val C1 end))
    P2.f(C2)
    P2.g(C2)
    env.out.print("ok")
