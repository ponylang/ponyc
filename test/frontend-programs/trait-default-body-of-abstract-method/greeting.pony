use "collections"

trait Greeting is HasHello
  fun hello(env: Env) =>
    let hi = Map[String, String]
    hi.insert("hello", "world!")
    try env.out.print(hi("hello")?) end
