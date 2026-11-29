// T.go passes an untyped lambda to take; C, declared before T, overrides take
// with a U64 lambda parameter. go is written in T, so the lambda's parameter
// takes its type, Any val, from T's take. C and D both print "otherother".
primitive Name
  fun apply[X](x: X): String => iftype X <: U64 then "u64" else "other" end

class C is T
  fun take(f: {(U64): String} val): String => f(1)

class D is T

trait T
  fun take(f: {(Any val): String} val): String => f(U64(1))
  fun go(): String => take({(x) => Name[None](None) + Name(x)})

actor Main
  new create(env: Env) =>
    env.out.print(C.go() + " " + D.go())
