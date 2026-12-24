## Fix slow compilation of type arguments when type aliases repeat

A type alias can use another alias more than once, and that alias can do the same with the next one:

```pony
interface I
  fun i(): U8

interface J
  fun j(): U8

type X0 is (I val & J val)
type X1 is (X0 & (J val & X0))
type X2 is (X1 & (J val & X1))
// and so on

class V[A: Any val]

primitive P
  fun f(x: V[X2]) => None
```

The time to compile a type argument like the `X2` in `V[X2]` doubled with each alias. With `X20`, it took a few seconds, and with `X25`, more than a minute. Now both take a fraction of a second.
