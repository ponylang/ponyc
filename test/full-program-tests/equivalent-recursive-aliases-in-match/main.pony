use @pony_exitcode[None](code: I32)

// The aliases are the same type, written with 1, 4 and 5 levels before they
// repeat. The program doesn't use an S[One], so nothing else connects S[Four]
// and S[Five].
class val A
class val Box[T]

type One is (A | Box[One])
type Four is (A | Box[(A | Box[(A | Box[(A | Box[Four])])])])
type Five is (A | Box[(A | Box[(A | Box[(A | Box[(A | Box[Five])])])])])

class S[X]

class C
  fun get(): (S[Four] | None) => S[Four]

interface I
  fun get(): (S[One] | None)

interface J
  fun get(): (S[Five] | None)

actor Main
  new create(env: Env) =>
    let i: I = C
    let j: J = i
    match j.get()
    | let s: S[Five] => @pony_exitcode(1)
    | None => @pony_exitcode(2)
    end
