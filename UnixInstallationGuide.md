# Installing ImageMagick from Source on Unix-Like Systems

ImageMagick builds from source on a wide variety of Unix and Unix-like operating systems, including Linux (Ubuntu, Debian, Fedora, RHEL, openSUSE), FreeBSD, macOS, and Windows (via MinGW/Cygwin/WSL). Compiling from source requires a standard C/C++ compiler (such as `gcc` or `clang`) and standard build tools (`make`), which are pre-installed or easily obtainable on virtually all modern Unix systems.

---

## 1. Download & Unpack

First, download the latest source distribution archive from the official ImageMagick repository:
* **Download URL:** `https://download.imagemagick.org/archive/ImageMagick.tar.gz`

You can download it directly via your terminal using `curl` or `wget`:

```bash
$ wget https://download.imagemagick.org/archive/ImageMagick.tar.gz
# OR
$ curl -O https://download.imagemagick.org/archive/ImageMagick.tar.gz
```

Next, unpack the compressed tarball and navigate into the extracted source directory (note that the version number in the directory name will match the release you downloaded):

```bash
$ tar xvzf ImageMagick.tar.gz
$ cd ImageMagick-7.1.1-*
```

Now that you have the ImageMagick source distribution unpacked, you are ready to configure the build environment.

---

## 2. Configure the Build

The `configure` script inspects your system environment to determine how ImageMagick can be compiled and installed. Specifically, it checks for:
* A working C and C++ compiler.
* The locations of standard system header files (e.g., `stdlib.h`).
* Available third-party **delegate libraries** that enable support for specific image formats (e.g., JPEG, PNG, TIFF, WebP, FreeType).

### Basic Configuration
If you are satisfied with the default configuration options and wish to build directly within the source directory, run:

```bash
$ ./configure
```

> **Tip:** Watch the `configure` script output carefully—especially the final summary lines—to verify that it detects all the compilers, features, and image format delegates you expect.

### Customizing Environment Variables
You can influence the compiler choice, optimization flags, and library search paths by passing environment variables directly to the `configure` command line:

* **`CC`**: Name or path of the C compiler to use (e.g., `gcc`, `clang`, or `cc -Xa`).
* **`CXX`**: Name or path of the C++ compiler to use (e.g., `g++` or `clang++`).
* **`CFLAGS`**: Compiler flags for C code (e.g., `-g -O2`).
* **`CXXFLAGS`**: Compiler flags for C++ code (e.g., `-g -O2`).
* **`CPPFLAGS`**: Preprocessor flags, primarily used to specify include paths for header files (e.g., `-I/usr/local/include`).
* **`LDFLAGS`**: Linker flags used to specify library search paths (e.g., `-L/usr/local/lib`). Systems that utilize a runtime library search path may require an additional argument so the dynamic linker can locate shared libraries at runtime:
  * **Solaris linker:** `-R/usr/local/lib`
  * **Linux (direct linker):** `-rpath /usr/local/lib`
  * **Linux (via `gcc`):** `-Wl,-rpath,/usr/local/lib`
* **`LIBS`**: Extra libraries required during the linking phase (e.g., `-lposix` or `-L/usr/local/lib -lcustom`).

#### Example Custom Command
```bash
$ ./configure CC=c99 CFLAGS="-O2" LIBS="-lposix"
```

> **Important:** Any variable requiring a directory path (such as `CPPFLAGS` or `LDFLAGS`) **must** specify an absolute path rather than a relative path.

If `configure` fails to automatically locate X11 Window System header and library files, you can specify them explicitly:
```bash
$ ./configure --x-includes=/path/to/include --x-libraries=/path/to/lib
```

---

## 3. ImageMagick Configuration Options

The `configure` script provides numerous ImageMagick-specific flags. To view a complete, up-to-date list of all flags supported by your version, run:

```bash
$ ./configure --help
```

### Understanding Features vs. Packages
ImageMagick flags fall into two categories:
1. **Features (`--enable-FEATURE` / `--disable-FEATURE`)**: Toggles internal code already built into ImageMagick. Using `--disable-something` is equivalent to `--enable-something=no`.
2. **Packages (`--with-PACKAGE` / `--without-PACKAGE`)**: Instructs `configure` to search for external third-party libraries (delegates). If the headers and compiled libraries are found, support is compiled in. Using `--without-something` is equivalent to `--with-something=no`.

By default, **most features are disabled** and **all detected packages are enabled**. Typically, you only need to disable a package if an installed library on your system is outdated, broken, or compiled with incompatible flags.

---

### Optional Build Features

* **`--enable-shared`** *(Recommended)*
  Builds shared libraries (`.so`, `.dylib`, `.dll`) and enables support for dynamically loading coder and filter modules. Shared libraries allow multiple programs to share common code, drastically reducing binary sizes. Furthermore, shared libraries are **required** if you want your existing Perl interpreter to dynamically load `PerlMagick`; otherwise, a separate, statically linked Perl binary must be built and installed.
  * *Delegate Dependency Note:* If ImageMagick is built statically (the default when `--enable-shared` is omitted), delegate libraries can be either static (`.a`) or shared. However, if ImageMagick is built using `--enable-shared`, **all delegate libraries must also be built as shared libraries** using Position Independent Code (e.g., compiled with `-fPIC` in `gcc`).

* **`--disable-static`**
  Prevents the building of static archive libraries (`.a`). If you are building shared libraries (`--enable-shared`), static archives are usually unnecessary and skipping them speeds up compilation. 
  * *When to keep static libraries:* 1) They are often easier to debug; 2) Resulting binaries have no external runtime dependencies (like `libMagickCore.so`); 3) Recompiling third-party delegates with `-fPIC` can require extra effort; 4) Your target platform does not support shared libraries.

* **`--disable-installed`** *(Default: enabled)*
  Disables configuring ImageMagick to run from a fixed, system-wide installation directory tree. By default, hard-coded installation paths are compiled into the binaries for maximum security and reliability. Passing `--disable-installed` configures ImageMagick to locate its configuration and coder files relative to the executable's location (or via the `MAGICK_HOME` environment variable). This is ideal for portable or relocatable binary distributions.

* **`--disable-openmp`** *(Default: enabled)*
  Disables OpenMP multi-processing support. Many computationally intensive ImageMagick algorithms (such as convolution and resizing) achieve substantial speedups on multi-core processors when OpenMP is enabled. Disable this only if you encounter threading conflicts with an application embedding ImageMagick (such as certain Apache/PHP configurations).

* **`--disable-largefile`** *(Default: enabled if supported by OS)*
  Disables support for 64-bit file offsets. By default, ImageMagick supports files larger than 2 GB on 32-bit architectures. Disabling this may occasionally be necessary if linking against legacy 32-bit applications that were not compiled with large-file support flags.

* **Debugging & Profiling Flags** *(All disabled by default)*:
  * `--enable-ccmalloc`: Enables `ccmalloc` memory debugging support.
  * `--enable-prof`: Enables standard `prof` profiling support.
  * `--enable-gprof`: Enables GNU `gprof` profiling support.
  * `--enable-gcov`: Enables GNU `gcov` code coverage analysis.

---

### Quantum Depth & Memory Configuration

* **`--with-quantum-depth=BITS`** *(Default: `16`)*
  Sets the bit-depth of a single pixel quantum (the size of each individual Red, Green, Blue, and Alpha channel). Supported values are `8`, `16`, or `32`.
  * **8-bit (`Q8`)**: Matches standard computer displays. Fastest execution and lowest memory footprint, but may introduce banding during heavy color manipulation.
  * **16-bit (`Q16`, Recommended)**: Preserves high color fidelity and supports 16-bit-per-channel image formats (such as raw camera files and high-end TIFF/PNGs).
  * **32-bit (`Q32`)**: Ultra-high precision for scientific or specialized visual effects pipelines.

  Each quantum step supports $256$ times ($2^8$) as many discrete values as the previous level:

  | Quantum Depth | Valid Value Range (Decimal) | Valid Value Range (Hexadecimal) |
  | :--- | :--- | :--- |
  | **8-bit (Q8)** | `0` – `255` | `00` – `FF` |
  | **16-bit (Q16)** | `0` – `65535` | `0000` – `FFFF` |
  | **32-bit (Q32)** | `0` – `4294967295` | `00000000` – `FFFFFFFF` |

  **Performance & Memory Impact:** Higher quantum depths require more RAM and CPU cycles. For instance, `Q16` typically runs 15% to 50% slower and consumes twice as much memory as `Q8`. Because image processing often holds multiple copies of an image in memory simultaneously, you can estimate the virtual memory required for a single image using the formula:

  $$\text{Memory (Bytes)} = \frac{5 \times \text{Quantum Depth} \times \text{Rows} \times \text{Columns}}{8}$$

  For a standard $1024 \times 768$ image, approximate memory consumption per image is:

  | Quantum Depth | Approximate Virtual Memory |
  | :--- | :--- |
  | **8-bit (Q8)** | ~3 MB |
  | **16-bit (Q16)** | ~8 MB |
  | **32-bit (Q32)** | ~15 MB |

* **`--enable-hdri`** *(Default: enabled in IMv7; optional in IMv6)*
  Enables High Dynamic Range Imaging (HDRI), storing pixel components as floating-point values rather than integers. This prevents value clipping during intermediate processing steps and accurately represents extreme intensity ranges.

* **`--with-cache=THRESHOLD`** *(Defaults to available system RAM)*
  Sets the pixel cache heap memory threshold (in megabytes). Once image data exceeds this threshold in RAM, ImageMagick automatically spills raw pixel data to memory-mapped temporary files on disk.

---

### Optional Packages & System Integrations

* **`--without-modules`**
  Disables building image coders and filters as dynamically loadable modules. When enabled (requires `--enable-shared`), modules are installed under `[prefix]/lib/ImageMagick-X.X.X/modules-QN/` (where `N` is `8`, `16`, or `32`). Note: If you specify both `--enable-shared` and `--disable-modules`, the dynamic module loader remains active (allowing you to drop in third-party plugins later), while ImageMagick's built-in coders are compiled directly into the core library.

* **`--without-threads`**
  Disables POSIX multi-threading support inside the ImageMagick library.

* **`--with-frozenpaths`**
  Hard-codes the full filesystem paths of external delegate executables (such as `gs` or `ffmpeg`) into `delegates.xml` based on what `configure` finds. Useful in server environments where end-users have restricted or differing `PATH` variables.

* **`--without-magick-plus-plus`**
  Disables building `Magick++`, the C++ API wrapper for ImageMagick. Requires a modern C++ compiler (`CXX`).

* **`--with-package-release-name=NAME`**
  Encodes a custom release string into the shared library filenames (via libtool's `-release` flag).

* **`--enable-osx-universal-binary`**
  Builds a multi-architecture universal binary on macOS (e.g., `x86_64` and `arm64`).

* **`--with-share-path=DIR`**
  Specifies an alternate path for architecture-independent data files (defaults to `[prefix]/share/ImageMagick`).

* **`--with-libstdc=DIR`**
  Specifies the directory containing `libstdc++` when using GNU C++.

#### PerlMagick Options
* **`--without-perl`**: Disables automatic compilation and installation of `PerlMagick` during the main `make` step. (You can still build it manually later from the `PerlMagick/` subdirectory).
* **`--with-perl=/path/to/perl`**: Specifies a particular Perl binary if the default `perl` in your `PATH` is not Perl 5 or is not the interpreter you wish to target.
* **`--with-perl-options=OPTIONS`**: Passes extra arguments to `Makefile.PL`. By default, `PerlMagick` installs into your Perl interpreter's `PREFIX`, which may require root permissions if Perl is system-managed. To install `PerlMagick` into a custom directory, use:
  `--with-perl-options="PREFIX=/custom/path"` (Other valid `MakeMaker` options include `LIB`, `LIBPERL_A`, `LINKTYPE`, and `OPTIMIZE`).

#### Font & Display Options
* **`--with-fontpath=DIR`**: Prepends a custom directory to ImageMagick's default font search path.
* **`--with-gs-font-dir=DIR`**: Specifies the directory containing Ghostscript PostScript Type 1 font files (e.g., `n022003l.pfb`) for rendering via FreeType. Usually auto-detected at `${prefix}/share/ghostscript/fonts`.
* **`--with-windows-font-dir=DIR`**: Specifies a directory containing Microsoft TrueType fonts on non-Windows systems.
* **`--without-x`**: Disables X11 Window System support. Graphical sub-commands (`display`, `animate`, and `import`) will not be built, and X11 fonts will be unavailable (use TrueType or PostScript fonts instead).

#### Image Format & Compression Delegates
Disable or enable specific format libraries using these flags:
* **Compression:** `--without-bzlib`, `--without-lzma`, `--without-zlib`
* **Raster Formats:** `--without-jbig`, `--without-jpeg`, `--without-jp2` (JPEG 2000), `--without-png`, `--without-tiff`, `--without-webp`, `--with-fpx` (FlashPIX)
* **Vector & Document Formats:** `--without-dps` (Display PostScript), `--with-gslib` (Ghostscript library), `--without-wmf` (Windows Metafile), `--without-xml`
* **Typography & Color Management:** `--without-freetype` (TrueType), `--without-lcms` (LittleCMS v1), `--without-lcms2` (LittleCMS v2)

---

### Troubleshooting Configuration Failures

The `configure` script validates headers and libraries by compiling tiny test programs using your specified `CC`, `CFLAGS`, `CPPFLAGS`, and `LDFLAGS`. All test results and compiler outputs are recorded in **`config.log`**.

> **Note:** Seeing compiler errors inside `config.log` is completely normal! The script deliberately probes for optional features and platform-specific headers by testing whether they fail. An error in `config.log` is only a concern if a test failed for a library you know is installed.

**Common Causes of `configure` Failures:**
1. A delegate header file is not in the compiler's include path (fix via `CPPFLAGS="-I/path/to/include"`).
2. A delegate library is not in the linker's search or runtime path (fix via `LDFLAGS="-L/path/to/lib -Wl,-rpath,/path/to/lib"`).
3. An installed delegate library is too old and lacks a required symbol/function.
4. Your compiler toolchain or environment variables are misconfigured.

If you suspect an actual bug in the `configure` script, report it on the [ImageMagick Discussions/Support Forum](https://github.com/ImageMagick/ImageMagick/discussions). Include your OS details (`uname -a`), your compiler version (`gcc --version` or `clang --version`), the `configure` output, and the relevant failure snippet from `config.log`.

---

## 4. Build & Install

Once `configure` completes without critical errors, compile ImageMagick using `make` (you can pass `-j$(nproc)` on Linux or `-j$(sysctl -n hw.ncpu)` on macOS to speed up compilation across multiple CPU cores):

```bash
$ make -j4
```

### Standard `make` Targets
* **`make`**: Compiles the ImageMagick libraries and command-line utilities.
* **`sudo make install`**: Installs the compiled binaries, libraries, headers, and documentation onto your system.
* **`make check`**: Runs the automated test suite against your installation (must be run *after* `make install`). Note that Ghostscript (`gs`) must be installed for EPS, PS, and PDF tests to pass.
* **`make clean`**: Removes compiled object files and binaries from the build directory while preserving your `./configure` settings.
* **`make distclean`**: Removes all files generated by both `./configure` and `make`, returning the source tree to its original state.
* **`make uninstall`**: Removes all files installed by `make install` (note: Perl no longer supports an automated `uninstall` target for `PerlMagick`).

### Installation Directories
Install ImageMagick onto your system:

```bash
$ sudo make install
```

By default, files are installed under `/usr/local`:
* **Binaries:** `/usr/local/bin`
* **Libraries:** `/usr/local/lib`
* **Header files:** `/usr/local/include`
* **Documentation & config:** `/usr/local/share`

To install to a custom directory (for example, if you lack `root` privileges or want to isolate the build), pass `--prefix=/path/to/install` during the `./configure` step.

---

## 5. Verify the Installation

Ensure your installation's `bin` directory (e.g., `/usr/local/bin`) is included in your `PATH`, then run the following verification commands:

1. **Check the build configuration and active delegates:**
   ```bash
   $ magick -list configure
   # (Or on older IMv6 setups: identify -list configure)
   ```

2. **List all supported image formats and read/write modes:**
   ```bash
   $ magick -list format
   ```

3. **Test X11 GUI display (if built with X11 support):**
   ```bash
   $ magick display
   ```
   This should open the ImageMagick logo on your X11 display.

4. **Run the full test suite:**
   ```bash
   $ make check
   ```
   *(Note: Minor test discrepancies can occasionally occur due to differences in CPU architecture, compiler optimizations, or third-party delegate versions compared to the developers' reference environment.)*

---

## 6. Platform-Specific Build Instructions

### Building an RPM on Linux (RHEL / Fedora / CentOS)
1. Download `ImageMagick.src.rpm` from the official ImageMagick archive or mirror and verify its SHA-256 checksum.
2. Rebuild the source RPM into binary RPM packages:
   ```bash
   $ rpmbuild --rebuild ImageMagick.src.rpm
   ```
3. Locate the generated packages in your `~/rpmbuild/RPMS/` directory and install them:
   ```bash
   $ sudo rpm -ivh ~/rpmbuild/RPMS/x86_64/ImageMagick-7.1.1-*.rpm
   ```

### Building on Windows with MinGW
While you can compile delegate libraries from source, pre-compiled packages are readily available via MSYS2 or GnuWin32. Ensure you install the **development headers** alongside the binaries for formats like JPEG, PNG, and TIFF.

```bash
$ tar xvjf ImageMagick-7.1.1-*.tar.bz2
$ cd ImageMagick-7.1.1-*
$ export CPPFLAGS="-Ic:/Progra~1/GnuWin32/include"
$ export LDFLAGS="-Lc:/Progra~1/GnuWin32/lib"
$ ./configure --without-perl
$ make
$ make install
```

---

## 7. Troubleshooting Common Post-Build Issues

### Missing Dependency Tracking Files (`.deps/source.PLO`)
If `make` fails with errors complaining about missing `.deps` files, re-run configuration with dependency tracking disabled:
```bash
$ ./configure --disable-dependency-tracking
```

### Unresolved Symbols During Linking
If linking fails due to unresolved symbols in third-party libraries, explicitly supply both the library path (`-L`) and runtime path (`-R` or `-Wl,-rpath`):
```bash
$ ./configure LDFLAGS="-L/usr/local/lib -Wl,-rpath,/usr/local/lib"
```

### Shared Library Not Found at Runtime (`libMagickCore.so`)
If running `magick` produces an error stating that `libMagickCore` or `libMagickWand` cannot be opened, update your system's dynamic linker cache:
```bash
$ sudo /sbin/ldconfig /usr/local/lib
```
To inspect which shared libraries the executable is linking against on Linux or Solaris, run:
```bash
$ ldd $(which magick)
```

### Missing Format Support (`no decode/encode delegate for this image format`)
If you encounter warnings such as:
```text
no decode delegate for this image format `JPEG'
no encode delegate for this image format `JPEG'
```
This means the required third-party library or its development headers (`-devel` or `-dev` package) were missing when `./configure` was executed.

**How to fix:**
1. Install both the runtime library and the development headers using your system's package manager:
   * **Debian / Ubuntu:** `sudo apt-get install libjpeg-dev`
   * **RHEL / Fedora / CentOS:** `sudo dnf install libjpeg-turbo-devel` (or `yum install libjpeg-devel`)
   * **openSUSE:** `sudo zypper install libjpeg8-devel`
2. Re-run `./configure`, `make`, and `sudo make install` in your ImageMagick source directory.
3. Verify that the format now appears with `rw-` (read/write) permissions:
   ```bash
   $ magick -list format | grep -i jpeg
   ```

### `PerlMagick` Linking Errors (`libperl.a not found`)
If `PerlMagick` fails to link because a static `libperl.a` archive cannot be located on your system, reconfigure ImageMagick to build shared libraries and loadable modules:
```bash
$ ./configure --enable-shared --with-modules
```