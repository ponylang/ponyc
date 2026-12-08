// The then branch's object literal captures b as a U8 field, so its class
// has no type parameter and is never built for a String (#6734).
// Expects "5" and "x".
interface Show
  fun show(): String

primitive P
  fun make[B: Stringable val](b: B): Show val =>
    iftype B <: U8 then
      object val is Show
        fun show(): String => (b + 1).string()
      end
    else
      object val is Show
        fun show(): String => b.string()
      end
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.make[U8](4).show())
    env.out.print(P.make[String]("x").show())
