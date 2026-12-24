"""
A program whose C code calls Pony methods. The C files of a package can call
the exported functions of its own `\c_api\` types, and of the `\c_api\` types in
the packages that it uses. ponyc writes one header for the package's own types,
and one for each package that it uses.
"""
