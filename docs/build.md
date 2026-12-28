# Build and install BuntOS for the TB375FC

How this tablet was built and installed on 2026-12-22. It covers a full build
from nothing, the parts to rebuild after a change, and the install.

Upstream has its own guides, in Korean:
`source/kernel/tb375fc/README.md` (kernel),
`source/bsp/lenovo-tb375fc/README.md` (board) and
`source/docs/tb375fc/bringup-checklist.md` (unlock, flash, first start).

## Contents

1. [Build VM](#1-build-vm)
2. [Full build](#2-full-build)
3. [Root image for the tablet](#3-root-image-for-the-tablet)
4. [First install](#4-first-install)
5. [Rebuild after a change](#5-rebuild-after-a-change)
6. [Tests](#6-tests)
7. [Traps](#7-traps)
8. [Build on the tablet](#8-build-on-the-tablet)

## 1. Build VM

You need an arm64 Linux machine. On an Apple Silicon Mac, use Lima. The build
needs about 60 GB of disk in the VM.

```bash
brew install lima
git clone https://github.com/blackmallangcow/buntos-TB375FC source
cd source
limactl create --name=buntos-dev --tty=false --cpus=12 --memory=14 --disk=100 \
  --mount-only "$PWD:w" tools/devvm/buntos-dev.yaml
limactl start --tty=false buntos-dev
limactl shell buntos-dev bash tools/devvm/setup.sh
limactl shell buntos-dev bash -c 'sudo apt-get install -y --no-install-recommends \
  flex bison bc libssl-dev libelf-dev dwarves cpio kmod lz4 device-tree-compiler \
  debhelper libdw-dev docker.io docker-cli rsync xxd mkbootimg busybox-static; \
  sudo usermod -aG docker "$USER"'
limactl stop buntos-dev; limactl start buntos-dev
limactl shell buntos-dev bash -c 'sudo fallocate -l 8G /swapfile; \
  sudo chmod 600 /swapfile; sudo mkswap /swapfile; sudo swapon /swapfile; \
  mkdir -p ~/buntos-build/logs'
```

`mkbootimg` and `busybox-static` are not in the upstream list, but the build
stops without them. `swapon` does not survive a VM restart.

Done when `docker info` works in the VM and `/dev/kvm` exists.

`--mount-only` shows the source in the VM at the same path as on the Mac. In this
repo the mount is the parent folder. To move it, change `mounts:` in
`~/.lima/buntos-dev/lima.yaml` while the VM is stopped.

## 2. Full build

Run each command from `source/`, in this form:

```bash
limactl shell --workdir "$PWD" buntos-dev -- bash -lc '<command>'
```

Output goes to `~/buntos-build/` in the VM. Steps in the same row can run at the
same time.

| Step | Command | Result |
|---|---|---|
| 1 | `kernel/tb375fc/build.sh image` | Kernel package for the root image, `tb375fc/deb/` |
| 1 | `bsp/lenovo-tb375fc/mesa/build.sh` | Graphics driver, `tb375fc/mesa-deb/` |
| 1 | `bsp/lenovo-tb375fc/{upower,vaapi,libcamera}/build.sh` | Power, video and camera packages |
| 2 | `kernel/tb375fc/build.sh all` | Start-up kernel and modules, `tb375fc/out/`, `tb375fc/modules/` |
| 3 | [Start-up images](#start-up-images) | `boot.img`, `boot-release.img`, kernel package |
| 4 | `export PATH=$PATH:/usr/sbin; tools/image/build.sh lenovo-tb375fc` | Root image, `lenovo-tb375fc/buntos.root-arm64.raw` |

Step 4 needs the results of step 1. Two different kernels are normal:
`7.2.12-tb375fc` belongs to the root image, and `7.2.12-tb375fc-<n>` is the one
that the tablet starts.

### Start-up images

```bash
export PATH=$PATH:/usr/sbin
bsp/lenovo-tb375fc/initramfs/mkinitramfs.sh --modules ~/buntos-build/tb375fc/modules
kernel/tb375fc/test-kernel/build-test.sh
BUNTOS_BOOT_PROFILE=release kernel/tb375fc/test-kernel/build-test.sh
kernel/tb375fc/package.sh
```

This gives `.handoff/tb375fc-test-kernel/images/boot.img` (profile `dev`: a root
shell over USB, no password), `boot-release.img` (no shell), and
`~/buntos-build/tb375fc/kernel-deb/buntos-tb375fc-kernel-<n>_*.deb`, which holds
both images and the modules.

## 3. Root image for the tablet

The plain image from step 4 does not have the layout that the start-up image
expects. Convert it:

1. Extract the private firmware from your own tablet. Inputs: the `vendor`
   partition of firmware 16.0.20.091 and your `nvdata` partition backup.

   ```bash
   mkdir -p ~/tabletfw/src/partitions ~/tabletfw/mnt; chmod 700 ~/tabletfw
   # copy vendor_a.img to ~/tabletfw/ and nvdata.img to ~/tabletfw/src/partitions/nvdata.bin
   sudo modprobe erofs; sudo mount -t erofs -o ro,loop ~/tabletfw/vendor_a.img ~/tabletfw/mnt
   sudo mkdir -p ~/tabletfw/src/vendor
   sudo cp -a ~/tabletfw/mnt/firmware ~/tabletfw/src/vendor/; sudo umount ~/tabletfw/mnt
   sudo chown -R "$(id -u):$(id -g)" ~/tabletfw/src/vendor
   sudo env PATH="$PATH:/usr/sbin" bsp/lenovo-tb375fc/firmware/extract.sh ~/tabletfw/src ~/tabletfw/out
   ```

   The result contains Wi-Fi calibration for one tablet. Keep it private.

2. Run [`scripts/install/rootprep.sh`](../scripts/install/rootprep.sh):

   ```bash
   sudo env PATH=$PATH:/usr/sbin rootprep.sh \
     ~/buntos-build/lenovo-tb375fc/buntos.root-arm64.raw \
     ~/buntos-build/tb375fc/kernel-deb/buntos-tb375fc-kernel-<n>_*.deb \
     ~/tabletfw/out/lenovo/tb375fc <ssh public key> ~/final.raw
   ```

   It makes the btrfs subvolumes `buntos-full` and `@home`, installs the kernel
   package and firmware, and adds the SSH key for root.

Done when `btrfs check` at the end reports no error.

## 4. First install

This step erases Android's data. It is written as a record, not as a script to
run blind: each check compares against values from this one tablet.

1. **Back up all partitions** except `userdata`, and check each hash.
2. **Get firmware 16.0.20.091 on slot A.** Newer firmware cannot be unlocked with
   the public method. Leave `preloader_a` and `preloader_b` out of the write.
3. **Unlock the bootloader** as in `bringup-checklist.md`.
4. **Write slot B** with `scripts/legion/flash.sh <boot image> --activate`. It
   writes `dtbo_b`, `boot_b` and `vendor_boot_b` only.
5. **Turn off verification for slot B:** set byte 123 of `vbmeta_b` to 3, then
   `fastboot --slot=b flash vbmeta`. Without this, slot B does not start.
6. **Start the installer image.** It is the `dev` profile without `root=`, so it
   stays in a RAM shell on USB (`172.16.42.1`, telnet). `waittab.sh` waits for
   it and stops its restart timer; `tabsh.py` runs a command in it.
7. **Write the new partition table** (`scripts/install/gptplan.py` computes it):
   a smaller `userdata` and a new 80 GiB partition named `buntos`. Test it on a
   mock disk first. Save the old table.
8. **Copy `final.raw`** to the new partition and compare the hash on the tablet.
9. **Write `boot.img`** to `boot_b` and restart.

Done when SSH answers on `172.16.42.1` and `systemctl is-system-running` prints
`running`.

## 5. Rebuild after a change

Build from a clone inside the VM, because the shared mount is slower:

```bash
git clone -b tablet /Users/raykennedy/projects/buntos_tablet/source ~/compsrc   # first time
cd ~/compsrc && git fetch && git checkout -B tablet origin/tablet               # later
```

### Kernel

1. Add the patch to `source/kernel/tb375fc/patches/` and its name to `series`.
2. Commit, update the clone in the VM, and run `kernel/tb375fc/build.sh all`
   there. The build number
   goes up by 1. About 00:00:40 when only a few files changed, 00:05:40 after a change of the configuration.
3. Make the [start-up images](#start-up-images). About 00:02:00.
4. Copy the package to the tablet and install it as root:
   `apt-get install ./buntos-tb375fc-kernel-<n>_*.deb`. It makes a snapshot, writes `boot_b`, reads it back,
   and keeps the running kernel as the previous kernel.
5. Check with `buntos-bootimg status`, then restart.

**Test the package before step 4** (about 00:00:30). It starts the final image in QEMU with a root on btrfs, and loads the
modules. Copy `out/System.map` after each `build-test.sh`, because the next one replaces it:

```bash
scripts/kernel-test/package.sh <package>.deb dev <System.map of dev> ~/buntos-build/modules-<n>
scripts/kernel-test/package.sh <package>.deb release <System.map of release> ~/buntos-build/modules-<n>
```

Run them one after the other. Two at the same time are about 15 times slower, and stop at the limit of 100 s without `PASS` (seen with `-8`).

Install only after two `PASS` lines. Kernel `-4` was installed without this test, loaded no modules, and stopped in the
recovery menu (`docs/issues/kernel.md`).

**Go back:** in the recovery menu, select the previous kernel. If the tablet
cannot reach that menu, start fastboot and run
`fastboot flash boot_b <old boot.img>`. `flash.sh` refuses, because it is only
for the first install, when slot A is active.

### Compositor

```bash
cd ~/compsrc
export CARGO_TARGET_DIR=~/buntos-build/cargo-target
cargo test --release -p bunt-comp
cargo build --release -p bunt-comp
strip -o comp.new $CARGO_TARGET_DIR/release/bunt-comp
```

Keep a copy of `/usr/bin/bunt-comp`, replace it, and restart `greetd`. That
closes all apps. A BuntOS package update replaces the file again.

### Desktop packages

All desktop programs with their icons, settings schema and translations, as `buntos-desktop`, `-agent`, `-face` and
`-foot`. In the VM, from a clean clone (about 00:06:00):

```bash
cd ~/compsrc; W=~/buntos-build/desktop; export PATH=$PATH:/usr/sbin:~/.cargo/bin
tools/image/stage.sh $W/stage $W/shlibs
tools/package/build.sh --stage $W/stage --shlibs $W/shlibs --out $W/debs --arch arm64 --image-only $W/image-only
tools/package/test.sh; cargo test --release --locked --workspace
```

Install on the tablet, as root. All four files must have the same version:

1. `apt-get -s install ./buntos-{agent,desktop,face,foot}_*r<count>.g<commit>_arm64.deb`. Then the same without `-s`.
2. Put back a line that only the image build adds to the login screen (GTK draws with GL):

   ```bash
   sed -i 's|^export XDG_SESSION_TYPE=wayland$|&\n[ -e /dev/dri/renderD128 ] \&\& export GSK_RENDERER=gl|' \
     /usr/libexec/buntos/greeter-session
   ```

3. Compare `/etc/buntos/comp.toml` with `source/comp/data/comp.toml`. Only the `launcher` line may differ.
4. Log out and in: the programs start with the next login.
5. When the desktop stays up, copy `/usr/bin/bunt-comp` to `/var/lib/bunt-comp-patch/stock`.

The packages do not bring files from `mkosi.extra` (services, udev rules). Copy those by hand. Upstream's apt source also
has these packages, so a later upstream version can replace the patched programs. Look for `buntos-` in each
simulated upgrade.

## 6. Tests

| What | How |
|---|---|
| Whole system | Start `final.raw` in QEMU with `~/buntos-build/lenovo-tb375fc/buntos.vmlinuz` and `buntos.initrd`, KVM on. Four services fail there, because the tablet's hardware is missing. |
| Scheduler fix | `scripts/kernel-test/`: makes and removes groups under load, then counts dangling pointers. Run it after `build.sh` and before the start-up image step, or set `OUT=` to a kernel build folder. |
| Start of the finished kernel package | `scripts/kernel-test/package.sh`, see section 5. |
| Window resize | `scripts/resize-test/`: drags a window corner in two VMs, old and new. Its two images are on the Mac: `~/buntos-vm-archive/rt-*.raw.zst` (`zstd -d`, into `~/rt`). |

## 7. Traps

- **`Image` changes after the start-up image step.** `build-test.sh` puts the
  tablet's device tree into it, and QEMU cannot start it. Copy it first, or use `scripts/kernel-test/package.sh`.
- **A restored source file is not compiled again if its date is old.** After you
  swap a kernel file for a test, `touch` it, and check the result in `vmlinux`.
- **Mounts in a chroot can hide the VM's own `/run`.** Use `unshare -m` first.
- **One compositor test can hang.** `a_client_that_reads_late_is_kept_through_a_burst_of_events` used a whole CPU for
  9 minutes, one time (2026-12-23). 120 runs after that passed. Give `cargo test` a `timeout`, and run it again.
  On 2026-12-25 at 18:40 it hung in 9 of 9 runs, also with a build that passed at 17:59: the state of the VM, not the code (a loop in the test reads a closed
  socket for ever). Skip it with `-- --skip a_client_that_reads_late` then, and run the rest.
- **QEMU start tests that time out** (2026-12-25): the guests are about 15 times slower in some phases. It came with a second busy guest in the VM, and one time without one. No cause is proven. Test an older good kernel too: if it
  fails as well, the kernel is not the cause. Repeat a few minutes later: a normal test takes 30 s. No restart of the VM was needed. Emulation (`-accel tcg`) is no way out: the good `-18` fails there too.
- **`prepare` resets the kernel tree.** Edits made there are lost; use a patch.
- **QEMU cannot open a disk file that `root` owns.** `chown` it after `sudo cp`.
- **greetd logs the test user in once per start.** Remove `/run/greetd.run`
  before you restart `greetd`.
- **A VM process stops with its shell.** Start it with `systemd-run --user`.

## 8. Build on the tablet

`~/buntos-build` on the tablet holds a Debian chroot (`root/`), the patched kernel
tree of `7.2.12-tb375fc-2` (`kbuild/tb375fc/`), a clone of the source on branch
`tablet-local` (`repo/`) and the stock Android files (`teeiroot/`, `android/`).
It is for modules and programs. Kernels and images still come from the VM.

| Part | Command | Result in `~/buntos-build` |
|---|---|---|
| Fingerprint modules and programs | `fingerprint/build.sh` (00:00:20) | `out/fingerprint/` |
| Sleep recorder | `sleep/build.sh` | `out/spmlog/` |
| Desktop programs (Rust): compositor, shell, Settings, login and lock screens | In a source tree below `~/buntos-build`: `scripts/cargo-gentle.sh build --release --locked -p bunt-comp` | `target/release/` of that source tree |

- **One `-p` for each build and test of `bunt-comp`.** Together with `bunt-shell` or `bunt-settings`, Cargo gives it their Wayland library (feature `client_system`); then the test `a_client_that_reads_late…` hangs for ever.
- **Run each Rust build and test on the tablet through `scripts/cargo-gentle.sh`**, never `cargo` itself: the user works on this
  tablet at the same time. It needs no root, waits while another build runs, and shares compiled libraries between
  source trees (`~/buntos-build/cargo-build`). Keep no `target` folder of your own.
- **Tries and tests: `FAST=1 scripts/cargo-gentle.sh …`.** After one changed line in the shell a build takes 4 to 7 s, not 39 s (2026-12-28, one run each).
  Install a build without `FAST`.
- **Put several patches in one source tree and build them together.** A change of tree compiles all our crates again: 124 s for the shell and Settings.
  Keep the same set of `-p` packages: each new set compiles the shared libraries again, one time.
- **Trap, video driver:** the chroot has no `libavcodec-dev`. Without its headers the driver builds with no error but without its software decoder (`strings … | grep 'built without'`). Unpack
  `libavcodec-dev` and `libavutil-dev` in a folder and give `make` that path as `AV_CFLAGS`. `mock/test.sh` starts all cases at once: on the tablet, run 4 at a time. The way `dark` then still fails now and then, with the installed driver too.
- In the chroot, `~` is `~/buntos-build`.
- `sudo` needs a terminal. An agent without one puts the password in a private file
  and sets `SUDO_FILE` to its path.
- The chroot holds mounts of `/dev` and of this repo. Run
  `scripts/build-chroot-umount.sh` before you move or delete the folder.
- Install a build of the compositor, shell and settings, or go back: `scripts/desktop-install.sh` (root).
- Run the compositor tests with `-p bunt-comp` alone. With `-p bunt-shell` in the same command, Cargo
  gives the test client libwayland (`client_system`), and `a_client_that_reads_late_…` never ends.
  Plain upstream does the same.
- `recording::tests::frames_read_from_the_scene_…` fails at random on a busy machine, also on plain
  upstream. Run it alone before you look for a cause.
- `sudo -S` does not read the password if face unlock answers first. The password then stays in the
  input of the command. Give the command its own `</dev/null`.
- Modules are built without the symbol list of the running kernel. Check that each
  unresolved name is in `/proc/kallsyms` before you load a changed module.
- One module on the tablet for the running kernel: copy `/proc/config.gz` as `.config` into a copy of `kbuild/tb375fc/out`, run
  `make olddefconfig prepare0` with `LOCALVERSION=-<n>`, build with `M=`. Compare the size of `struct module` with a module from the VM
  (`~/buntos-build/k5/mk5.sh` and `idmap.sh`). `modules_prepare` stops in the chroot at `resolve_btfids`.
- Modules for a new kernel come from the VM: `scripts/modules-vm.sh <n>`. On the tablet, `scripts/module-tree.sh <n>`
  works only for a kernel with the options of `-2`. `LOCALVERSION`
  alone does not change the version in a module, and the kernel then refuses it.
- To replace the compositor from the tablet itself, install `compositor-guard/`
  first: keep the stock file as `/var/lib/bunt-comp-patch/stock`.
- Test a compositor build on the real screen, without a restart of the desktop:
  `speed/measure/second-console.sh start <bunt-comp> <seconds>` (root). It runs on
  console 3 and goes back by itself. The desktop is hidden in that time, so ask first.

## 9. Several jobs at the same time

`scripts/vm-job.sh <job> '<command>'` runs a command in the build VM with a private view of the kernel tree and its build output.
A module compiles in a few seconds, and the real tree does not change. The real tree must stay as it is while a job is open: before a full
kernel build, take the results of the jobs over and reset them.
