## Fix release builds rejecting `\noalloc\` behaviours reached through a trait

A `be \noalloc\` can implement a trait's `fun \noalloc\`. When code called that function through the trait, release builds failed at link time, even when the calling method wasn't `\noalloc\`:

```pony
trait Notified
  fun \noalloc\ notify()

actor Worker is Notified
  be \noalloc\ notify() => None

  be run() => _notify(this)

  fun _notify(n: Notified box) => n.notify()

actor Main
  new create(env: Env) => Worker.run()
```

The error said `function 'Worker_box_notify_o' is marked \noalloc\ but performs an FFI call`. The same failure happened when a trait declared a `be \noalloc\` and the actor's `be` took a parameter that is traced differently, such as `String tag` for the trait's `String val`. These programs now compile. In release builds, a `\noalloc\` method that calls `notify` through the trait still fails at link time.
