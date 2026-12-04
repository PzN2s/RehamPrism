{ pkgs ? import <nixpkgs> {
    overlays = [
      (final: prev: {
        mpv = prev.mpv.override { youtubeSupport = false; };
      })
    ];
  }
}:

let
  # Extra GdkPixbuf loaders so WebP, AVIF, HEIF, JPEG XL, and SVG work
  # outside NixOS too, not just with the system loader cache.
  loaderPkgs = [
    pkgs.gdk-pixbuf
    pkgs.librsvg
    pkgs.webp-pixbuf-loader
    pkgs.libavif
    pkgs.libjxl
  ] ++ pkgs.lib.optional (pkgs.libheif ? lib) pkgs.libheif.lib;

  loaderPath = pkgs.lib.makeSearchPath
    "lib/gdk-pixbuf-2.0/2.10.0/loaders" loaderPkgs;

  wpDeps =
    [ pkgs.ffmpeg pkgs.procps ]
    ++ (if pkgs ? awww then [ pkgs.awww ]
        else if pkgs ? swww then [ pkgs.swww ]
        else [])
    ++ (if pkgs ? hyprpaper then [ pkgs.hyprpaper ] else [])
    ++ (if pkgs ? swaybg then [ pkgs.swaybg ] else [])
    ++ (if pkgs ? mpvpaper then [ pkgs.mpvpaper ] else []);
in
pkgs.stdenv.mkDerivation {
  pname = "rehamprism";
  version = "1.1.3";
  src = ./.;

  nativeBuildInputs = [
    pkgs.pkg-config
    pkgs.makeWrapper
    pkgs.wrapGAppsHook4
    pkgs.gdk-pixbuf.dev
  ];

  buildInputs = [
    pkgs.gtk4
    pkgs.gtk4-layer-shell
    pkgs.glib
    pkgs.gobject-introspection
  ] ++ loaderPkgs;

  buildPhase = ''
    $CC -O2 -Wall -Wextra -DHAVE_LAYER_SHELL -D_FORTIFY_SOURCE=2 \
      -fstack-protector-strong -fPIE \
      rehamprism.c -o rehamprism \
      $(pkg-config --cflags --libs gtk4 gtk4-layer-shell-0) -lm
  '';

  preFixup = ''
    mkdir -p $out/lib/gdk-pixbuf-2.0/2.10.0/loaders
    IFS=: read -r -a loaderDirs <<< "${loaderPath}"
    for dir in "''${loaderDirs[@]}"; do
      if [ -d "$dir" ]; then
        cp -a "$dir"/libpixbufloader-*.so \
          $out/lib/gdk-pixbuf-2.0/2.10.0/loaders/ 2>/dev/null || true
      fi
    done
    GDK_PIXBUF_MODULEDIR=$out/lib/gdk-pixbuf-2.0/2.10.0/loaders \
      ${pkgs.gdk-pixbuf.dev}/bin/gdk-pixbuf-query-loaders \
      > $out/lib/gdk-pixbuf-2.0/2.10.0/loaders.cache
    gappsWrapperArgs+=(--set GDK_PIXBUF_MODULE_FILE \
      "$out/lib/gdk-pixbuf-2.0/2.10.0/loaders.cache")
  '';

  installPhase = ''
    mkdir -p $out/bin
    cp rehamprism $out/bin/rehamprism
    install -Dm644 dev.reham.prism.desktop $out/share/applications/dev.reham.prism.desktop
    install -Dm644 rehamprism.png $out/share/pixmaps/rehamprism.png
    wrapProgram $out/bin/rehamprism \
      --prefix PATH : ${pkgs.lib.makeBinPath wpDeps} \
      --set GDK_PIXBUF_MODULE_FILE "$out/lib/gdk-pixbuf-2.0/2.10.0/loaders.cache" \
      --set GTK_PATH "$out/lib/gtk-4.0" \
      --prefix XDG_DATA_DIRS : "$out/share"
  '';

  meta = {
    description = "Square GTK4 wallpaper launcher with automatic theme color sync";
    license = pkgs.lib.licenses.mit;
    platforms = pkgs.lib.platforms.linux;
    mainProgram = "rehamprism";
  };
}
