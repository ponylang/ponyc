## Fix crashes and freed fields with union members that are `box`, `ref`, `trn`, `iso!` or `trn!`

The garbage collector read the fields of an object held in a union with a `box`, `ref` or `trn` member, even when the object could be another actor's object held through a `tag` member of the same union. An example is a class that provides both `T` and `U`, held in a `(T tag | U box)`. Code can't read such an object's fields through that union, but the collector read them while the other actor changed them, which could crash the program. The same happened when the other member was an alias of an `iso`, such as the `T iso!` in `(U box | T iso!)`. Now the collector doesn't read the fields of such an object.

Sending an alias of an `iso` as an argument whose type is a union such as `(U val | T iso!)`, and then sending the `iso` itself, could also crash the program. These sends no longer crash.

The collector also freed the fields of an object held through a `trn!` member, such as the `T trn!` in `(T trn! | String val)`, although code can match a `T box` out of such a union and read them. Those reads returned other data. Now the collector keeps those fields alive.

These fixes cover members of a union. Tuple elements that are `box`, `ref`, `trn` or `trn!`, such as the `U box` in `((Local, T tag) | (Remote, U box))`, still have these problems.

```pony
trait T
  fun text(): String

class C is T
  let _text: String
  new val create(n: U64) => _text = "payload-" + n.string()
  fun text(): String => _text

actor Main
  let held: Array[(T trn! | String val)] = Array[(T trn! | String val)]

  new create(env: Env) =>
    held.push(C(1))
    check(env)

  be check(env: Env) =>
    try
      match held.pop()?
      | let t: T box => env.out.print(t.text()) // could print freed memory
      end
    end
```
