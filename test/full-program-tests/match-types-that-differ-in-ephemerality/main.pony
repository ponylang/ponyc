use @printf[I32](fmt: Pointer[U8] tag, ...)

// Two types that differ only in a ^ in a type argument are different types, so
// an object of one never matches the other. Each line of the output is one kind
// of type. The first two numbers are the cases that the type with C iso and the
// type with C iso^ match, and the others say the same with the cases in the
// other order. So each line is "1 2 1 2".

class C

class G[A: #any*]
struct S[A: #any*]
actor Act[X: #any*]
primitive R[X: #any*]
trait T[X: #any*]
class K[X: #any*] is T[X]
class IsoProvider is T[C iso]
class EphProvider is T[C iso^]
trait Sub[X: #any*] is T[X]
class Deep[X: #any*] is Sub[X]
interface I[X: #any*]
  fun f(): G[X] ref
class M[X: #any*]
  fun f(): G[X] ref => G[X]

type Iso is C iso
type Eph is C iso^
type Rec[X: #any*] is (X | G[Rec[X]])

primitive Classes
  fun apply(x: Any ref): I32 =>
    match x
    | let _: G[C iso] => 1
    | let _: G[C iso^] => 2
    else 0
    end

  fun swapped(x: Any ref): I32 =>
    match x
    | let _: G[C iso^] => 2
    | let _: G[C iso] => 1
    else 0
    end

primitive Generic[X: #any*, Y: #any*]
  fun apply(x: Any ref): I32 =>
    match x
    | let _: G[X] => 1
    | let _: G[Y] => 2
    else 0
    end

  fun swapped(x: Any ref): I32 =>
    match x
    | let _: G[Y] => 2
    | let _: G[X] => 1
    else 0
    end

primitive Traits
  fun apply(x: Any ref): I32 =>
    match x
    | let _: T[C iso] => 1
    | let _: T[C iso^] => 2
    else 0
    end

  fun swapped(x: Any ref): I32 =>
    match x
    | let _: T[C iso^] => 2
    | let _: T[C iso] => 1
    else 0
    end

primitive Interfaces
  fun apply(x: Any ref): I32 =>
    match x
    | let _: I[C iso] => 1
    | let _: I[C iso^] => 2
    else 0
    end

  fun swapped(x: Any ref): I32 =>
    match x
    | let _: I[C iso^] => 2
    | let _: I[C iso] => 1
    else 0
    end

primitive Structs
  fun apply(x: ((S[C iso] ref, U8) | (S[C iso^] ref, U8))): I32 =>
    match x
    | (let _: S[C iso], let _: U8) => 1
    | (let _: S[C iso^], let _: U8) => 2
    end

  fun swapped(x: ((S[C iso] ref, U8) | (S[C iso^] ref, U8))): I32 =>
    match x
    | (let _: S[C iso^], let _: U8) => 2
    | (let _: S[C iso], let _: U8) => 1
    end

primitive Tuples
  fun apply(x: (Any ref, U8)): I32 =>
    match x
    | (let _: G[C iso], let _: U8) => 1
    | (let _: G[C iso^], let _: U8) => 2
    else 0
    end

  fun swapped(x: (Any ref, U8)): I32 =>
    match x
    | (let _: G[C iso^], let _: U8) => 2
    | (let _: G[C iso], let _: U8) => 1
    else 0
    end

primitive Actors
  fun apply(x: Any tag): I32 =>
    match x
    | let _: Act[C iso] => 1
    | let _: Act[C iso^] => 2
    else 0
    end

  fun swapped(x: Any tag): I32 =>
    match x
    | let _: Act[C iso^] => 2
    | let _: Act[C iso] => 1
    else 0
    end

primitive Primitives
  fun apply(x: Any val): I32 =>
    match x
    | let _: R[C iso] => 1
    | let _: R[C iso^] => 2
    else 0
    end

  fun swapped(x: Any val): I32 =>
    match x
    | let _: R[C iso^] => 2
    | let _: R[C iso] => 1
    else 0
    end

primitive Intersections
  fun apply(x: Any ref): I32 =>
    match x
    | let _: (T[C iso] ref & Any ref) => 1
    | let _: (T[C iso^] ref & Any ref) => 2
    else 0
    end

  fun swapped(x: Any ref): I32 =>
    match x
    | let _: (T[C iso^] ref & Any ref) => 2
    | let _: (T[C iso] ref & Any ref) => 1
    else 0
    end

primitive As
  fun apply(x: Any ref): I32 =>
    try x as G[C iso]; return 1 end
    try x as G[C iso^]; return 2 end
    0

  fun swapped(x: Any ref): I32 =>
    try x as G[C iso^]; return 2 end
    try x as G[C iso]; return 1 end
    0

// The operand can hold another actor's object as a tag, and the capture reads
// and writes the object.
primitive BesideATag
  fun apply(x: (G[C iso] tag | G[C iso^] ref)): I32 =>
    match x
    | let _: G[C iso^] ref => 2
    | let _: G[C iso] tag => 1
    end

  fun swapped(x: (G[C iso] tag | G[C iso^] ref)): I32 =>
    match x
    | let _: G[C iso] tag => 1
    | let _: G[C iso^] ref => 2
    end

actor Main
  new create(env: Env) =>
    let g: G[C iso] = G[C iso]
    let g_eph: G[C iso^] = G[C iso^]
    print(Classes(g), Classes(g_eph), Classes.swapped(g),
      Classes.swapped(g_eph))
    print(Classes(G[Iso]), Classes(G[Eph]), Classes.swapped(G[Iso]),
      Classes.swapped(G[Eph]))
    print(As(g), As(g_eph), As.swapped(g), As.swapped(g_eph))
    print(BesideATag(g), BesideATag(g_eph), BesideATag.swapped(g),
      BesideATag.swapped(g_eph))
    print(Tuples((g, 0)), Tuples((g_eph, 0)), Tuples.swapped((g, 0)),
      Tuples.swapped((g_eph, 0)))

    generic[C iso, C iso^]()
    generic[C trn, C trn^]()
    generic[(C iso, U8), (C iso^, U8)]()
    generic[(C iso | U8), (C iso^ | U8)]()
    generic[G[C iso], G[C iso^]]()
    generic[Rec[C iso], Rec[C iso^]]()

    traits(K[C iso], K[C iso^])
    traits(IsoProvider, EphProvider)
    traits(Deep[C iso], Deep[C iso^])

    let m: M[C iso] = M[C iso]
    let m_eph: M[C iso^] = M[C iso^]
    print(Interfaces(m), Interfaces(m_eph), Interfaces.swapped(m),
      Interfaces.swapped(m_eph))

    print(Structs((S[C iso], 0)), Structs((S[C iso^], 0)),
      Structs.swapped((S[C iso], 0)), Structs.swapped((S[C iso^], 0)))

    let a = Act[C iso]
    let a_eph = Act[C iso^]
    print(Actors(a), Actors(a_eph), Actors.swapped(a), Actors.swapped(a_eph))
    print(Primitives(R[C iso]), Primitives(R[C iso^]),
      Primitives.swapped(R[C iso]), Primitives.swapped(R[C iso^]))

  fun generic[X: #any*, Y: #any*]() =>
    let x: G[X] = G[X]
    let y: G[Y] = G[Y]
    print(Generic[X, Y](x), Generic[X, Y](y), Generic[X, Y].swapped(x),
      Generic[X, Y].swapped(y))

  fun traits(x: Any ref, y: Any ref) =>
    print(Traits(x), Traits(y), Traits.swapped(x), Traits.swapped(y))
    print(Intersections(x), Intersections(y), Intersections.swapped(x),
      Intersections.swapped(y))

  fun print(a: I32, b: I32, c: I32, d: I32) =>
    @printf("%d %d %d %d\n".cstring(), a, b, c, d)
