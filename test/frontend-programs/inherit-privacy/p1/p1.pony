interface P30HasName
  fun name(): String
primitive _P30H1
  fun name(): String => "p1._H1"
type P30PubH1 is _P30H1
primitive P30MakeH1
  fun apply(): P30PubH1 => _P30H1
trait P30T1[A: P30HasName val]
  fun f(x: A): String => x.name()

interface P45HasName
  fun name(): String
trait P45T1[A: P45HasName val]
  fun f(x: A): String => x.name()

interface P54HasName
  fun name(): String

trait P54T1[A: P54HasName val]
  fun say(x: A): String => x.name()

interface P57HasName
  fun name(): String

trait P57T1[A: P57HasName val]
  fun say(x: A): String => x.name()

interface P58HasName
  fun name(): String

trait P58T1[A: P58HasName val]
  fun say(x: A): String => x.name()
