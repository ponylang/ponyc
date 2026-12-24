// Each case before the last is unsafe for some of these type arguments: a
// Stringable box can be a String val or a String ref, and the match can't tell
// them apart. None of those cases can safely take any value of the type
// argument, and the last case takes every value, so the match is right without
// them.
interface val Named
  fun name(): String

class val Bob is Named
  fun name(): String => "bob"

primitive P
  fun show[A](x: A): String =>
    match \exhaustive\ x
    | let s: String => s
    | let n: Named => n.name()
    | None => "none"
    | let a: A! => "other"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.show[String]("s"))
    env.out.print(P.show[(String | None)](None))
    env.out.print(P.show[Bob](Bob))
    env.out.print(P.show[Array[U8] ref](Array[U8]))
    env.out.print(P.show[Stringable](U8(1)))
    env.out.print(P.show[OutStream](env.out))
    env.out.print(P.show[Seq[U8]](Array[U8]))
