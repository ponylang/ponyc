// The compiler can't compare Three with Four, because it stops after a number
// of nested levels, and these take 12. It can compare One with each, so all
// three are one type. Reach finds One last. An actor made as a Receiver[Three]
// still has to handle a message that the program sends to it as a
// Receiver[Four].

type One is (None | Array[One])
type Three is (None | Array[(None | Array[(None | Array[Three])])])
type Four is
  (None | Array[(None | Array[(None | Array[(None | Array[Four])])])])

actor Receiver[X]
  let _env: Env
  new create(env: Env) => _env = env
  be apply(n: U32) => _env.out.print("received " + n.string())

primitive First
  fun apply(env: Env) =>
    let a: Any tag = Receiver[Three](env)
    Second(env, a)

primitive Second
  fun apply(env: Env, a: Any tag) =>
    match a
    | let w: Receiver[Four] tag => w(3)
    else
      env.out.print("no match")
    end
    Third(env)

primitive Third
  fun apply(env: Env) =>
    let one: Any tag = Receiver[One](env)

actor Main
  new create(env: Env) => First(env)
