// G[A].f builds a lambda in a branch where Z is narrowed to Array[A], and the
// lambda calls string() on an element of its captured z. The lambda's class
// takes A from that narrowing. Expects "u8 first 3" for G[U8] and "first t"
// for G[String].
class G[A: Stringable val]
  new create() => None
  fun f[Z: Any val](z: Z): {(): String} val =>
    let tag' = iftype A <: U8 then "u8 " else "" end
    iftype Z <: Array[A] val then
      {()(z): String =>
        try tag' + "first " + z(0)?.string() else "empty" end} val
    else
      {(): String => "no"} val
    end

actor Main
  new create(env: Env) =>
    env.out.print(G[U8].f[Array[U8] val]([as U8: 3])())
    env.out.print(G[String].f[Array[String] val](["t"])())
