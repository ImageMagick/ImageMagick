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

  MagickCore private locale methods.
*/
#ifndef MAGICKCORE_LOCALE_PRIVATE_H
#define MAGICKCORE_LOCALE_PRIVATE_H

#if defined(__cplusplus) || defined(c_plusplus)
extern "C" {
#endif

#if !defined(MagickLocaleExtent)
# define MagickLocaleExtent  256
#endif

extern MagickPrivate MagickBooleanType
  LocaleComponentGenesis(void);

extern MagickPrivate void
  LocaleComponentTerminus(void);

extern MagickPrivate ssize_t
  FormatLocaleFileList(FILE *,const char *magick_restrict,va_list)
    magick_attribute((__format__ (__printf__,2,0))),
  FormatLocaleStringList(char *magick_restrict,const size_t,
    const char *magick_restrict,va_list)
    magick_attribute((__format__ (__printf__,3,0)));

/*
  Case folding for MagickCore keywords is defined by the "C" locale, which
  maps only the ASCII letters A-Z and a-z.  It is implemented directly
  rather than through tolower()/toupper(), which honor the process locale
  (e.g. 'I' does not fold to 'i' under a Turkish single-byte locale), and
  rather than through tolower_l()/toupper_l(), which are spelled differently
  on Windows (_tolower_l) and need a locale object private to locale.c.
  Values outside A-Z/a-z, including EOF and bytes >= 0x80, are returned
  unchanged, exactly as the "C" locale does on every platform.
*/
static inline int LocaleToLowercase(const int c)
{
  if ((c >= 'A') && (c <= 'Z'))
    return(c+('a'-'A'));
  return(c);
}

static inline int LocaleToUppercase(const int c)
{
  if ((c >= 'a') && (c <= 'z'))
    return(c-('a'-'A'));
  return(c);
}

#if defined(__cplusplus) || defined(c_plusplus)
}
#endif

#endif
