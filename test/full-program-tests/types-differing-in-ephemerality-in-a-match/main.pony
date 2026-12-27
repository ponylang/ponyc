// The body of Mover's run names `Message[String iso^]`, so the compiler reaches
// that type before `Message[String iso]`. The match in `Find` has to take `Kept`
// all the same, so don't reorder the calls in `create`.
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
    let mover: Task[String iso^] = Mover
    env.out.print(mover.run())
    env.out.print(Run(Keeper))
    Later(env)
