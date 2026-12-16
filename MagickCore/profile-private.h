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

  MagickCore private image profile methods.
*/
#ifndef MAGICKCORE_PROFILE_PRIVATE_H
#define MAGICKCORE_PROFILE_PRIVATE_H

#include "MagickCore/string_.h"

#if defined(__cplusplus) || defined(c_plusplus)
extern "C" {
#endif

/*
  SetImageProfilePrivate() takes ownership of the StringInfo in every case:
  it is stored in the image or destroyed (on rejection or failure), so the
  caller must not touch it afterwards.  The profile name is taken from the
  StringInfo itself (SetStringInfoName()).
*/
extern MagickExport MagickBooleanType
  SetImageProfilePrivate(Image *,StringInfo *,ExceptionInfo *);

extern MagickExport size_t
  GetMaxProfileCount(void);

/*
  Both return NULL (with a ResourceLimitWarning) when the length exceeds the
  policy's maximum profile size; the result is named and zero-padded.
*/
extern MagickExport StringInfo
  *AcquireProfileStringInfo(const char *,const size_t,ExceptionInfo *),
  *BlobToProfileStringInfo(const char *,const void *,const size_t,
    ExceptionInfo *);

extern MagickPrivate void
  AppendImageProfileProperty(Image *,const char *,const char *,const char *,
    ExceptionInfo *),
  Update8BIMClipPath(const Image *,const size_t,const size_t,
    const RectangleInfo *),
  SyncImageProfiles(Image *);

#if defined(__cplusplus) || defined(c_plusplus)
}
#endif
#endif
