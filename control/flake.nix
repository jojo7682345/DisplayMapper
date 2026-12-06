{
    description = "DisplayMapper Control";

    inputs = {
        nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

        avbuilder = {
            url = "github:jojo7682345/avBuilder";
            inputs.nixpkgs.follows = "nixpkgs";
        };

		cui = {
			url = "github:yappologistic/CUI";
			flake = false;
		};
    };

    outputs = { self, nixpkgs, avbuilder, cui, ... }:
        let
            system = "x86_64-linux";
            pkgs = import nixpkgs { inherit system; };

            avbuilderPkg =
                avbuilder.packages.${system}.avbuilder;

            runtimeDependencies = with pkgs; [
                vulkan-loader
                glfw
                libxkbcommon
                libX11
            ];

            buildDependencies = with pkgs; [
                avbuilderPkg
                vulkan-headers
                vulkan-loader
                shaderc
                shaderc.lib
                spirv-tools
                wayland
                wayland-protocols
                wayland-scanner
                pkg-config
                glibc.dev
				git
            ];

            developmentTools = with pkgs; [
                stdenv.cc
                gdb
                vulkan-tools
            ];

        in {
            packages.${system}.default = pkgs.stdenv.mkDerivation {
                pname = "displayMapper-control";
                version = "1.0.0";

                src = ./.;

                nativeBuildInputs = buildDependencies ++ developmentTools;

                buildInputs = runtimeDependencies;

                buildPhase = ''
					mkdir -p ./build
					mkdir -p ./3rd-party/CUI
					cp -r ${cui}/. ./3rd-party/CUI/

                    export AVBUILDER_HOME=${avbuilderPkg}/share/avBuilder
                    export CC=${pkgs.stdenv.cc}/bin/cc
                    export CXX=${pkgs.stdenv.cc}/bin/c++

                    echo "Running AvBuilder..."

                    avBuilder ./displayMapper-control.project --debugCommands
                '';

                installPhase = ''
                    runHook preInstall

                    mkdir -p $out/bin
                    install -m755 bin/displayMapper-control $out/bin/displayMapper-control

					mkdir -p "$out/share/applications"
					cat > $out/share/applications/displayMapper-control.desktop <<EOF
[Desktop Entry]
Name=DisplayMapper Control
Comment=Configure DisplayMapper projection settings
Exec=$out/bin/displayMapper-control
Terminal=false
Type=Application
Categories=Settings;HardwareSettings;
EOF


                    runHook postInstall
                '';
            };

            devShells.${system}.default = pkgs.mkShell {
                buildInputs = runtimeDependencies;

                nativeBuildInputs = buildDependencies ++ developmentTools;

                shellHook = ''
                    export CC=${pkgs.stdenv.cc}/bin/cc
                    export CXX=${pkgs.stdenv.cc}/bin/c++

                    export AVBUILDER_HOME=${avbuilderPkg}/share/avBuilder
                '';
            };
        };
}