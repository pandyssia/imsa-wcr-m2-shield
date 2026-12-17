# Android port plan: Shield Tablet (Tegra K1) and original Shield controller

See also the [K1 guidelines](android/k1-guidelines.md).

Target: `armeabi-v7a`, API 24, 1920x1200, 2 GB RAM. Builds run in GitHub
Actions. Drafted by a planning agent from the source and a Shield Tablet K1
performance guide; nothing here has been built or run.

K1 evidence levels in brackets (`measured`, `verified-log`, `unverified`) are
the guide's own.

Scope: Android is the only build target. The Linux jobs (QEMU tests, renderer
parity) are test harnesses for it, not desktop releases.

## Current code (verified by reading)

- Guest memory is one 256 MiB `calloc` (`runtime/src/recomp_entry.c`). No
  `mmap` or fixed mappings. Guest accesses are bounds-checked byte assembly, so
  32-bit pointers and unaligned access are not design blockers.
- One x86-only block clears flush-to-zero; it needs an ARM FPSCR equivalent.
- Hot paths use `_Thread_local`. API 24 uses emulated TLS, so each access is a
  function call.
- 64-bit atomics are used in the runtime, audio and perf code.
- `guest_mem_init` returns early if already set up, so a reused Android process
  would start with stale state.
- Savestate load allocates a 256 MiB scratch buffer: about 512 MiB committed.
- Both renderers request GL 3.3 Core. Functions load through
  `SDL_GL_GetProcAddress`. To change for ES: `noperspective`, `glClearDepth`,
  `glDepthRange`, `glDrawBuffer`, shader version and precision.
- Framebuffer copy-back uses `glReadPixels`, and the guest needs it.
- The software renderer works only headless.
- Input defaults are keyboard-only; controllers bind by raw joystick index.
- No `__ANDROID__` code. `executable_dir()` reads `/proc/self/exe`.
- Disc import (`launcher/disc_import.h`) and `launcher/run_flags.h` do not
  depend on wxWidgets and can be reused over JNI.

## Assumptions to confirm

- SDL 3.4.x supports API 24 `armeabi-v7a`, and NDK r27 LTS builds for it.
- The SDL thread has about a 1 MiB stack.
- The controller appears as a standard Android gamepad.
- Desktop GL through EGL works on the tablet. The driver log shows only ES 3.2
  [`verified-log`].

## Decisions

1. **Renderer:** port `CleanRenderer` and `gl_clt_targets.h` to GLES 3.2 behind
   `IMSA_GL_ES`, which also builds on desktop. Not Vulkan (shader math about 35%
   slower [`measured`], and a rewrite). Probe desktop GL once, as a diagnostic.
   Replace `noperspective` by writing `value * w` and multiplying by
   `gl_FragCoord.w`.
2. **Software renderer:** reference for comparing output, not a fallback.
3. **Native build:** plain CMake with the NDK toolchain writes `.so` files to
   `jniLibs`; Gradle only packages. Flags: `-mcpu=cortex-a15
   -mfpu=neon-vfpv4 -fsigned-char`, keeping `-ffp-contract=off
   -fno-fast-math`. Do not budget on NEON or fused multiply-add gains.
4. **Playable build:** only in a job using the `release` environment. The APK
   goes to a draft release, never `upload-artifact`. Public CI builds a stub
   APK. Scan the game APK for disc data.
5. **Game process:** separate (`android:process=":game"`), killed when
   `SDL_main` returns.
6. **Signing:** push or manual dispatch only, never `pull_request`. Decode the
   keystore to `$RUNNER_TEMP`, `zipalign`, `apksigner sign` (key password =
   store password), verify, delete.

## Phases

### P0: CI and 32-bit checks (no device)

- `android-ci.yml`: stub NDK cross-build, including the compile-check targets,
  with `-Wformat -Werror=format`.
- armhf cross-build of the unit tests under `qemu-arm`.
- ARM FPSCR block in `recomp_entry.c`.
- Add the K1 guide as `docs/android/k1-guidelines.md` and `k1-reference.md`
  (not over `AGENTS.md`; link from it). Add the lint as
  `tools/k1/k1_lint.py`, advisory (`--fail-on none`). Remove the local machine
  path from the reference first.
- With the disc (release environment): headless desktop run under
  `ulimit -s 1024`, and peak memory with `/usr/bin/time -v`.

**Exit:** jobs green; stack and memory numbers recorded.

### P1: Headless CPU benchmark on the tablet

Game-enabled `m2host` as a plain Android executable, dummy video and audio,
pushed with adb. Run `--fast-forward --frames N` in a race and log guest,
command-list and DSPP time, and memory.

**Exit:** steadily above 60 fps with clear headroom, peak under about 300 MiB.
If not, do the P5 CPU work before any UI work.

### P2: Signed stub APK and GLES renderer

- `android/` Gradle project (minSdk 24, `GameActivity` extends `SDLActivity`).
- Logs to logcat and file, Android paths, `SDL_main.h`, Back button trap.
- GLES port; CI runs `test_gl_backend_parity` on Mesa ES under xvfb.

**Exit:** APK installs; controller input logged; survives Home, Back, screen
off; GL version, extensions and refresh rate logged.

### P3: Playable APK

- Controller-friendly launcher activity: pick the ISO, verify and extract it
  (about 640 MB) into app storage.
- Defaults: render scale 2, no MSAA, swap interval 1, texture caches about
  48/32 MiB.
- `SDL_Gamepad` bindings: left stick steer, RT throttle, LT brake, bumpers
  shift, A confirm, B back, Start pause, Y view.
- FFmpeg LGPL cross-build for `armeabi-v7a`.

**Exit:** import on device, boot to menus with music and video, finish a race
at 60 Hz, saves persist.

### P4: Lifecycle

Pause guest, timers and audio in the background; evict caches on low memory;
rebuild the renderer on context loss; disable or rewrite savestate load.

**Exit:** 20-minute race, Home, Back, screen off, controller reconnect, low
memory all pass.

### P5: Performance, driven by profiles

Reduce TLS reads, compare `-marm` with Thumb, batch draws by program,
asynchronous readback.

## Risks, ranked

| Risk | Retire in |
| --- | --- |
| CPU throughput on 4x A15 at lowered clocks | P1 |
| Memory on 2 GB (low-memory killer) | P0, P1 |
| 1 MiB thread stacks | P0 |
| Emulated TLS cost | P1 |
| GLES correctness | P2 |
| Lifecycle and process reuse | P2, P4 |
| 32-bit bugs | P0 |
| Game code or data leaking from the public repo | P0 |
| SDL on API 24 and controller mapping | P2 |
| FFmpeg cross-build | P3 |
| Thermal throttling [`unverified`] | P4 |

## Open questions

1. Answered over adb: Shield Tablet K1, Android 7.0 (API 24), build matching the
   guide's measurements, `neon vfpv4 idiva idivt`, GLES 3.2, 2 GB RAM.
2. The private data repo, `release` environment and `GAME_DATA_TOKEN` were not
   found on 2026-12-17. P0's disc checks and P1 need them. Who sets them up?
3. Game APK in a draft release, or a private mirror repo?
4. App id and name? Does the keystore hold a single key?
5. Controller only, or touch too? Include shooter2d?
6. Should changes be shaped for an upstream pull request?
7. Publish the K1 measurement documents in this public repo?
