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

  MagickCore private timer methods.
*/
#ifndef MAGICKCORE_TIMER_PRIVATE_H
#define MAGICKCORE_TIMER_PRIVATE_H

#include "MagickCore/locale_.h"

#if defined(__cplusplus) || defined(c_plusplus)
extern "C" {
#endif

static inline void GetMagickUTCTime(const time_t *timep,struct tm *result)
{
  (void) memset(result,0,sizeof(*result));
#if defined(MAGICKCORE_HAVE_GMTIME_R)
  (void) gmtime_r(timep,result);
#elif defined(_MSC_VER)
  (void) gmtime_s(result,timep);
#else
  {
    struct tm
      *my_time;

    my_time=gmtime(timep);
    if (my_time != (struct tm *) NULL)
      (void) memcpy(result,my_time,sizeof(*my_time));
  }
#endif
}

static inline void GetMagickLocaltime(const time_t *timep,struct tm *result)
{
  (void) memset(result,0,sizeof(*result));
#if defined(MAGICKCORE_HAVE_LOCALTIME_R)
  (void) localtime_r(timep,result);
#elif defined(_MSC_VER)
  (void) localtime_s(result,timep);
#else
  {
    struct tm
      *my_time;

    my_time=localtime(timep);
    if (my_time != (struct tm *) NULL)
      (void) memcpy(result,my_time,sizeof(*my_time));
  }
#endif
}

extern MagickExport MagickBooleanType
  IsSourceDataEpochSet(void);

extern MagickExport time_t
  GetMagickTime(void);

static inline MagickBooleanType IsImageTTLExpired(const Image *image)
{
  if ((image == (const Image *) NULL) || (image->ttl == (time_t) 0))
    return(MagickFalse);
  return(image->ttl < time((time_t *) NULL) ? MagickTrue : MagickFalse);
}

static inline time_t ParseMagickTimeToLive(const char *time_to_live)
{
  char
    *q;

  double
    value;

  time_t
    ttl;

  /*
    Time to live, absolute or relative, e.g. 1440, 2 hours, 3 days, ...
  */
  if (time_to_live == (const char *) NULL)
    return((time_t) 0);
  value=InterpretLocaleValue(time_to_live,&q);
  if (q != time_to_live)
    {
      while (isspace((int) ((unsigned char) *q)) != 0)
        q++;
      if (LocaleNCompare(q,"second",6) == 0)
        value*=1.0;
      else if (LocaleNCompare(q,"minute",6) == 0)
        value*=60.0;
      else if (LocaleNCompare(q,"hour",4) == 0)
        value*=3600.0;
      else if (LocaleNCompare(q,"day",3) == 0)
        value*=86400.0;
      else if (LocaleNCompare(q,"week",4) == 0)
        value*=604800.0;
      else if (LocaleNCompare(q,"month",5) == 0)
        value*=2628000.0;
      else if (LocaleNCompare(q,"year",4) == 0)
        value*=31536000.0;
    }
  if ((IsNaN(value) != 0) || (value < 0.0))
    {
      errno=ERANGE;
      return((time_t) 0);
    }
  if (value >= (double) MAGICK_SSIZE_MAX)
    {
      if (value > (double) MAGICK_SSIZE_MAX)
        errno=ERANGE;
      return((time_t) MAGICK_SSIZE_MAX);
    }
  ttl=(time_t) value;
  return(ttl);
}

extern MagickPrivate void
  SetMagickDatePrecision(const unsigned long);

#if defined(__cplusplus) || defined(c_plusplus)
}
#endif

#endif
