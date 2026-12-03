{
  description = "RehamPrism Wallpaper & Theme Launcher by reham";
  inputs.nixpkgs.url = "nixpkgs";
  outputs = { self, nixpkgs }:
    let
      systems = [ "x86_64-linux" "aarch64-linux" ];
      forAllSystems = f:
        nixpkgs.lib.genAttrs systems (system:
          f (import nixpkgs {
            inherit system;
            overlays = [
              (final: prev: {
                mpv = prev.mpv.override { youtubeSupport = false; };
              })
            ];
          }));
    in {
      packages = forAllSystems (pkgs: {
        default = import ./default.nix { inherit pkgs; };
        rehamprism = import ./default.nix { inherit pkgs; };
      });
    };
}
