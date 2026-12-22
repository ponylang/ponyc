// A match can take a tuple with a C[Two] in it as a tuple with a C[Three],
// because they're one type. K.f gets that tuple boxed through Tr and unboxes
// it, so the unboxing has to accept both ways of writing the tuple's type. The
// type checker can't compare Two with Three, because it stops after a number of
// nested levels, but it can compare One with each.

type One is (None | Array[One])
type Two is (None | Array[(None | Array[Two])])
type Three is (None | Array[(None | Array[(None | Array[Three])])])

class val C[A]
  let n: U32 = 42

type Pairs is ((U64, C[Three]) | (String, C[Three]))

trait Tr
  fun f(x: Pairs): String

class K is Tr
  fun f(x: ((U64 | String), C[Three])): String =>
    match x._1
    | let a: U64 => "U64 " + a.string() + " " + x._2.n.string()
    | let b: String => "String " + b + " " + x._2.n.string()
    end

actor Main
  new create(env: Env) =>
    let k: Tr = K
    let pairs = [as Any val:
      (U64(7), C[Two])
      ("seven", C[Two])
      (U64(1), C[Three])
      ("one", C[Three])
      (U64(2), C[One])
      ("two", C[One])
    ]
    for pair in pairs.values() do
      match pair
      | let p: Pairs => env.out.print(k.f(p))
      else
        env.out.print("no match")
      end
    end
