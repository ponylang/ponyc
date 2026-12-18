use "lib:codegen-trace-additional"
use @gc_foreign_has_object[Bool](target: Any tag, addr: USize)
use @objectmap_has_object[Bool](map: Pointer[None], addr: USize)
use @gc_local[Pointer[None]](target: Any tag)
use @pony_exitcode[None](code: I32)

// Main sends a String to Receiver inside an object of each of the classes C0,
// CT, CU, CTU and CUV, typed as the class, to parameters of union types. For
// each send, Main's object map records whether Main's send traced the String,
// and Receiver's foreign object map records whether Receiver traced it when it
// received it. The two must agree: if Receiver traces the String and Main's
// send didn't, the reference counts disagree. In each case, the trace mode for
// the class depends on the union's other members.

trait T
  fun t(): U8 => 1
trait U
  fun u(): U8 => 2
trait V
  fun v(): U8 => 3

class C0
  let s: String val
  new iso create(s': String val) => s = s'
class CT is T
  let s: String val
  new iso create(s': String val) => s = s'
class CU is U
  let s: String val
  new iso create(s': String val) => s = s'
class CTU is (T & U)
  let s: String val
  new iso create(s': String val) => s = s'
class CUV is (U & V)
  let s: String val
  new iso create(s': String val) => s = s'
actor Receiver
  embed held: Array[Any tag] = Array[Any tag]
  embed traced: Array[Bool] = Array[Bool].init(false, 54)
  var _mismatches: USize = 0

  be take0(x: (Any iso | Any val | None), addr: USize) =>
    held.push(x)
    try traced(0)? = @gc_foreign_has_object(this, addr) end

  be take1(x: (Any iso | Any val | None), addr: USize) =>
    held.push(x)
    try traced(1)? = @gc_foreign_has_object(this, addr) end

  be take2(x: (T iso | T val | None), addr: USize) =>
    held.push(x)
    try traced(2)? = @gc_foreign_has_object(this, addr) end

  be take3(x: (T iso | Any val | None), addr: USize) =>
    held.push(x)
    try traced(3)? = @gc_foreign_has_object(this, addr) end

  be take4(x: (T val | Any iso | None), addr: USize) =>
    held.push(x)
    try traced(4)? = @gc_foreign_has_object(this, addr) end

  be take5(x: (Any iso | Any val | None), addr: USize) =>
    held.push(x)
    try traced(5)? = @gc_foreign_has_object(this, addr) end

  be take6(x: (T iso | T val | None), addr: USize) =>
    held.push(x)
    try traced(6)? = @gc_foreign_has_object(this, addr) end

  be take7(x: (T iso | Any val | None), addr: USize) =>
    held.push(x)
    try traced(7)? = @gc_foreign_has_object(this, addr) end

  be take8(x: (T val | Any iso | None), addr: USize) =>
    held.push(x)
    try traced(8)? = @gc_foreign_has_object(this, addr) end

  be take9(x: (Any iso | Any val | None), addr: USize) =>
    held.push(x)
    try traced(9)? = @gc_foreign_has_object(this, addr) end

  be take10(x: (U iso | U val | None), addr: USize) =>
    held.push(x)
    try traced(10)? = @gc_foreign_has_object(this, addr) end

  be take11(x: (U iso | Any val | None), addr: USize) =>
    held.push(x)
    try traced(11)? = @gc_foreign_has_object(this, addr) end

  be take12(x: (U val | Any iso | None), addr: USize) =>
    held.push(x)
    try traced(12)? = @gc_foreign_has_object(this, addr) end

  be take13(x: (Any iso | Any val | None), addr: USize) =>
    held.push(x)
    try traced(13)? = @gc_foreign_has_object(this, addr) end

  be take14(x: (U iso | U val | None), addr: USize) =>
    held.push(x)
    try traced(14)? = @gc_foreign_has_object(this, addr) end

  be take15(x: (U iso | Any val | None), addr: USize) =>
    held.push(x)
    try traced(15)? = @gc_foreign_has_object(this, addr) end

  be take16(x: (U val | Any iso | None), addr: USize) =>
    held.push(x)
    try traced(16)? = @gc_foreign_has_object(this, addr) end

  be take17(x: (Any iso | Any val | None), addr: USize) =>
    held.push(x)
    try traced(17)? = @gc_foreign_has_object(this, addr) end

  be take18(x: (T iso | T val | None), addr: USize) =>
    held.push(x)
    try traced(18)? = @gc_foreign_has_object(this, addr) end

  be take19(x: (T iso | U val | None), addr: USize) =>
    held.push(x)
    try traced(19)? = @gc_foreign_has_object(this, addr) end

  be take20(x: (T iso | Any val | None), addr: USize) =>
    held.push(x)
    try traced(20)? = @gc_foreign_has_object(this, addr) end

  be take21(x: (T val | U iso | None), addr: USize) =>
    held.push(x)
    try traced(21)? = @gc_foreign_has_object(this, addr) end

  be take22(x: (T val | Any iso | None), addr: USize) =>
    held.push(x)
    try traced(22)? = @gc_foreign_has_object(this, addr) end

  be take23(x: (U iso | U val | None), addr: USize) =>
    held.push(x)
    try traced(23)? = @gc_foreign_has_object(this, addr) end

  be take24(x: (U iso | Any val | None), addr: USize) =>
    held.push(x)
    try traced(24)? = @gc_foreign_has_object(this, addr) end

  be take25(x: (U val | Any iso | None), addr: USize) =>
    held.push(x)
    try traced(25)? = @gc_foreign_has_object(this, addr) end

  be take26(x: (Any iso | Any val | None), addr: USize) =>
    held.push(x)
    try traced(26)? = @gc_foreign_has_object(this, addr) end

  be take27(x: (T iso | T val | None), addr: USize) =>
    held.push(x)
    try traced(27)? = @gc_foreign_has_object(this, addr) end

  be take28(x: (T iso | U val | None), addr: USize) =>
    held.push(x)
    try traced(28)? = @gc_foreign_has_object(this, addr) end

  be take29(x: (T iso | Any val | None), addr: USize) =>
    held.push(x)
    try traced(29)? = @gc_foreign_has_object(this, addr) end

  be take30(x: (T val | U iso | None), addr: USize) =>
    held.push(x)
    try traced(30)? = @gc_foreign_has_object(this, addr) end

  be take31(x: (T val | Any iso | None), addr: USize) =>
    held.push(x)
    try traced(31)? = @gc_foreign_has_object(this, addr) end

  be take32(x: (U iso | U val | None), addr: USize) =>
    held.push(x)
    try traced(32)? = @gc_foreign_has_object(this, addr) end

  be take33(x: (U iso | Any val | None), addr: USize) =>
    held.push(x)
    try traced(33)? = @gc_foreign_has_object(this, addr) end

  be take34(x: (U val | Any iso | None), addr: USize) =>
    held.push(x)
    try traced(34)? = @gc_foreign_has_object(this, addr) end

  be take35(x: (Any iso | Any val | None), addr: USize) =>
    held.push(x)
    try traced(35)? = @gc_foreign_has_object(this, addr) end

  be take36(x: (U iso | U val | None), addr: USize) =>
    held.push(x)
    try traced(36)? = @gc_foreign_has_object(this, addr) end

  be take37(x: (U iso | V val | None), addr: USize) =>
    held.push(x)
    try traced(37)? = @gc_foreign_has_object(this, addr) end

  be take38(x: (U iso | Any val | None), addr: USize) =>
    held.push(x)
    try traced(38)? = @gc_foreign_has_object(this, addr) end

  be take39(x: (U val | V iso | None), addr: USize) =>
    held.push(x)
    try traced(39)? = @gc_foreign_has_object(this, addr) end

  be take40(x: (U val | Any iso | None), addr: USize) =>
    held.push(x)
    try traced(40)? = @gc_foreign_has_object(this, addr) end

  be take41(x: (V iso | V val | None), addr: USize) =>
    held.push(x)
    try traced(41)? = @gc_foreign_has_object(this, addr) end

  be take42(x: (V iso | Any val | None), addr: USize) =>
    held.push(x)
    try traced(42)? = @gc_foreign_has_object(this, addr) end

  be take43(x: (V val | Any iso | None), addr: USize) =>
    held.push(x)
    try traced(43)? = @gc_foreign_has_object(this, addr) end

  be take44(x: (Any iso | Any val | None), addr: USize) =>
    held.push(x)
    try traced(44)? = @gc_foreign_has_object(this, addr) end

  be take45(x: (U iso | U val | None), addr: USize) =>
    held.push(x)
    try traced(45)? = @gc_foreign_has_object(this, addr) end

  be take46(x: (U iso | V val | None), addr: USize) =>
    held.push(x)
    try traced(46)? = @gc_foreign_has_object(this, addr) end

  be take47(x: (U iso | Any val | None), addr: USize) =>
    held.push(x)
    try traced(47)? = @gc_foreign_has_object(this, addr) end

  be take48(x: (U val | V iso | None), addr: USize) =>
    held.push(x)
    try traced(48)? = @gc_foreign_has_object(this, addr) end

  be take49(x: (U val | Any iso | None), addr: USize) =>
    held.push(x)
    try traced(49)? = @gc_foreign_has_object(this, addr) end

  be take50(x: (V iso | V val | None), addr: USize) =>
    held.push(x)
    try traced(50)? = @gc_foreign_has_object(this, addr) end

  be take51(x: (V iso | Any val | None), addr: USize) =>
    held.push(x)
    try traced(51)? = @gc_foreign_has_object(this, addr) end

  be take52(x: (V val | Any iso | None), addr: USize) =>
    held.push(x)
    try traced(52)? = @gc_foreign_has_object(this, addr) end

  be take53(x: (Any iso | Any val | None), addr: USize) =>
    held.push(x)
    try traced(53)? = @gc_foreign_has_object(this, addr) end

  be report(i: USize, sent: Bool) =>
    let received = try traced(i)? else false end
    if sent != received then _mismatches = _mismatches + 1 end

  be finish() =>
    @pony_exitcode(if _mismatches == 0 then 1 else 2 end)

actor Main
  new create(env: Env) =>
    let r = Receiver
    let s0: String val = recover val String .> append("p") end
    r.take0(C0(s0), digestof s0)
    r.report(0, @objectmap_has_object(@gc_local(this), digestof s0))
    let s1: String val = recover val String .> append("p") end
    let v1: C0 val = C0(s1)
    r.take1(v1, digestof s1)
    r.report(1, @objectmap_has_object(@gc_local(this), digestof s1))
    let s2: String val = recover val String .> append("p") end
    r.take2(CT(s2), digestof s2)
    r.report(2, @objectmap_has_object(@gc_local(this), digestof s2))
    let s3: String val = recover val String .> append("p") end
    r.take3(CT(s3), digestof s3)
    r.report(3, @objectmap_has_object(@gc_local(this), digestof s3))
    let s4: String val = recover val String .> append("p") end
    r.take4(CT(s4), digestof s4)
    r.report(4, @objectmap_has_object(@gc_local(this), digestof s4))
    let s5: String val = recover val String .> append("p") end
    r.take5(CT(s5), digestof s5)
    r.report(5, @objectmap_has_object(@gc_local(this), digestof s5))
    let s6: String val = recover val String .> append("p") end
    let v6: CT val = CT(s6)
    r.take6(v6, digestof s6)
    r.report(6, @objectmap_has_object(@gc_local(this), digestof s6))
    let s7: String val = recover val String .> append("p") end
    let v7: CT val = CT(s7)
    r.take7(v7, digestof s7)
    r.report(7, @objectmap_has_object(@gc_local(this), digestof s7))
    let s8: String val = recover val String .> append("p") end
    let v8: CT val = CT(s8)
    r.take8(v8, digestof s8)
    r.report(8, @objectmap_has_object(@gc_local(this), digestof s8))
    let s9: String val = recover val String .> append("p") end
    let v9: CT val = CT(s9)
    r.take9(v9, digestof s9)
    r.report(9, @objectmap_has_object(@gc_local(this), digestof s9))
    let s10: String val = recover val String .> append("p") end
    r.take10(CU(s10), digestof s10)
    r.report(10, @objectmap_has_object(@gc_local(this), digestof s10))
    let s11: String val = recover val String .> append("p") end
    r.take11(CU(s11), digestof s11)
    r.report(11, @objectmap_has_object(@gc_local(this), digestof s11))
    let s12: String val = recover val String .> append("p") end
    r.take12(CU(s12), digestof s12)
    r.report(12, @objectmap_has_object(@gc_local(this), digestof s12))
    let s13: String val = recover val String .> append("p") end
    r.take13(CU(s13), digestof s13)
    r.report(13, @objectmap_has_object(@gc_local(this), digestof s13))
    let s14: String val = recover val String .> append("p") end
    let v14: CU val = CU(s14)
    r.take14(v14, digestof s14)
    r.report(14, @objectmap_has_object(@gc_local(this), digestof s14))
    let s15: String val = recover val String .> append("p") end
    let v15: CU val = CU(s15)
    r.take15(v15, digestof s15)
    r.report(15, @objectmap_has_object(@gc_local(this), digestof s15))
    let s16: String val = recover val String .> append("p") end
    let v16: CU val = CU(s16)
    r.take16(v16, digestof s16)
    r.report(16, @objectmap_has_object(@gc_local(this), digestof s16))
    let s17: String val = recover val String .> append("p") end
    let v17: CU val = CU(s17)
    r.take17(v17, digestof s17)
    r.report(17, @objectmap_has_object(@gc_local(this), digestof s17))
    let s18: String val = recover val String .> append("p") end
    r.take18(CTU(s18), digestof s18)
    r.report(18, @objectmap_has_object(@gc_local(this), digestof s18))
    let s19: String val = recover val String .> append("p") end
    r.take19(CTU(s19), digestof s19)
    r.report(19, @objectmap_has_object(@gc_local(this), digestof s19))
    let s20: String val = recover val String .> append("p") end
    r.take20(CTU(s20), digestof s20)
    r.report(20, @objectmap_has_object(@gc_local(this), digestof s20))
    let s21: String val = recover val String .> append("p") end
    r.take21(CTU(s21), digestof s21)
    r.report(21, @objectmap_has_object(@gc_local(this), digestof s21))
    let s22: String val = recover val String .> append("p") end
    r.take22(CTU(s22), digestof s22)
    r.report(22, @objectmap_has_object(@gc_local(this), digestof s22))
    let s23: String val = recover val String .> append("p") end
    r.take23(CTU(s23), digestof s23)
    r.report(23, @objectmap_has_object(@gc_local(this), digestof s23))
    let s24: String val = recover val String .> append("p") end
    r.take24(CTU(s24), digestof s24)
    r.report(24, @objectmap_has_object(@gc_local(this), digestof s24))
    let s25: String val = recover val String .> append("p") end
    r.take25(CTU(s25), digestof s25)
    r.report(25, @objectmap_has_object(@gc_local(this), digestof s25))
    let s26: String val = recover val String .> append("p") end
    r.take26(CTU(s26), digestof s26)
    r.report(26, @objectmap_has_object(@gc_local(this), digestof s26))
    let s27: String val = recover val String .> append("p") end
    let v27: CTU val = CTU(s27)
    r.take27(v27, digestof s27)
    r.report(27, @objectmap_has_object(@gc_local(this), digestof s27))
    let s28: String val = recover val String .> append("p") end
    let v28: CTU val = CTU(s28)
    r.take28(v28, digestof s28)
    r.report(28, @objectmap_has_object(@gc_local(this), digestof s28))
    let s29: String val = recover val String .> append("p") end
    let v29: CTU val = CTU(s29)
    r.take29(v29, digestof s29)
    r.report(29, @objectmap_has_object(@gc_local(this), digestof s29))
    let s30: String val = recover val String .> append("p") end
    let v30: CTU val = CTU(s30)
    r.take30(v30, digestof s30)
    r.report(30, @objectmap_has_object(@gc_local(this), digestof s30))
    let s31: String val = recover val String .> append("p") end
    let v31: CTU val = CTU(s31)
    r.take31(v31, digestof s31)
    r.report(31, @objectmap_has_object(@gc_local(this), digestof s31))
    let s32: String val = recover val String .> append("p") end
    let v32: CTU val = CTU(s32)
    r.take32(v32, digestof s32)
    r.report(32, @objectmap_has_object(@gc_local(this), digestof s32))
    let s33: String val = recover val String .> append("p") end
    let v33: CTU val = CTU(s33)
    r.take33(v33, digestof s33)
    r.report(33, @objectmap_has_object(@gc_local(this), digestof s33))
    let s34: String val = recover val String .> append("p") end
    let v34: CTU val = CTU(s34)
    r.take34(v34, digestof s34)
    r.report(34, @objectmap_has_object(@gc_local(this), digestof s34))
    let s35: String val = recover val String .> append("p") end
    let v35: CTU val = CTU(s35)
    r.take35(v35, digestof s35)
    r.report(35, @objectmap_has_object(@gc_local(this), digestof s35))
    let s36: String val = recover val String .> append("p") end
    r.take36(CUV(s36), digestof s36)
    r.report(36, @objectmap_has_object(@gc_local(this), digestof s36))
    let s37: String val = recover val String .> append("p") end
    r.take37(CUV(s37), digestof s37)
    r.report(37, @objectmap_has_object(@gc_local(this), digestof s37))
    let s38: String val = recover val String .> append("p") end
    r.take38(CUV(s38), digestof s38)
    r.report(38, @objectmap_has_object(@gc_local(this), digestof s38))
    let s39: String val = recover val String .> append("p") end
    r.take39(CUV(s39), digestof s39)
    r.report(39, @objectmap_has_object(@gc_local(this), digestof s39))
    let s40: String val = recover val String .> append("p") end
    r.take40(CUV(s40), digestof s40)
    r.report(40, @objectmap_has_object(@gc_local(this), digestof s40))
    let s41: String val = recover val String .> append("p") end
    r.take41(CUV(s41), digestof s41)
    r.report(41, @objectmap_has_object(@gc_local(this), digestof s41))
    let s42: String val = recover val String .> append("p") end
    r.take42(CUV(s42), digestof s42)
    r.report(42, @objectmap_has_object(@gc_local(this), digestof s42))
    let s43: String val = recover val String .> append("p") end
    r.take43(CUV(s43), digestof s43)
    r.report(43, @objectmap_has_object(@gc_local(this), digestof s43))
    let s44: String val = recover val String .> append("p") end
    r.take44(CUV(s44), digestof s44)
    r.report(44, @objectmap_has_object(@gc_local(this), digestof s44))
    let s45: String val = recover val String .> append("p") end
    let v45: CUV val = CUV(s45)
    r.take45(v45, digestof s45)
    r.report(45, @objectmap_has_object(@gc_local(this), digestof s45))
    let s46: String val = recover val String .> append("p") end
    let v46: CUV val = CUV(s46)
    r.take46(v46, digestof s46)
    r.report(46, @objectmap_has_object(@gc_local(this), digestof s46))
    let s47: String val = recover val String .> append("p") end
    let v47: CUV val = CUV(s47)
    r.take47(v47, digestof s47)
    r.report(47, @objectmap_has_object(@gc_local(this), digestof s47))
    let s48: String val = recover val String .> append("p") end
    let v48: CUV val = CUV(s48)
    r.take48(v48, digestof s48)
    r.report(48, @objectmap_has_object(@gc_local(this), digestof s48))
    let s49: String val = recover val String .> append("p") end
    let v49: CUV val = CUV(s49)
    r.take49(v49, digestof s49)
    r.report(49, @objectmap_has_object(@gc_local(this), digestof s49))
    let s50: String val = recover val String .> append("p") end
    let v50: CUV val = CUV(s50)
    r.take50(v50, digestof s50)
    r.report(50, @objectmap_has_object(@gc_local(this), digestof s50))
    let s51: String val = recover val String .> append("p") end
    let v51: CUV val = CUV(s51)
    r.take51(v51, digestof s51)
    r.report(51, @objectmap_has_object(@gc_local(this), digestof s51))
    let s52: String val = recover val String .> append("p") end
    let v52: CUV val = CUV(s52)
    r.take52(v52, digestof s52)
    r.report(52, @objectmap_has_object(@gc_local(this), digestof s52))
    let s53: String val = recover val String .> append("p") end
    let v53: CUV val = CUV(s53)
    r.take53(v53, digestof s53)
    r.report(53, @objectmap_has_object(@gc_local(this), digestof s53))
    r.finish()
