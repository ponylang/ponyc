## Link `pony-dep` on Windows against a supported LibreSSL

`pony-dep` uses LibreSSL for its HTTPS downloads. The Windows builds of `pony-dep` linked LibreSSL 3.9.1, a release that no longer gets security fixes. They now link LibreSSL 4.3.5.
