use "collections"

use @pony_os_ip_string[Pointer[U8]](src: Pointer[U8], len: I32)
use @X509_get_subject_name[Pointer[_X509Name]](cert: Pointer[X509])
use @X509_NAME_get_index_by_NID[I32](name: Pointer[_X509Name], nid: I32,
  lastpos: I32)
use @X509_NAME_get_entry[Pointer[_X509NameEntry]](name: Pointer[_X509Name],
  loc: I32)
use @X509_NAME_ENTRY_get_data[Pointer[_Asn1String] tag](
  entry: Pointer[_X509NameEntry])
use @ASN1_STRING_to_UTF8[I32](out: Pointer[Pointer[U8]],
  value: Pointer[_Asn1String] tag)
use @memcmp[I32](dst: Pointer[None] tag, src: Pointer[None] tag, len: USize)
use @CRYPTO_free[None](ptr: Pointer[U8], file: Pointer[U8] tag, line: I32)
use @X509_get_ext_d2i[Pointer[_GeneralNameStack]](cert: Pointer[X509],
  nid: I32, crit: Pointer[I32], idx: Pointer[I32])
use @OPENSSL_sk_pop[Pointer[_GeneralName]](stack: Pointer[_GeneralNameStack])
  if "openssl_1.1.x" or "openssl_3.0.x" or "openssl_4.0.x"
use @sk_pop[Pointer[_GeneralName]](stack: Pointer[_GeneralNameStack])
  if "libressl"
use @GENERAL_NAME_get0_value[Pointer[_Asn1String] tag](
  name: Pointer[_GeneralName], ptype: Pointer[I32])
use @ASN1_STRING_type[I32](value: Pointer[_Asn1String] tag)
use @ASN1_STRING_get0_data[Pointer[U8]](value: Pointer[_Asn1String] tag)
use @ASN1_STRING_length[I32](value: Pointer[_Asn1String] tag)
use @GENERAL_NAME_free[None](name: Pointer[_GeneralName])
use @OPENSSL_sk_free[None](stack: Pointer[_GeneralNameStack])
  if "openssl_1.1.x" or "openssl_3.0.x" or "openssl_4.0.x"
use @sk_free[None](stack: Pointer[_GeneralNameStack])
  if "libressl"

primitive _X509Name
primitive _X509NameEntry
primitive _GeneralName
primitive _GeneralNameStack
primitive _Asn1String

primitive _DNSSanTag
primitive _IpSanTag
primitive _CommonNameTag

type _CertName is
  ((_DNSSanTag, String) | (_IpSanTag, String) | (_CommonNameTag, String))

primitive X509
  """
  Reads the names an OpenSSL X509 certificate is valid for, and matches a host
  against them. `Pointer[X509]` stands in for the C `X509 *`; the primitive
  itself holds nothing.
  """
  fun valid_for_host(cert: Pointer[X509], host: String): Bool =>
    """
    Checks whether an OpenSSL X509 certificate is valid for a given host,
    following RFC 6125. When the certificate has DNS SANs, the common name
    is not checked. IP hosts are matched only against iPAddress SANs; DNS
    hosts are matched against DNS SANs (and the CN when no DNS SAN exists).

    The common name is only matched if it is stored in the certificate as the
    same bytes as its UTF-8 text. A name stored with two or four bytes for each
    character matches no host.

    A DNS SAN containing a NUL byte matches no host, but the certificate still
    has a DNS SAN, so the common name is not checked. A certificate with a SAN
    extension that can't be decoded, or with more than one SAN extension, is
    not valid for any host.

    IPv6 addresses are compared as strings, so a non-canonical form like
    `0:0:0:0:0:0:0:1` does not match a canonical `::1` in the certificate.
    """
    (let names, let use_common_name) = _all_typed_names(cert)
    let is_ip = DNS.is_ip4(host) or DNS.is_ip6(host)

    for n in names.values() do
      match \exhaustive\ n
      | (_IpSanTag, let s: String) =>
        if is_ip and (host == s) then return true end
      | (_DNSSanTag, let s: String) =>
        if (not is_ip) and _match_name(host, s) then return true end
      | (_CommonNameTag, let s: String) =>
        if (not is_ip) and use_common_name and _match_name(host, s) then
          return true
        end
      end
    end
    false

  fun common_name(cert: Pointer[X509]): String ? =>
    """
    Get the common name for the certificate, as UTF-8. Raises an error if the
    certificate has no common name, if the common name can't be converted to
    UTF-8, or if the converted name contains any NUL bytes.

    The certificate isn't necessarily valid for a host with this name. Use
    `valid_for_host` to check a host.
    """
    _common_name(cert)?._1

  fun _common_name(cert: Pointer[X509]): (String, Bool) ? =>
    """
    Returns the common name as UTF-8, and whether that is the same as its bytes
    in the certificate. Raises an error in the same cases as `common_name`.
    """
    if cert.is_null() then error end

    let subject = @X509_get_subject_name(cert)
    let index = @X509_NAME_get_index_by_NID(subject, I32(13), I32(-1))
    if index < 0 then error end

    let value = @X509_NAME_ENTRY_get_data(@X509_NAME_get_entry(subject, index))

    recover val
      var utf8 = Pointer[U8]
      let len = @ASN1_STRING_to_UTF8(addressof utf8, value)
      if len < 0 then error end

      let common = String.copy_cpointer(utf8, len.usize())
      @CRYPTO_free(utf8, Pointer[U8], I32(0))

      if common.contains("\0") then error end

      let data = @ASN1_STRING_get0_data(value)
      let same_bytes =
        (@ASN1_STRING_length(value) == len) and
          (@memcmp(data, common.cpointer(), common.size()) == 0)

      (common, same_bytes)
    end

  fun all_names(cert: Pointer[X509]): Array[String] val =>
    """
    Returns the certificate's common name, DNS SANs and iPAddress SANs. A DNS
    SAN containing NUL bytes is not included. The common name is not included if
    `common_name` raises an error for it. If the certificate has a SAN extension
    that can't be decoded, or more than one SAN extension, no SANs are included.

    The certificate isn't necessarily valid for each of these names. Use
    `valid_for_host` to check a host.
    """
    (let typed, _) = _all_typed_names(cert)
    let array = recover Array[String](typed.size()) end
    for entry in typed.values() do
      match \exhaustive\ entry
      | (_DNSSanTag, let s: String) => array.push(s)
      | (_IpSanTag, let s: String) => array.push(s)
      | (_CommonNameTag, let s: String) => array.push(s)
      end
    end
    array

  fun _all_typed_names(cert: Pointer[X509]): (Array[_CertName] val, Bool) =>
    """
    Returns the common name, the DNS SANs and the iPAddress SANs, without a DNS
    SAN that has a NUL byte and without a common name for which `common_name`
    raises an error.

    The Bool is whether a host can be matched against the common name. It is
    false if the certificate has a DNS SAN, even one that isn't in the array. It
    is also false if the certificate has a SAN extension that can't be decoded,
    or more than one SAN extension, or if the bytes of the common name in the
    certificate aren't its UTF-8 text.
    """
    let array = recover Array[_CertName] end

    if cert.is_null() then
      return (consume array, false)
    end

    // Depending on the library, libcrypto checks an authority's name
    // constraints against the bytes of the common name or against its text. If
    // the two differ, a name could pass that check as one name and match a host
    // as another.
    var use_common_name = false
    try
      (let common, use_common_name) = _common_name(cert)?
      array.push((_CommonNameTag, common))
    end

    var crit = I32(0)
    let stack =
      @X509_get_ext_d2i(cert, I32(85), addressof crit, Pointer[I32])

    if stack.is_null() then
      // `crit` is -1 only if there is no SAN extension. Otherwise there is one
      // that can't be decoded, or more than one.
      return (consume array, use_common_name and (crit == -1))
    end

    var name =
      ifdef "openssl_1.1.x" or "openssl_3.0.x" or "openssl_4.0.x" then
        @OPENSSL_sk_pop(stack)
      elseif "libressl" then
        @sk_pop(stack)
      else
        compile_error "You must select an SSL version to use."
      end

    while not name.is_null() do
      var ptype = I32(0)
      let value =
        @GENERAL_NAME_get0_value(name, addressof ptype)

      match ptype
      | 2 => // GEN_DNS
        use_common_name = false
        if @ASN1_STRING_type(value) == 22 then
          try
            let s: String val =
              recover val
                let data = @ASN1_STRING_get0_data(value)
                let len = @ASN1_STRING_length(value)
                let s' = String.copy_cstring(data)
                if s'.size() != len.usize() then error end
                s'
              end
            array.push((_DNSSanTag, s))
          end
        end
      | 7 => // GEN_IPADD
        let s: String val =
          recover val
            let data = @ASN1_STRING_get0_data(value)
            let len = @ASN1_STRING_length(value)
            String.from_cstring(@pony_os_ip_string(data, len))
          end
        array.push((_IpSanTag, s))
      end

      @GENERAL_NAME_free(name)
      ifdef "openssl_1.1.x" or "openssl_3.0.x" or "openssl_4.0.x" then
        name = @OPENSSL_sk_pop(stack)
      elseif "libressl" then
        name = @sk_pop(stack)
      else
        compile_error "You must select an SSL version to use."
      end
    end

    ifdef "openssl_1.1.x" or "openssl_3.0.x" or "openssl_4.0.x" then
      @OPENSSL_sk_free(stack)
    elseif "libressl" then
      @sk_free(stack)
    else
      compile_error "You must select an SSL version to use."
    end
    (consume array, use_common_name)

  fun _match_name(host: String, name: String): Bool =>
    """
    Matches a DNS hostname against a single certificate name,
    case-insensitively. Wildcards of the form `*.domain.tld` match a single
    non-empty label.
    """
    if DNS.is_ip4(host) or DNS.is_ip6(host) then
      return host == name
    end

    if (name.size() > 0) and (host.size() == name.size()) and
      (host.compare_sub(name, name.size(), 0, 0, true) is Equal)
    then
      return true
    end

    try
      if name(0)? == '*' then
        if (name.size() < 3) or (name(1)? != '.') or (name(2)? == '.') then
          return false
        end

        // RFC 6125 §6.4.3: at least two non-empty domain levels after *.
        let offset = name.find(".", 3)?
        if name.at_offset(offset + 1)? == '.' then
          return false
        end

        let domain = host.find(".")?

        if domain == 0 then
          return false
        end

        let host_tail = host.size() - domain.usize()
        let name_tail = name.size() - 1
        if host_tail != name_tail then
          return false
        end

        return
          host.compare_sub(name, name_tail, domain, 1, true) is Equal
      end
    end

    false
