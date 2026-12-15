[t101] Logging from a retail PS2

### Goal

Run the samples and EE tests on a retail PS2 from the PC and read their `printf` output there, over Ethernet. Console: a retail PS2 with the network adapter, started from Free McBoot (FMCB). Tools: ps2link on the console, ps2client on the PC.

### What you get

- Every `printf` from the EE and from IOP modules, as text on the PC.
- ELFs loaded straight from the PC's build directory: no copying to a card or stick.
- `host:` as a device: the program can open, read and write files on the PC.
- A reset back to ps2link from the PC between runs.

### Console setup (once)

- **Hardware**
  - A fat PS2 with expansion bay (SCPH-30000 to 50000) and the network adapter, or a slim, which has Ethernet built in.
  - FMCB does not boot on the last models: SCPH-90000 with boot ROM 2.30 or newer (datecode 8C onwards).
  - A genuine memory card. Clones that fail MagicGate cannot hold FMCB.
- **FMCB** on the memory card, with wLaunchELF (installed by FMCB as `BOOT/BOOT.ELF`).
- **ps2link** on the card:
  - Get `ps2link-<hash>-default.tar.gz` from https://github.com/ps2dev/ps2link/releases (the `latest` build). It holds `PS2LINK.ELF` and `IPCONFIG.DAT`; the network modules are inside the ELF.
  - Copy both to one folder on the card, for example `mc0:/PS2LINK/`, with wLaunchELF from a FAT32 USB stick.
  - Use the `default` build, not `highloading`: it sits below 0x00100000, where our ELFs start.
- **IPCONFIG.DAT**, beside `PS2LINK.ELF`, upper-case name, one line:
  ```
  192.168.0.10 255.255.255.0 192.168.0.1
  ```
  - Console address, netmask, gateway, single spaces. No DHCP.
  - ps2link reads only the copy in its own folder, not wLaunchELF's `mc0:/SYS-CONF/IPCONFIG.DAT`.
  - Without the file it falls back to 192.168.1.10, which is not ps2client's default.
- **Start it**: from wLaunchELF's file browser, or add a menu entry in `mc0:/SYS-CONF/FREEMCB.CNF`:
  ```
  name_OSDSYS_ITEM_2 = ps2link
  path1_OSDSYS_ITEM_2 = mc?:/PS2LINK/PS2LINK.ELF
  ```
- ps2link shows `Net config: ...` on the TV when it is up.

### Host setup (once)

- `ps2client` is already installed with the toolchain: `/usr/local/ps2dev/bin/ps2client`.
- PC and console on the same Ethernet segment: the log is a UDP broadcast and does not cross a router.
- Firewall: allow inbound UDP 18194. Outbound, ps2client uses UDP 18194 and TCP 18193 to the console.
- `export PS2HOSTNAME=192.168.0.10` (the console's address), or pass `-h` each time.
- Check: `ps2client ping`.

### Use

Run from the directory that holds the ELF: `host:` paths are relative to where ps2client was started.

```
cd ../build/endgame/samples
ps2client execee host:s02_clipping.elf     # load, run, print the log until Ctrl-C
ps2client reset                            # back to ps2link; needed before the next execee
ps2client listen                           # log and host: files, without starting anything
ps2client console                          # log only, no connection needed
ps2client -t 30 -e "checks," execee host:ee_clipping.elf   # stop at a marker or after 30 s idle
```

- One ps2client at a time: a second cannot open the log port.
- If the EE is wedged, `reset` cannot help: use the console's button.

### What it means for our code

- ps2link loads no pad or memory card modules. `Controller` loads `rom0:SIO2MAN` and `rom0:PADMAN` itself, which is what is needed.
- Do not reset the IOP from a program: ps2link's network stack lives in IOP memory.
- Log lines can be lost: UDP, unacknowledged. A test's last line is the one that matters, so print it once more or keep it short.
- `ps2client -e` takes its exit status from `status=N` on the marker line. Our tests print `N checks, M failures`; adding `status=M` would let a script run them.

### Status

Written from the tools' sources and documentation (2026-12-15). Nothing here has been tried on a console.

### Related

- [t001] to [t004]: every sample still has its hardware run open.
- `docs/notes.md`: ps2dev links.

### Claude

**Sources** (read 2026-12-15)

- ps2link `README.md`, `ee/ps2link.c`, `ee/cmdHandler.c`, `include/globals.h`, `ee/linkfile`: https://github.com/ps2dev/ps2link
- ps2client `README.md`, `src/ps2link.c`, `src/utility.c`: https://github.com/ps2dev/ps2client
- udptty (`iop/network/udptty`) in https://github.com/ps2dev/ps2sdk
- FMCB installer documentation and default `FREEMCB.CNF`: https://github.com/israpps/FreeMcBoot-Installer
- wLaunchELF `main.c`, `config.c`: https://github.com/ps2homebrew/wLaunchELF
- Console models and the adapter: Wikipedia, not a primary source.

**Not confirmed**

- Whether ps2link can read `IPCONFIG.DAT` from the card under every launcher (it opens the file before loading its own modules).
- What happens when a program returns from `main` under ps2link. The samples do when `MAX_FRAMES` is set.
- Any conflict from loading `rom0:SIO2MAN`/`PADMAN` under ps2link.
- "Do not reset the IOP" is my inference from the source, not a documented rule.
- ps2link's `README.md` still says the IRX files sit beside the ELF; the source and the release say they are embedded.
- The stock network driver on every slim revision.
- The FMCB Configurator's own steps for adding a menu entry; the `.CNF` lines above are from the default file's format.

**Next**

- Try it on the console and correct this ticket.
- A `make run ELF=...` target wrapping `ps2client`, and `status=` on the tests' last line.
