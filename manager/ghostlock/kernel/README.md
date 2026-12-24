# kernel

`cve_2026_145930/` contains the temporary DirtyWrap UMH kernel module. The module temporarily relaxes SELinux enforcement, invokes the userspace UMH forwarder, and returns so it is not retained after dispatch.

Build and validate kernel modules from local DirtyWrap DDK container images with:

```sh
python3 build.py kernel
python3 build.py kernel --module cve_2026_145930 --kmi android15-6.6 --jobs 4
```

`build.py kernel` defaults to every registered backend and KMI; `--module` selects one backend and all its KMIs, `--kmi` selects that KMI across supporting backends, and both select a single target. Local non-dangling Docker images are matched by their `io.ddk.kernel.src` label, which must equal the requested KMI, and each target requires exactly one matching image. Images are never pulled automatically. The matched image's `KDIR` environment value must be under `/opt/ddk/kdir/`; the command mounts only `build/dirtywrap` at `/work` and builds without network access. Generated module artifacts and intermediate outputs stay under `build/`. Building the module does not establish device support: a kernel-range profile match is only a runtime candidate, and runtime/device validation is still required.

## License

Files under `kernel/` are licensed under **GPL-2.0-only** ([LICENSE](LICENSE)), matching the Linux kernel license. All other parts of the repository are licensed under **GPL-3.0-or-later** ([../LICENSE](../LICENSE)).
