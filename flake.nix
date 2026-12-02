{
  description = "ESP32-S3-Touch-LCD-1.69 LVGL app";

  inputs = {
    esp-dev.url = "github:mirrexagon/nixpkgs-esp-dev";
    nixpkgs.follows = "esp-dev/nixpkgs";
    flake-utils.url = "github:numtide/flake-utils";
    # Janet tools, pinned like photo-tools: esp-dev's nixpkgs has jpm 1.1.0, too old for janet-lsp's spork
    nixpkgs-janet.url = "github:cachix/devenv-nixpkgs/c2f38fe7f9e04d9aadd354d380f2bd40531d9737";
  };

  outputs = { nixpkgs, nixpkgs-janet, esp-dev, flake-utils, ... }:
    flake-utils.lib.eachDefaultSystem (system:
      let
        pkgs = nixpkgs.legacyPackages.${system};
        janet-pkgs = nixpkgs-janet.legacyPackages.${system};
        janet-lsp = janet-pkgs.callPackage ./janet-lsp.nix { }; # same as photo-tools
      in {
        # ESP-IDF v5.5.2 (same as the factory firmware) with the xtensa (ESP32-S3) toolchain
        devShells.default = pkgs.mkShell {
          packages = [
            esp-dev.packages.${system}.esp-idf-xtensa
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
      });
}
