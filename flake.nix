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
      # Odin links through ODIN_CLANG_PATH, not through a clang in PATH: a
      # program that odin run starts inherits the PATH of odin, and the project
      # tool must find the plain clang and the GNU as and ld of the dev shell.
      installPhase = ''
        runHook preInstall
        mkdir -p $out/bin $out/share
        cp odin $out/bin/odin
        cp -r base core $out/share
        wrapProgram $out/bin/odin \
          --prefix PATH : ${pkgs.lib.makeBinPath (with pkgs.llvmPackages_18; [llvm lld])} \
          --set-default ODIN_CLANG_PATH ${pkgs.llvmPackages_18.clang}/bin/clang \
          --set-default ODIN_ROOT $out/share
        runHook postInstall
      '';
    });

    # Upstream chibicc, the C compiler that the bootstrap chain of modus uses
    # before formula (src/md/infrastructure/bootstrap.md). It finds its headers
    # in <folder of argv[0]>/include and runs itself again by argv[0] for each
    # input, so the wrapper calls it by its full path.
    chibicc = pkgs.stdenv.mkDerivation {
      pname = "chibicc";
      version = "0-unstable-2020-12-07";
      src = pkgs.fetchFromGitHub {
        owner = "rui314";
        repo = "chibicc";
        rev = "90d1f7f199cc55b13c7fdb5839d1409806633fdb";
        hash = "sha256-sGSPQv9JPXTnyv+7CnmzWq1objCJRctK4wKII8GM26s=";
      };
      nativeBuildInputs = [pkgs.makeWrapper];
      buildFlags = ["chibicc"];
      installPhase = ''
        runHook preInstall
        mkdir -p $out/bin $out/libexec/chibicc
        cp chibicc $out/libexec/chibicc/chibicc
        cp -r include $out/libexec/chibicc/include
        makeWrapper $out/libexec/chibicc/chibicc $out/bin/chibicc
        runHook postInstall
      '';
    };

    # The tools that the command build of tools/formula runs. The wrapped clang
    # adds the include folders of a C library and -nostdlibinc, which -nostdinc
    # with -Werror refuses; the compiler has no C library, so clang is plain.
    compilerBuildTools = [chibicc pkgs.llvmPackages_18.clang-unwrapped pkgs.binutils-unwrapped];

    # The C hooks come with the first source of the compiler (ROADMAP.md).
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
      # The project tool checks the changelog fragments and the roadmap, then
      # builds the compiler with clang and chibicc and runs its tests. The
      # tool writes build/, so it runs on a writable copy of the source.
      project = pkgs.runCommand "formula-project" {nativeBuildInputs = [odin] ++ compilerBuildTools;} ''
        export HOME=$TMPDIR
        odin build ${./tools/formula} -out:$TMPDIR/formula -vet -strict-style
        cp -r ${./.} $TMPDIR/source
        chmod -R u+w $TMPDIR/source
        cd $TMPDIR/source
        $TMPDIR/formula check
        $TMPDIR/formula test
        touch $out
      '';
    };

    formatter.${system} = pkgs.alejandra;

    devShells.${system}.default = pkgs.mkShell {
      packages = preCommitCheck.enabledPackages ++ [odin] ++ compilerBuildTools;
      inherit (preCommitCheck) shellHook;
    };
  };
}
