# janet-lsp.nix
# Language server for Janet (https://github.com/CFiggers/janet-lsp).
# Built in its own jpm tree: it needs CFiggers' forks of `cmd` and `judge`.
{ pkgs, lib ? pkgs.lib, janet ? pkgs.janet, jpm ? pkgs.jpm }:

let
  # Revisions follow janet-lsp's lockfile.jdn.
  src = {
    janet-lsp = pkgs.fetchFromGitHub { owner = "CFiggers";   repo = "janet-lsp"; rev = "f38b4c8a17ac01ff29536b93d66198a0fec8a680"; hash = "sha256-VkEhGifL49UsBsDfXUOMv0N2VgFPWC6HwbC5yEEHqKA="; };
    spork     = pkgs.fetchFromGitHub { owner = "janet-lang"; repo = "spork";     rev = "dbfc90d4c86fa54a74c56d406517605e49569a8b"; hash = "sha256-NbQ7Ghu1VINlkMAzQfVUQRtLQ3sUOYjMnrfFV2H1ZNo="; };
    jayson    = pkgs.fetchFromGitHub { owner = "CFiggers";   repo = "jayson";    rev = "4f54041617340c8ff99bc1e6b285b720184965e2"; hash = "sha256-961JRjy/JB0mDGTVbMofBf6vwu95TcUnnb7GxYkQ9EI="; };
    cmd       = pkgs.fetchFromGitHub { owner = "CFiggers";   repo = "cmd";       rev = "b0a34d6e854578bd672d43303e80b9777af08b42"; hash = "sha256-Kkwde3hHgbi8aj9ud6rOh13KWVxdNCNY4zXnDVj7uzA="; };
    judge     = pkgs.fetchFromGitHub { owner = "CFiggers";   repo = "judge";     rev = "1d329cb3a7384c3ff0f6232e60d81aa9db3a5440"; hash = "sha256-iR7bCEVvJK3lF9m4hXJhQ4JRnhvcGjgBrWuWIiYT7dg="; };
  };

  installPkg = pkg: installPkgWith pkg "";

  installPkgWith = pkg: patch: ''
    cp -r --no-preserve=mode ${pkg} "$TMPDIR/pkg"
    chmod -R u+w "$TMPDIR/pkg"
    ( cd "$TMPDIR/pkg" && ${patch} jpm install --tree=$JANET_TREE )
    rm -rf "$TMPDIR/pkg"
  '';
in
pkgs.stdenv.mkDerivation {
  pname = "janet-lsp";
  version = "0.0.13";

  nativeBuildInputs = [ janet jpm pkgs.makeWrapper ];

  buildCommand = ''
    export JANET_TREE=$out/tree
    mkdir -p $JANET_TREE $out/bin

    ${installPkg src.spork}
    ${installPkg src.jayson}
    ${installPkg src.cmd}
    ${installPkg src.judge}
    # main.janet shells out to `git rev-parse` at build time; no git in the sandbox.
    # At startup it also walks the whole project with `os/stat`, which follows
    # symlinks: `.direnv/` links lead into the Nix store and the walk never
    # ends, so `initialize` times out. Use `os/lstat` and skip dot-directories.
    # It reads stubs only from ./.janet-lsp/startup.janet: also load $JANET_LSP_STARTUP,
    # so projects that import devenv.nix get the board's stubs.
    ${installPkgWith src.janet-lsp ''
      substituteInPlace src/main.janet \
        --replace-fail '(when (os/stat "./.janet-lsp/startup.janet")' '(when-let [f (os/getenv "JANET_LSP_STARTUP")] (merge-into root-env (dofile f :env (curenv)))) (when (os/stat "./.janet-lsp/startup.janet")' \
        --replace-fail '"git" "rev-parse" "--short" "HEAD"' '"echo" "${builtins.substring 0 7 src.janet-lsp.rev}"' \
        --replace-fail '(case (os/stat path :mode)' '(case (os/lstat path :mode)' \
        --replace-fail '(not= (path/basename path) "jpm_tree")' '(not (or (= (path/basename path) "jpm_tree") (string/has-prefix? "." (path/basename path))))' &&
    ''}

    # The binscript has no shebang, and the tree's other binaries (judge,
    # janet-format...) are not needed: expose janet-lsp only.
    makeWrapper ${janet}/bin/janet $out/bin/janet-lsp \
      --set JANET_PATH $JANET_TREE/lib \
      --add-flags $JANET_TREE/bin/janet-lsp
  '';
}
