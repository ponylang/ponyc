// main's private primitive _Impl provides lib's T. T.f, written in lib, puts
// this in a local, an array and a tuple, and calls a lambda. f() is checked in
// lib with this as T; in _Impl's f(), this is main's private _Impl, and that
// body must still compile. The program must print "i2ii!".
use l = "lib"
primitive _Impl is l.T
  fun g(): String => "i"
actor Main
  new create(env: Env) => env.out.print(_Impl.f())
