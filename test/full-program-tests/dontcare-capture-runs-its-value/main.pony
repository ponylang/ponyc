// The value of a capture that is named `_` runs where the lambda is written, in
// order with the values of the other captures. Then it's dropped.
class Log
  let _out: OutStream

  new create(out: OutStream) =>
    _out = out

  fun apply(s: String): String =>
    _out.print(s)
    s

  fun fails(s: String): String ? =>
    _out.print(s)
    error

actor Main
  new create(env: Env) =>
    let log = Log(env.out)

    let typed =
      {()(a = log("1"), _ = log("2"), b = log("3"), _: String = log("4"))
        : String
      =>
        a + b
      }
    log("the lambda is made")
    log(typed())
    log(typed())

    let only = {()(_ = log("only")) => None}
    only()

    let caught = {()(_ = try log.fails("fails")? else log("caught") end) => None}
    caught()

    try
      let never = {()(_ = log.fails("fails again")?, _ = log("never")) => None}
      never()
      log("not reached")
    else
      log("the lambda isn't made")
    end
