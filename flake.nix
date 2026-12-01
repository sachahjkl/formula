{
  description = "A low-level, data-oriented programming language";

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

    # modus at the commit of pins.lex, read by the copy of the reader of
    # modus (src/md/infrastructure/bootstrap.md, "The pin of modus").
    inherit (import ./nix/pins_reader.nix {} ./pins.lex) modus;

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

    # The chibicc of modus, the C compiler that the bootstrap chain of modus
    # uses before formula (src/md/infrastructure/bootstrap.md): its source at
    # the commit that modus pins, and the patches of modus that keep the
    # output of upstream, GNU assembly for a program of Linux. The others
    # (0001, 0003, 0005) make the assembly and the units of the module of
    # modus, which the build of the host does not read, and 0004 records the
    # place of an error for the system files of that module. It finds its headers
    # in <folder of argv[0]>/include and runs itself again by argv[0] for each
    # input, so the wrapper calls it by its full path.
    chibiccOfModus = "${modus}/src/outside/chibicc";
    chibicc = pkgs.stdenv.mkDerivation {
      pname = "chibicc";
      version = "0-unstable-modus";
      inherit ((pkgs.callPackage "${chibiccOfModus}/chibicc.nix" {})) src;
      patches = map (name: "${chibiccOfModus}/patches/${name}") [
        "0002-reproducible-dates.patch"
        "0006-a-long-double-is-a-double.patch"
        "0007-static-assert.patch"
        "0008-include-guard-nesting.patch"
        "0009-class-of-an-argument.patch"
      ];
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
      # The copy of the reader of the pins is the reader of the pinned modus,
      # byte for byte.
      pins-reader = pkgs.runCommand "formula-pins-reader" {} ''
        if ! cmp -s ${./nix/pins_reader.nix} ${modus}/tools/modustool/pins/pins_reader.nix; then
          echo "nix/pins_reader.nix differs from the reader of the pinned modus: copy it again" >&2
          exit 1
        fi
        touch $out
      '';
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
