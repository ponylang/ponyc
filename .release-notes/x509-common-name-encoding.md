## Fix certificates being accepted for the wrong host because of how their common name is stored

A certificate can store its common name as UTF-8 or ASCII, but also with two or four bytes for each character. With OpenSSL, `X509.valid_for_host` in `net` compared the host with the stored bytes instead of with the name. A certificate with a common name of seven characters, stored with two bytes each, could be valid for `victim.example`, because those 14 bytes are also the text `victim.example`.

TLS and DTLS clients that verify the server's host name use the same check. Because of this, an authority that is only allowed to sign certificates for some domains could sign one that they accepted for other domains. With LibreSSL, there was a similar problem: a name stored with two or four bytes for each character was accepted even if the authority wasn't allowed to sign for it.

Now a common name only matches a host if it's stored as UTF-8 or ASCII. If you use LibreSSL and have a certificate with no DNS name in its `subjectAltName` extension, and with a common name that is stored in any other way, it isn't valid for its host any more. Add the host as a DNS name in `subjectAltName` instead.

`X509.common_name` and `X509.all_names` now return the common name as UTF-8. If it can't be converted to UTF-8, or if the converted name contains a NUL character, `X509.common_name` raises an error and `X509.all_names` leaves it out. With OpenSSL, they used the stored bytes before. If any of those bytes was zero, `X509.common_name` raised an error and `X509.all_names` left the name out.
