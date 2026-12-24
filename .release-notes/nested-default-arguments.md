## Fix slow compilation of default arguments that call methods with default arguments

When a default argument called a method and used that method's own default argument, the extra time and memory that `ponyc` needed at least doubled with each level:

```pony
primitive Defaults
  fun first(x: U8 = Defaults.second()): U8 => x
  fun second(x: U8 = Defaults.third()): U8 => x
  fun third(x: U8 = 0): U8 => x
```

The cost was small with a few levels, but a program with 16 levels needed several gigabytes of memory. Generic methods reached that with fewer levels. Now 8 levels need about as much time and memory as none.
