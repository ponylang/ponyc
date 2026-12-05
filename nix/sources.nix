{ pkgs, libsSource }:
let
  pin = builtins.fromJSON (builtins.readFile (libsSource + "/lib/llvm/source.json"));
in {
  llvmRevision = pin.revision;
  llvm = pkgs.fetchurl {
    inherit (pin) url sha256;
  };
  benchmark = pkgs.fetchurl {
    url = "https://github.com/google/benchmark/archive/v1.9.5.tar.gz";
    hash = "sha256-ljE0HIK6xKKIvvlR+LJrQfaQIXlBhOzpafhHOXfqo0A=";
  };
  googletest = pkgs.fetchurl {
    url = "https://github.com/google/googletest/releases/download/v1.17.0/googletest-1.17.0.tar.gz";
    hash = "sha256-Zfq3AdmCnTjLd8FKzcQx0hCL/b+JeeQOuK5Wft8Qsnw=";
  };
}
