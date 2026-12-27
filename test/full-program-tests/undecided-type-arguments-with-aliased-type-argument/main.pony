// An X iso! is an X tag in a type argument. ponyc can't decide whether
// Nest[X iso] and Nest[X tag] are one type, so a program can't have a G of each.
class X

interface Nest[A]
  fun f(): Nest[Array[A]]

class G[A]

class Holder[A]
  let a: G[Nest[A]] = G[Nest[A]]
  let b: G[Nest[A!]] = G[Nest[A!]]

actor Main
  new create(env: Env) => Holder[X iso]
