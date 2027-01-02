actor Main
  new create(env: Env) => None

  fun f[A: Any val](a: A) =>
    iftype A <: ((U8, Any val) & (Any val, U8)) then
      a._3
      (let x, let y, let z) = a
    end
    iftype A <: ((U8, Any val) | None) then
      a._1
    end

  fun several[A: Any #any](h: Cell[A] iso) =>
    iftype A <: ((Main #read, U8) | (Main iso, U8)) then
      let v = (consume h).f
      (let x: Main tag, _) = v
      v._1
    end

  fun branches[A, B](a: A, b: B) =>
    (let x, _) = iftype A <: (S1 val, #read) then a else (S2, "") end
    (let y, _) = iftype A <: (U8, #read) then a
      elseif B <: (#read, U8) then b else (U8(0), "") end
    (let z, _) = iftype A <: (U8, #read) then a else U8(1) end

class Cell[A]
  var f: A
  new create(a: A) => f = consume a

struct S1

struct S2
  new val create() => None
