use p1 = "../p1"

trait P30T2 is p1.P30T1[p1.P30PubH1]

primitive _P45H2
  fun name(): String => "p2._H2"
primitive P45MakeH2
  fun apply(): P45HasH2 => _P45H2
type P45HasH2 is _P45H2
trait P45T2 is p1.P45T1[_P45H2]

primitive _P54H
  fun name(): String => "p2 private H"

type P54PubH is _P54H

trait P54T2 is p1.P54T1[P54PubH]

primitive P54Make
  fun h(): P54PubH => _P54H

primitive _P57H
  fun name(): String => "p2 private H"

type P57PubH is _P57H

trait P57T2 is p1.P57T1[P57PubH]

primitive P57Make
  fun h(): P57PubH => _P57H

primitive _P58H
  fun name(): String => "p2 private H"

type P58PubH is _P58H

trait P58T2 is p1.P58T1[P58PubH]

primitive P58Make
  fun h(): P58PubH => _P58H
