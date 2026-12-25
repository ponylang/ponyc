// The then branch's object literal has a field with the condition's type, so its
// class is valid for any A, and G[U8] takes the else branch. Expects "3 0"
// (#6919).
class G[A: Any val]
  fun f(a: A): USize =>
    let xs =
      [ iftype A <: String val then
          object let s: String = a fun apply(): USize => s.size() end
        else
          object fun apply(): USize => 0 end
        end ]
    try xs(0)?.apply() else 99 end

actor Main
  new create(env: Env) =>
    env.out.print(G[String].f("abc").string() + " " + G[U8].f(1).string())
