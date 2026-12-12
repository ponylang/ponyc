// The runtime accepts --ponytracingoutput with "-" as a separate argument and
// removes both from the program's arguments.
actor Main
  new create(env: Env) =>
    if env.args.size() != 1 then
      env.exitcode(1)
    end
