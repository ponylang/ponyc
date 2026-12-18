## Fix the garbage collector freeing the fields of objects held as a trait or interface in a union

The garbage collector could free the fields of an object while code could still read them. This happened when a union held the object as a trait or interface member, such as the `U val` in `(T tag | U val)` or the `Any val` in `(Foo ref | Any val)`, and code matched the object out of the union by its class, such as a `B val` where `B` provides `U` and not `T`. Reading the fields then returned other data or crashed the program.

```pony
trait T
trait U
class B is U
  let text: String
  new val create(n: U64) => text = "payload-" + n.string()

actor Main
  let held: Array[(T tag | U val)] = Array[(T tag | U val)]

  new create(env: Env) =>
    held.push(B(1))
    check(env)

  be check(env: Env) =>
    for h in held.values() do
      match h
      | let b: B val => env.out.print(b.text) // could print freed memory
      end
    end
```

The same happened when an actor sent such an object to a behaviour whose parameter has a union type like `(T tag | U val)`, when a tuple was held as the `Any val` in a union such as `(T tag | Any val)`, and when code consumed a union such as `(B iso | B val | None)` before matching a `B val` out of it. Some sends to a behaviour whose parameter is a union could also crash the program, for example sending a tuple held as `Any val` to a `(T tag | Any val | (String val, Foo tag))` parameter, sending a `(Foo iso, Bool)` tuple to a `((Foo tag, Bool) | Any val)` parameter, or sending an object typed as its class to a `(U iso | U val | None)` parameter. Now the garbage collector keeps these fields alive while code can still read them, and these sends no longer crash.
