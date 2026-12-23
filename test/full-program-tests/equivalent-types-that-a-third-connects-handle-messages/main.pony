// The type checker can't compare Two with Three, because it stops after a
// number of nested levels. It can compare One with each of them, so all three
// are one type. Reach finds One last. An actor made as a Receiver[Two] still
// has to handle a message that the program sends to it as a Receiver[Three].

type One is (None | Array[One])
type Two is (None | Array[(None | Array[Two])])
type Three is (None | Array[(None | Array[(None | Array[Three])])])

actor Receiver[X]
  let _env: Env
  new create(env: Env) => _env = env
  be apply(n: U32) => _env.out.print("received " + n.string())

primitive First
  fun apply(env: Env) =>
    let a: Any tag = Receiver[Two](env)
    Second(env, a)

primitive Second
  fun apply(env: Env, a: Any tag) =>
    match a
    | let w: Receiver[Three] tag => w(3)
    else
      env.out.print("no match")
    end
    Third(env)

primitive Third
  fun apply(env: Env) =>
    let one: Any tag = Receiver[One](env)

actor Main
  new create(env: Env) => First(env)
