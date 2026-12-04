{
  description = "iMessage, SMS and RCS from your iPhone over Bluetooth";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
  };

  outputs = { self, nixpkgs }:
    let
      systems = [ "x86_64-linux" "aarch64-linux" ];
      forAllSystems = f: nixpkgs.lib.genAttrs systems (system: f nixpkgs.legacyPackages.${system});
    in
    {
      packages = forAllSystems (pkgs:
        let
          blue-messages = pkgs.stdenv.mkDerivation {
            pname = "blue-messages";
            version = "0.2.31";
            src = pkgs.lib.cleanSource ./.;

            nativeBuildInputs = [
              pkgs.pkg-config
              pkgs.qt6.qmake
              pkgs.qt6.wrapQtAppsHook
            ];

            buildInputs = [
              pkgs.qt6.qtbase
              pkgs.qt6.qtdeclarative
              pkgs.qt6.qtsvg
              pkgs.qt6.qtwayland
              pkgs.sqlite
            ];

            qmakeFlags = [ "blue.pro" ];
            enableParallelBuilding = true;

            installPhase = ''
              runHook preInstall
              install -Dm755 blue-messages "$out/bin/blue-messages"
              install -Dm644 LICENSE "$out/share/licenses/blue-messages/LICENSE"
              install -Dm644 packaging/linux/blue-messages.svg "$out/share/icons/hicolor/scalable/apps/blue-messages.svg"
              install -Dm644 packaging/linux/blue-messages.desktop "$out/share/applications/blue-messages.desktop"
              install -Dm644 packaging/linux/io.github.maxberggren.Blue.metainfo.xml "$out/share/metainfo/io.github.maxberggren.Blue.metainfo.xml"
              runHook postInstall
            '';

            meta = with pkgs.lib; {
              description = "iMessage, SMS and RCS from your iPhone over Bluetooth";
              homepage = "https://github.com/maxberggren/blue";
              license = licenses.mit;
              platforms = systems;
              mainProgram = "blue-messages";
            };
          };
        in
        {
          default = blue-messages;
          inherit blue-messages;
        });

      apps = forAllSystems (pkgs: {
        default = {
          type = "app";
          program = "${self.packages.${pkgs.stdenv.hostPlatform.system}.default}/bin/blue-messages";
        };
      });

      devShells = forAllSystems (pkgs: {
        default = pkgs.mkShell {
          inputsFrom = [ self.packages.${pkgs.stdenv.hostPlatform.system}.default ];
        };
      });

      nixosModules.default = { config, lib, pkgs, ... }:
        let
          cfg = config.services.blue-messages;
        in
        {
          options.services.blue-messages = {
            enable = lib.mkEnableOption "Blue (iPhone Messages over Bluetooth)";
            package = lib.mkOption {
              type = lib.types.package;
              default = self.packages.${pkgs.stdenv.hostPlatform.system}.default;
              description = "The blue-messages package to install.";
            };
          };

          config = lib.mkIf cfg.enable {
            environment.systemPackages = [ cfg.package ];

            # Enable BlueZ with Experimental (needed for BLE/ANCS) and Car Kit
            # device class so iOS exposes Messages (MAP) and Contacts (PBAP).
            hardware.bluetooth = {
              enable = lib.mkDefault true;
              settings.General = {
                Experimental = lib.mkDefault true;
                Class = lib.mkDefault "0x240408";
              };
            };
          };
        };
    };
}
