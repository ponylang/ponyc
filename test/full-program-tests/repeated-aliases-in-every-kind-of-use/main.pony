// Each level of the aliases uses the one below twice, so written out, Both40 and
// Either40 have 2^41 members. Each use below adds another number to the exit
// code, so a call to the wrong method or a wrong branch changes it.
trait Give
  fun give(a: I32 = 1): I32 => a

trait Two
  fun two(): I32 => 2

class val GiveAndTwo is (Give & Two)
class val OnlyGive is Give
class val OnlyTwo is Two

type Both0 is (Give val & Two val)
type Both1 is (Both0 & Both0)
type Both2 is (Both1 & Both1)
type Both3 is (Both2 & Both2)
type Both4 is (Both3 & Both3)
type Both5 is (Both4 & Both4)
type Both6 is (Both5 & Both5)
type Both7 is (Both6 & Both6)
type Both8 is (Both7 & Both7)
type Both9 is (Both8 & Both8)
type Both10 is (Both9 & Both9)
type Both11 is (Both10 & Both10)
type Both12 is (Both11 & Both11)
type Both13 is (Both12 & Both12)
type Both14 is (Both13 & Both13)
type Both15 is (Both14 & Both14)
type Both16 is (Both15 & Both15)
type Both17 is (Both16 & Both16)
type Both18 is (Both17 & Both17)
type Both19 is (Both18 & Both18)
type Both20 is (Both19 & Both19)
type Both21 is (Both20 & Both20)
type Both22 is (Both21 & Both21)
type Both23 is (Both22 & Both22)
type Both24 is (Both23 & Both23)
type Both25 is (Both24 & Both24)
type Both26 is (Both25 & Both25)
type Both27 is (Both26 & Both26)
type Both28 is (Both27 & Both27)
type Both29 is (Both28 & Both28)
type Both30 is (Both29 & Both29)
type Both31 is (Both30 & Both30)
type Both32 is (Both31 & Both31)
type Both33 is (Both32 & Both32)
type Both34 is (Both33 & Both33)
type Both35 is (Both34 & Both34)
type Both36 is (Both35 & Both35)
type Both37 is (Both36 & Both36)
type Both38 is (Both37 & Both37)
type Both39 is (Both38 & Both38)
type Both40 is (Both39 & Both39)

type Either0 is (OnlyGive | OnlyTwo)
type Either1 is (Either0 | Either0)
type Either2 is (Either1 | Either1)
type Either3 is (Either2 | Either2)
type Either4 is (Either3 | Either3)
type Either5 is (Either4 | Either4)
type Either6 is (Either5 | Either5)
type Either7 is (Either6 | Either6)
type Either8 is (Either7 | Either7)
type Either9 is (Either8 | Either8)
type Either10 is (Either9 | Either9)
type Either11 is (Either10 | Either10)
type Either12 is (Either11 | Either11)
type Either13 is (Either12 | Either12)
type Either14 is (Either13 | Either13)
type Either15 is (Either14 | Either14)
type Either16 is (Either15 | Either15)
type Either17 is (Either16 | Either16)
type Either18 is (Either17 | Either17)
type Either19 is (Either18 | Either18)
type Either20 is (Either19 | Either19)
type Either21 is (Either20 | Either20)
type Either22 is (Either21 | Either21)
type Either23 is (Either22 | Either22)
type Either24 is (Either23 | Either23)
type Either25 is (Either24 | Either24)
type Either26 is (Either25 | Either25)
type Either27 is (Either26 | Either26)
type Either28 is (Either27 | Either27)
type Either29 is (Either28 | Either28)
type Either30 is (Either29 | Either29)
type Either31 is (Either30 | Either30)
type Either32 is (Either31 | Either31)
type Either33 is (Either32 | Either32)
type Either34 is (Either33 | Either33)
type Either35 is (Either34 | Either34)
type Either36 is (Either35 | Either35)
type Either37 is (Either36 | Either36)
type Either38 is (Either37 | Either37)
type Either39 is (Either38 | Either38)
type Either40 is (Either39 | Either39)

class Fields
  var _both: Both40
  var _either: Either40

  new create(both: Both40, either: Either40) =>
    _both = both
    _either = either

  fun call_field(): I32 =>
    _both.give() + _both.two()

  fun match_viewpoints(both: this->Both40, either: box->Either40): I32 =>
    match either
    | let g: OnlyGive => g.give(20)
    | let t: OnlyTwo => both.two()
    end

class Generic[T: Both40]
  fun call_constraint(x: T): I32 => x.give(40)

actor Main
  let _env: Env

  new create(env: Env) =>
    _env = env
    let fields = Fields(GiveAndTwo, OnlyGive)
    var total = fields.call_field()

    let maybe: (Both40 | None) = GiveAndTwo
    match maybe
    | let b: Both40 => total = total + b.give(10)
    end

    let either: Either40 = OnlyTwo
    try total = total + (either as OnlyTwo).two() end

    let pair: (Both40, Either40) = (GiveAndTwo, OnlyGive)
    match pair
    | (let b: Both40, let g: OnlyGive) =>
      total = total + fields.match_viewpoints(b, g)
    end

    let recovered = recover val pair._1 end
    total = total + Generic[Both40].call_constraint(recovered)

    let lambda = {(b: Both40): I32 => b.give(78) + recovered.two() }
    total = total + lambda(GiveAndTwo)
    finish(recovered, total)

  be finish(both: Both40, total: I32) =>
    _env.exitcode(total + both.give(7))
