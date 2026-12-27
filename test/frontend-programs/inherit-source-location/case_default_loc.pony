// Do not edit lines above SL01T.run: expected-stdout.txt checks __loc line 6.
primitive SL01Check
  fun apply(b: Bool, loc: SourceLoc = __loc): String =>
    if b then "ok" else "fail@" + loc.line().string() end
trait SL01T
  fun run(): {(): String} val => {(): String => SL01Check(false)}
  fun run2(): String => SL01Check(true)
class val SL01C is SL01T
  new val create() => None
class val SL01D is SL01T
  new val create() => None

primitive SL01Run
  fun apply(env: Env) =>
    let t: SL01T val = SL01C
    env.out.print(
      "source-location-default-loc-in-trait-lambda-shared-by-classes: " +
      SL01C.run()() + " " + SL01D.run()() + " " + SL01C.run2() + " " +
      (SL01C.run() is SL01D.run()).string())
