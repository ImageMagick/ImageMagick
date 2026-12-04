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

  MagickCore private memory methods.
*/
#ifndef MAGICKCORE_MEMORY_PRIVATE_H
#define MAGICKCORE_MEMORY_PRIVATE_H

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include "MagickCore/magick-config.h"

#if defined(__cplusplus) || defined(c_plusplus)
extern "C" {
#endif

#if defined(__powerpc__)
#  define CACHE_LINE_SIZE  (16 * MAGICKCORE_SIZEOF_VOID_P)
#else
#  define CACHE_LINE_SIZE  (8 * MAGICKCORE_SIZEOF_VOID_P)
#endif

#define CACHE_ALIGNED(n)  MAGICKCORE_ALIGN_UP(n,CACHE_LINE_SIZE)

#if defined(__has_builtin)
#  if __has_builtin(__builtin_assume_aligned)
#    define MAGICK_HAVE_ASSUME_ALIGNED
#  endif
#elif (__GNUC__ > 4) || ((__GNUC__ == 4) && (__GNUC_MINOR__ > 6))
#  define MAGICK_HAVE_ASSUME_ALIGNED
#endif

#if defined(MAGICK_HAVE_ASSUME_ALIGNED) && !defined(__ICC)
#define MagickAssumeAligned(address) \
  __builtin_assume_aligned((address),CACHE_LINE_SIZE)
#else
#define MagickAssumeAligned(address)  (address)
#endif

static inline MagickBooleanType HeapOverflowCheckAdd(const size_t size,
  const size_t increment)
{
  if (size > (MAGICK_SIZE_MAX-increment))
    {
      errno=ENOMEM;
      return(MagickTrue);
    }
  return(MagickFalse);
}

static inline size_t OverAllocateMemory(const size_t length)
{
  size_t
    extent;

  /*
    Over allocate memory, typically used when concatenating strings.
  */
  extent=length;
  if (extent < 131072)
    {
      extent=256;
      while (extent < length)
        extent*=2;
    }
  return(extent);
}

extern MagickPrivate MagickBooleanType
  ShredMagickMemory(void *,const size_t);

extern MagickPrivate void
  ResetVirtualAnonymousMemory(void),
  SetMaxMemoryRequest(const MagickSizeType),
  SetMaxProfileSize(const MagickSizeType);

#if defined(__cplusplus) || defined(c_plusplus)
}
#endif

#endif
