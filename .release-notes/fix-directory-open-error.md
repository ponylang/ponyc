## Fix Directory.open not raising an error when opening fails

On Linux and BSD, `Directory.open` returned an unusable `Directory` instead of raising an error when the target did not exist, was not a directory, or could not be opened.

`Directory.open` now raises an error when opening the target directory fails on Linux and BSD, matching macOS and Windows.
