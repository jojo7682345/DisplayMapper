
{
    description = "DisplayMapper Core";

    inputs = {
        nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

        avbuilder = {
            url = "github:jojo7682345/avBuilder";
            inputs.nixpkgs.follows = "nixpkgs";
        };
    };

    outputs = { self, nixpkgs, avbuilder, ... }:
		


        let
            system = "x86_64-linux";
            pkgs = import nixpkgs { inherit system; };

            avbuilderPkg =
                avbuilder.packages.${system}.avbuilder;

			runtimeDependencies = with pkgs; [
					wayland
					libdrm
					vulkan-loader
			];


            buildDependencies = with pkgs; [
				avbuilderPkg
                wayland-protocols
                libdrm.dev
                vulkan-headers
                vulkan-loader
                shaderc
                shaderc.lib
                spirv-tools
                glibc.dev
                linuxHeaders
            ];

            developmentTools = with pkgs; [
                stdenv.cc
                gdb
                vulkan-tools
                vulkan-validation-layers
            ];

        in {


			packages.${system}.default = pkgs.stdenv.mkDerivation {
				pname = "displayMapper";
				version = "1.0.0";

				src = ./.;

				nativeBuildInputs = buildDependencies ++ developmentTools;

				buildInputs = runtimeDependencies;

				buildPhase = ''
					runHook preBuild

					export AVBUILDER_HOME=${avbuilderPkg}/share/avBuilder
					export CC=${pkgs.stdenv.cc}/bin/cc
					export CXX=${pkgs.stdenv.cc}/bin/c++
					export NIX_CFLAGS_COMPILE="-isystem ${pkgs.linuxHeaders}/include/drm $NIX_CFLAGS_COMPILE"

					echo "Running AvBuilder..."
					
					avBuilder ./displayMapper.project

					runHook postBuild
				'';

				installPhase = ''
					mkdir -p $out/bin
					install -m755 bin/displayMapper $out/bin/displayMapper
				'';
			};
			

            devShells.${system}.default = pkgs.mkShell {
                buildInputs = runtimeDependencies;

                nativeBuildInputs = buildDependencies ++ developmentTools;

                shellHook = ''
                    export CC=${pkgs.stdenv.cc}/bin/cc
                    export CXX=${pkgs.stdenv.cc}/bin/c++

                    export AVBUILDER_HOME=${avbuilderPkg}/share/avBuilder

                    export NIX_CFLAGS_COMPILE="-isystem ${pkgs.linuxHeaders}/include/drm $NIX_CFLAGS_COMPILE"
                '';
            };
        };
}
