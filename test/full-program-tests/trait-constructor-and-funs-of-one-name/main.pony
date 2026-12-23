// A trait's constructor and two traits' `fun`s have one name. Don't reorder the
// calls: what `C` needs for `FunC.f` has to be right even if `CtorA.f` and
// `FunB.f` are reached first.
trait CtorA
  new val f()

trait FunB
  fun ref f(): Any val

trait val FunC
  fun val f(): Any val

class C is (FunB & FunC)
  fun box f(): U8 => 5

actor Main
  new create(env: Env) =>
    call[(CtorA & FunB)](None)
    only_b()
    only_c(env)

  fun call[T: FunB](x: (T | None)): Bool =>
    match x
    | let t: T => t.f() is None
    else
      true
    end

  fun only_b() =>
    let b: FunB = C
    b.f()

  fun only_c(env: Env) =>
    let v: FunC = C

    match v.f()
    | let n: U8 => env.out.print(n.string())
    else
      env.out.print("wrong")
    end
