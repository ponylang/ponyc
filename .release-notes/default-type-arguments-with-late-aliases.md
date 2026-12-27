## Fix a compiler crash with a default type argument and a class that has one too

`ponyc` crashed on this program with an assertion failure in `cap.c`:

```pony
class C
  fun f(a: P[Late]) => None

class P[X: Any #any, Y: Any #any = X->String]
class G[T: Any #any = U8]

type Late is G

actor Main
  new create(env: Env) => None
```

It happened when a default type argument has a viewpoint on another type parameter, such as `X->String`, and you pass a type alias that you declare later in the program. The alias also had to leave out a type argument, as `G` does here. This program now compiles.

With a default such as `iso->X` and another one that aliases it, such as `Y!`, there was no crash, but the second one could get the wrong capability. It now gets the right one.

If the alias had a mistake in it, such as a name that doesn't exist, you got the crash instead of the error. You now get the error.
