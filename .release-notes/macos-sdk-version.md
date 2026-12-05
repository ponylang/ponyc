## Record the SDK version in macOS programs

ponyc linked macOS programs without an SDK version, so `otool -l` showed `sdk n/a` in the program's `LC_BUILD_VERSION`. At run time, macOS system libraries compare that version against fixed SDK versions to select a behavior, and a program with no SDK version got the oldest behavior. ponyc now records the version of the SDK it links against. If the SDK has no valid `SDKSettings.json`, ponyc records the macOS version the program targets instead, and it prints a warning when the file exists but is not valid.
