use "pony_test"

use @X509_new[Pointer[X509]]()
use @X509_NAME_new[Pointer[_X509Name]]()
use @X509_NAME_free[None](name: Pointer[_X509Name])
use @X509_NAME_add_entry_by_NID[I32](name: Pointer[_X509Name], nid: I32,
  kind: I32, bytes: Pointer[U8] tag, len: I32, loc: I32, set: I32)
use @X509_set_subject_name[I32](cert: Pointer[X509], name: Pointer[_X509Name])
use @ASN1_OCTET_STRING_new[Pointer[_Asn1String]]()
use @ASN1_OCTET_STRING_free[None](value: Pointer[_Asn1String])
use @ASN1_OCTET_STRING_set[I32](value: Pointer[_Asn1String],
  data: Pointer[U8] tag, len: I32)
use @X509_EXTENSION_create_by_NID[Pointer[_X509Extension]](
  ex: Pointer[Pointer[_X509Extension]], nid: I32, crit: I32,
  data: Pointer[_Asn1String])
use @X509_EXTENSION_free[None](ex: Pointer[_X509Extension])
use @X509_add_ext[I32](cert: Pointer[X509], ex: Pointer[_X509Extension],
  loc: I32)

primitive \nodoc\ _X509Extension

primitive \nodoc\ _TestSan
  """
  DER encodings of a `subjectAltName` extension and of the names in it. A name,
  or a list of names, must be shorter than 128 bytes, because its length is
  written as one byte.
  """
  fun apply(names: Array[Array[U8] val] val): Array[U8] val =>
    let body =
      recover val
        let out = Array[U8]
        for n in names.values() do out.append(n) end
        out
      end
    _tlv(0x30, body)

  fun dns(name: String): Array[U8] val => _tlv(0x82, name.array())
  fun email(name: String): Array[U8] val => _tlv(0x81, name.array())
  fun ip(address: Array[U8] val): Array[U8] val => _tlv(0x87, address)

  fun malformed(): Array[U8] val =>
    """
    An extension with one name, whose length goes past the end of the
    extension.
    """
    [0x30; 0x04; 0x82; 0x20; 'a'; 'b']

  fun _tlv(tag': U8, body: Array[U8] val): Array[U8] val =>
    recover val
      Array[U8](body.size() + 2)
        .> push(tag')
        .> push(body.size().u8())
        .> append(body)
    end

primitive \nodoc\ _TestCertificate
  fun apply(
    h: TestHelper,
    what: String,
    common_name: String,
    sans: Array[Array[U8] val] val,
    check: {(Pointer[X509])} val)
  =>
    """
    Calls `check` with a certificate that has the common name `common_name` and
    one `subjectAltName` extension for each element of `sans`. A failure to
    build the certificate is reported with `what`.
    """
    // V_ASN1_UTF8STRING
    let cert = with_name(h, what, 12, common_name.array(), sans)

    try
      h.assert_eq[String](common_name, X509.common_name(cert)?, what)
    else
      h.fail("the certificate has no common name: " + what)
    end

    check(cert)
    @ERR_clear_error()
    @X509_free(cert)

  fun with_name(
    h: TestHelper,
    what: String,
    kind: I32,
    common_name: Array[U8] val,
    sans: Array[Array[U8] val] val = [])
    : Pointer[X509]
  =>
    """
    Returns a certificate whose common name is an ASN.1 string of type `kind`
    with the bytes `common_name`, and with one `subjectAltName` extension for
    each element of `sans`. The common name is not the first entry of the
    subject. The caller frees it.
    """
    // NID_commonName
    with_subject(h, what, [organization(); (13, kind, common_name)], sans)

  fun organization(): (I32, I32, Array[U8] val) =>
    // NID_organizationName, V_ASN1_UTF8STRING
    (17, 12, "Org".array())

  fun with_subject(
    h: TestHelper,
    what: String,
    subject: Array[(I32, I32, Array[U8] val)] val,
    sans: Array[Array[U8] val] val = [])
    : Pointer[X509]
  =>
    """
    Returns a certificate with a subject entry for each element of `subject`: a
    NID, an ASN.1 string type and the bytes of the string. The certificate has
    one `subjectAltName` extension for each element of `sans`. The caller frees
    it.
    """
    let cert = @X509_new()
    let name = @X509_NAME_new()
    h.assert_false(cert.is_null() or name.is_null(), what)
    for (nid, kind, bytes) in subject.values() do
      h.assert_eq[I32](
        1,
        @X509_NAME_add_entry_by_NID(
          name,
          nid,
          kind,
          bytes.cpointer(),
          bytes.size().i32(),
          -1,
          0),
        what)
    end
    h.assert_eq[I32](1, @X509_set_subject_name(cert, name), what)
    @X509_NAME_free(name)

    for san in sans.values() do
      let value = @ASN1_OCTET_STRING_new()
      h.assert_false(value.is_null(), what)
      h.assert_eq[I32](
        1,
        @ASN1_OCTET_STRING_set(value, san.cpointer(), san.size().i32()),
        what)
      let ex =
        @X509_EXTENSION_create_by_NID(
          Pointer[Pointer[_X509Extension]],
          85, // NID_subject_alt_name
          0,
          value)
      h.assert_eq[I32](1, @X509_add_ext(cert, ex, -1), what)
      @X509_EXTENSION_free(ex)
      @ASN1_OCTET_STRING_free(value)
    end
    cert

class \nodoc\ iso _TestValidForHostUsesCommonName is UnitTest
  """
  The common name is used if the certificate has no DNS name, even if it has
  names of other types.
  """
  fun name(): String => "net/ssl/X509.valid_for_host/common_name"

  fun apply(h: TestHelper) =>
    let cases: Array[(String, Array[Array[U8] val] val)] val =
      [ ("no extension", [])
        ("no names", [_TestSan([])])
        ("email", [_TestSan([_TestSan.email("a@other.example")])])
        ("email with NUL", [_TestSan([_TestSan.email("a\0@other.example")])])
        ("IP", [_TestSan([_TestSan.ip([10; 0; 0; 1])])]) ]

    for (what, sans) in cases.values() do
      let check =
        {(cert: Pointer[X509]) =>
          h.assert_true(X509.valid_for_host(cert, "cn.example"), what)
          h.assert_false(X509.valid_for_host(cert, "other.example"), what)
        } val
      _TestCertificate(h, what, "cn.example", sans, check)
    end

class \nodoc\ iso _TestValidForHostIgnoresCommonName is UnitTest
  """
  The common name isn't used if the certificate has a DNS name, even one that
  can't match a host.
  """
  fun name(): String => "net/ssl/X509.valid_for_host/common_name_ignored"

  fun apply(h: TestHelper) =>
    let good = _TestSan.dns("other.example")
    let nul = _TestSan.dns("other\0.example")
    let email = _TestSan.email("a@other.example")
    let cases: Array[(String, Array[Array[U8] val] val)] val =
      [ ("DNS", [_TestSan([good])])
        ("NUL", [_TestSan([nul])])
        ("NUL at the start", [_TestSan([_TestSan.dns("\0")])])
        ("NUL at the end", [_TestSan([_TestSan.dns("cn.example\0")])])
        ("empty DNS", [_TestSan([_TestSan.dns("")])])
        ("NUL, then email", [_TestSan([nul; email])])
        ("email, then NUL", [_TestSan([email; nul])]) ]

    for (what, sans) in cases.values() do
      let check =
        {(cert: Pointer[X509]) =>
          h.assert_false(X509.valid_for_host(cert, "cn.example"), what)
        } val
      _TestCertificate(h, what, "cn.example", sans, check)
    end

class \nodoc\ iso _TestX509UnreadableSans is UnitTest
  """
  A certificate is valid for no host, and `all_names` returns only its common
  name, if its `subjectAltName` extension can't be decoded or if it has two.
  """
  fun name(): String => "net/ssl/X509/unreadable_sans"

  fun apply(h: TestHelper) =>
    let ip = _TestSan.ip([10; 0; 0; 1])
    let first = _TestSan([_TestSan.dns("a.example"); ip])
    let second = _TestSan([_TestSan.dns("b.example")])
    let cases: Array[(String, Array[Array[U8] val] val)] val =
      [ ("malformed", [_TestSan.malformed()])
        ("empty value", [[]])
        ("two extensions", [first; second])
        ("malformed, then good", [_TestSan.malformed(); second])
        ("good, then malformed", [first; _TestSan.malformed()]) ]

    for (what, sans) in cases.values() do
      let check =
        {(cert: Pointer[X509]) =>
          let hosts = ["cn.example"; "a.example"; "b.example"; "10.0.0.1"]
          for host in hosts.values() do
            h.assert_false(X509.valid_for_host(cert, host), what + ": " + host)
          end
          let expected: Array[String] val = ["cn.example"]
          h.assert_array_eq[String](expected, X509.all_names(cert), what)
        } val
      _TestCertificate(h, what, "cn.example", sans, check)
    end

class \nodoc\ iso _TestValidForHostIPHost is UnitTest
  """
  An IP host doesn't match a common name or a DNS name with the same text.
  """
  fun name(): String => "net/ssl/X509.valid_for_host/ip_host"

  fun apply(h: TestHelper) =>
    let san = _TestSan([_TestSan.dns("10.0.0.1")])
    let check =
      {(cert: Pointer[X509]) =>
        h.assert_false(X509.valid_for_host(cert, "10.0.0.1"))
      } val
    _TestCertificate(h, "common name", "10.0.0.1", [], check)
    _TestCertificate(h, "DNS name", "cn.example", [san], check)

class \nodoc\ iso _TestValidForHostNulName is UnitTest
  """
  A DNS name with a NUL byte matches no host, and the other names in the
  extension still match.
  """
  fun name(): String => "net/ssl/X509.valid_for_host/nul_name"

  fun apply(h: TestHelper) =>
    let nul = _TestSan.dns("bad.example\0.other.example")
    let good = _TestSan.dns("good.example")
    let ip = _TestSan.ip([10; 0; 0; 1])

    let whole_name = "bad.example\0.other.example"
    let cases: Array[(String, Array[U8] val)] val =
      [ ("NUL first", _TestSan([nul; good; ip]))
        ("NUL last", _TestSan([ip; good; nul])) ]

    for (what, san) in cases.values() do
      let check =
        {(cert: Pointer[X509]) =>
          h.assert_true(X509.valid_for_host(cert, "good.example"), what)
          h.assert_true(X509.valid_for_host(cert, "10.0.0.1"), what)
          h.assert_false(X509.valid_for_host(cert, "bad.example"), what)
          h.assert_false(X509.valid_for_host(cert, whole_name), what)
          h.assert_false(X509.valid_for_host(cert, "cn.example"), what)
        } val
      _TestCertificate(h, what, "cn.example", [san], check)
    end

class \nodoc\ iso _TestAllNamesNulName is UnitTest
  """
  `all_names` returns the common name and leaves out a DNS name with a NUL byte.
  """
  fun name(): String => "net/ssl/X509.all_names/nul_name"

  fun apply(h: TestHelper) =>
    let san =
      _TestSan([_TestSan.dns("a\0.example"); _TestSan.dns("good.example")])
    let check =
      {(cert: Pointer[X509]) =>
        let expected: Array[String] val = ["cn.example"; "good.example"]
        h.assert_array_eq_unordered[String](expected, X509.all_names(cert))
      } val
    _TestCertificate(h, "NUL name", "cn.example", [san], check)

class \nodoc\ iso _TestCommonNameEncoding is UnitTest
  """
  `common_name` returns the text of the name for each encoding, and raises an
  error if the name isn't a character string or has a NUL character.
  """
  fun name(): String => "net/ssl/X509.common_name/encoding"

  fun apply(h: TestHelper) =>
    let latin1: Array[U8] val = [as U8: 'J'; 'o'; 's'; 0xE9]
    let ascii = "cn.example".array()
    let cases: Array[(String, I32, Array[U8] val, (String | None))] val =
      [ ("UTF8String", 12, "José".array(), "José")
        ("PrintableString", 19, ascii, "cn.example")
        ("IA5String", 22, ascii, "cn.example")
        ("TeletexString", 20, latin1, "José")
        ("BMPString", 30, _TestWide("cn.example", 2), "cn.example")
        ("BMPString, ASCII bytes", 30, "cn".array(), "据")
        ("UniversalString", 28, _TestWide("cn.example", 4), "cn.example")
        ("empty", 12, "".array(), "")
        ("UTF8String with NUL", 12, "a\0b".array(), None)
        ("UTF8String, NUL at the end", 12, "ab\0".array(), None)
        ("BMPString with NUL", 30, _TestWide("a\0b", 2), None)
        ("BIT STRING", 3, ascii, None) ]

    for (what, kind, bytes, expected) in cases.values() do
      let cert = _TestCertificate.with_name(h, what, kind, bytes)
      let actual = try X509.common_name(cert)? end
      let all: Array[String] val =
        match \exhaustive\ expected
        | let e: String => [e]
        | None => []
        end
      h.assert_array_eq[String](all, X509.all_names(cert), what)
      match \exhaustive\ (expected, actual)
      | (let e: String, let a: String) => h.assert_eq[String](e, a, what)
      | (None, None) => None
      | (None, let a: String) => h.fail(what + ": no error, but " + a)
      | (let e: String, None) => h.fail(what + ": error instead of " + e)
      end
      @X509_free(cert)
    end

    let no_name =
      _TestCertificate.with_subject(
        h,
        "no common name",
        [_TestCertificate.organization()])
    try
      h.fail("no common name: no error, but " + X509.common_name(no_name)?)
    end
    @X509_free(no_name)

class \nodoc\ iso _TestValidForHostEncodedCommonName is UnitTest
  """
  A common name matches a host only if its bytes in the certificate are its
  UTF-8 text. Otherwise it matches neither the text nor the bytes.
  """
  fun name(): String => "net/ssl/X509.valid_for_host/encoded_common_name"

  fun apply(h: TestHelper) =>
    let host = "cn.example"
    let ascii = host.array()
    let latin1: Array[U8] val = [as U8: 'J'; 'o'; 's'; 0xE9]
    let cases: Array[(String, I32, Array[U8] val, String, Bool)] val =
      [ ("UTF8String", 12, ascii, host, true)
        ("PrintableString", 19, ascii, host, true)
        ("TeletexString", 20, ascii, host, true)
        ("IA5String", 22, ascii, host, true)
        ("TeletexString, same bytes", 20, latin1, "Jos\xE9", false)
        ("TeletexString, same text", 20, latin1, "José", false)
        ("BIT STRING", 3, ascii, host, false)
        ("BMPString, same bytes", 30, ascii, host, false)
        ("BMPString, same text", 30, _TestWide(host, 2), host, false)
        ("BMPString, same size", 30, [as U8: 0; 0xE9], "é", false)
        ("UniversalString", 28, _TestWide(host, 4), host, false) ]
    let ip = _TestSan([_TestSan.ip([10; 0; 0; 1])])
    let extensions: Array[(String, Array[Array[U8] val] val)] val =
      [ (" without a SAN extension", [])
        (" with an IP SAN", [ip]) ]

    for (kind_name, kind, bytes, host', expected) in cases.values() do
      for (extension, sans) in extensions.values() do
        let what: String = kind_name + extension
        let cert = _TestCertificate.with_name(h, what, kind, bytes, sans)
        h.assert_eq[Bool](expected, X509.valid_for_host(cert, host'), what)
        @X509_free(cert)
      end
    end

primitive \nodoc\ _TestWide
  fun apply(ascii: String, width: USize): Array[U8] val =>
    """
    Each byte of `ascii` as a big-endian character of `width` bytes.
    """
    recover val
      let out = Array[U8](ascii.size() * width)
      for c in ascii.values() do
        var zeros = width - 1
        while zeros > 0 do
          out.push(0)
          zeros = zeros - 1
        end
        out.push(c)
      end
      out
    end
