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

  MagickCore private string methods.
*/
#ifndef MAGICKCORE_STRING_PRIVATE_H
#define MAGICKCORE_STRING_PRIVATE_H

#include <ctype.h>
#include <limits.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "MagickCore/locale_.h"
#include "MagickCore/string_.h"

#if defined(__cplusplus) || defined(c_plusplus)
extern "C" {
#endif

#define MagickOffsetTypeMax  ((MagickOffsetType) (MagickULLConstant(~0) >> 1))
#define MagickOffsetTypeMin  (-MagickOffsetTypeMax-1)

static inline int MagickSscanf(const char *buffer,const char *format,...)
{
  int
    ret;

  va_list
    args;

  /*
    Custom implementation so we can use sscanf without defining
    _CRT_SECURE_NO_WARNINGS.
  */
  if ((buffer == (const char *) NULL) || (format == (const char *) NULL))
    return(EOF);
  va_start(args,format);
#if defined(_MSC_VER)
  #pragma warning(push)
  #pragma warning(disable:4996)
#endif
  ret=vsscanf(buffer,format,args);
#if defined(_MSC_VER)
  #pragma warning(pop)
#endif
  va_end(args);
  return(ret);
}

static inline double SiPrefixToDoubleInterval(const char *string,
  const double interval)
{
  char
    *q;

  double
    value;

  if (string == (const char *) NULL)
    return(0.0);
  q=(char *) NULL;
  value=InterpretSiPrefixValue(string,&q);
  if ((q != (char *) NULL) && (*q == '%'))
    value*=interval/100.0;
  return(value);
}

static inline double StringToDouble(const char *magick_restrict string,
  char *magick_restrict *sentinel)
{
  return(InterpretLocaleValue(string,sentinel));
}

static inline float StringToFloat(const char *magick_restrict string,
  char *magick_restrict *sentinel)
{
  return((float) InterpretLocaleValue(string,sentinel));
}

static inline const char *StringLocateSubstring(const char *haystack,
  const char *needle)
{
  if ((haystack == (const char *) NULL) || (needle == (const char *) NULL))
    return((const char *) NULL);
#if defined(MAGICKCORE_HAVE_STRCASESTR)
  return(strcasestr(haystack,needle));
#else
  {
    size_t
      i,
      length_haystack,
      length_needle;

    length_needle=strlen(needle);
    if (length_needle == 0)
      return(haystack);
    length_haystack=strlen(haystack);
    /*
      Guard against size_t underflow when needle is longer than haystack.
    */
    if (length_needle > length_haystack)
      return((const char *) NULL);
    for (i=0; i <= (length_haystack-length_needle); i++)
    {
      size_t
        j;

      for (j=0; j < length_needle; j++)
        if (toupper((int) ((unsigned char) haystack[i+j])) !=
            toupper((int) ((unsigned char) needle[j])))
          break;
      if (j == length_needle)
        return(haystack+i);
    }
    return((const char *) NULL);
  }
#endif
}

static inline double StringToDoubleInterval(const char *string,
  const double interval)
{
  char
    *q;

  double
    value;

  if (string == (const char *) NULL)
    return(0.0);
  q=(char *) NULL;
  value=InterpretLocaleValue(string,&q);
  if ((q != (char *) NULL) && (*q == '%'))
    value*=interval/100.0;
  return(value);
}

static inline int StringToInteger(const char *magick_restrict value)
{
  long
    result;

  if (value == (const char *) NULL)
    return(0);
  result=strtol(value,(char **) NULL,10);
#if LONG_MAX > INT_MAX
  /*
    Clamp rather than silently truncate when long is wider than int.
  */
  if (result > (long) INT_MAX)
    return(INT_MAX);
  if (result < (long) INT_MIN)
    return(INT_MIN);
#endif
  return((int) result);
}

static inline long StringToLong(const char *magick_restrict value)
{
  if (value == (const char *) NULL)
    return(0);
  return(strtol(value,(char **) NULL,10));
}

static inline MagickOffsetType StringToMagickOffsetType(const char *string,
  const double interval)
{
  double
    value;

  value=SiPrefixToDoubleInterval(string,interval);
  if (value != value)  /* NaN */
    return(0);
  if (value >= (double) MagickOffsetTypeMax)
    return(MagickOffsetTypeMax);
  if (value <= (double) MagickOffsetTypeMin)
    return(MagickOffsetTypeMin);
  return((MagickOffsetType) value);
}

static inline MagickSizeType StringToMagickSizeType(const char *string,
  const double interval)
{
  double
    value;

  value=SiPrefixToDoubleInterval(string,interval);
  if (!(value > 0.0))  /* negative, zero, or NaN */
    return(0);
  if (value >= (double) MagickULLConstant(~0))
    return(MagickULLConstant(~0));
  return((MagickSizeType) value);
}

static inline size_t StringToSizeType(const char *string,const double interval)
{
  double
    value;

  value=SiPrefixToDoubleInterval(string,interval);
  if (!(value > 0.0))  /* negative, zero, or NaN */
    return(0);
  /*
    Compare against SIZE_MAX.
  */
  if (value >= (double) SIZE_MAX)
    return((size_t) SIZE_MAX);
  return((size_t) value);
}

static inline unsigned long StringToUnsignedLong(
  const char *magick_restrict value)
{
  if (value == (const char *) NULL)
    return(0);
  {
    const char
      *p;

    /*
      strtoul() silently wraps negative input to a huge value; treat it as 0.
    */
    p=value;
    while (isspace((int) ((unsigned char) *p)) != 0)
      p++;
    if (*p == '-')
      return(0);
  }
  return(strtoul(value,(char **) NULL,10));
}

#if defined(__cplusplus) || defined(c_plusplus)
}
#endif

#endif
