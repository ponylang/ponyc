// Checking D against K's g1 fails A ref <: I box as a constraint, through
// J1's m. Checking D against K's g2 then needs A ref <: I box as a subtype,
// through J2's h, which holds. If the first failure answered the second
// check, D would be missing from K's subtypes, and calling g2 through k
// would crash.

interface I
  fun i(): None

class A
  fun i(): None => None

interface J1
  fun m[X: A ref](): None

interface J2
  fun h(): I box

class C
  fun m[X: I box](): None => None
  fun h(): A ref => A

interface K
  fun g1(): (J1 | C)
  fun g2(): J2

class D
  fun g1(): C => C
  fun g2(): C => C

actor Main
  new create(env: Env) =>
    let k: K = D
    let j: J2 = k.g2()
    j.h().i()
