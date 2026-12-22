// builtin has private types with these names, and converts numbers to strings
// with its own `_ToString`. The package here is called builtin too, and has a
// private type with that name.
use b = "lib/builtin"

primitive _ToString
  fun hello(): String => "hello"

class _UTF32Encoder
  let encoded: U8 = 5

actor Main
  new create(env: Env) =>
    if (b.Hello() == "hello from the package") and
      (_ToString.hello() == "hello") and (_UTF32Encoder.encoded == 5) and
      (U32(42).string() == "42") and (String.from_utf32(0xE9).size() == 2)
    then
      env.exitcode(1)
    end
