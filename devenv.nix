# devenv module for other projects: Janet, janet-lsp with the board's API stubs, and the
# board REPL (tools/repl.py) as `janet-board-repl`. See "Use from another devenv project" in README.md.
# It builds with the importing project's nixpkgs; the ESP-IDF toolchain stays in flake.nix.
{ pkgs, ... }:

let
  janet-lsp = pkgs.callPackage ./janet-lsp.nix { };
  python = pkgs.python3.withPackages (p: [ p.pyserial ]);
  janet-board-repl = pkgs.writeShellScriptBin "janet-board-repl" ''
    exec ${python}/bin/python ${./tools/repl.py} "$@"
  '';
in
{
  packages = [ pkgs.janet janet-lsp janet-board-repl ];
  env.JANET_LSP_STARTUP = "${./.janet-lsp/startup.janet}";
}
