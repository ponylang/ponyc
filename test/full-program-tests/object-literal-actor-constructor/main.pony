use @pony_exitcode[None](code: I32)

// Runs a constructor written in an object literal that is an actor.

actor Main
  new create(env: Env) =>
    let a = object
      var _n: I32 = 0
      new make() => _n = 1
      be exit() => @pony_exitcode(_n)
    end
    a.make().exit()
