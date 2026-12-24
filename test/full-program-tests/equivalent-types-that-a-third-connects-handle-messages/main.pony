// The type checker treats (C iso | None) and (None | C iso^) as different. But
// it treats (C iso | None) and (None | C iso) as the same type, and a Receiver
// of (None | C iso) has the same name in reach as one of (None | C iso^). Reach
// finds that Receiver last. An actor made as a Receiver[(C iso | None)] has to
// handle a message that the program sends to it as a Receiver[(None | C iso^)].
class C

actor Receiver[X]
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
    Third(env)

primitive Third
  fun apply(env: Env) =>
    let one: Any tag = Receiver[(None | C iso)](env)

actor Main
  new create(env: Env) => First(env)
