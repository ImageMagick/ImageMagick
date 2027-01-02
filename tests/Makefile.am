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

tests_validate_SOURCES  = tests/validation/validate.c tests/validation/validate.h
tests_validate_CPPFLAGS = $(TESTS_CPPFLAGS)
tests_validate_LDFLAGS  = $(LDFLAGS)
tests_validate_LDADD    = $(MAGICKCORE_LIBS) $(MAGICKWAND_LIBS) $(MATH_LIBS)

tests_drawtest_SOURCES  = tests/api/drawtest.c
tests_drawtest_CPPFLAGS = $(TESTS_CPPFLAGS)
tests_drawtest_LDFLAGS  = $(LDFLAGS)
tests_drawtest_LDADD    = $(MAGICKCORE_LIBS) $(MAGICKWAND_LIBS)

tests_wandtest_SOURCES  = tests/api/wandtest.c
tests_wandtest_CPPFLAGS = $(TESTS_CPPFLAGS)
tests_wandtest_LDFLAGS  = $(LDFLAGS)
tests_wandtest_LDADD    = $(MAGICKCORE_LIBS) $(MAGICKWAND_LIBS)

tests_resize_filter_pixels_SOURCES = tests/api/resize-filter-pixels.c
tests_resize_filter_pixels_CPPFLAGS = $(TESTS_CPPFLAGS)
tests_resize_filter_pixels_LDFLAGS = $(LDFLAGS)
tests_resize_filter_pixels_LDADD = $(MAGICKCORE_LIBS) $(MATH_LIBS)

tests_guided_filter_SOURCES = tests/api/guided-filter.c
tests_guided_filter_CPPFLAGS = $(TESTS_CPPFLAGS)
tests_guided_filter_LDFLAGS = $(LDFLAGS)
tests_guided_filter_LDADD = $(MAGICKCORE_LIBS) $(MAGICKWAND_LIBS) $(MATH_LIBS)

TESTS_XFAIL_TESTS = 

TESTS_TESTS = \
  tests/api/drawtest.tap \
  tests/api/guided-filter.tap \
  tests/api/resize-filter-pixels.tap \
  tests/api/wandtest.tap \
  tests/cli/channel-layout.tap \
  tests/cli/encoder-stream.tap \
  tests/cli/fx.tap \
  tests/cli/gzip.tap \
  tests/cli/meta-channels.tap \
  tests/cli/mogrify.tap \
  tests/cli/pipe.tap \
  tests/cli/policy.tap \
  tests/cli/property.tap \
  tests/cli/reader-blob-size.tap \
  tests/cli/similarity.tap \
  tests/cli/coders/aai.tap \
  tests/cli/coders/ase.tap \
  tests/cli/coders/bgr.tap \
  tests/cli/coders/bmp.tap \
  tests/cli/coders/cmyk.tap \
  tests/cli/coders/dcm.tap \
  tests/cli/coders/dds.tap \
  tests/cli/coders/djvu.tap \
  tests/cli/coders/dpx.tap \
  tests/cli/coders/exr.tap \
  tests/cli/coders/fl32.tap \
  tests/cli/coders/gif.tap \
  tests/cli/coders/gray.tap \
  tests/cli/coders/hdr.tap \
  tests/cli/coders/heic.tap \
  tests/cli/coders/icon.tap \
  tests/cli/coders/ipl.tap \
  tests/cli/coders/jp2.tap \
  tests/cli/coders/jpeg.tap \
  tests/cli/coders/ktx2.tap \
  tests/cli/coders/mat.tap \
  tests/cli/coders/miff.tap \
  tests/cli/coders/mpc.tap \
  tests/cli/coders/palm.tap \
  tests/cli/coders/pam.tap \
  tests/cli/coders/pcx.tap \
  tests/cli/coders/pdb.tap \
  tests/cli/coders/pgx.tap \
  tests/cli/coders/pict.tap \
  tests/cli/coders/png.tap \
  tests/cli/coders/pnm.tap \
  tests/cli/coders/ps.tap \
  tests/cli/coders/psd.tap \
  tests/cli/coders/raw.tap \
  tests/cli/coders/rla.tap \
  tests/cli/coders/sct.tap \
  tests/cli/coders/sixel.tap \
  tests/cli/coders/sun.tap \
  tests/cli/coders/svg.tap \
  tests/cli/coders/tga.tap \
  tests/cli/coders/tiff.tap \
  tests/cli/coders/txt.tap \
  tests/cli/coders/uhdr.tap \
  tests/cli/coders/video.tap \
  tests/cli/coders/viff.tap \
  tests/cli/coders/webp.tap \
  tests/cli/coders/wpg.tap \
  tests/cli/coders/xcf.tap \
  tests/cli/coders/xwd.tap \
  tests/cli/coders/yaml.tap \
  tests/cli/options/alpha.tap \
  tests/cli/options/animation-timing.tap \
  tests/cli/options/auto-threshold.tap \
  tests/cli/options/cdl.tap \
  tests/cli/options/charcoal.tap \
  tests/cli/options/chop-splice.tap \
  tests/cli/options/coalesce.tap \
  tests/cli/options/color-units.tap \
  tests/cli/options/colorize.tap \
  tests/cli/options/colormap.tap \
  tests/cli/options/colors.tap \
  tests/cli/options/colorspace.tap \
  tests/cli/options/compose-formulas.tap \
  tests/cli/options/cycle.tap \
  tests/cli/options/direction.tap \
  tests/cli/options/distort.tap \
  tests/cli/options/draw-image.tap \
  tests/cli/options/evaluate.tap \
  tests/cli/options/features.tap \
  tests/cli/options/gamma.tap \
  tests/cli/options/gray-colors.tap \
  tests/cli/options/kuwahara.tap \
  tests/cli/options/limit.tap \
  tests/cli/options/linear-stretch.tap \
  tests/cli/options/mask.tap \
  tests/cli/options/mean-shift.tap \
  tests/cli/options/montage-tile.tap \
  tests/cli/options/morphology.tap \
  tests/cli/options/read-write.tap \
  tests/cli/options/regard-warnings.tap \
  tests/cli/options/region.tap \
  tests/cli/options/retinex.tap \
  tests/cli/options/sample.tap \
  tests/cli/options/sketch.tap \
  tests/cli/options/statistic.tap \
  tests/cli/options/stroke-dash.tap \
  tests/cli/options/transpose.tap \
  tests/cli/options/trim.tap \
  tests/cli/profiles/exif-color.tap \
  tests/cli/profiles/exif.tap \
  tests/cli/profiles/xmp.tap \
  tests/validation/validate-colorspace.tap \
  tests/validation/validate-compare.tap \
  tests/validation/validate-composite.tap \
  tests/validation/validate-convert.tap \
  tests/validation/validate-formats-disk.tap \
  tests/validation/validate-formats-map.tap \
  tests/validation/validate-formats-memory.tap \
  tests/validation/validate-identify.tap \
  tests/validation/validate-import.tap \
  tests/validation/validate-magick.tap \
  tests/validation/validate-montage.tap \
  tests/validation/validate-stream.tap

TESTS_EXTRA_DIST = \
  tests/common.shi \
  tests/input/rose.pnm \
  tests/input/cli-uhdr-iptc.jpg \
  tests/input/svg_font_shorthand.svg \
  tests/input/svg_gradient_transform.svg \
  tests/input/svg_inline_style.svg \
  tests/input/indexed.xcf \
  tests/input/256c.miff \
  tests/input/bilevel.miff \
  tests/input/cmyk.jp2 \
  tests/input/gray.miff \
  tests/input/gray_opacity.xcf \
  tests/input/layer_groups.psd \
  tests/input/layer_groups.xcf \
  tests/input/layer_mask.xcf \
  tests/input/layer_modes.xcf \
  tests/input/layer_offsets.xcf \
  tests/input/linear_float.xcf \
  tests/input/premultiplied_alpha.avif \
  tests/input/rgb_opacity.xcf \
  tests/input/truecolor.miff \
  tests/input/sequence.miff \
  tests/input/sketch.miff \
  tests/input/zlib_16bit.xcf \
  tests/input/resize-filter-pixels.q16.txt \
  $(TESTS_TESTS)

TESTS_CLEANFILES = \
  tests/*_out.* \
  tests/resize-filter-pixels.out
