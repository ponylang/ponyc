## Make the C header for `\c_api\` types match the compiled functions

The C header that `ponyc` writes for a `\c_api\` type didn't always match the functions in the program.

The header said that a method that returns `None` is a `void` function in C, but the compiled function returned a pointer. It's now a `void` function too.

The header also declared `compile_intrinsic` methods, such as `linux` for a type alias of `Platform`. They have no function in the program, so C code that called one didn't link. They're no longer in the header.

Methods with a tuple in their signature aren't exported, but some methods with a union were exported when they shouldn't have been. That's a union where one member is a tuple, and all the others are subtypes of it with the same capabilities. For example, if a method takes `(A | (I2, U8))`, and `A` is `(I1, U8)`, where `I1` and `I2` are interfaces with the same methods, the union is one tuple type. The header had a `void*` for a union like that. If the members were the same type, the function took or returned the tuple itself. These methods are no longer exported.

Methods that take or return a bare lambda are no longer exported either. The header used `void*` for the bare lambda, but ISO C doesn't guarantee that a `void*` can hold a function pointer. If you have a method like that, put the function pointer in a C struct, pass a pointer to the struct as a `Pointer[None]`, and call the function from C.

Before:

```pony
primitive \c_api\ Numbers
  fun twice(f: @{(I64): I64}, x: I64): I64 => f(f(x))
```

```c
int64_t add_six(int64_t x)
{
  return Numbers_twice(add_three, x);
}
```

After:

```pony
use @call_function[I64](f: Pointer[None] tag, x: I64)

primitive \c_api\ Numbers
  fun twice(f: Pointer[None] tag, x: I64): I64 =>
    @call_function(f, @call_function(f, x))
```

```c
struct function
{
  int64_t (*call)(int64_t);
};

int64_t call_function(void* f, int64_t x)
{
  struct function* function = f;
  return function->call(x);
}

int64_t add_six(int64_t x)
{
  struct function f = {add_three};
  return Numbers_twice(&f, x);
}
```

If a type has no other methods that C can call, `ponyc` now reports that it has no exportable methods. This includes a type alias for a `NullablePointer`.

`ponyc` also reports an error for a method of a `\c_api\` type in two other cases:

- It can't decide whether the members of a union in the signature are all one type. That can happen if the members contain a generic interface with a method that returns the same interface with a bigger type argument. It can also happen if a generic type is nested in itself more than four deep, inside an interface, a lambda type or another union.
- The method has a union in its signature, and the program also uses the type with type arguments that only differ in a `^` and turn that union into a tuple. Before, the header had a `void*` where the function took or returned a tuple.

If you get one of these errors, export a type of your own instead, with a method that has other types in its signature and calls the original method.
