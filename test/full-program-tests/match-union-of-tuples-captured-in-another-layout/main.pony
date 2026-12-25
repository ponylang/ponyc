// A tuple matches a pattern that is a union of tuples element by element, and
// its own type stores the elements in another way than the tuples in the
// pattern do. The captured value has to be a box of the tuple that it matches,
// because code that takes apart a value of the union only knows those.

type Member is ((U64, Bool) | (String, Bool))

primitive Capture
  fun apply[A: Any val](t: A): (Member | None) =>
    match t
    | let p: Member => p
    end

  fun element[A: Any val](t: (U8, A)): (Member | None) =>
    match t
    | (let n: U8, let p: Member) => p
    end

actor Main
  let _out: OutStream

  new create(env: Env) =>
    _out = env.out
    let number: ((U64 | String), Bool) = (U64(7), true)
    let string: ((U64 | String), Bool) = ("seven", false)
    show(Capture[((U64 | String), Bool)](number))
    show(Capture[((U64 | String), Bool)](string))
    show(Capture.element[((U64 | String), Bool)]((1, number)))
    show(Capture.element[((U64 | String), Bool)]((1, string)))

  fun show(m: (Member | None)) =>
    match m
    | let p: Member =>
      (let x, let b) = p
      let text = match x | let n: U64 => n.string() | let s: String => s end
      _out.print(text + " " + b.string())
    | None => _out.print("None")
    end
