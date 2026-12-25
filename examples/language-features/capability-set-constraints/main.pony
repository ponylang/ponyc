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

    let first = Mailbox[String]
    let second = Mailbox[String]
    Broadcast[String]("to everyone", first, second)
    for mailbox in [first; second].values() do
      mailbox.take(
        {(text) =>
          match \exhaustive\ text
          | let t: String => out.print("Broadcast: " + t)
          | None => out.print("The mailbox was empty")
          end
        })
    end

    let secrets = Mailbox[Secret iso]
    let other_secrets = Mailbox[Secret iso]
    Broadcast[Secret iso](Secret(7), secrets, other_secrets)
    for (name, mailbox) in
      [("first", secrets); ("second", other_secrets)].values()
    do
      mailbox.take(
        {(secret) =>
          let has_secret = secret isnt None
          out.print("Secret in the " + name + " mailbox: " +
            has_secret.string())
        })
    end
