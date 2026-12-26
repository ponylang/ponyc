// Decl declares f with no body, and Impl provides Decl and gives f a body using
// its parameter b. The object literal in Mk provides Impl. The literal's class
// takes Impl's body, so b must be the class's own parameter.
// The test expects f(1, 41) to return 42.
trait Decl
  fun f(a: U8, b: U8): U8
trait Impl is Decl
  fun f(a: U8, b: U8): U8 => b + 1
trait Mk
  fun apply(): Impl val =>
    object val is Impl end
primitive Make is Mk
actor Main
  new create(env: Env) =>
    env.out.print(Make().f(1, 41).string())
