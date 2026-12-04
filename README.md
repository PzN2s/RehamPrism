![rehamprism](rehamprism.png)

square gtk4 wallpaper launcher for linux with theme color sync

scans wallpaper folders shows square grid applies selected wallpaper extracts colors updates supported desktop components

supports images png jpg jpeg webp gif bmp tga avif jxl jfif tif tiff svg heic and videos mp4 mkv webm mov avi m4v flv ts ogv wmv

needs ffmpeg procps gdkpixbuf loaders for webp avif heif jxl svg and a wallpaper backend like awww swww hyprpaper swaybg mpvpaper

## theme sync targets

**status bars:** quickshell waybar hyprpanel ags/astal eww polybar swaync

**terminals & prompt:** kitty foot ghostty alacritty wezterm starship

**window managers & lockscreen:** hyprland borders niri borders sway borders hyprlock

**launchers:** rofi wofi fuzzel

**notifications:** mako dunst

**gtk & apps:** gtk3/gtk4 firefox(pywalfox) neovim btop yazi cava

**discord themes:** vesktop(system24) vencord betterdiscord equicord legcord

**automation:** adaptive light mode user hook script (~/.config/rehamprism/hook.sh)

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