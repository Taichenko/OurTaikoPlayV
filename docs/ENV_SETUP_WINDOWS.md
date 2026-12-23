# Windows 纯 Native Vita 环境（2026-12-21 装好并验证）

## 装了什么

| 组件 | 位置 | 版本 |
|---|---|---|
| VitaSDK | `C:\Users\m1610\vitasdk`（`VITASDK` 用户环境变量已设） | 2026.08 / GCC 15.2 |
| vdpm + 包 | 同上，已装 `libvita2d`、`libvorbis`、`freetype`、`libpng`、`libjpeg-turbo`、`libogg`、`zlib`、`bzip2` | vdpm 0.1.3 |
| CMake | `C:\Users\m1610\Tools\cmake\bin`（便携版，已加入用户 PATH） | 4.5.2 |
| Rust | `C:\Users\m1610\.cargo\bin`，默认工具链 `nightly-x86_64-pc-windows-msvc`，已装 `rust-src` | 1.103.0-nightly |
| LiveArea 占位图 | `port\vita\sce_sys\`（生成 128/960×544/280×158 + template.xml） | — |

## 装的过程中踩到的 Windows 坑（脚本/配置里已处理）

1. **vdpm 的 PowerShell 引导脚本用了 `[IO.Path]::IsPathFullyQualified`**，Windows PowerShell 5.1（.NET Framework）没有这个方法 → 本地把 `C:\Users\m1610\vdpm\bootstrap-vitasdk.ps1` 里两处改成 `IsPathRooted`。
2. **Windows 自带 `tar.exe` 解 `.tar.bz2` 要外部 `bzip2`**，系统没有 → 临时把 Git 自带的 `bzip2.exe` + `msys-2.0.dll` 放进一个目录加进 PATH 才跑通引导。
3. **`vdpm pacman -S libpng` 解包失败**（`/cygdrive/c/...` 路径警告，`libpng.a` 没落盘）→ 用 Python `tarfile` 从 `vitasdk\var\cache\pacman\pkg\libpng-*.pkg.tar.xz` 手动解包修复。
4. **`rustup` 的 GNU 主机工具链（`x86_64-pc-windows-gnu`）编译出的 host 程序在本机直接 0xC0000005 崩溃** → 改用 `nightly-x86_64-pc-windows-msvc`（本机有 VS 2022 Community 的 `link.exe`）。
5. Rust 的 `std` 在 Vita 目标上缺 `pthread_*`/`fchown`/`mkfifo`/`symlink`/`readlink` 等符号 → 链接时加 `-lpthread` + `-Wl,--gc-sections` 可过（长期方案是加 `vita-newlib-shims` crate）。
6. `port/vita/src/main.cpp`：`sceAudioOutInit` 在当前 SDK 没声明（直接 `sceAudioOutOpenPort`）；`vita2d_pvf_draw_text` 签名多了 `float scale`；`-ffast-math-` 不是合法 GCC 选项；需要 `ScePvf_stub` / `SceGxm_stub`。

## 已验证

```powershell
# ① C++ 时序骨架 → VPK
cmake -S port/vita -B build/vita -G Ninja -DCMAKE_BUILD_TYPE=Release `
      -DCMAKE_TOOLCHAIN_FILE="$env:VITASDK/share/vita.toolchain.cmake"
cmake --build build/vita
# → build/vita/ourtaiko.vpk（157,753 B）

# ② Rust 判定核心 → Vita 静态库
cargo build -Z build-std=std,panic_abort --target=armv7-sony-vita-newlibeabihf --release
# → port/rust/target/armv7-sony-vita-newlibeabihf/release/libourtaiko_core.a
```

## 未解决：spike 打包时 `vita-elf-create` 崩溃

`port/spike` 的 C+`libourtaiko_core.a` 已经链接成 ELF（`build/spike/ourtaiko_spike`，10.7 MB），
但 `vita-elf-create` 以 `0xC0000374`（堆破坏）退出。gdb 回溯到
`sce-elf.c:1035` 的 `free(data)`——即函数走了某个 `FAILX` 失败分支后释放了已被写坏的数据。

对照实验（都在本机）：
- 纯 C + `vita-elf-create` → 成功；
- 只链接 Rust core + 最小 C 主程序（`ot_version` 一个调用）→ **成功**（`core.velf`）；
- Rust core + vita2d 的最小混合 → 成功；
- 完整 `port/spike`（用 `ot_load/ot_advance/ot_visible/...`）→ 失败；
- 去掉 debug 段、重命名长符号（>120 字符）都不能绕过。

结论：Tier 3 + Windows 的 `vita-elf-create` 在这款二进制上触发了工具 bug。
下一步二选一：① 把 `port/spike` 的 `.elf` 拿到 Linux/WSL 上用同一版本的 `vita-elf-create` 试一下（最省事）；
② 继续隔离（按调用的 FFI 函数逐个裁剪）找触发点。
