// The compiler can't list every form of the types with and without a ^, because
// a recursive alias holds an iso type. None of the types has a ^.
class C
class Box[X]
class G[X]
type Rec is (C iso | Box[Rec])

primitive P
  fun apply(x: (G[(Rec, C ref)] | G[(Rec, C val)])): String =>
    match x
    | let y: G[(Rec, C val)] => "val"
    | let y: G[(Rec, C ref)] => "ref"
    end

  // The other type argument decides.
  fun decided(x: (Pair[Rec, C ref] | Pair[Rec, C val])): String =>
    match x
    | let y: Pair[Rec, C val] => "val"
    | let y: Pair[Rec, C ref] => "ref"
    end

class Pair[X, Y]

actor Main
  new create(env: Env) => None
