## Fix compiler hang on a constructor that creates several objects of its own type

Release builds never finished if a constructor created two or more objects of its own type that it didn't keep:

```pony
class Node
  var x: U64

  new create(n: U64) =>
    x = n
    if n > 1 then
      Node(n - 1)
      Node(n - 2)
    end

actor Main
  new create(env: Env) =>
    env.out.print(Node(5).x.string())
```

`ponyc` got to "Linking" and then kept running and used more and more memory. The same happened with types whose constructors created objects of each other's type. Now these programs compile.

`ponyc` now limits how much code it optimizes this way. As a result, it can reject a `\noalloc\` method that it accepted before, if the method creates many objects that each keep other objects of their own type.
