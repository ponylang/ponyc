// C1 provides T twice with the same type argument, so it takes T's methods
// once. C2 provides T with two different type arguments and defines each of
// T's methods itself, so it takes none of T's bodies. Expects
// "u8 own-h own-g own".
primitive Name
  fun apply[X](): String =>
    iftype X <: U8 then "u8" else "other" end

trait T[A: Any val]
  fun hello(): String => "h"
  fun greet(): String => hello()
  fun label(): String => Name[A]()

trait S1 is T[U8]
trait S3 is T[U8]
trait S2 is T[String]

class C1 is (S1 & S3)
  new create() => None

class C2 is (S2 & S3)
  new create() => None
  fun hello(): String => "own-h"
  fun greet(): String => "own-g"
  fun label(): String => "own"

actor Main
  new create(env: Env) =>
    env.out.print(C1.label() + " " + C2.hello() + " " + C2.greet() + " " +
      C2.label())
