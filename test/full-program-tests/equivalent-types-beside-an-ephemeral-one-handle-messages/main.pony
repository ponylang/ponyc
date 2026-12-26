// (C iso | None) and (None | C iso) are the same type, and (None | C iso^) is
// another one. An actor made as a Receiver[(C iso | None)] has to handle a
// message that the program sends to it as a Receiver[(None | C iso)], and must
// not match a Receiver[(None | C iso^)]. Reach finds that one between the other
// two.
class C

actor Receiver[X: #any*]
  let _env: Env
  new create(env: Env) => _env = env
  be apply(n: U32) => _env.out.print("received " + n.string())

primitive First
  fun apply(env: Env) =>
    let a: Any tag = Receiver[(C iso | None)](env)
    Second(env, a)

primitive Second
  fun apply(env: Env, a: Any tag) =>
    match a
    | let w: Receiver[(None | C iso^)] tag => w(3)
    else
      env.out.print("no match")
    end
    Third(env, a)

primitive Third
  fun apply(env: Env, a: Any tag) =>
    match a
    | let w: Receiver[(None | C iso)] tag => w(4)
    end

actor Main
  new create(env: Env) => First(env)
