## Fix `pony-lsp` using more and more memory as you work

`pony-lsp` compiles your program again and again while you work, and its memory use went up with almost every compile. Programs with many lambdas or object literals that use variables from outside them were the worst.

Now memory use levels off after the first compiles. Any other program that compiles Pony code repeatedly with the `pony_compiler` library gets the same fix.
