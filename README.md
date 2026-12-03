# Termnix

Termnix is a desktop client and manager for remote connections on Linux: SSH with SFTP, Telnet and serial consoles. Hosts live in nested collections, credentials in an encrypted library shared between hosts, and every connection opens in a tab that can be split into panes.

Termnix is a Qt 6 Widgets application for Fedora and other Linux desktops, Wayland first. It is distributed as a Flatpak bundle attached to GitHub releases.

![The main window with nested collections and an SSH session in a terminal](docs/screenshots/main.png)

## Features

- SSH with passwords, private keys, certificates, the SSH agent and keys on FIDO2 security keys; jump hosts, port forwarding (local, remote and SOCKS5), keep-alive and a startup command.
- Telnet and serial consoles, and a choice of character encoding for older systems.
- Tabs that split into up to four panes, search in the terminal and its scrollback, and twelve built-in terminal colour schemes, with more from files of other terminals or made by hand; a host or a collection can have its own.
- Files over SFTP on the same connection: beside the terminal, or in a tab with this computer and the host side by side and a transfer queue.
- Info & status beside a terminal: the host's system, CPU, memory, file systems, disks and network, with nothing to install on the host.
- Nested collections with colours and icons, favourites, search, and quick connect to an address without saving it.
- A keychain of identities and keys used by many hosts; keys are generated, imported, or read from a security key.
- A library with encrypted secrets, an app lock with a master password or a security key, and collections and hosts protected with passwords of their own.
- Export and import of everything or chosen collections in one file that can be encrypted.
- Light and dark themes, several palettes, an accent colour of your own, high contrast, English and Russian interface.

![A host's files and the local files side by side in the dark theme](docs/screenshots/files-dark.png)

## Install

Download `termnix-<version>.x86_64.flatpak` from the [latest release](https://github.com/nir0k/Termnix/releases/latest) and install it:

```sh
flatpak remote-add --user --if-not-exists flathub https://dl.flathub.org/repo/flathub.flatpakrepo
flatpak install --user termnix-<version>.x86_64.flatpak
flatpak run io.github.nir0k.Termnix
```

The bundle runs on the KDE Platform runtime from Flathub, which is installed with it. A newer release is installed the same way over the older one.

## Building and contributing

[docs/development.md](docs/development.md) describes the requirements, building, code style, tests, the test stand, translations and packages. [CONTRIBUTING.md](CONTRIBUTING.md) explains how to report problems and propose changes, and [SECURITY.md](SECURITY.md) how to report a vulnerability.

## License

Termnix is licensed under the [Apache License 2.0](LICENSE).

The Flatpak bundle also contains [libghostty-vt](https://ghostty.org/) (MIT), [libssh](https://www.libssh.org/) (LGPL 2.1), [libfido2](https://developers.yubico.com/libfido2/) (BSD 2-Clause) and [libcbor](https://github.com/PJK/libcbor) (MIT), built from their released sources. The terminal colour schemes GitHub Primer, Solarized, Dracula, Nord, Gruvbox, One Dark, One Light and Catppuccin are under the MIT License. The license texts are in [app/resources/licenses/](app/resources/licenses/) and in the application's settings.
