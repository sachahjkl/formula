{
  description = "A low-level, data-oriented programming language";

  inputs = {
    nixpkgs.url = "https://flakehub.com/f/NixOS/nixpkgs/0.2611";
    git-hooks = {
      url = "https://flakehub.com/f/cachix/git-hooks.nix/0.1";
      inputs.nixpkgs.follows = "nixpkgs";
    };
  };

  outputs = inputs: let
    # The packaged compiler boots on Linux amd64 and can cross-compile for other targets.
    system = "x86_64-linux";
    pkgs = inputs.nixpkgs.legacyPackages.${system};

    # modus at the commit of pins.lex, read by the copy of the reader of
    # modus (src/md/infrastructure/bootstrap.md, "The pin of modus").
    inherit (import ./nix/pins_reader.nix {} ./pins.lex) modus;

    # The portable pure-Formula self-hosted release compiler binary bundled with
    # the complete standard library (`share/formula/library`) and the source of
    # the compiler (`share/formula/src`, the collection `formula:`) so
    # `nix run github:sachahjkl/formula` discovers `std:*` and `formula:*`
    # automatically with no environment variables. Bootstraps with ZERO C compilers from
    # `bootstrap/` (`hex0 -> hex2 -> m0 -> proto -> bridge -> seed -> bootstrap`)
    # through `debug-1 == debug-2` and `release-1 == release-2`.
    # The commit of the sources: `formula --version` shows it after `+`
    # (src/version/version.fm). A tree with changes gives `<hash>-dirty`.
    commit = inputs.self.shortRev or inputs.self.dirtyShortRev or "unknown";
    linuxInterpreter = pkgs.stdenv.cc.bintools.dynamicLinker;
    linuxLibraryPath = pkgs.lib.makeLibraryPath [pkgs.glibc pkgs.vulkan-loader pkgs.libxcb];
    compilerOptions = "--define FORMULA_COMMIT=${commit} --define FORMULA_LINUX_INTERPRETER=${linuxInterpreter} --define FORMULA_LINUX_LIBRARY_PATH=${linuxLibraryPath}";

    formulaPackage = pkgs.stdenvNoCC.mkDerivation (finalAttrs: {
      pname = "formula";
      version = builtins.head (builtins.match ''.*FORMULA_VERSION :: "([^"]+)".*'' (builtins.readFile ./src/version/version.fm));
      src = pkgs.lib.cleanSource ./.;
      nativeBuildInputs = [];
      buildPhase = ''
        runHook preBuild
        sh bootstrap/linux/bootstrap.sh --test --quiet build/bootstrap
        ./build/bootstrap/stages/bootstrap --threads 1 build src/driver -o build/bootstrap/stages/debug-1
        ./build/bootstrap/stages/debug-1 build src/driver -o build/bootstrap/stages/debug-2
        cmp -s build/bootstrap/stages/debug-1 build/bootstrap/stages/debug-2
        ./build/bootstrap/stages/debug-1 build src/driver -o build/bootstrap/stages/release-1 --release ${compilerOptions}
        ./build/bootstrap/stages/release-1 build src/driver -o build/bootstrap/stages/release-2 --release ${compilerOptions}
        cmp -s build/bootstrap/stages/release-1 build/bootstrap/stages/release-2
        cp build/bootstrap/stages/release-1 formula
        runHook postBuild
      '';
      installPhase = ''
        runHook preInstall
        mkdir -p $out/bin $out/share/formula/library $out/share/formula/src $out/share/formula/examples $out/share/doc/formula
        cp formula $out/bin/formula
        mkdir -p $out/share/lpf/providers
        substitute formula.lpf.in $out/share/lpf/providers/formula.lpf --subst-var version
        chmod 0755 $out/bin/formula
        cp -r library/. $out/share/formula/library/
        cp -r src/. $out/share/formula/src/
        install -Dm644 .project/image.png $out/share/formula/.project/image.png
        for ex in assert bounds commands config efi_hello hello linux_system stdlib_os visualiser windows_system; do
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
        test "$($out/bin/formula --version)" = "formula ${finalAttrs.version}+${commit} by Froment Software"
        # The test lives in tests/, so the suite runs it and it keeps the form of the tests.
        cp ${./tests/install_smoke.fm} "$TMPDIR/install_smoke.fm"
        $out/bin/formula test "$TMPDIR/install_smoke.fm"
        example="$out/share/formula/examples/config"
        test "$("$out/bin/formula" run "$example/src" main "$example/services.variables" network.tls.provider)" = openssl
        $out/bin/formula check "$out/share/formula/src/driver/inspect" --target windows --define GUI=true
        cp ${./tests/install/dynamic_linux.fm} "$TMPDIR/dynamic_linux.fm"
        PATH=/no-tools "$out/bin/formula" run ./dynamic_linux.fm
        runHook postInstallCheck
      '';
      meta = {
        description = "A low-level, data-oriented programming language by Froment Software";
        homepage = "https://formula.modus.systems/";
        license = pkgs.lib.licenses.mit;
        mainProgram = "formula";
        platforms = ["x86_64-linux"];
      };
    });

    # Keep the C shader generator separate from the zero-C Formula bootstrap.
    shokado = pkgs.stdenv.mkDerivation {
      pname = "shokado";
      version = "0.1.1-alpha";
      src = pkgs.fetchFromGitHub {
        owner = "shokado";
        repo = "shokado";
        tag = "0.1.1-alpha";
        hash = "sha256-Z3VhJNRnBJWhoJNSCsuA9lV5V/BAaSAjc+MkRMRMrAs=";
      };
      patches = [./nix/shokado-dxil-vertex-uavs.patch];
      # Nix binaries use the Nix glibc and need no portable symbol version pins.
      makeFlags = ["RELEASE=1" "PIN_GLIBC=true"];
      buildFlags = ["bin"];
      enableParallelBuilding = true;
      installPhase = ''
        runHook preInstall
        mkdir -p "$out/bin" "$out/share/shokado"
        for tool in bto-c skd-link skd-llc skd-dis skd-val; do
          install -m755 ".build/release/bin/$tool" "$out/bin/"
        done
        install -m644 .build/release/std.sbc COPYRIGHT VERSION "$out/share/shokado/"
        runHook postInstall
      '';
    };

    shaderCheckSource = pkgs.lib.fileset.toSource {
      root = ./.;
      fileset = pkgs.lib.fileset.unions [./tools/formulatool ./library/render/shaders];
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
      # The tools of the suite only: the toolchains of the opt-in commands
      # have shells of their own (below). util-linux gives taskset and setarch,
      # which the bench of matmul in self_tool runs.
      # wabt validates and runs the modules of the WASM target (tests/wasm_*.fm).
      packages = preCommitCheck.enabledPackages ++ [pkgs.raylib pkgs.util-linux pkgs.wabt pkgs.gitMinimal];
      # The native Formula source of modus for integration tests and examples.
      MODUS_SOURCE = pkgs.applyPatches {
        name = "modus-formula-errors";
        src = modus;
        patches = [
          ./nix/modus-error-enums.patch
          ./nix/modus-explicit-discards.patch
          ./nix/modus-git-imports.patch
          ./nix/modus-iwl-firmware-u64.patch
          ./nix/modus-unnamed-enum-values.patch
        ];
      };
      FORMULA_LINUX_INTERPRETER = linuxInterpreter;
      # Only Formula programs built in the test environment need to find OpenSSL.
      FORMULA_LINUX_LIBRARY_PATH = "${linuxLibraryPath}:${pkgs.lib.makeLibraryPath [pkgs.openssl]}";
      FORMULA_AWS_LC_LIBRARY = "${pkgs.lib.getLib pkgs.aws-lc}/lib/libcrypto-awslc.so";
      FORMULA_REQUIRE_OPENSSL = "1";
      # Library directory of the raylib of nixpkgs for examples/raylib, whose
      # API vendor/raylib/raylib_api.json holds (the check raylib-api).
      RAYLIB_LIB = "${pkgs.raylib}/lib";
      inherit (preCommitCheck) shellHook;
    };
  in {
    packages.${system} = {
      default = formulaPackage;
      formula = formulaPackage;
      inherit shokado;
    };

    apps.${system}.default = {
      type = "app";
      program = "${formulaPackage}/bin/formula";
      inherit (formulaPackage) meta;
    };

    checks.${system} = {
      pre-commit = preCommitCheck;
      shaders =
        pkgs.runCommand "formula-shaders" {
          nativeBuildInputs = [formulaPackage pkgs.directx-shader-compiler pkgs.spirv-tools];
        } ''
          export HOME="$TMPDIR"
          export FORMULA_LINUX_INTERPRETER=${linuxInterpreter}
          export FORMULA_LINUX_LIBRARY_PATH=${linuxLibraryPath}
          cp -r ${shaderCheckSource} source
          chmod -R u+w source
          cd source
          ln -s ${formulaPackage}/share/formula/src src
          mkdir build
          formula --threads "$NIX_BUILD_CORES" build tools/formulatool/build.fm --out build
          ./build/formulatool shaders ${shokado}
          for stage in vert frag; do
            for format in dxil spv metallib; do
              shader="library/render/shaders/quad.$stage.$format"
              cmp "${shaderCheckSource}/$shader" "$shader"
            done
            dxv "library/render/shaders/quad.$stage.dxil"
            spirv-val --target-env vulkan1.3 "library/render/shaders/quad.$stage.spv"
          done
          touch "$out"
        '';
      # The copy of the reader of the pins is the reader of the pinned modus,
      # byte for byte.
      pins-reader = pkgs.runCommand "formula-pins-reader" {} ''
        if ! cmp -s ${./nix/pins_reader.nix} ${modus}/tools/modustool/pins/pins_reader.nix; then
          echo "nix/pins_reader.nix differs from the reader of the pinned modus: copy it again" >&2
          exit 1
        fi
        touch $out
      '';
      # examples/raylib binds the raylib of nixpkgs from the API that its
      # source describes; the copy in vendor/raylib builds the example where
      # Nix does not run (Windows), so it must be that file.
      raylib-api = pkgs.runCommand "formula-raylib-api" {} ''
        if ! cmp -s ${./vendor/raylib/raylib_api.json} ${pkgs.raylib.src}/tools/rlparser/output/raylib_api.json; then
          echo "vendor/raylib/raylib_api.json differs from the API of raylib ${pkgs.raylib.version}: copy ${pkgs.raylib.src}/tools/rlparser/output/raylib_api.json to it" >&2
          exit 1
        fi
        touch $out
      '';
      # The pure-Formula project tool (zero C bootstrap) checks the
      # changelog fragments and the roadmap, bootstraps the compiler from
      # `bootstrap/`, and runs the full test, example, self-hosting,
      # Raylib, and docs/site suite. `pkgs.raylib` and `pkgs.stdenv.cc` are
      # included only for the Raylib and `--emit obj` C-linking integration tests;
      # `pkgs.util-linux` gives setarch to the bench of matmul in self_tool.
      # The init and vendor tests create local Git worktrees.
      project = pkgs.runCommand "formula-project" {nativeBuildInputs = [pkgs.raylib pkgs.stdenv.cc pkgs.util-linux pkgs.wabt pkgs.gitMinimal];} ''
        export HOME=$TMPDIR
        export MODUS_SOURCE=${shellArguments.MODUS_SOURCE}
        export FORMULA_LINUX_INTERPRETER=${linuxInterpreter}
        export FORMULA_LINUX_LIBRARY_PATH=${linuxLibraryPath}
        cp -r ${./.} $TMPDIR/source
        chmod -R u+w $TMPDIR/source
        cd $TMPDIR/source
        sh bootstrap/linux/bootstrap.sh --quiet build/bootstrap
        ./build/bootstrap/stages/bootstrap --threads 1 build src/driver -o build/formula-debug
        ./build/formula-debug build src/driver -o build/formula --release
        ./build/formula build tools/formulatool/build.fm --release --out build
        export RAYLIB_LIB=${pkgs.raylib}/lib
        ./build/formulatool check
        export FORMULA_AWS_LC_LIBRARY=${shellArguments.FORMULA_AWS_LC_LIBRARY}
        export FORMULA_REQUIRE_OPENSSL=${shellArguments.FORMULA_REQUIRE_OPENSSL}
        export FORMULA_LINUX_LIBRARY_PATH=${shellArguments.FORMULA_LINUX_LIBRARY_PATH}
        ./build/formulatool test
        touch $out
      '';
    };

    formatter.${system} = pkgs.alejandra;

    devShells.${system} = {
      default = pkgs.mkShell shellArguments;
      # The opt-in command bench builds each program of benchmarks/ in C,
      # Rust and Odin too: clang, rustc and odin, which pull LLVM, stay out of
      # the default shell. rustc links with the cc of the shell. clang has an
      # explicit major version, so an update of nixpkgs does not move the C
      # reference of the bench. perf counts the user cycles of bench --cycles.
      bench = pkgs.mkShell (shellArguments
        // {
          packages = shellArguments.packages ++ [pkgs.llvmPackages_18.clang pkgs.rustc pkgs.odin pkgs.perf];
        });
      # The opt-in command efi-run of the project tool runs the EFI example in
      # QEMU with the OVMF firmware: they stay out of the default shell.
      efi = pkgs.mkShell (shellArguments
        // {
          packages = shellArguments.packages ++ [pkgs.qemu_kvm];
          OVMF_FD = "${pkgs.OVMF.fd}/FV/OVMF.fd";
        });
      # The fuzzer builds each generated program for Windows too and runs it
      # under Wine when wine is on the path: Wine stays out of the default
      # shell. WINEDEBUG keeps the messages of Wine out of the outputs that
      # the fuzzer compares, and WINEDLLOVERRIDES skips the Mono and Gecko
      # installers when Wine writes a new prefix.
      fuzz = pkgs.mkShell (shellArguments
        // {
          packages = shellArguments.packages ++ [pkgs.wineWow64Packages.stable];
          WINEDEBUG = "-all";
          WINEDLLOVERRIDES = "mscoree,mshtml=";
        });
      # The opt-in command record-demo records the home page with asciinema,
      # tmux and neovim, and compares the player of the site with the
      # emulator of asciinema in a headless Chromium: they stay out of the
      # default shell.
      recording = pkgs.mkShell (shellArguments
        // {
          packages = shellArguments.packages ++ [pkgs.asciinema pkgs.tmux pkgs.neovim pkgs.chromium];
          # The shell of the recorded pane has readline, as the shell of a person does; the bash of the stdenv,
          # first on PATH here, has none.
          RECORD_DEMO_BASH = "${pkgs.bashInteractive}/bin/bash";
        });
    };
  };
}
