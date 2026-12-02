# Mainline Shell development packages

Version 0.1.3 provides a windowed Wayland preview and a selectable Sway session. This channel contains native packages built by the project. Each target directory is a signed package repository. [Source and release](https://github.com/Dodaskot/mainline-recovery/releases/tag/shell-v0.1.3-preview-895d21e8)

The repository key fingerprint is `AF8F A89C 6EF2 4A2C C551 E6BE B527 FBF7 9771 9246`. Fetch the public key and compare its full fingerprint before configuring trust.

```sh
base=https://raw.githubusercontent.com/Dodaskot/mainline-recovery/mainline-shell-packages
curl -fLo mainline-shell.asc "$base/mainline-shell.asc"
gpg --show-keys --with-fingerprint mainline-shell.asc
```

## Debian, Ubuntu and Mobian

Select the suite that matches your system. This example uses Debian 13 on amd64. Other directories are debian-13-arm64, mobian-13-arm64, ubuntu-24.04-amd64, ubuntu-24.04-arm64 and ubuntu-26.04-arm64. Mobian packages use Debian 13 arm64 libraries.

```sh
sudo install -Dm644 mainline-shell.asc /etc/apt/keyrings/mainline-shell.asc
echo "deb [signed-by=/etc/apt/keyrings/mainline-shell.asc] $base/debian-13-amd64 ./" | sudo tee /etc/apt/sources.list.d/mainline-shell.list
sudo apt update
sudo apt install mainline-shell
```

## Fedora 45

Use fedora-45-arm64 on aarch64 and fedora-45-amd64 on x86_64.

```sh
sudo install -Dm644 mainline-shell.asc /etc/pki/rpm-gpg/RPM-GPG-KEY-mainline-shell
sudo tee /etc/yum.repos.d/mainline-shell.repo <<CONF
[mainline-shell]
name=Mainline Shell development packages
baseurl=$base/fedora-45-amd64/
enabled=1
gpgcheck=1
repo_gpgcheck=1
gpgkey=file:///etc/pki/rpm-gpg/RPM-GPG-KEY-mainline-shell
CONF
sudo dnf install mainline-shell
```

## Arch Linux, Arch Linux ARM and Manjaro ARM

Import the verified key and sign it locally.

```sh
sudo pacman-key --add mainline-shell.asc
sudo pacman-key --lsign-key AF8FA89C6EF24A2CC551E6BEB527FBF797719246
```

Append the following section to `/etc/pacman.conf`. Use archlinuxarm-arm64 or manjaro-arm64 for the corresponding ARM system.

```ini
[mainline-shell]
SigLevel = Required DatabaseRequired
Server = https://raw.githubusercontent.com/Dodaskot/mainline-recovery/mainline-shell-packages/archlinux-amd64
```

Install with `sudo pacman -Syu mainline-shell`. The usual distribution upgrade command also updates Mainline Shell. Remove the package with your package manager and remove the repository configuration to stop receiving this channel.
