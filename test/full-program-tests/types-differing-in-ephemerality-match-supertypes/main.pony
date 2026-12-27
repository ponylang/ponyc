// K[X iso] and K[X iso^] are different types, and so are two traits, unions or
// tuples that differ in the same way. Of some of these pairs, the program uses
// the type with `X iso` first, and of others the type with `X iso^`. Each
// object still has to match the types that it's a subtype of.

use @pony_exitcode[None](code: I32)

class X

trait Named[A: #any*]
  fun name(): String

class K[A: #any*] is Named[A]
  fun name(): String => "K"

class L[A: #any*] is Named[A]
  fun name(): String => "L"

actor Act[A: #any*] is Named[A]
  fun name(): String => "Act"
  be run() => None

primitive P[A: #any*] is Named[A]
  fun name(): String => "P"

struct S[A: #any*]
  var x: U8 = 0

class M[A: #any*]

interface HasSize[A: #any*]
  fun size(x: M[A] box): USize

class Q[A: #any*]
  fun size(x: M[A] box): USize => 7

// Reach adds the types of these fields before any other type below.
class First
  var class_first: (K[X iso^] | None) = None
  var trait_second: (Named[X iso] | None) = None
  var tuple_first: (K[X iso^], U8) = (K[X iso^], 0)
  var union_second: (((K[X iso], U8) | (L[X iso], U8)) | None) = None
  var one_tuple: ((K[X iso], U8) | None) = None
  var struct_first: (S[X iso^], U8) = (S[X iso^], 0)
  var struct_second: (((S[X iso], U8) | (S[X iso], U16)) | None) = None
  var interface_first: (HasSize[X iso^] | None) = None
  var class_second: (Q[X iso] | None) = None

actor Main
  var _check: I32 = 0
  var _failed: Bool = false
  let _first: First = First

  new create(env: Env) =>
    trait_in_union(K[X iso^], "K")
    trait_in_union(L[X iso^], "L")
    trait_in_union(P[X iso^], "P")

    let actor_or_none: (Named[X iso^] tag | None) = Act[X iso^]
    check(
      match actor_or_none | let n: Named[X iso^] tag => true else false end)

    let any: Any ref = L[X iso^]
    check(match any | let n: Named[X iso^] => n.name() == "L" else false end)

    let k: K[X iso^] = K[X iso^]
    let a: ((K[X iso^], U8) | (L[X iso^], U8) | None) = (k, 1)
    let b: ((K[X iso^], U8) | (L[X iso^], U8) | None) = (k, 1)
    let c: ((K[X iso^], U8) | (L[X iso^], U8) | None) = (K[X iso^], 1)
    check(a is b)
    check(a isnt c)
    check((digestof a) == (digestof b))
    check(
      match a
      | (let k': K[X iso^], let n: U8) => (k' is k) and (n == 1)
      else false end)

    let one: ((K[X iso^], U8) | None) = (k, 1)
    let same: ((K[X iso^], U8) | None) = (k, 1)
    check(one is same)

    let s: S[X iso^] = S[X iso^]
    let sa: ((S[X iso^], U8) | (S[X iso^], U16) | None) = (s, U8(1))
    let sb: ((S[X iso^], U8) | (S[X iso^], U16) | None) = (s, U8(1))
    check(sa is sb)
    check(
      match sa
      | (let s': S[X iso^], let n: U8) => (s' is s) and (n == 1)
      else false end)

    let q: Any ref = Q[X iso^]
    check(
      match q | let h: HasSize[X iso^] => h.size(M[X iso^]) == 7 else false end)

  fun ref trait_in_union(n: (Named[X iso^] box | None), name: String) =>
    check(
      match n | let n': Named[X iso^] box => n'.name() == name else false end)

  // The exit code is the number of the first check that fails.
  fun ref check(ok: Bool) =>
    _check = _check + 1

    if not ok and not _failed then
      _failed = true
      @pony_exitcode(_check)
    end
