actor Main
  new create(env: Env) =>
    let out = env.out
    out.print(Label[U32]("A number", 7))
    out.print(Label[String]("A text", "hello"))

    Mailbox[Secret iso]
      .> put(Secret(42))
      .> take(
        {(secret) =>
          match \exhaustive\ consume secret
          | let s: Secret iso =>
            out.print("Got it: " + s.matches(42).string())
          | None => out.print("The mailbox was empty")
          end
        })
