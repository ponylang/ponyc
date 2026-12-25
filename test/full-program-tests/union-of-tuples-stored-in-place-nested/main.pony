// Unions of tuples whose elements are tuples. The union of the elements at a
// position is itself a union of tuples that is stored in place.

interface val I1
  fun f(): U8
interface val I2
  fun f(): U8
  fun g(): U8

class val One is I1
  new val create() => None
  fun f(): U8 => 1

class val Two is (I1 & I2)
  new val create() => None
  fun f(): U8 => 2
  fun g(): U8 => 3

type Pair[A: Any #any, B: Any #any] is ((A, U32) | (B, U32))
type Nested is Pair[(I2, U16), (I1, U16)]
type Deeper is Pair[((I2, U16), U8), ((I1, U16), U8)]
type Three[A: Any #any, B: Any #any, C: Any #any] is
  ((A, U32) | (B, U32) | (C, U32))

actor Main
  new create(env: Env) =>
    let a: Array[((I1, U16), U32)] = a.create()
    let b: Array[Nested] = a
    b.push(((Two, 3), 4))
    a.push(((One, 5), 6))
    for ((i, n), m) in a.values() do
      env.out.print(i.f().string() + "," + n.string() + "," + m.string())
    end
    for t in b.values() do
      match t
      | ((let i: I2, let n: U16), let m: U32) =>
        env.out.print("I2 " + i.g().string() + "," + n.string() + ","
          + m.string())
      | ((let i: I1, let n: U16), let m: U32) =>
        env.out.print("I1 " + n.string() + "," + m.string())
      end
    end

    let c: Array[(((I1, U16), U8), U32)] = c.create()
    let d: Array[Deeper] = c
    d.push((((Two, 7), 8), 9))
    try
      ((_, let n: U16), let m: U8) = c(0)?._1
      env.out.print(n.string() + "," + m.string() + "," + c(0)?._2.string())
    end

    // The widest tuple is last, then in the middle.
    let e: Array[(Any val, U32)] = e.create()
    let f: Array[Three[I2, I1, Any val]] = e
    let g: Array[Three[I2, Any val, I1]] = e
    f.push((Two, 10))
    g.push((None, 11))
    f.push((U8(12), 13))
    for (x, n) in e.values() do
      match x
      | let i: I2 => env.out.print("I2 " + n.string())
      | let u: U8 => env.out.print("U8 " + u.string() + "," + n.string())
      | None => env.out.print("None " + n.string())
      end
    end
