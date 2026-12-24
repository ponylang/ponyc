class Box

primitive Sink
  fun take(b: Box iso) => None

actor Main
  new create(env: Env) =>
    var y: Box iso = recover Box end
    let d = env.args.size() > 1
    while d do
      Sink.take(consume y)
      if d then y = recover Box end end
    end
