{
	description = "flake description";

	inputs = {
		nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
		avbuilder = {
			type = "github";
			owner = "jojo7682345";
			repo = "avBuilder";
			inputs.nixpkgs.follows = "nixpkgs";
			
		};
	};

	outputs = { self, nixpkgs, ... } @inputs: let
		system = "x86_64-linux";
		pkgs = import nixpkgs { inherit system; };
		avbuilder = inputs.avbuilder.packages.${system}.avbuilder;
	in {
		devShells.${system}.default = pkgs.mkShell {

			buildInputs = with pkgs; [
			];

			nativeBuildInputs = with pkgs; [
				stdenv.cc
				gdb
				glibc.dev
				avbuilder
				wayland-protocols
				wayland
				libdrm
				libdrm.dev
				vulkan-headers
				vulkan-tools
				vulkan-validation-layers
				vulkan-loader
				shaderc
				shaderc.lib
				spirv-tools
			];

			shellHook = ''
				export CC=${pkgs.stdenv.cc}/bin/cc
				export CXX=${pkgs.stdenv.cc}/bin/c++
				export AVBUILDER_HOME=${avbuilder}/share/avBuilder
				export NIX_CFLAGS_COMPILE="-isystem ${pkgs.linuxHeaders}/include/drm $NIX_CFLAGS_COMPILE"
			'';
		};
	};
}
