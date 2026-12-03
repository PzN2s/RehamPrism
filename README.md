![rehamprism](rehamprism.png)

square gtk4 wallpaper launcher for linux with theme color sync

scans wallpaper folders shows square grid applies selected wallpaper extracts colors updates supported desktop components

supports images png jpg webp gif avif jxl heic svg and videos mp4 mkv webm mov

needs ffmpeg procps gdkpixbuf loaders for webp avif heif jxl svg and a wallpaper backend like awww swww hyprpaper swaybg mpvpaper

## install

```sh
sh install.sh
```

options

```sh
sh install.sh --user
sh install.sh --prefix /opt/rehamprism
sh install.sh --skip-deps
sh install.sh --yes
```

## nix

```sh
nix build .#
./result/bin/rehamprism
```

or

```sh
nix profile install .
```

## uninstall

```sh
sh uninstall.sh
```

options

```sh
sh uninstall.sh --user
sh uninstall.sh --system
sh uninstall.sh --prefix /opt/rehamprism
sh uninstall.sh --purge
sh uninstall.sh --yes
```

## known issue

ubuntu 2204 jxl preview not available no gdkpixbuf loader in apt ffmpeg too old

## license

mit