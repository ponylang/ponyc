// A call through `Task[String iso]` can't reach `Mover`, which is only a
// `Task[String iso^]`. The compiler can still give `Mover` the method that the
// call uses. The body of that method names `Message[String iso^]`. If the
// compiler reached it before `Message[String iso]`, the match in `Find`
// wouldn't take `Kept`, so don't reorder the calls in `create`.
trait val Message[A: #any*]
  fun text(): String

class val Kept is Message[String iso]
  fun text(): String => "kept"

class val Other
  let _text: String
  new val create(text': String) => _text = text'
  fun text(): String => _text

trait Task[A: #any*]
  fun run(): String

class Mover is Task[String iso^]
  fun run(): String =>
    let message: (Message[String iso^] | None) = None
    match message
    | None => "none"
    else
      "some"
    end

class Keeper is Task[String iso]
  fun run(): String => "keeper"

primitive Run
  fun apply(task: Task[String iso]): String => task.run()

primitive Find
  fun apply(x: (Message[String iso] | Other)): String =>
    match x
    | let m: Message[String iso] => m.text()
    | let o: Other => o.text()
    end

primitive Later
  fun apply(env: Env) =>
    env.out.print(Find(Kept))
    env.out.print(Find(Other("other")))

actor Main
  new create(env: Env) =>
    let any: Any = Mover
    env.out.print(Run(Keeper))
    Later(env)
