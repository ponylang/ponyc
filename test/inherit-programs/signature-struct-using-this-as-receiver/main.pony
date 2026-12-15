// A struct can be provided methods that use `this` only as the receiver of a
// call, in a chain whose value is unused, or with `is`, `isnt` or
// `digestof`, in parentheses or not: call_name() runs S's name(), quiet()
// chains on `this` and discards the result, and the rest compare S with
// itself. Expects "s", "s", "true", "false", "true", "true", "true" and "true".
trait T
  fun name(): String => "t"
  fun touch() => None
  fun call_name(): String => name()
  fun quiet(): String =>
    this.>touch()
    name()
  fun same(): Bool => this is this
  fun differs(): Bool => this isnt this
  fun hashed(): Bool => (digestof this) == (digestof this)
  fun same_in_parens(): Bool => (this) is this
  fun hashed_in_parens(): Bool => (digestof (this)) == (digestof this)
  fun hashed_chain(): Bool => (digestof this.>touch()) == (digestof this)

struct S is T
  new create() => None
  fun name(): String => "s"

actor Main
  new create(env: Env) =>
    let s = S
    env.out.print(s.call_name())
    env.out.print(s.quiet())
    env.out.print(s.same().string())
    env.out.print(s.differs().string())
    env.out.print(s.hashed().string())
    env.out.print(s.same_in_parens().string())
    env.out.print(s.hashed_in_parens().string())
    env.out.print(s.hashed_chain().string())
