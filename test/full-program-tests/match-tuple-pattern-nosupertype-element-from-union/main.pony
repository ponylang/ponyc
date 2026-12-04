// A tuple with a \nosupertype\ element matches out of a union that names that
// tuple type. The other union member can't hold the tuple, whatever the order
// of the tuple's elements.
class \nosupertype\ N
  new create() => None

actor Main
  new create(env: Env) =>
    let u: (Any val | (N val, U32)) = (recover val N end, U32(1))
    match u
    | (let n: N val, let v: U32) => env.out.print("tuple: " + v.string())
    else
      env.out.print("tuple: no match")
    end

    let s: (Any tag | (String ref, N ref)) = (String, N)
    match s
    | (let a: String ref, let n: N ref) => env.out.print("ref first: matched")
    end

    let t: (Any tag | (N ref, String ref)) = (N, String)
    match t
    | (let n: N ref, let a: String ref) => env.out.print("ref last: matched")
    end
