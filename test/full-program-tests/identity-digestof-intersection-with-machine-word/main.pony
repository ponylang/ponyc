// A value whose type is an intersection that holds a machine word is a boxed
// machine word, so its identity and digest are those of the number, as they are
// for the same number typed as Any val. U64 and U32 cover both box
// representations.
type Is[A] is (A & Any val)

actor Main
  new create(env: Env) =>
    let x: (U64 & Any val) = 7
    let y: (U64 & Any val) = 7
    let a: Any val = U64(7)
    let w: U64 = 7
    env.out.print("u64 digestof " + (digestof x).string())
    env.out.print("u64 is same type " + (x is y).string())
    env.out.print("u64 is Any val " + (x is a).string())
    env.out.print("u64 Any val is " + (a is x).string())
    env.out.print("u64 is value " + (x is w).string())

    let s: (U32 & Any val) = 5
    let r: (U32 & Any val) = 5
    let b: Any val = U32(5)
    env.out.print("u32 digestof " + (digestof s).string())
    env.out.print("u32 is same type " + (s is r).string())
    env.out.print("u32 is Any val " + (s is b).string())
    env.out.print("u32 is value " + (s is U32(5)).string())
    env.out.print("u32 different " + (s is U32(6)).string())

    let z: Is[U64] = 7
    env.out.print("alias digestof " + (digestof z).string())
    env.out.print("alias is " + (z is x).string())

    let n: ((U64 & Any val) & Stringable) = 7
    env.out.print("nested digestof " + (digestof n).string())
    env.out.print("nested is " + (n is a).string())

    let other: (U64 & Any val) = 8
    env.out.print("different " + (x is other).string())
