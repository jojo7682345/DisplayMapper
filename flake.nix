{
    description = "DisplayMapper projection mapping software";

    inputs = {
        nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

        core = {
            url = "path:./core";
            inputs.nixpkgs.follows = "nixpkgs";
        };

        control = {
            url = "path:./control";
            inputs.nixpkgs.follows = "nixpkgs";
        };
    };

    outputs = { self, nixpkgs, core, control, ... }:
        let
            system = "x86_64-linux";
            pkgs = import nixpkgs { inherit system; };
        in {
            nixosModules.default = { config, lib, pkgs, ... }: let
                cfg = config.programs.displayMapper;
                system2 = pkgs.stdenv.hostPlatform.system;
                core = self.packages.${system2}.displayMapper-core;
            in {

                options.programs.displayMapper = {
                    enable = lib.mkEnableOption "DisplayMapper";

                    enableControl = lib.mkOption {
                        type = lib.types.bool;
                        default = true;
                        description = "Install DisplayMapper Control.";
                    };
                };

                config = lib.mkIf cfg.enable {
                    environment.systemPackages =
                        [
                            self.packages.${system}.displayMapper-core
                        ]
                        ++ lib.optionals cfg.enableControl [
                            self.packages.${system}.displayMapper-control
                        ];

                    systemd.user.services.displayMapper-core = {
                        description = "DisplayMapper Core";
                        serviceConfig = {
                            ExecStart = "${core}/bin/displayMapper";
                        };
                    };
                };
            };

            packages.${system} = {
                inherit (core.packages.${system})
                    default;

                displayMapper-core =
                    core.packages.${system}.default;

                displayMapper-control =
                    control.packages.${system}.default;

            };

            devShells.${system}.default = pkgs.mkShell {
                inputsFrom = [
                    core.devShells.${system}.default
                    control.devShells.${system}.default
                ];
            };
        };
}