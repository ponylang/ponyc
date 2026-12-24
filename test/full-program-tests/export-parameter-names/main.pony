use @call_keywords[I64](names: Names)
use @call_types[I64](names: Names)
use @call_receiver[I64](names: Names)
use @call_macros[F64](names: Names)

// Most of the parameters have the name of a C keyword, type or macro. Each digit
// of a result is one argument.
class \c_api\ val Names
  new val create() => None

  fun keywords(int: I64, struct': I64, void: I64): I64 =>
    (int * 100) + (struct' * 10) + void

  fun types(size_t: I64, n: USize, bool: I64, int64_t: I64): I64 =>
    (size_t * 1000) + (n.i64() * 100) + (bool * 10) + int64_t

  fun receiver(pony_this: I64, x': I64): I64 =>
    (pony_this * 10) + x'

  fun macros(errno: F64, linux: F64, paren: F64): F64 =>
    (errno * 100) + (linux * 10) + paren

actor Main
  new create(env: Env) =>
    let names = Names
    env.exitcode(
      if @call_keywords(names) != 123 then
        1
      elseif @call_types(names) != 1234 then
        2
      elseif @call_receiver(names) != 12 then
        3
      elseif @call_macros(names) != 123 then
        4
      else
        0
      end)
