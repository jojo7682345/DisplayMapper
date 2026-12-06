
{ config, lib, pkgs, displayMapper, ... }:

let
    cfg = config.programs.displayMapper;
    system = pkgs.stdenv.hostPlatform.system;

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
                displayMapper.packages.${system}.displayMapper-core
            ]
            ++ lib.optionals cfg.enableControl [
                displayMapper.packages.${system}.displayMapper-control
            ];
    };
}
