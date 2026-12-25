## Fix rejection of `this` in a constructor when it goes through another expression

In a constructor, the arguments of a call run before the call uses its receiver. So an argument can set the last field, and the receiver can then use `this` as a `ref`. `ponyc` rejected that when the argument set the field in every case of an exhaustive `match` without an `else`, and `this` was the value of an `if` or another control expression, was in a tuple, was matched on, was the receiver of a `.>` call, or set the type of a local or a type argument:

```pony
primitive Red
primitive Blue

class Gallery
  var count: U8 = 0
  fun ref add(n: U8) => count = count + n

primitive Galleries
  fun of(paint: Paint ref): Gallery => Gallery

class Paint
  var code: U8

  new create(color: (Red | Blue), flag: Bool, other: Paint ref) =>
    Galleries.of(if flag then this else other end)
      .add(match color | Red => code = 1; U8(1) | Blue => code = 2; U8(2) end)
```

This failed with "argument not assignable to parameter". It now compiles, and so does an assignment such as `Galleries.of(if flag then this else other end).count = match ... end`.

A few programs like this are still rejected. In one kind, the last field gets its value inside an argument that may take a type from the parameter, or in an argument after one of those: an array literal, a lambda, a partial application, an `iftype`, or an `if` or another control expression with bare lambda branches. The other kind calls a generic method with `this` as an argument, after an argument like that or after a named argument in another order. Set the field in an earlier statement there.

In code like this, `ponyc` could also take `this` to be a `tag` without an error. Now it's a `ref`, as it is after a statement that sets the last field. That matters if a type is inferred from it, or if you pass it to a method of an `iso` or a `trn`, which can take only sendable arguments. If your code needs the `tag`, write the type:

```pony
    // Before
    Runner.start({()(self = this) => self.tick()}).add(match ... end)

    // After
    let me: Paint tag = this
    Runner.start({()(self = me) => self.tick()}).add(match ... end)
```
