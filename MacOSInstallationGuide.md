# Installing ImageMagick on macOS

ImageMagick runs natively on macOS across both **Apple Silicon (`arm64`)** and **Intel (`x86_64`)** architectures. You can install ImageMagick on macOS using one of three approaches:

1. **Homebrew** *(Recommended)* — The fastest and easiest way to install a pre-compiled, feature-rich build.

2. **MacPorts** — A robust package manager alternative for macOS.

3. **Compiling from Source** — Ideal if you need custom `configure` flags, specific quantum depths, or non-standard installation prefixes.

## 1. Prerequisites: Xcode Command Line Tools

Before installing ImageMagick or any package manager on macOS, you must install Apple's **Xcode Command Line Tools**, which provide essential compilers (`clang`), `make`, and system headers.

1. Open the **Terminal** app (`Applications > Utilities > Terminal.app`).

2. Run the following command:

   ```bash
   xcode-select --install
   ```

3. Click **Install** in the pop-up dialog and accept the license agreement.

> **Note:** Full **Xcode** from the Mac App Store is *not* required unless you plan to build macOS/iOS GUI apps or need the full macOS SDK GUI tools; the standalone Command Line Tools package is sufficient for ImageMagick.

## 2. Method 1: Install via Homebrew (Recommended)

[Homebrew](https://brew.sh) is the most popular package manager for macOS and provides an up-to-date ImageMagick 7 formula pre-configured with most common delegate libraries (including JPEG, PNG, TIFF, WebP, HEIC, FreeType, LittleCMS, and HDRI support).

### Step 1: Install Homebrew

If you do not already have Homebrew installed, visit <https://brew.sh> or run the official installation script in Terminal:

```bash
/bin/bash -c "$(curl -fsSL https://raw.githubusercontent.com/Homebrew/install/HEAD/install.sh)"
```

*(Follow the on-screen instructions at the end of the installation to add Homebrew to your shell `PATH`—`/opt/homebrew/bin` on Apple Silicon Macs or `/usr/local/bin` on Intel Macs.)*

### Step 2: Install ImageMagick

Install the latest stable release of ImageMagick:

```bash
brew install imagemagick
```

*(Note: If a legacy workflow specifically requires ImageMagick 6, you can install it side-by-side via `brew install imagemagick@6`.)*

### Step 3: Verify the Installation

Confirm that ImageMagick is installed and check its supported features and delegates:

```bash
magick -version
magick -list format
```

### Customizing Homebrew Builds & Troubleshooting

* **Customizing Build Options:** Unlike older versions of Homebrew, modern `brew install` no longer accepts inline `--with-*` flags. If you need to customize compilation flags (such as disabling HDRI or changing quantum depth), inspect and modify the formula locally:

  ```bash
  brew edit imagemagick
  brew reinstall --build-from-source imagemagick
  ```

* **Troubleshooting Homebrew:** If you encounter permission issues, broken symlinks, or missing dependencies, run Homebrew's built-in diagnostic tool and follow its recommendations:

  ```bash
  brew doctor
  ```

## 3. Method 2: Install via MacPorts (Alternative)

If you prefer [MacPorts](https://www.macports.org/) over Homebrew, you can install ImageMagick directly as a managed port without compiling it manually:

1. Download and install the MacPorts `.pkg` installer for your macOS version from <https://www.macports.org/install.php>.

2. Update your ports tree and install ImageMagick:

   ```bash
   sudo port selfupdate
   sudo port install ImageMagick
   ```

*(By default, MacPorts installs binaries into `/opt/local/bin`.)*

## 4. Method 3: Compile from Source

*(Skip this section if you already installed ImageMagick using Method 1 or Method 2.)*

Compiling ImageMagick from source gives you complete control over compiler optimizations, quantum depth, and optional delegate libraries.

### Step 1: Install Delegate Libraries

Before running `./configure`, install the third-party image and font delegate libraries you want ImageMagick to support. You can install these using either **MacPorts** or **Homebrew**:

* **Option A: Using MacPorts** (installs headers and libraries into `/opt/local`):

  ```bash
  sudo port -v install freetype
  sudo port -v install librsvg
  sudo port -v install graphviz +gs +wmf +jbig +jpeg2 +lcms
  sudo port install jpeg libpng tiff webp
  ```

* **Option B: Using Homebrew** (installs headers and libraries into `/opt/homebrew` on Apple Silicon or `/usr/local` on Intel):

  ```bash
  brew install jpeg libpng libtiff webp freetype little-cms2 librsvg ghostscript
  ```

### Step 2: Download & Unpack the Source Archive

Download the latest ImageMagick source distribution from <https://imagemagick.org/archive/>, verify its SHA-256 checksum, and unpack it:

```bash
curl -O https://download.imagemagick.org/archive/ImageMagick.tar.gz
tar xvzf ImageMagick.tar.gz
cd ImageMagick-7.*
```

### Step 3: Configure the Build

Configure ImageMagick while pointing `CPPFLAGS` and `LDFLAGS` to the directory where your package manager installed the delegate headers and libraries:

* **If your delegates were installed via MacPorts (`/opt/local`):**

  ```bash
  ./configure --prefix=/opt/local \
    CPPFLAGS="-I/opt/local/include" \
    LDFLAGS="-L/opt/local/lib" \
    --with-quantum-depth=16 \
    --disable-dependency-tracking \
    --without-perl
  ```

* **If your delegates were installed via Homebrew on Apple Silicon (`/opt/homebrew`):**

  ```bash
  ./configure --prefix=/usr/local \
    CPPFLAGS="-I/opt/homebrew/include" \
    LDFLAGS="-L/opt/homebrew/lib" \
    --with-quantum-depth=16 \
    --disable-dependency-tracking \
    --without-perl
  ```

*(Note: On Intel Macs using Homebrew, replace `/opt/homebrew` with `/usr/local`. If you wish to build a universal macOS binary supporting both `arm64` and `x86_64`, ensure universal delegates are installed and pass `--enable-osx-universal-binary`.)*

### Step 4: Compile & Install

Compile ImageMagick using all available CPU cores and install it onto your system:

```bash
make -j$(sysctl -n hw.ncpu)
sudo make install
```

### Step 5: Verify Your Source Installation

Ensure your installation's `bin` directory (e.g., `/opt/local/bin` or `/usr/local/bin`) is in your `PATH`, then verify that ImageMagick detects its configuration, fonts, and image formats:

```bash
magick -version
magick -list configure
magick -list font
```

## 5. Troubleshooting Common macOS Issues

* **`command not found: magick` (or `brew` / `port`):**
  Ensure your package manager or custom `--prefix` `bin` directory is exported in your shell profile (`~/.zshrc` on modern macOS). For example, on Apple Silicon with Homebrew:

  ```bash
  echo 'eval "$(/opt/homebrew/bin/brew shellenv)"' >> ~/.zshrc
  source ~/.zshrc
  ```

* **Missing Image Delegates After Compiling from Source:**
  If `magick -list format` does not show formats like `JPEG`, `PNG`, or `SVG`, `configure` could not locate your delegate headers or libraries. Verify that `CPPFLAGS` (`-I...`) and `LDFLAGS` (`-L...`) point to the exact directory where your delegate libraries reside, check `config.log` for details, and re-run `./configure`, `make`, and `sudo make install`.

* **X11 Display Commands (`magick display` / `magick animate`) Not Working:**
  macOS no longer includes an X11 server natively. If you need to use ImageMagick's X11 GUI tools, install [XQuartz](https://www.xquartz.org/) and log out and back in before running `magick display`.