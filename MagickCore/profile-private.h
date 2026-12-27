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
#include <string.h>

/* JPEG Extended XMP APP1 segments are stored separately from the primary XMP. */
#define MagickXMPJPEGExtensionProfilePrefix "xmp-jpeg-extension-"

/*
  A profile name alone can also refer to an unrelated user profile. Recognize
  only the complete generated name and the JPEG extension marker payload.
*/
static inline MagickBooleanType IsJPEGXMPExtensionProfile(const char *name,
  const StringInfo *profile)
{
  static const char
    signature[]="http://ns.adobe.com/xmp/extension/";

  size_t
    i,
    prefix_length = strlen(MagickXMPJPEGExtensionProfilePrefix);

  if ((name == (const char *) NULL) || (profile == (const StringInfo *) NULL) ||
      (strlen(name) != prefix_length+20) ||
      (strncmp(name,MagickXMPJPEGExtensionProfilePrefix,prefix_length) != 0) ||
      (GetStringInfoLength(profile) < sizeof(signature)) ||
      (memcmp(GetStringInfoDatum(profile),signature,sizeof(signature)) != 0))
    return(MagickFalse);
  for (i=prefix_length; i < prefix_length+20; i++)
    if ((name[i] < '0') || (name[i] > '9'))
      return(MagickFalse);
  return(MagickTrue);
}

#if defined(__cplusplus) || defined(c_plusplus)
extern "C" {
#endif

/*
  These methods take ownership of the StringInfo in every case. It is stored
  in the image or destroyed, so the caller must not touch it afterwards.
  The profile name is taken from the StringInfo (SetStringInfoName()).
  FromDecoder preserves imported resources, Owned applies edit side effects,
  and Private retains the existing import behavior.
*/
extern MagickExport MagickBooleanType
  SetImageProfileFromDecoder(Image *,StringInfo *,ExceptionInfo *),
  SetImageProfileOwned(Image *,StringInfo *,ExceptionInfo *),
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
