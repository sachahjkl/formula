{
  description = "A compiler that turns low-level, data-oriented source into fast machine code, with compile-time code that drives its own build";

  inputs = {
    nixpkgs.url = "https://flakehub.com/f/NixOS/nixpkgs/0.2605";
    git-hooks = {
      url = "https://flakehub.com/f/cachix/git-hooks.nix/0.1";
      inputs.nixpkgs.follows = "nixpkgs";
    };
  };

  outputs = inputs: let
    # The compiler targets x86-64 only, and the build host is the same.
    system = "x86_64-linux";
    pkgs = inputs.nixpkgs.legacyPackages.${system};

    # The Odin fork of modus at the commit that modus pins: the translator
    # parses modus with its core:odin/parser, which knows the syntax of the
    # fork (asm(), the target of modus). LLVM 18 of Nixpkgs is enough here:
    # the patch of modus fixes an order of LLVM that only the optimiser of a
    # modus build reaches.
    odinRelease = "dev-2026-11a";
    odin = pkgs.odin.overrideAttrs (_: {
      version = odinRelease;
      src = pkgs.fetchFromGitHub {
        owner = "sachahjkl";
        repo = "Odin";
        rev = "746fb85303f7740eb4116af35a994712043fc0e1";
        hash = "sha256-3a7GUKh1796AXH+Aw/VZg+CCZ1IflJW75VFe/LnyqS8=";
      };
      patches = [];
      postPatch = "patchShebangs --build build_odin.sh";
      # The compiler and its base and core libraries only: no vendor library.
      installPhase = ''
        runHook preInstall
        mkdir -p $out/bin $out/share
        cp odin $out/bin/odin
        cp -r base core $out/share
        wrapProgram $out/bin/odin \
          --prefix PATH : ${pkgs.lib.makeBinPath (with pkgs.llvmPackages_18; [llvm bintools clang lld])} \
          --set-default ODIN_ROOT $out/share
        runHook postInstall
      '';
    });

    # The C hooks and the build of the compiler come with the first source of
    # the compiler (ROADMAP.md).
    preCommitCheck = inputs.git-hooks.lib.${system}.run {
      package = pkgs.prek;
      src = ./.;
      hooks = {
        alejandra.enable = true;
        deadnix.enable = true;
        statix.enable = true;
        end-of-file-fixer.enable = true;
        trim-trailing-whitespace.enable = true;
      };
    };
  in {
    checks.${system} = {
      pre-commit = preCommitCheck;
      # The translator builds with the Odin of modus.
      translate = pkgs.runCommand "formula-translate" {nativeBuildInputs = [odin];} ''
        export HOME=$TMPDIR
        odin build ${./tools/translate} -out:$out -vet -strict-style
      '';
    };

    formatter.${system} = pkgs.alejandra;

    devShells.${system}.default = pkgs.mkShell {
      packages = preCommitCheck.enabledPackages ++ [odin];
      inherit (preCommitCheck) shellHook;
    };
  };
}
