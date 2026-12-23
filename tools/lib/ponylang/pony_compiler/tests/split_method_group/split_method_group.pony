"""
A class that shares the versions of two methods with a trait in another file.
"""
use "sized"

class _Box2[A] is Sized[A]
  fun kind(): U32 iftype A <: U8 => 10
  fun size(): U32 => 11

actor Main
  new create(env: Env) =>
    env.out.print(_Box2[U8].kind().string() + _Box2[U8].size().string())
