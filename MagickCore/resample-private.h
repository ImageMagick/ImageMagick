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

  MagickCore image resampling private methods.
*/
#ifndef MAGICKCORE_RESAMPLE_PRIVATE_H
#define MAGICKCORE_RESAMPLE_PRIVATE_H

#include "MagickCore/exception.h"
#include "MagickCore/memory_.h"
#include "MagickCore/resample.h"
#include "MagickCore/resource_.h"
#include "MagickCore/thread-private.h"

#if defined(__cplusplus) || defined(c_plusplus)
extern "C" {
#endif

/*
  The array is allocated with one extra, always-NULL sentinel slot, and filters
  are filled contiguously from index 0.  Destroy walks to the sentinel instead
  of re-reading the thread resource limit, which may have changed since the
  array was acquired (reading past the allocation otherwise).
*/
static inline ResampleFilter **DestroyResampleFilterTLS(ResampleFilter **filter)
{
  ssize_t
    i;

  if (filter == (ResampleFilter **) NULL)
    return((ResampleFilter **) NULL);
  for (i=0; filter[i] != (ResampleFilter *) NULL; i++)
    filter[i]=DestroyResampleFilter(filter[i]);
  filter=(ResampleFilter **) RelinquishMagickMemory(filter);
  return(filter);
}

static inline ResampleFilter **AcquireResampleFilterTLS(const Image *image,
  const VirtualPixelMethod method,const MagickBooleanType interpolate,
  ExceptionInfo *exception)
{
  ssize_t
    i;

  ResampleFilter
    **filter;

  MagickSizeType
    limit;

  size_t
    number_threads;

  /*
    Clamp before narrowing: an unlimited or oversized thread limit must not
    truncate on 32-bit builds or wrap number_threads+1 to zero below.
  */
  limit=GetMagickResourceLimit(ThreadResource);
  if (limit > (MagickSizeType) (MAGICK_SSIZE_MAX/sizeof(*filter)-1))
    limit=(MagickSizeType) (MAGICK_SSIZE_MAX/sizeof(*filter)-1);
  number_threads=(size_t) limit;
  if (number_threads == 0)
    number_threads=1;
  /*
    One extra slot holds the NULL sentinel used by DestroyResampleFilterTLS().
  */
  filter=(ResampleFilter **) AcquireQuantumMemory(number_threads+1,
    sizeof(*filter));
  if (filter == (ResampleFilter **) NULL)
    ThrowFatalException(ResourceLimitFatalError,"MemoryAllocationFailed");
  (void) memset(filter,0,(number_threads+1)*sizeof(*filter));
  for (i=0; i < (ssize_t) number_threads; i++)
  {
    filter[i]=AcquireResampleFilter(image,exception);
    if (filter[i] == (ResampleFilter *) NULL)
      return(DestroyResampleFilterTLS(filter));
    if (method != UndefinedVirtualPixelMethod)
      (void) SetResampleFilterVirtualPixelMethod(filter[i],method);
    if (interpolate != MagickFalse)
      SetResampleFilter(filter[i],PointFilter);
  }
  return(filter);
}

#if defined(__cplusplus) || defined(c_plusplus)
}
#endif

#endif
