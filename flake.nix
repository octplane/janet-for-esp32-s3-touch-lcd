{
  description = "ESP32-S3-Touch-LCD-1.69 Brookesia app";

  inputs = {
    esp-dev.url = "github:mirrexagon/nixpkgs-esp-dev";
    nixpkgs.follows = "esp-dev/nixpkgs";
    flake-utils.url = "github:numtide/flake-utils";
  };

  outputs = { nixpkgs, esp-dev, flake-utils, ... }:
    flake-utils.lib.eachDefaultSystem (system:
      let pkgs = nixpkgs.legacyPackages.${system}; in {
        # ESP-IDF v5.5.2 (same as the factory firmware) with the xtensa (ESP32-S3) toolchain
        devShells.default = pkgs.mkShell {
          packages = [ esp-dev.packages.${system}.esp-idf-xtensa pkgs.uv ];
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
