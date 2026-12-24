// S[(X iso | Y iso)] and S[(Y iso | X iso)] are the same type, but each has a
// type descriptor of its own. A type argument with ^ shares the descriptor of
// the one without it. The pattern must match the struct whichever of these
// types the compiler met first; here the one with ^ is last. An S[String] is
// another struct, and reading an S of another type as one would crash.
class X
class Y

struct S[A]
  var v: A
  new create(v': A) => v = consume v'

primitive P
  fun f(x: ((S[(Y iso | X iso)] ref, U8) | (S[String] ref, U8))): String =>
    match x
    | (let s: S[(X iso | Y iso)] ref, let n: U8) => "xy"
    | (let s: S[String] ref, let n: U8) => "string " + s.v
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f((S[(Y iso | X iso)](recover X end), 1)))
    env.out.print(P.f((S[String]("s"), 1)))
    env.out.print(Array[S[(Y iso^ | X iso^)]].size().string())
