# Development

## Requirements

Fedora 44 or newer with:

```sh
sudo dnf install cmake ninja-build gcc-c++ clang-tools-extra \
  qt6-qtbase-devel qt6-qtsvg-devel qt6-qttools-devel qt6-qtserialport-devel \
  libssh-devel libfido2-devel libcbor-devel libsecret-devel openssl-devel flatpak-builder fuse
```

Fedora's libssh is built with libfido2, so keys on security keys work in development builds too.

libghostty-vt is not packaged by Fedora. It is built from its release archives with Zig; the build needs Zig 0.17 exactly (Fedora 44 has 0.16), taken from ziglang.org:

```sh
mkdir -p ~/.local/opt && cd ~/.local/opt
curl -LO https://ziglang.org/download/0.17.1/zig-x86_64-linux-0.17.1.tar.xz
echo "3581863e3cbcfd0fce0efc682ce7e9e93da96668a977791d356a26d2a7e9b17a  zig-x86_64-linux-0.17.1.tar.xz" | sha256sum -c -
tar xf zig-x86_64-linux-0.17.1.tar.xz && ln -sfn zig-x86_64-linux-0.17.1 zig

cd "$(mktemp -d)"
curl -LO https://release.files.ghostty.org/libghostty-vt/1.0.2/libghostty-vt-1.0.2.tar.gz
curl -LO https://release.files.ghostty.org/libghostty-vt/1.0.2/libghostty-vt-1.0.2-deps.tar.gz
sha256sum -c <<'EOF'
1dcafa8a3357f3a6bbf4f2696e61de611400c5469518716793dfffd35f008b3e  libghostty-vt-1.0.2.tar.gz
c56156dbea82fdf71f13bf0d704cdf4393b6a04208d7f9691e0d7f60c7f9ca4d  libghostty-vt-1.0.2-deps.tar.gz
EOF
tar xzf libghostty-vt-1.0.2.tar.gz && tar xzf libghostty-vt-1.0.2-deps.tar.gz
cd libghostty-vt-1.0.2
ZIG_GLOBAL_CACHE_DIR="$PWD/../zig-cache" ~/.local/opt/zig/zig build \
  --prefix ~/.local/opt/libghostty-vt-1.0.2 --system "$PWD/../libghostty-vt-1.0.2-deps" \
  -Doptimize=ReleaseFast -Dcpu=baseline
ln -sfn libghostty-vt-1.0.2 ~/.local/opt/libghostty-vt
```

The `dev` preset looks for it in `~/.local/opt/libghostty-vt`.

## Build and run

All commands run in `app/`.

```sh
cmake --preset dev               # configure a debug build in build/dev
cmake --build --preset dev       # build
ctest --preset dev               # tests that need no stand, and translation checks
LD_LIBRARY_PATH=~/.local/opt/libghostty-vt/lib build/dev/src/termnix -v
```

`-v`, `-vv` and `-vvv` also print the log to the console from INFO, DEBUG or TRACE; the log file is `$XDG_STATE_HOME/termnix/termnix.log` (by default `~/.local/state/termnix/termnix.log`).

`cmake --preset lint` and `cmake --build --preset lint` build once more in `build/lint` with clang-tidy; findings fail the build. `clang-format --dry-run -Werror src/*/*.cpp src/*/*.h tests/*.cpp` checks formatting; `clang-format -i` with the same files applies it.

The `release` preset builds an optimised binary without tests.

## Code style

Warnings are errors in the `dev` preset; formatting follows `app/.clang-format`, static checks `app/.clang-tidy` and naming the Qt coding conventions. Declarations in headers have Doxygen comments (`///` with `@param` and `@return`), as in the existing code.

## Test stand

`tests/` holds a disposable SSH and Telnet server with htop, vim, tmux and mc, and a second SSH server `inner` with no published port, reached only through the first one as a jump host. From `tests/`:

```sh
docker compose up -d     # SSH on 127.0.0.1:2222, Telnet on 127.0.0.1:2323
docker compose down      # stop it; nothing it stored stays behind
```

The account is `termnix` with the password `termnix`; these fixture credentials exist only in the stand. Public keys in `TERMNIX_AUTHORIZED_KEYS` (one per line, keys on security keys too) are accepted for the key sign-in, and certificates signed by the stand's CA are trusted:

```sh
TERMNIX_AUTHORIZED_KEYS="$(cat ~/.ssh/id_ed25519_sk.pub)" docker compose up -d --force-recreate
docker compose exec stand ssh-keygen -s /etc/ssh/user_ca -I test -n termnix <key.pub>
```

In Termnix, a host with the address `inner` and port 22 connects through a jump host with the address 127.0.0.1 and port 2222.

The tests against the stand are programs of their own, named `tst_*_stand` and labelled `stand`. `ctest --preset dev` leaves them out; `ctest --preset stand` runs only them, against 127.0.0.1, and fails when the stand is not running. Run without a preset and without `TERMNIX_TEST_STAND`, they are reported as skipped.

These variables change a run:

| Variable | Meaning |
| --- | --- |
| `TERMNIX_TEST_STAND` | Address of the stand, such as `127.0.0.1`; the `stand` preset sets it. |
| `TERMNIX_TEST_KEY` | A private key file authorized on the stand, for the key sign-in of `tst_connections_stand`. |
| `TERMNIX_TEST_KEY_PASSPHRASE` | The passphrase of that key. |
| `TERMNIX_TEST_SCREENSHOTS` | A folder where `tst_programs_stand`, `tst_mainwindow` and `tst_mainwindow_stand` save an image of each state. |
| `TERMNIX_TEST_LANGUAGE` | The language of the window in `tst_mainwindow` and `tst_mainwindow_stand`, such as `ru`. |

```sh
ctest --preset stand
TERMNIX_TEST_STAND=127.0.0.1 TERMNIX_TEST_SCREENSHOTS=/tmp/termnix-shots build/dev/tests/tst_mainwindow_stand
```

The test classes of `tst_mainwindow` run in turn on one shared window, each going on from where the one before left it; `tst_mainwindow_stand` has a window of its own. Both need a display; `QT_QPA_PLATFORM=offscreen` runs them without one. Registering and unlocking with a real security key is checked by hand in Settings → Security.

The key of each library has a keyring entry named after the absolute path of its file, so a library under another `XDG_DATA_HOME` never touches the entry of the real one.

## Translations

Interface strings use `tr()` with English source text. After adding or changing strings:

```sh
cmake --build --preset dev --target update_translations
```

This refreshes `i18n/termnix_ru.ts` (every string) and `i18n/termnix_en.ts` (English plural forms only). Translate the new entries in Qt Linguist or in the file itself. `ctest` fails while any entry is unfinished, obsolete or inconsistent with its source (punctuation, place markers, accelerators).

## Version

The version lives in the repository's `VERSION` file; CMake reads it and stamps the binary.

## Packages

```sh
app/packaging/flatpak/build-flatpak.sh                          # from the repository root
app/packaging/flatpak/build-flatpak.sh --disable-rofiles-fuse   # without the fuse package or where FUSE is not available
flatpak install --user app/packaging/flatpak/build/termnix-<version>.x86_64.flatpak
```

The script packs the working tree, builds libcbor, libfido2, libssh (with FIDO2), libghostty-vt (with Zig, a build tool only) and Termnix against the KDE runtime 6.11, runs the unit tests, validates the desktop entry and the AppStream metadata, and writes the bundle into `app/packaging/flatpak/build`.

The `fuse` package is needed only for this build: flatpak-builder mounts its cache with `rofiles-fuse` and unmounts it with `fusermount` from FUSE 2, while Fedora installs only FUSE 3 (`fusermount3`) by default. Without it, the mount stays behind and the next stage fails with "Failure spawning rofiles-fuse"; `--disable-rofiles-fuse` copies files instead of mounting them and gives the same bundle. A mount left behind by such a run (`findmnt -l | grep rofiles`) is removed with `fusermount3 -u <mount point>`. The application and its users do not need the package.
