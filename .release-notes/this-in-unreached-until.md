## Fix `this` being a `tag` in a `repeat` condition that can't run

If every path through the body of a `repeat` loop leaves the loop, nothing runs its `until` condition. In a constructor or the initial value of a field, `ponyc` still treated `this` as a `tag` there if some field didn't have a value yet, and rejected valid programs like this one:

```pony
class Example
  var _x: U8

  new create() =>
    repeat
      break
    until this.ready() end
    _x = 1

  fun ref ready(): Bool => true
```

It compiles now.
