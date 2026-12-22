## Fix wrong and missing hints when a receiver can't call a method

When a call failed because of the receiver's capability, the compiler could add the hint "you are trying to change state in a box function; this would be possible in a ref function" to the error even if a `ref` function wouldn't help. For example, in this program the receiver's capability doesn't depend on the function:

```pony
class Counter
  fun ref increment() => None

class Reader[A: Any #read]
  fun box f(c: A->Counter ref) => c.increment()
```

Another hint says that the call would be possible if the arguments and return value were all sendable. The compiler never added that hint to a "receiver type is not a subtype of target type" error, even for a program like this one, where sendable arguments make the call possible:

```pony
class Names
  var _names: Array[String] ref = Array[String]

  fun ref set(names: Array[String] ref) => _names = names

actor Main
  new create(env: Env) =>
    let names: Names iso = recover Names end
    names.set(Array[String])
```

The compiler now checks the call again with the change before it gives either hint. When a call to a `ref` method in a `box` function needs both changes, a single hint says so.
