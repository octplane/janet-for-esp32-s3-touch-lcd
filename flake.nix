{
  description = "Janet with LVGL bindings on the Waveshare ESP32-S3-Touch-LCD-1.69";

  inputs = {
    esp-dev.url = "github:mirrexagon/nixpkgs-esp-dev";
    nixpkgs.follows = "esp-dev/nixpkgs";
    # Janet tools: esp-dev's nixpkgs has jpm 1.1.0, too old for janet-lsp's spork
    nixpkgs-janet.url = "github:cachix/devenv-nixpkgs/c2f38fe7f9e04d9aadd354d380f2bd40531d9737";
    flake-parts.url = "github:hercules-ci/flake-parts";
  };

  outputs = inputs@{ flake-parts, ... }:
    flake-parts.lib.mkFlake { inherit inputs; } {
      systems = [ "x86_64-linux" "aarch64-linux" "x86_64-darwin" "aarch64-darwin" ];

      # pkgs defaults to inputs.nixpkgs (esp-dev's nixpkgs) for the current system
      perSystem = { pkgs, inputs', ... }:
        let
          janet-pkgs = inputs'.nixpkgs-janet.legacyPackages;
          janet-lsp = janet-pkgs.callPackage ./janet-lsp.nix { };
        in {
          # ESP-IDF v5.5.2 (same as the factory firmware) with the xtensa (ESP32-S3) toolchain
          devShells.default = pkgs.mkShell {
            packages = [
              inputs'.esp-dev.packages.esp-idf-xtensa
              pkgs.uv
              janet-pkgs.janet # host REPL to try code; the board runs the vendored 1.43.1
              janet-lsp # editor support; .janet-lsp/startup.janet declares the board's bindings
            ];
            # shortcut: nixpkgs-esp-dev ships idf-component-manager 2.2.2, which fails on newer lvgl
            # manifests (MissingKconfigError LV_USE_FREETYPE). IDF 5.5 allows ~=2.2, so overlay 2.5.2.
            # Remove when nixpkgs-esp-dev ships >= 2.5.
            shellHook = ''
              icm="$PWD/.direnv/idf-component-manager-2.5.2"
              [ -d "$icm" ] || uv pip install -q --python "$(command -v python)" --target "$icm" idf-component-manager==2.5.2
              export PYTHONPATH="$icm''${PYTHONPATH:+:$PYTHONPATH}"
            '';
          };
        };
    };
}
