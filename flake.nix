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

    # The chibicc of modus for the host, the C compiler that the bootstrap
    # chain of modus uses before formula (src/md/infrastructure/bootstrap.md):
    # modus builds it, with the patches that it chooses.
    chibicc = pkgs.callPackage "${modus}/src/outside/chibicc/chibicc_host.nix" {};

    # The tools that the command build of tools/formula_fm runs. The wrapped clang
    # adds the include folders of a C library and -nostdlibinc, which -nostdinc
    # with -Werror refuses; the compiler has no C library, so clang is plain.
    compilerBuildTools = [chibicc pkgs.llvmPackages_18.clang-unwrapped pkgs.binutils-unwrapped];

    # The portable pure-Formula self-hosted release compiler binary bundled with
    # the complete standard library (`share/formula/library`) so
    # `nix run github:sachahjkl/formula` discovers `formula:*` automatically with
    # no environment variables. Bootstraps from `bootstrap/formula.c` through
    # `src/build.fm` -> `stage2_release == stage3_release` fixed point.
    formulaPackage = pkgs.stdenvNoCC.mkDerivation {
      pname = "formula";
      version = "0.4.0";
      src = pkgs.lib.cleanSource ./.;
      nativeBuildInputs = [
        pkgs.llvmPackages_18.clang-unwrapped
        pkgs.binutils-unwrapped
      ];
      buildPhase = ''
        runHook preBuild
        mkdir -p build/stage0 build/selfhost
        clang -std=c11 -ffreestanding -fno-builtin -nostdinc -fno-stack-protector \
          -fno-pic -fno-pie -Wall -Wextra -Werror -O2 -Ibootstrap -c -o build/stage0/formula.o bootstrap/formula.c
        as -o build/stage0/system_linux.o bootstrap/system_linux.s
        ld -static -nostdlib -e _start -o build/stage0/formula build/stage0/formula.o build/stage0/system_linux.o
        ./build/stage0/formula --out build/selfhost build src/build.fm
        ./build/selfhost/stage1 --release build src/driver -o build/selfhost/stage2_release
        ./build/selfhost/stage2_release --release build src/driver -o build/selfhost/stage3_release
        cmp -s build/selfhost/stage2_release build/selfhost/stage3_release
        cp build/selfhost/stage3_release formula
        runHook postBuild
      '';
      installPhase = ''
        runHook preInstall
        mkdir -p $out/bin $out/share/formula/library $out/share/formula/examples $out/share/doc/formula
        cp formula $out/bin/formula
        chmod 0755 $out/bin/formula
        cp -r library/. $out/share/formula/library/
        for ex in assert bounds commands efi_hello hello linux_system stdlib_os visualiser windows_system; do
          cp -r "examples/$ex" "$out/share/formula/examples/$ex"
          rm -rf "$out/share/formula/examples/$ex/build"
        done
        cp README.md LICENSE $out/share/doc/formula/
        runHook postInstall
      '';
      doInstallCheck = true;
      installCheckPhase = ''
        runHook preInstallCheck
        unset FORMULA_ROOT
        cd "$TMPDIR"
        test "$($out/bin/formula --version)" = "formula 0.4.0"
        cat > "$TMPDIR/nix_smoke.fm" <<'EOF'
        module nix_smoke

        import "formula:memory"
        import "formula:path"
        import "formula:temporal"

        // run: check_pkg() == 1
        check_pkg :: proc() -> int {
          backing: [512]u8
          arena := memory.arena_make(backing[:])
          joined, ok := path.join(&arena, "a/b", "main.fm")
          if !ok || joined != "a/b/main.fm" do return 0
          if temporal.to_milliseconds(temporal.SECOND) != 1000 do return 0
          return 1
        }
        EOF
        $out/bin/formula test "$TMPDIR/nix_smoke.fm"
        runHook postInstallCheck
      '';
      meta = {
        description = "A low-level, data-oriented programming language";
        homepage = "https://formula.modus.systems/";
        license = pkgs.lib.licenses.mit;
        mainProgram = "formula";
        platforms = ["x86_64-linux"];
      };
    };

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

    shellArguments = {
      # rustc builds the Rust programs of the command bench; it links with
      # the cc of the shell. perf and taskset count the user cycles of
      # bench --cycles on one processor.
      packages = preCommitCheck.enabledPackages ++ [odin pkgs.raylib pkgs.rustc pkgs.perf pkgs.util-linux] ++ compilerBuildTools;
      # The source of modus that the command translate converts.
      MODUS_SOURCE = modus;
      # Library directory of the pinned Raylib 5.5 shared object for examples/raylib.
      RAYLIB_LIB = "${pkgs.raylib}/lib";
      # The C compiler of the command bench: the clang of the shell is plain
      # for the compiler, and the C programs of bench need a C library.
      BENCHMARK_CC = "${pkgs.llvmPackages_18.clang}/bin/clang";
      inherit (preCommitCheck) shellHook;
    };
  in {
    packages.${system} = {
      default = formulaPackage;
      formula = formulaPackage;
    };

    apps.${system}.default = {
      type = "app";
      program = "${formulaPackage}/bin/formula";
      inherit (formulaPackage) meta;
    };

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
      # The pure-Formula project tool (zero Odin) checks the changelog fragments
      # and the roadmap, builds the compiler with clang and chibicc, and runs
      # the full test, example, self-hosting, Raylib, and docs/site suite. The
      # tool writes build/, so it runs on a writable copy of the source.
      project = pkgs.runCommand "formula-project" {nativeBuildInputs = compilerBuildTools ++ [pkgs.raylib pkgs.stdenv.cc];} ''
        export HOME=$TMPDIR
        cp -r ${./.} $TMPDIR/source
        chmod -R u+w $TMPDIR/source
        cd $TMPDIR/source
        mkdir -p build/clang
        clang -std=c11 -ffreestanding -fno-builtin -nostdinc -fno-stack-protector \
          -fno-pic -fno-pie -Wall -Wextra -Werror -O2 -Ibootstrap -c -o build/clang/formula.o bootstrap/formula.c
        as -o build/clang/system_linux.o bootstrap/system_linux.s
        ld -static -nostdlib -e _start -o build/clang/formula build/clang/formula.o build/clang/system_linux.o
        ./build/clang/formula --out build build tools/formula_fm/build.fm
        export RAYLIB_LIB=${pkgs.raylib}/lib
        ./build/formula_fm check
        ./build/formula_fm test
        touch $out
      '';
    };

    formatter.${system} = pkgs.alejandra;

    devShells.${system} = {
      default = pkgs.mkShell shellArguments;
      # The opt-in command efi-run of the project tool runs the EFI example in
      # QEMU with the OVMF firmware: they stay out of the default shell.
      efi = pkgs.mkShell (shellArguments
        // {
          packages = shellArguments.packages ++ [pkgs.qemu_kvm];
          OVMF_FD = "${pkgs.OVMF.fd}/FV/OVMF.fd";
        });
    };
  };
}
