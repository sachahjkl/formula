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

    # The repository holds Nix and Markdown only until the compiler exists.
    # The C hooks and the build of the compiler come with the first source
    # (ROADMAP.md, "Now").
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
    checks.${system}.pre-commit = preCommitCheck;

    formatter.${system} = pkgs.alejandra;

    devShells.${system}.default = pkgs.mkShell {
      packages = preCommitCheck.enabledPackages;
      inherit (preCommitCheck) shellHook;
    };
  };
}
