/*
  Copyright @ 1999 ImageMagick Studio LLC, a non-profit organization
  dedicated to making software imaging solutions freely available.

  You may not use this file except in compliance with the License.  You may
  obtain a copy of the License at

    https://imagemagick.org/license/

  Unless required by applicable law or agreed to in writing, software
  distributed under the License is distributed on an "AS IS" BASIS,
  WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
  See the License for the specific language governing permissions and
  limitations under the License.

  MagickCore image private methods.
*/
#ifndef MAGICKCORE_IMAGE_PRIVATE_H
#define MAGICKCORE_IMAGE_PRIVATE_H

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stddef.h>
#include "MagickCore/geometry.h"
#include "MagickCore/list.h"
#include "MagickCore/pixel-accessor.h"
#include "MagickCore/quantum-private.h"

#if defined(__cplusplus) || defined(c_plusplus)
extern "C" {
#endif

#define BackgroundColor  "#ffffff"  /* white */
#define BackgroundColorRGBA  QuantumRange,QuantumRange,QuantumRange,OpaqueAlpha
#define BorderColor  "#dfdfdf"  /* gray */
#define BorderColorRGBA  ScaleShortToQuantum(0xdfdf),\
  ScaleShortToQuantum(0xdfdf),ScaleShortToQuantum(0xdfdf),OpaqueAlpha
#define DefaultResolution  72.0
#define DefaultTileFrame  "15x15+3+3"
#define DefaultTileGeometry  "120x120+4+3>"
#define DefaultTileLabel  "%f\n%G\n%b"
#define ForegroundColor  "#000"  /* black */
#define ForegroundColorRGBA  0,0,0,OpaqueAlpha
#define LoadImagesTag  "Load/Images"
#define LoadImageTag  "Load/Image"
#define Magick2PI    6.28318530717958647692528676655900576839433879875020
#define MaxCommonTicksPerSecond  1000000UL  /* microseconds */
#define MagickAbsoluteValue(x)  ((x) < 0 ? -(x) : (x))
#define MagickPHI    1.61803398874989484820458683436563811772030917980576
#define MagickPI2    1.57079632679489661923132169163975144209858469968755
#define MagickPI     3.1415926535897932384626433832795028841971693993751058209749445923078164062
#define MagickSQ1_2  0.70710678118654752440084436210484903928483593768847
#define MagickSQ2    1.41421356237309504880168872420969807856967187537695
#define MagickSQ2PI  2.50662827463100024161235523934010416269302368164062
#define MAGICK_UCHAR_MAX  (UCHAR_MAX)
#define MAGICK_UINT_MAX  (UINT_MAX)
#define MAGICK_ULONG_MAX  (ULONG_MAX)
#define MAGICK_USHORT_MAX  (USHRT_MAX)
#define MatteColor  "#bdbdbd"  /* gray */
#define MatteColorRGBA  ScaleShortToQuantum(0xbdbd),\
  ScaleShortToQuantum(0xbdbd),ScaleShortToQuantum(0xbdbd),OpaqueAlpha
#define PSDensityGeometry  "72.0x72.0"
#define PSPageGeometry  "612x792"
#define SaveImagesTag  "Save/Images"
#define SaveImageTag  "Save/Image"
#define TransparentColor  "#00000000"  /* transparent black */
#define TransparentColorRGBA  (Quantum) 0,(Quantum) 0,(Quantum) 0,TransparentAlpha
#define UndefinedCompressionQuality  0UL
#define UndefinedTicksPerSecond  100L

#if !defined(MAGICK_INT_MAX)
#define MAGICK_INT_MAX  (INT_MAX)
#endif
#if !defined(MAGICK_INT_MIN)
#define MAGICK_INT_MIN  (INT_MIN)
#endif
#if !defined(IsNaN)
#define IsNaN(a)  ((a) != (a))
#endif

static inline int CastDoubleToInt(const double x)
{
  double
    value;

  if (IsNaN(x) != 0)
    {
      errno=ERANGE;
      return(0);
    }
  value=(x < 0.0) ? ceil(x) : floor(x);
  if (value < ((double) MAGICK_INT_MIN))
    {
      errno=ERANGE;
      return(MAGICK_INT_MIN);
    }
  if (value > ((double) MAGICK_INT_MAX))
    {
      errno=ERANGE;
      return(MAGICK_INT_MAX);
    }
  return((int) value);
}

static inline ptrdiff_t CastDoubleToPtrdiffT(const double x)
{
  double
    value;

  if (IsNaN(x) != 0)
    {
      errno=ERANGE;
      return(0);
    }
  value=(x < 0.0) ? ceil(x) : floor(x);
  if (value < ((double) MAGICK_PTRDIFF_MIN))
    {
      errno=ERANGE;
      return(MAGICK_PTRDIFF_MIN);
    }
  if (value >= ((double) MAGICK_PTRDIFF_MAX))
    {
      errno=ERANGE;
      return(MAGICK_PTRDIFF_MAX);
    }
  return((ptrdiff_t) value);
}

static inline size_t CastDoubleToSizeT(const double x)
{
  double
    value;

  if (IsNaN(x) != 0)
    {
      errno=ERANGE;
      return(0);
    }
  value=(x < 0.0) ? ceil(x) : floor(x);
  if (value < 0.0)
    {
      errno=ERANGE;
      return(0);
    }
  if (value >= ((double) MAGICK_SIZE_MAX))
    {
      errno=ERANGE;
      return(MAGICK_SIZE_MAX);
    }
  return((size_t) value);
}

static inline ssize_t CastDoubleToSsizeT(const double x)
{
  double
    value;

  if (IsNaN(x) != 0)
    {
      errno=ERANGE;
      return(0);
    }
  value=(x < 0.0) ? ceil(x) : floor(x);
  if (value < ((double) MAGICK_SSIZE_MIN))
    {
      errno=ERANGE;
      return((ssize_t) MAGICK_SSIZE_MIN);
    }
  if (value >= ((double) MAGICK_SSIZE_MAX))
    {
      errno=ERANGE;
      return((ssize_t) MAGICK_SSIZE_MAX);
    }
  return((ssize_t) value);
}

static inline unsigned char CastDoubleToUChar(const double x)
{
  double
    value;

  if (IsNaN(x) != 0)
    {
      errno=ERANGE;
      return(0);
    }
  value=(x < 0.0) ? ceil(x) : floor(x);
  if (value < 0.0)
    {
      errno=ERANGE;
      return(0);
    }
  if (value > ((double) MAGICK_UCHAR_MAX))
    {
      errno=ERANGE;
      return(MAGICK_UCHAR_MAX);
    }
  return((unsigned char) value);
}

static inline unsigned int CastDoubleToUInt(const double x)
{
  double
    value;

  if (IsNaN(x) != 0)
    {
      errno=ERANGE;
      return(0);
    }
  value=(x < 0.0) ? ceil(x) : floor(x);
  if (value < 0.0)
    {
      errno=ERANGE;
      return(0);
    }
  if (value > ((double) MAGICK_UINT_MAX))
    {
      errno=ERANGE;
      return(MAGICK_UINT_MAX);
    }
  return((unsigned int) value);
}

static inline unsigned short CastDoubleToUShort(const double x)
{
  double
    value;

  if (IsNaN(x) != 0)
    {
      errno=ERANGE;
      return(0);
    }
  value=(x < 0.0) ? ceil(x) : floor(x);
  if (value < 0.0)
    {
      errno=ERANGE;
      return(0);
    }
  if (value > ((double) MAGICK_USHORT_MAX))
    {
      errno=ERANGE;
      return(MAGICK_USHORT_MAX);
    }
  return((unsigned short) value);
}

static inline double DegreesToRadians(const double degrees)
{
  return((double) (MagickPI*degrees/180.0));
}

static inline MagickBooleanType IsValidFormatSpecifier(const char *start,
  const char *end)
{
  char
    specifier;

  size_t
    length;

  /*
    Is this a valid format specifier?
  */
  if ((start == (const char *) NULL) || (end == (const char *) NULL) ||
      (end <= start))
    return(MagickFalse);
  specifier=end[-1];
  length=(size_t) (end-start);
  if ((specifier != 'd') && (specifier != 'x') && (specifier != 'o'))
    return(MagickFalse);
  if (length > 8)
    return(MagickFalse);
  if ((length == 1) && (*start == specifier))
    return(MagickTrue);
  if (length >= 2)
    {
      size_t
        i = 0;

      if (*start == '0')
        {
          if ((length >= 3) && (start[1] == '0'))
            return(MagickFalse);
          i=1;
        }
      for ( ; i < (length-1); i++)
        if (isdigit((int) ((unsigned char) start[i])) == 0)
          return(MagickFalse);
      return(MagickTrue);
    }
  return(MagickFalse);
}

static inline double RadiansToDegrees(const double radians)
{
  return((double) (180.0*radians/MagickPI));
}

/*
  An image is displayed for delay/ticks_per_second seconds.  The tick rate
  varies by image format, never compare or add delays without considering it.
*/
static inline size_t GetImageTicksPerSecond(const Image *image)
{
  return(image->ticks_per_second > 0 ? (size_t) image->ticks_per_second :
    (size_t) UndefinedTicksPerSecond);
}

static inline double GetImageDelaySeconds(const Image *image)
{
  return((double) image->delay/(double) GetImageTicksPerSecond(image));
}

static inline size_t ScaleImageDelay(const Image *image,
  const size_t ticks_per_second)
{
  /*
    Image delay in units of the given tick rate, rounded to the nearest tick.
  */
  if (GetImageTicksPerSecond(image) == ticks_per_second)
    return(image->delay);
  return(CastDoubleToSizeT((double) image->delay*(double) ticks_per_second/
    (double) GetImageTicksPerSecond(image)+0.5));
}

static inline size_t GetTicksGreatestCommonDivisor(size_t x,size_t y)
{
  while (y != 0)
  {
    size_t
      remainder;

    remainder=x % y;
    x=y;
    y=remainder;
  }
  return(x == 0 ? 1 : x);
}

static inline size_t GetCommonTicksPerSecond(const Image *image,
  const size_t ticks_per_second)
{
  size_t
    scale,
    ticks;

  /*
    Smallest multiple of ticks_per_second that represents the image delay
    exactly.  Settle for microseconds, or the finer of the two rates, when that
    is unreasonably large.
  */
  ticks=GetImageTicksPerSecond(image);
  ticks/=GetTicksGreatestCommonDivisor(image->delay,ticks);
  scale=ticks/GetTicksGreatestCommonDivisor(ticks_per_second,ticks);
  if (scale == 1)
    return(ticks_per_second);
  if (ticks_per_second <= (MaxCommonTicksPerSecond/scale))
    return(scale*ticks_per_second);
  ticks=GetImageTicksPerSecond(image);
  if (ticks < ticks_per_second)
    ticks=ticks_per_second;
  return(ticks < MaxCommonTicksPerSecond ? MaxCommonTicksPerSecond : ticks);
}

static inline size_t GetImageListTicksPerSecond(const Image *images,
  const size_t maximum)
{
  const Image
    *next;

  size_t
    ticks_per_second;

  /*
    Tick rate for a format that has a single rate for the entire sequence: that
    of the first image unless a later delay requires a finer one.
  */
  ticks_per_second=GetImageTicksPerSecond(images);
  for (next=images; next != (Image *) NULL; next=GetNextImageInList(next))
    ticks_per_second=GetCommonTicksPerSecond(next,ticks_per_second);
  return(ticks_per_second > maximum ? (size_t) MaxCommonTicksPerSecond :
    ticks_per_second);
}

static inline void SetImageDelayFromGeometry(Image *image,
  const MagickStatusType flags,const GeometryInfo *geometry_info,
  const size_t default_ticks_per_second)
{
  double
    delay,
    ticks_per_second;

  /*
    Set the delay from ticks[xticks-per-second][<>].  The delays are compared
    in seconds, and the delay and its tick rate only change together.
  */
  delay=geometry_info->rho > 0.0 ? floor(geometry_info->rho+0.5) : 0.0;
  ticks_per_second=(double) default_ticks_per_second;
  if (((flags & SigmaValue) != 0) && (geometry_info->sigma >= 0.5))
    ticks_per_second=floor(geometry_info->sigma+0.5);
  if (((flags & GreaterValue) != 0) &&
      (GetImageDelaySeconds(image) <= (delay/ticks_per_second)))
    return;
  if (((flags & GreaterValue) == 0) && ((flags & LessValue) != 0) &&
      (GetImageDelaySeconds(image) >= (delay/ticks_per_second)))
    return;
  image->delay=CastDoubleToSizeT(delay);
  image->ticks_per_second=CastDoubleToSsizeT(ticks_per_second);
}

static inline unsigned char ScaleColor5to8(const unsigned int color)
{
  return((unsigned char) ((((color) & 0x1f) << 3) | (((color) & 0x1f) >> 2)));
}

static inline unsigned char ScaleColor6to8(const unsigned int color)
{
  return((unsigned char) ((((color) & 0x3f) << 2) | (((color) & 0x3f) >> 4)));
}

static inline unsigned int ScaleColor8to5(const unsigned char color)
{
  return((unsigned int) (((color) & ~0x07) >> 3));
}

static inline unsigned int ScaleColor8to6(const unsigned char color)
{
  return((unsigned int) (((color) & ~0x03) >> 2));
}

#if defined(__cplusplus) || defined(c_plusplus)
}
#endif

#endif
