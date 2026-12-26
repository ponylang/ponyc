## Fix `pony-dep` failing for a URL with an IPv6 address

`pony-dep` couldn't download from a URL with an IPv6 address, such as `http://[::1]:8000/foo.par`. It reported "DNS resolution failed". Now it connects to the address.
