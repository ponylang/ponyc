## Don't use a certificate's common name if its DNS name can't be used

`X509.valid_for_host` in `net` used a certificate's common name even if the certificate had a DNS name with a NUL byte in its `subjectAltName` extension. A certificate with the common name `victim.example` and the DNS name `other\0.example` was valid for `victim.example`. TLS and DTLS clients that verify the server's host name could accept such a certificate if it was signed by an authority that they trust, even an authority that is only allowed to sign certificates for other domains.

`X509.valid_for_host` also used the common name if the certificate had a `subjectAltName` extension that couldn't be decoded, or more than one of them. That only affected programs that call `X509.valid_for_host` themselves. TLS and DTLS clients that verify the server already rejected such a certificate.

Now the common name isn't used in any of these cases. A certificate with a `subjectAltName` extension that can't be decoded, or with more than one, isn't valid for any host.
