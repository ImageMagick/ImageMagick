# Copyright 1999 ImageMagick Studio LLC, a non-profit organization
# dedicated to making software imaging solutions freely available.
#
# You may not use this file except in compliance with the License.
# obtain a copy of the License at
#
#   https://imagemagick.org/license/
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.
#
#  Makefile for the ImageMagick validation suite.
TESTS_CPPFLAGS = $(AM_CPPFLAGS)

TESTS_CHECK_PGRMS = \
  tests/validate \
  tests/drawtest \
  tests/wandtest \
  tests/resize-filter-pixels \
  tests/guided-filter

tests_validate_SOURCES  = tests/validate.c tests/validate.h
tests_validate_CPPFLAGS = $(TESTS_CPPFLAGS)
tests_validate_LDFLAGS  = $(LDFLAGS)
tests_validate_LDADD    = $(MAGICKCORE_LIBS) $(MAGICKWAND_LIBS) $(MATH_LIBS)

tests_drawtest_SOURCES  = tests/drawtest.c
tests_drawtest_CPPFLAGS = $(TESTS_CPPFLAGS)
tests_drawtest_LDFLAGS  = $(LDFLAGS)
tests_drawtest_LDADD    = $(MAGICKCORE_LIBS) $(MAGICKWAND_LIBS)

tests_wandtest_SOURCES  = tests/wandtest.c
tests_wandtest_CPPFLAGS = $(TESTS_CPPFLAGS)
tests_wandtest_LDFLAGS  = $(LDFLAGS)
tests_wandtest_LDADD    = $(MAGICKCORE_LIBS) $(MAGICKWAND_LIBS)

tests_resize_filter_pixels_SOURCES = tests/resize-filter-pixels.c
tests_resize_filter_pixels_CPPFLAGS = $(TESTS_CPPFLAGS)
tests_resize_filter_pixels_LDFLAGS = $(LDFLAGS)
tests_resize_filter_pixels_LDADD = $(MAGICKCORE_LIBS) $(MATH_LIBS)

tests_guided_filter_SOURCES = tests/guided-filter.c
tests_guided_filter_CPPFLAGS = $(TESTS_CPPFLAGS)
tests_guided_filter_LDFLAGS = $(LDFLAGS)
tests_guided_filter_LDADD = $(MAGICKCORE_LIBS) $(MAGICKWAND_LIBS) $(MATH_LIBS)

TESTS_XFAIL_TESTS = 

TESTS_TESTS = \
  tests/cli-ase.tap \
  tests/cli-alpha-export.tap \
  tests/cli-bgr.tap \
  tests/cli-bmp.tap \
  tests/cli-colors.tap \
  tests/cli-colorspace.tap \
  tests/cli-compose-formulas.tap \
  tests/cli-distort.tap \
  tests/cli-djvu.tap \
  tests/cli-dpx.tap \
  tests/cli-encoder-stream.tap \
  tests/cli-exif.tap \
  tests/cli-exif-color.tap \
  tests/cli-exr.tap \
  tests/cli-fx.tap \
  tests/cli-gif.tap \
  tests/cli-gzip.tap \
  tests/cli-gray.tap \
  tests/cli-hdr.tap \
  tests/cli-heic.tap \
  tests/cli-icon.tap \
  tests/cli-jpeg.tap \
  tests/cli-mogrify.tap \
  tests/cli-morphology.tap \
  tests/cli-miff.tap \
  tests/cli-palm.tap \
  tests/cli-pam.tap \
  tests/cli-pcx.tap \
  tests/cli-pdb.tap \
  tests/cli-pict.tap \
  tests/cli-pipe.tap \
  tests/cli-pnm.tap \
  tests/cli-png.tap \
  tests/cli-policy.tap \
  tests/cli-property.tap \
  tests/cli-ps.tap \
  tests/cli-psd.tap \
  tests/cli-reader-blob-size.tap \
  tests/cli-reader-size-overflows.tap \
  tests/cli-svg.tap \
  tests/cli-retinex.tap \
  tests/cli-rla.tap \
  tests/cli-similarity.tap \
  tests/cli-sixel.tap \
  tests/cli-statistic.tap \
  tests/cli-sun.tap \
  tests/cli-tiff.tap \
  tests/cli-uhdr.tap \
  tests/cli-uhdr-encoder.tap \
  tests/cli-uhdr-resize-filter.tap \
  tests/cli-webp-animation.tap \
  tests/cli-webp.tap \
  tests/cli-xcf.tap \
  tests/cli-xmp.tap \
  tests/cli-video.tap \
  tests/validate-colorspace.tap \
  tests/validate-compare.tap \
  tests/validate-composite.tap \
  tests/validate-convert.tap \
  tests/validate-formats-disk.tap \
  tests/validate-formats-map.tap \
  tests/validate-formats-memory.tap \
  tests/validate-identify.tap \
  tests/validate-import.tap \
  tests/validate-magick.tap \
  tests/validate-montage.tap \
  tests/validate-stream.tap \
  tests/drawtest.tap \
  tests/guided-filter.tap \
  tests/resize-filter-pixels.tap \
  tests/wandtest.tap

TESTS_EXTRA_DIST = \
  tests/common.shi \
  tests/rose.pnm \
  tests/cli-uhdr-iptc.jpg \
  tests/input_svg_font_shorthand.svg \
  tests/input_svg_gradient_transform.svg \
  tests/input_svg_inline_style.svg \
  tests/input_256c.miff \
  tests/input_bilevel.miff \
  tests/input_gray.miff \
  tests/input_gray_opacity.xcf \
  tests/input_rgb_opacity.xcf \
  tests/input_truecolor.miff \
  tests/sequence.miff \
  tests/resize-filter-pixels.q16.txt \
  $(TESTS_TESTS)

TESTS_CLEANFILES = \
  tests/*_out.* \
  tests/resize-filter-pixels.out
