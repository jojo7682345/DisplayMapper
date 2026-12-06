
{
    description = "DisplayMapper projection mapping software";

    inputs = {
        nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

        core = {
            url = "path:./core";
            inputs.nixpkgs.follows = "nixpkgs";
        };

        editor = {
            url = "path:./editor";
            inputs.nixpkgs.follows = "nixpkgs";
        };

        hyprland = {
            url = "github:jojo7682345/Hyprland";
            inputs.nixpkgs.follows = "nixpkgs";
        };
    };

    outputs = { self, nixpkgs, core, editor, hyprland, ... }:
        let
            system = "x86_64-linux";
        in {
            packages.${system} = {
                inherit (core.packages.${system})
                    default;

                displayMapper-core =
                    core.packages.${system}.default;

                displayMapper-editor =
                    editor.packages.${system}.default;

                hyprland-displayMapper =
                    hyprland.packages.${system}.default;
            };

            devShells.${system}.default =
                nixpkgs.legacyPackages.${system}.mkShell {
                    inputsFrom = [
                        core.devShells.${system}.default
                        editor.devShells.${system}.default
                    ];
                };
        };
}
