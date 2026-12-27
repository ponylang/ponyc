// The types differ in a capability, beside a recursive alias that holds an iso
// type. Each match must compile.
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
