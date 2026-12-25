// A union of tuples is stored like the tuple that it's equivalent to, whether
// the types say so directly or only through a viewpoint. In a val array, the
// elements of b are (U64, C val) twice, and those of c are (Any val, U8) or a
// subtype of it. clone and apply have to read them as they were written.

interface val I1
  fun f(a: U8): U8

interface val I2
  fun f(b: U8): U8

primitive P is (I1 & I2)
  fun f(x: U8): U8 => x

primitive Push
  fun apply[X: Any val](a: Array[(X | (I1, U32))], x: X) =>
    a.push(x)

class C

// The compiler doesn't shorten these unions, because it only sees that one
// member includes the other when it has the type arguments.
type Both[A, B] is ((A, U64) | (B, U64))

primitive Sum
  fun apply(xs: Array[(U64, U64)]): U64 =>
    var sum: U64 = 0
    for (x, _) in xs.values() do sum = sum + x end
    sum

actor Main
  new create(env: Env) =>
    let a = Array[(I1, U32)]
    Push[(I2, U32)](a, (P, 77))
    try env.out.print(a(0)?._2.string()) end

    let b: Array[((U64, C ref) | (U64, C val))] val =
      recover val
        let r = Array[((U64, C ref) | (U64, C val))]
        r.push((U64(5), recover val C end))
        r
      end
    try
      match b.clone()(0)?
      | (let n: U64, _) => env.out.print(n.string())
      end
    end

    let c: Array[((Any ref, U8) | (U8, U8))] val =
      recover val
        let r = Array[((Any ref, U8) | (U8, U8))]
        r.push((U8(1), U8(2)))
        r
      end
    try
      match c(0)?
      | (let x: U8, let y: U8) => env.out.print(x.string() + y.string())
      end
    end

    let d = Array[((U8 | None), U8)]
    let e: Array[(((U8 | None), U8) | ((None | U8), U8))] = d
    e.push((None, 6))
    try env.out.print(d(0)?._2.string()) end

    // slice returns an array of the elements as this array sees them.
    let f: Array[Both[U64, U64 box]] val =
      recover val [as Both[U64, U64 box]: (5, 1); (6, 1)] end
    env.out.print(Sum(f.slice()).string())

    let g: Array[Both[C ref, C box]] = [(C, 5)]
    let g': Array[Both[C ref, C box]] box = g
    let h: Array[(C box, U64)] = g'.slice()
    try env.out.print(h(0)?._2.string()) end
