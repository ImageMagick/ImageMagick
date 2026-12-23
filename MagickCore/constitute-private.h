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

  MagickCore private image constitute methods.
*/
#ifndef MAGICKCORE_CONSTITUTE_PRIVATE_H
#define MAGICKCORE_CONSTITUTE_PRIVATE_H

#include <assert.h>
#include <errno.h>
#include "MagickCore/constitute.h"
#include "MagickCore/exception.h"
#include "MagickCore/log.h"
#include "MagickCore/magick.h"
#include "MagickCore/magick-private.h"
#include "MagickCore/option.h"
#include "MagickCore/policy.h"
#include "MagickCore/policy-private.h"
#include "MagickCore/string_.h"
#include "MagickCore/utility.h"

#if defined(__cplusplus) || defined(c_plusplus)
extern "C" {
#endif

#if !defined(MagickMaxCoderDepth)
#  define MagickMaxCoderDepth  128
#endif

extern MagickExport Image
  *ReadImageWithoutPostProcessing(const ImageInfo *,ExceptionInfo *);

/*
  Count one level of coder nesting against image_info.  The counter is bumped
  even when the check fails, so a caller that ignores the result cannot
  recurse past the limit.
*/
static inline MagickBooleanType CheckCoderDepth(ImageInfo *image_info,
  ExceptionInfo *exception)
{
  assert(image_info != (ImageInfo *) NULL);
  assert(image_info->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  if (image_info->coder_depth++ >= MagickMaxCoderDepth)
    {
      (void) ThrowMagickException(exception,GetMagickModule(),OptionError,
        "ImageNestedTooDeeply","`%s'",image_info->filename);
      errno=EPERM;  /* set last: the throw above may clobber errno */
      return(MagickFalse);
    }
  return(MagickTrue);
}

/*
  Release one level of coder nesting acquired with CheckCoderDepth().  The
  Strict*() wrappers below call this once the nested read returns, so the
  counter measures nesting depth rather than the total number of reads made
  with the same image_info (a coder that reads many sub-images in a loop must
  not trip the limit).
*/
static inline void ReleaseCoderDepth(ImageInfo *image_info)
{
  assert(image_info != (ImageInfo *) NULL);
  assert(image_info->signature == MagickCoreSignature);
  if (image_info->coder_depth > 0)
    image_info->coder_depth--;
}

/*
  An external reference is a filename found inside a document: the href of an
  SVG image element or the filename of an MVG image primitive.  It is chosen by
  whoever authored the document, not by the caller, and the pixels it names are
  composited into the rendered result, so honoring it lets a document author
  read any image the process can read.  References are therefore refused
  unless the caller opts in with -define svg:external-references=true (or
  mvg:external-references=true) and the security policy does not veto it:

    <policy domain="system" name="svg" rights="none"
      pattern="external-references"/>

  Inline data: URIs carry their own pixels and are not external references.
*/
#define MagickExternalReferencesOption  "mvg:external-references"

static inline MagickBooleanType IsExternalReferenceAuthorized(const ImageInfo *image_info)
{
  const char
    *option;

  assert(image_info != (const ImageInfo *) NULL);
  assert(image_info->signature == MagickCoreSignature);
  option=GetImageOption(image_info,"svg:external-references");
  if (option == (const char *) NULL)
    option=GetImageOption(image_info,MagickExternalReferencesOption);
  if ((option == (const char *) NULL) || (IsStringTrue(option) == MagickFalse))
    return(MagickFalse);
  return(IsRightsAuthorizedByName(SystemPolicyDomain,"svg",ReadPolicyRights,"external-references"));
}

static inline Image *StrictReadImageInternal(ImageInfo *image_info,ExceptionInfo *exception)
{
  char
    magic[MagickPathExtent];

  *magic='\0';
  (void) GetPathComponent(image_info->filename,MagickPath,magic);
  if (*magic != '\0')
    {
      const MagickInfo
        *magick_info;

      /*
        Explicit coder prefix (e.g. "fmt:name"): only permitted for coders
        that opt in.
      */
      magick_info=GetMagickInfo(magic,exception);
      if ((magick_info == (const MagickInfo *) NULL) ||
          (GetMagickExplicitAllowed(magick_info) == MagickFalse))
        {
          (void) ThrowMagickException(exception,GetMagickModule(),ImageError,
            "ExplicitCoderNotAllowed","`%s'",image_info->filename);
          return((Image *) NULL);
        }
      return(ReadImage(image_info,exception));
    }
  /*
    Consult the path policy before touching the filesystem, otherwise the
    existence probe below tells a denied path that exists from one that does
    not.
  */
  if (IsPathAuthorized(ReadPolicyRights,image_info->filename) == MagickFalse)
    {
      (void) ThrowMagickException(exception,GetMagickModule(),PolicyError,"NotAuthorized","`%s'",
        image_info->filename);
      errno=EPERM;  /* set last: the throw above may clobber errno */
      return((Image *) NULL);
    }
  if (IsPathAccessible(image_info->filename) == MagickFalse)
    {
      (void) ThrowMagickException(exception,GetMagickModule(),FileOpenError,
        "UnableToOpenFile","`%s'",image_info->filename);
      return((Image *) NULL);
    }
  return(ReadImage(image_info,exception));
}

static inline Image *StrictReadImage(ImageInfo *image_info,ExceptionInfo *exception)
{
  Image
    *image;

  assert(image_info != (ImageInfo *) NULL);
  assert(image_info->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  if (CheckCoderDepth(image_info,exception) == MagickFalse)
    {
      ReleaseCoderDepth(image_info);
      return((Image *) NULL);
    }
  image=StrictReadImageInternal(image_info,exception);
  ReleaseCoderDepth(image_info);
  return(image);
}

static inline Image *StrictReadInlineImage(ImageInfo *image_info,const char *content,
  ExceptionInfo *exception)
{
  Image
    *image;

  assert(image_info != (ImageInfo *) NULL);
  assert(image_info->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  if (CheckCoderDepth(image_info,exception) == MagickFalse)
    {
      ReleaseCoderDepth(image_info);
      return((Image *) NULL);
    }
  if (content == (const char *) NULL)
    {
      ReleaseCoderDepth(image_info);
      (void) ThrowMagickException(exception,GetMagickModule(),OptionError,
        "NullInlineImageContent","`%s'",image_info->filename);
      return((Image *) NULL);
    }
  image=ReadInlineImage(image_info,content,exception);
  ReleaseCoderDepth(image_info);
  return(image);
}

#if defined(__cplusplus) || defined(c_plusplus)
}
#endif

#endif
