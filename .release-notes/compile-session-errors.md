## Fix a `CompileSession` that succeeds for a program with an error

If a pass failed in a `CompileSession` from `pony_compiler`, and you called `continue_to` again, it could return `true`:

```pony
session.continue_to(PassVerify)     // false, 1 error
session.continue_to(PassVerify)     // true
session.continue_to(PassFinaliser)  // true
```

After an error in an earlier pass, such as a type that doesn't exist, the second call could also crash. Now, `continue_to` returns `false` for the pass that failed and every later one, and the errors stay the same.

A session that you create with `PassParse` as its limit didn't run the syntax pass when you continued it. That pass finds errors such as a field in a primitive or a behavior in a class, so you got no error for those, and `continue_to` could crash if a function had no body. It now runs that pass. `pony-lint` continues sessions this way, so it now reports those errors too when it checks a rule that needs types.
