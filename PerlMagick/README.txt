PerlMagick
==========

INTRODUCTION
------------

PerlMagick is an object-oriented Perl interface to ImageMagick. Use it to
read, manipulate, or write an image or image sequence from within a Perl
script. This makes it well suited to web CGI scripts as well as to batch and
command-line tools.

Requirements:

    * ImageMagick 7.0.0 or later, including its development files (headers
      and libraries).
    * A working Perl installation.
    * A C compiler and the standard build tools (make, ExtUtils::MakeMaker).
      PerlMagick is compiled against your ImageMagick installation, so these
      are needed on every platform, including Windows.

Resources:

    * PerlMagick documentation:   https://imagemagick.org/perl-magick/
    * Help and discussion:        https://github.com/ImageMagick/ImageMagick/discussions
    * ImageMagick installation:   https://imagemagick.org/


INSTALLATION (UNIX, LINUX, macOS)
---------------------------------

PerlMagick is shipped inside the ImageMagick source distribution.

1. Unpack the ImageMagick distribution (adjust the file name to match the
   version you downloaded):

       tar xzf ImageMagick-7.1.2-0.tar.gz

2. Build and install ImageMagick itself by following the instructions in
   INSTALL-unix.txt.

3. Change to the PerlMagick directory inside the distribution:

       cd ImageMagick-7.1.2-0/PerlMagick

4. Check the LIBS and INC settings in Makefile.PL. ImageMagick's configure
   step normally fills these in for you; edit them only if they do not point
   to your installed MagickCore library and headers. If ImageMagick was
   built with JPEG, PNG, TIFF, or other delegate libraries, LIBS also needs
   library search paths (-L) for them.

   If a library is built as a shared library but is not installed in the
   system's default library search path, you may also need to add run-path
   information (usually -R or -Wl,-rpath) that matches the library search
   path, so the library can be found at run time.

5. Build, test, and install the dynamically loaded version of PerlMagick
   (the recommended method):

       perl Makefile.PL
       make
       make test
       make install

   See TESTING below for how to interpret test failures.

   On Unix you typically need root privileges for "make install". To avoid
   this, install into a directory you own, for example:

       perl Makefile.PL INSTALL_BASE=$HOME/perl5

   then add $HOME/perl5/lib/perl5 to your PERL5LIB environment variable.
   See the ExtUtils::MakeMaker(3) manual page for details.

You are now ready to use PerlMagick in your Perl scripts.


STATICALLY LINKED BUILDS (OPTIONAL)
-----------------------------------

Most users should use the dynamically loaded build above. If you need
PerlMagick linked statically into a Perl executable, you have two options.

Option 1: replace your existing "perl" executable. Use with caution: this
overwrites your current Perl interpreter.

    perl Makefile.PL
    make perl
    make -f Makefile.aperl inst_perl

Option 2: create a new interpreter with a different name (here,
"PerlMagick"), leaving your existing Perl untouched:

    perl Makefile.PL MAP_TARGET=PerlMagick
    make PerlMagick
    make -f Makefile.aperl inst_perl MAP_TARGET=PerlMagick

In both cases PerlMagick itself is linked statically; other libraries are
linked statically or dynamically according to your system linker's
defaults. See the ExtUtils::MakeMaker(3) manual page for more on building
Perl extensions.


INSTALLATION (WINDOWS)
----------------------

With Strawberry Perl (recommended):

1. Download the ImageMagick Windows binaries from
   https://imagemagick.org/download/#windows

2. Choose the dynamic (DLL) build. Your Perl and ImageMagick must both be
   32-bit or both be 64-bit; they cannot be mixed.

3. During installation, select the option to install the development files
   (libraries and headers).

4. Make sure ImageMagick's directory is in your PATH. The "magick" tool is
   used to detect your configuration.

5. You may also need the Visual C++ Redistributable Package. See the
   instructions on ImageMagick's binary release web page.

6. The ImageMagick Windows binaries may be built with 64-bit channel masks, in
   which case PerlMagick must be compiled as C++. Makefile.PL detects this from
   the installed headers and uses g++, included with Strawberry Perl, instead
   of gcc. To select the compiler yourself:

       perl Makefile.PL CC=g++ LD=g++

7. Install PerlMagick:

       cpan -i Image::Magick

   The Image::Magick version on CPAN should match your installed
   ImageMagick version. If the build fails, check this first.

With ActiveState or another Perl built with Visual C++, run the following
from the PerlMagick directory of the ImageMagick source distribution:

    perl Makefile.nt
    nmake install


TESTING
-------

Run the test suite after "make" and before "make install":

    make test

Some tests may fail if ImageMagick was built without the delegate
libraries for certain formats, such as JPEG, PNG, or TIFF. Such failures
usually mean that support for those formats is missing, not that the
build is broken.

To run a single test from the PerlMagick build directory, use "prove":

    prove -b -I. -v t/read.t

After installation, confirm that the module loads and check its version:

    perl -MImage::Magick -e 'print "$Image::Magick::VERSION\n"'

To run the PerlMagick demonstration scripts, from the PerlMagick directory:

    cd demo
    make


EXAMPLE SCRIPT
--------------

The following script reads three images, crops each of them, and writes the
result as a single animated GIF:

    #!/usr/bin/perl
    use strict;
    use warnings;
    use Image::Magick;

    my $image = Image::Magick->new;

    # Read three images into one image sequence.
    my $status = $image->Read("model.gif", "logo.gif", "rose.gif");
    warn "$status" if "$status";

    # Crop every image in the sequence to 100x100 pixels, starting at
    # an offset of (100,100).
    $status = $image->Crop(geometry => '100x100+100+100');
    warn "$status" if "$status";

    # Reset the virtual canvas left over from the crop (like +repage
    # on the command line).
    $image->Set(page => '0x0+0+0');

    # Write the sequence as a single animated GIF.
    $status = $image->Write("x.gif");
    warn "$status" if "$status";

Notes:

    * PerlMagick methods return an empty string on success and an error
      message on failure. Some methods, such as Read, also return a count
      in numeric context, so test the result as a string ("$status"), as
      shown above.
    * Methods operate on every image in the sequence, so the Crop call above
      affects all three images.
    * Writing a multi-image sequence to a format that supports animation
      (such as GIF) produces one animated file. Formats that do not support
      it typically write each image to its own file.


TROUBLESHOOTING
---------------

    * "Can't locate Image/Magick.pm": PerlMagick is not installed, or it was
      installed in a directory that is not in Perl's @INC path. If you
      installed into a private directory, add it to PERL5LIB.
    * Build errors about missing headers or libraries: check the LIBS and
      INC settings in Makefile.PL, and confirm that the ImageMagick
      development files are installed.
    * "error while loading shared libraries": the ImageMagick (or delegate)
      shared libraries are not in the system's library search path. Add
      their location to the run-path settings described in step 4 of the
      Unix installation, or to your system's library path configuration
      (for example, LD_LIBRARY_PATH or ldconfig on Linux).
    * Failures reading or writing certain formats: the required delegate
      library (JPEG, PNG, TIFF, and so on) was not available when
      ImageMagick was built. Rebuild ImageMagick with that library
      installed.
    * Version mismatch errors when loading the module: PerlMagick and the
      ImageMagick library it loads must come from the same release.
      Rebuild PerlMagick against your current ImageMagick.

If problems persist, ask for help at
https://github.com/ImageMagick/ImageMagick/discussions
