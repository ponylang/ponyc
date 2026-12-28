// Do not reorder: keep IR06Run before the guarded types so ponyc checks
// defaults at calls before their declaring methods.
primitive IR06Run
  fun apply(out: _SyncOut, collector: _Collector) =>
    out.push("iftype-guard-narrows-default-arguments", IR06Iftype[IR06B].f().string() + " " + IR06Iftype[IR06BQ].f().string() +
      " " + IR06Iftype[U8].f().string())
    out.push("iftype-guard-narrows-default-arguments", IR06Literal[IR06B].f().string() + " " + IR06Literal[U8].f().string())
    out.push("iftype-guard-narrows-default-arguments", IR06Lambda[IR06B].f().string() + " " + IR06Lambda[U8].f().string())
    out.push("iftype-guard-narrows-default-arguments", IR06FromInherited[IR06B].f().string() + " " +
      IR06FromInherited[IR06BQ].f().string() + " " + IR06FromInherited[U8].f().string())
    out.push("iftype-guard-narrows-default-arguments", IR06FromInheritedLambda[IR06B].f().string() + " " +
      IR06FromInheritedLambda[U8].f().string())
    out.push("iftype-guard-narrows-default-arguments", IR06And[IR06BQ].f().string() + " " + IR06And[IR06BQZ].f().string() + " " +
      IR06And[IR06B].f().string())
    out.push("iftype-guard-narrows-default-arguments", IR06Or[IR06BQ].f().string() + " " + IR06Or[IR06Q].f().string() + " " +
      IR06Or[IR06Z].f().string() + " " + IR06Or[U8].f().string())
    out.push("iftype-guard-narrows-default-arguments", IR06IftypeInLambda[IR06BQ].f().string() + " " +
      IR06IftypeInLambda[IR06B].f().string() + " " + IR06IftypeInLambda[U8].f().string())
    out.push("iftype-guard-narrows-default-arguments", IR06LitInIftype[IR06BQ].f().string() + " " +
      IR06LitInIftype[IR06B].f().string() + " " + IR06LitInIftype[U8].f().string())
    out.push("iftype-guard-narrows-default-arguments", IR06Ctor[IR06BQ].v.string() + " " + IR06Ctor[IR06B].v.string() + " " +
      IR06Ctor[U8].v.string())
    IR06Act[IR06BQ](collector).b()

trait val IR06Bar
trait val IR06Qux
trait val IR06Baz

interface val IR06Sz
  fun apply(): USize

class IR06NeedBar[T: IR06Bar val]
  new create() => None
  fun size(): USize => 1

class IR06NeedBarQux[T: (IR06Bar val & IR06Qux val)]
  new create() => None
  fun size(): USize => 2

class IR06NeedQuxOrBaz[T: (IR06Qux val | IR06Baz val)]
  new create() => None
  fun size(): USize => 3

class IR06Iftype[A: Any val]
  new create() => None
  fun f(x: USize = IR06NeedBar[A].size(),
    y: USize = iftype A <: IR06Qux then IR06NeedBar[A].size() + 1 else 0 end): USize
    iftype A <: IR06Bar
  =>
    x + y
  fun f(x: USize = 0, y: USize = 0): USize => 100

class IR06Literal[A: Any val]
  new create() => None
  fun f(x: IR06Sz = object val is IR06Sz fun apply(): USize => IR06NeedBar[A].size() end)
    : USize
    iftype A <: IR06Bar
  =>
    x()
  fun f(x: IR06Sz = object val is IR06Sz fun apply(): USize => 0 end): USize => 100

class IR06Lambda[A: Any val]
  new create() => None
  fun f(x: {(): USize} val = {(): USize => IR06NeedBar[A].size()}): USize
    iftype A <: IR06Bar
  =>
    x()
  fun f(x: {(): USize} val = {(): USize => 0}): USize => 100

trait IR06Inherited[A: Any val]
  fun f(x: USize = IR06NeedBar[A].size(),
    y: USize = iftype A <: IR06Qux then IR06NeedBar[A].size() + 1 else 0 end): USize
    iftype A <: IR06Bar
  =>
    x + y
  fun f(x: USize = 0, y: USize = 0): USize => 100

class IR06FromInherited[A: Any val] is IR06Inherited[A]
  new create() => None

trait IR06InheritedLambda[A: Any val]
  fun f(x: {(): USize} val = {(): USize => IR06NeedBar[A].size()}): USize
    iftype A <: IR06Bar
  =>
    x()
  fun f(x: {(): USize} val = {(): USize => 0}): USize => 100

class IR06FromInheritedLambda[A: Any val] is IR06InheritedLambda[A]
  new create() => None

class IR06And[A: Any val]
  new create() => None
  fun f(x: {(): USize} val = {(): USize => IR06NeedBarQux[A].size()},
    y: USize = iftype A <: IR06Baz then IR06NeedBarQux[A].size() + 10 else 0 end)
    : USize
    iftype A <: IR06Bar and A <: IR06Qux
  =>
    x() + y
  fun f(x: {(): USize} val = {(): USize => 0}, y: USize = 0): USize => 100

class IR06Or[A: Any val]
  new create() => None
  fun f(
    x: {(): USize} val = {(): USize => IR06NeedQuxOrBaz[A].size()},
    y: USize = iftype A <: IR06Bar then IR06NeedQuxOrBaz[A].size() else 7 end)
    : USize
    iftype A <: IR06Qux or A <: IR06Baz
  =>
    x() + y
  fun f(x: {(): USize} val = {(): USize => 0}, y: USize = 0): USize => 100

class IR06LitInIftype[A: Any val]
  new create() => None
  fun f(
    x: {(): USize} val =
      iftype A <: IR06Qux then
        {(): USize => IR06NeedBar[A].size() + 1}
      else
        {(): USize => IR06NeedBar[A].size()}
      end,
    y: USize =
      iftype A <: IR06Qux then
        (object val fun apply(): USize => IR06NeedBar[A].size() + 10 end)()
      else
        0
      end)
    : USize
    iftype A <: IR06Bar
  =>
    x() + y
  fun f(x: {(): USize} val = {(): USize => 0}, y: USize = 0): USize => 100

class IR06IftypeInLambda[A: Any val]
  new create() => None
  fun f(
    x: {(): USize} val =
      {(): USize =>
        iftype A <: IR06Qux then IR06NeedBar[A].size() + 1 else IR06NeedBar[A].size() end
      })
    : USize
    iftype A <: IR06Bar
  =>
    x()
  fun f(x: {(): USize} val = {(): USize => 0}): USize => 100

class IR06Ctor[A: Any val]
  let v: USize
  new create(
    x: USize = iftype A <: IR06Qux then IR06NeedBar[A].size() + 1 else 5 end,
    y: {(): USize} val = {(): USize => IR06NeedBar[A].size() + 40})
    iftype A <: IR06Bar
  =>
    v = x + y()
  new create(x: USize = 0, y: {(): USize} val = {(): USize => 0}) =>
    v = 100

actor IR06Act[A: Any val]
  let _collector: _Collector
  new create(collector: _Collector) => _collector = collector
  be b(
    x: {(): USize} val = {(): USize => IR06NeedBar[A].size()},
    y: USize = iftype A <: IR06Qux then IR06NeedBar[A].size() + 1 else 0 end)
    iftype A <: IR06Bar
  =>
    _collector.record(0, "iftype-guard-narrows-default-arguments", "be " + (x() + y).string())
  be b(x: {(): USize} val = {(): USize => 0}, y: USize = 0) =>
    _collector.record(0, "iftype-guard-narrows-default-arguments", "be plain")

primitive IR06B is IR06Bar
primitive IR06BQ is (IR06Bar & IR06Qux)
primitive IR06BQZ is (IR06Bar & IR06Qux & IR06Baz)
primitive IR06Q is IR06Qux
primitive IR06Z is IR06Baz
