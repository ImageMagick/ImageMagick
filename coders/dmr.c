/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%                            DDDD   M   M  RRRR                               %
%                            D   D  MM MM  R   R                              %
%                            D   D  M M M  RRRR                               %
%                            D   D  M   M  R R                                %
%                            DDDD   M   M  R  R                               %
%                                                                             %
%                                                                             %
%              Get or put content to a Digital Media Repository.              %
%                                                                             %
%                              Software Design                                %
%                                   Cristy                                    %
%                                  May 2023                                   %
%                                                                             %
%                                                                             %
%  Copyright @ 1999 ImageMagick Studio LLC, a non-profit organization         %
%  dedicated to making software imaging solutions freely available.           %
%                                                                             %
%  You may not use this file except in compliance with the License.  You may  %
%  obtain a copy of the License at                                            %
%                                                                             %
%    https://imagemagick.org/license/                                         %
%                                                                             %
%  Unless required by applicable law or agreed to in writing, software        %
%  distributed under the License is distributed on an "AS IS" BASIS,          %
%  WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.   %
%  See the License for the specific language governing permissions and        %
%  limitations under the License.                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%
*/

/*
  Include declarations.
*/
#include "MagickCore/studio.h"
#include "MagickCore/blob.h"
#include "MagickCore/blob-private.h"
#include "MagickCore/cipher.h"
#include "MagickCore/client.h"
#include "MagickCore/colormap.h"
#include "MagickCore/exception.h"
#include "MagickCore/exception-private.h"
#include "MagickCore/image.h"
#include "MagickCore/image-private.h"
#include "MagickCore/list.h"
#include "MagickCore/magick.h"
#include "MagickCore/memory_.h"
#include "MagickCore/monitor.h"
#include "MagickCore/monitor-private.h"
#include "MagickCore/pixel-accessor.h"
#include "MagickCore/policy.h"
#include "MagickCore/policy-private.h"
#include "MagickCore/quantum-private.h"
#include "MagickCore/static.h"
#include "MagickCore/string_.h"
#include "MagickCore/module.h"
#include "MagickCore/utility.h"
#include "MagickCore/xwindow-private.h"
#if defined(MAGICKCORE_DMR_DELEGATE)
#include <MagickCache/MagickCache.h>
#endif

#if defined(MAGICKCORE_DMR_DELEGATE)
/*
  Define declarations.
*/
#define DMRDefaultBlobFormat  "MIFF"

#define DestroyDMRResources() \
do \
{ \
  if (cache != (MagickCache *) NULL) \
    cache=DestroyMagickCache(cache); \
  if (message != (char *) NULL) \
    message=DestroyString(message); \
  if (passkey != (StringInfo *) NULL) \
    passkey=DestroyDMRSecret(passkey); \
  if (passphrase != (StringInfo *) NULL) \
    passphrase=DestroyDMRSecret(passphrase); \
  if (path != (char *) NULL) \
    path=DestroyString(path); \
  if (resource != (MagickCacheResource *) NULL) \
    resource=DestroyMagickCacheResource(resource); \
} while (0)

static MagickBooleanType IsDMRPathAuthorized(const PolicyRights rights,
  const char *path,const char *iri,ExceptionInfo *exception)
{
  char
    filename[MagickPathExtent];

  /*
    The repository is opened by the MagickCache library rather than by
    OpenBlob(): enforce the path policy on the resource within it here.
  */
  (void) FormatLocaleString(filename,MagickPathExtent,"%s%s%s",path,
    DirectorySeparator,iri);
  if (IsPathAuthorized(rights,filename) == MagickFalse)
    ThrowPolicyException(path,MagickFalse);
  return(MagickTrue);
}

/*
  Forward declarations.
*/
static MagickBooleanType
  WriteDMRImage(const ImageInfo *,Image *,ExceptionInfo *);

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   R e a d D M R I m a g e                                                   %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  ReadDMRImage() reads an image from a digital media repository and returns it.
%  It allocates the memory necessary for the new Image structure and returns a
%  pointer to the new image.
%
%  The format of the ReadDMRImage method is:
%
%      Image *ReadDMRImage(const ImageInfo *image_info,
%        ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image_info: the image info.
%
%    o exception: return any errors or warnings in this structure.
%
*/

static StringInfo *DestroyDMRSecret(StringInfo *secret)
{
  if (secret != (StringInfo *) NULL)
    {
      volatile unsigned char
        *p;

      size_t
        i,
        length;

      p=(volatile unsigned char *) GetStringInfoDatum(secret);
      length=GetStringInfoLength(secret);
      if (p != (volatile unsigned char *) NULL)
        for (i=0; i < length; i++)
          p[i]=0;
      (void) DestroyStringInfo(secret);
    }
  return((StringInfo *) NULL);
}

static void ThrowDMRResourceException(const MagickCacheResource *resource,const char *tag,
  const char *iri,ExceptionInfo *exception)
{
  char
    *reason;

  ExceptionType
    severity;

  /*
    The cause (e.g. the resource exists, or belongs to another passkey) is only
    recorded in the resource: report it before the resource is destroyed.
  */
  severity=UndefinedException;
  reason=GetMagickCacheResourceException(resource,&severity);
  if ((reason != (char *) NULL) && (*reason != '\0'))
    (void) ThrowMagickException(exception,GetMagickModule(),OptionError,tag,"`%s': %s",iri,reason);
  else
    (void) ThrowMagickException(exception,GetMagickModule(),OptionError,tag,"`%s'",iri);
  if (reason != (char *) NULL)
    reason=DestroyString(reason);
}

static MagickBooleanType DecipherDMRImages(Image *images,const StringInfo *passphrase,
  ExceptionInfo *exception)
{
  Image
    *next;

  /*
    PasskeyDecipherImage() restores a single image.  Frames without a cipher
    property were never scrambled (e.g. the trailing frames of a sequence
    stored by an earlier release): deciphering would garble them.
  */
  for (next=images; next != (Image *) NULL; next=GetNextImageInList(next))
  {
    if (GetImageProperty(next,"cipher:type",exception) == (const char *) NULL)
      continue;
    if (PasskeyDecipherImage(next,passphrase,exception) == MagickFalse)
      return(MagickFalse);
  }
  return(MagickTrue);
}

static Image *ReadDMRImage(const ImageInfo *image_info,ExceptionInfo *exception)
{
#define ThrowDMRReadException() \
do \
{ \
  DestroyDMRResources(); \
  if (image != (Image *) NULL) \
    image=DestroyImageList(image); \
  return(image); \
} while (0)

  char
    *message = (char *) NULL,
    *path = (char *) NULL;

  const char
    *option;

  Image
    *image = (Image *) NULL,
    *next;

  MagickBooleanType
    decipher = MagickFalse,
    status;

  MagickCache
    *cache = (MagickCache *) NULL;

  MagickCacheResource
    *resource = (MagickCacheResource *) NULL;

  MagickCacheResourceType
    type;

  StringInfo
    *passkey = (StringInfo *) NULL,
    *passphrase = (StringInfo *) NULL;

  assert(image_info != (const ImageInfo *) NULL);
  assert(image_info->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",
      image_info->filename);
  option=GetImageOption(image_info,"dmr:path");
  if (option == (const char *) NULL)
    {
      (void) ThrowMagickException(exception,GetMagickModule(),OptionError,
        "missing digital media repository path","`%s'",image_info->filename);
      ThrowDMRReadException();
    }
  path=ConstantString(option);
  option=GetImageOption(image_info,"dmr:passkey");
  if (option != (const char *) NULL)
    {
      passkey=FileToStringInfo(option,~0UL,exception);
      if (passkey == (StringInfo *) NULL)
        {
          message=GetExceptionMessage(errno);
          (void) ThrowMagickException(exception,GetMagickModule(),OptionError,
            "unable to read passkey","`%s': %s",option,message);
          ThrowDMRReadException();
        }
    }
  option=GetImageOption(image_info,"dmr:passphrase");
  if (option != (const char *) NULL)
    {
      passphrase=FileToStringInfo(option,~0UL,exception);
      if (passphrase == (StringInfo *) NULL)
        {
          message=GetExceptionMessage(errno);
          (void) ThrowMagickException(exception,GetMagickModule(),OptionError,
            "unable to read passphrase","`%s': %s",option,message);
          ThrowDMRReadException();
        }
    }
  if (IsDMRPathAuthorized(ReadPolicyRights,path,image_info->filename,
        exception) == MagickFalse)
    ThrowDMRReadException();
  cache=AcquireMagickCache(path,passkey);
  if (cache == (MagickCache *) NULL)
    {
      message=GetExceptionMessage(errno);
      (void) ThrowMagickException(exception,GetMagickModule(),OptionError,
        "unable to open digital media repository","`%s': %s",path,message);
      ThrowDMRReadException();
    }
  resource=AcquireMagickCacheResource(cache,image_info->filename);
  if (resource == (MagickCacheResource *) NULL)
    {
      (void) ThrowMagickException(exception,GetMagickModule(),OptionError,
        "unable to acquire resource","`%s'",image_info->filename);
      ThrowDMRReadException();
    }
  type=GetMagickCacheResourceType(resource);
  image=(Image *) NULL;
  switch (type)
  {
    case ImageResourceType:
    {
      image=GetMagickCacheResourceImage(cache,resource,(const char *) NULL);
      if (image != (Image *) NULL)
        image=CloneImageList(image,exception);
      /*
        The clone is labeled as an MPC image whose filename is a path inside
        the repository.  Do not expose the path, and do not let the image be
        written as MPC, whose pixels are left behind in a separate file.
      */
      for (next=image; next != (Image *) NULL; next=GetNextImageInList(next))
      {
        (void) CopyMagickString(next->filename,image_info->filename,MagickPathExtent);
        (void) CopyMagickString(next->magick,"DMR",MagickPathExtent);
      }
      /*
        Only image resources are enciphered by WriteDMRImage().
      */
      decipher=MagickTrue;
      break;
    }
    case BlobResourceType:
    {
      ImageInfo
        *read_info;

      size_t
        extent;

      void
        *blob;

      blob=GetMagickCacheResourceBlob(cache,resource);
      extent=GetMagickCacheResourceExtent(resource);
      if ((blob == (void *) NULL) || (extent == 0))
        break;
      /*
        Do not clone image_info: a blob may reference other images, which must
        not inherit the repository path and passkey.
      */
      read_info=AcquireImageInfo();
      read_info->ping=image_info->ping;
      image=BlobToImage(read_info,blob,extent,exception);
      read_info=DestroyImageInfo(read_info);
      for (next=image; next != (Image *) NULL; next=GetNextImageInList(next))
        (void) CopyMagickString(next->filename,image_info->filename,MagickPathExtent);
      break;
    }
    case MetaResourceType:
    {
      const char
        *meta;

      meta=GetMagickCacheResourceMeta(cache,resource);
      if (meta == (const char *) NULL)
        break;
      image=AcquireImage(image_info,exception);
      if (image == (Image *) NULL)
        break;
      status=SetImageExtent(image,1,1,exception);
      if (status != MagickFalse)
        status=SetImageBackgroundColor(image,exception);
      if (status != MagickFalse)
        status=SetImageProperty(image,"dmr:meta",meta,exception);
      if (status == MagickFalse)
        image=DestroyImageList(image);
      break;
    }
    default:
    {
      ThrowDMRResourceException(resource,"resource type not supported",image_info->filename,
        exception);
      ThrowDMRReadException();
    }
  }
  if (image == (Image *) NULL)
    {
      ThrowDMRResourceException(resource,"unable to read resource",image_info->filename,
        exception);
      ThrowDMRReadException();
    }
  if ((decipher != MagickFalse) && (passphrase != (StringInfo *) NULL))
    {
      status=DecipherDMRImages(image,passphrase,exception);
      if (status == MagickFalse)
        ThrowDMRReadException();
    }
  DestroyDMRResources();
  return(image);
}
#endif

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   R e g i s t e r D M R I m a g e                                           %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  RegisterDMRImage() adds attributes for the Digital Media Repository format
%  to the list of supported formats.  The attributes include the image format
%  tag, a method to read and/or write the format, whether the format supports
%  the saving of more than one frame to the same file or blob, whether the
%  format supports native in-memory I/O, and a brief description of the format.
%
%  The format of the RegisterDMRImage method is:
%
%      size_t RegisterDMRImage(void)
%
*/
ModuleExport size_t RegisterDMRImage(void)
{
  MagickInfo
    *entry;

  entry=AcquireMagickInfo("DMR","DMR","Digital Media Repository");
#if defined(MAGICKCORE_DMR_DELEGATE)
  entry->decoder=(DecodeImageHandler *) ReadDMRImage;
  entry->encoder=(EncodeImageHandler *) WriteDMRImage;
#endif
  entry->flags&=~CoderBlobSupportFlag;
  (void) RegisterMagickInfo(entry);
  return(MagickImageCoderSignature);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   U n r e g i s t e r D M R I m a g e                                       %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  UnregisterDMRImage() removes format registrations made by the DMR module
%  from the list of supported formats.
%
%  The format of the UnregisterDMRImage method is:
%
%      UnregisterDMRImage(void)
%
*/
ModuleExport void UnregisterDMRImage(void)
{
  (void) UnregisterMagickInfo("DMR");
}

#if defined(MAGICKCORE_DMR_DELEGATE)
/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   W r i t e D M R I m a g e                                                 %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  WriteDMRImage() puts an image to the digital media repository.
%
%  The format of the WriteDMRImage method is:
%
%      MagickBooleanType WriteDMRImage(const ImageInfo *image_info,
%        Image *image,ExceptionInfo *exception)
%
%  A description of each parameter follows.
%
%    o image_info: the image info.
%
%    o image:  The image.
%
%    o exception: return any errors or warnings in this structure.
%
*/

static MagickBooleanType EncipherDMRImages(Image *images,const StringInfo *passphrase,
  ExceptionInfo *exception)
{
  Image
    *next;

  /*
    PasskeyEncipherImage() scrambles a single image: visit the entire list or
    all but the first frame of an image sequence is stored in the clear.
  */
  for (next=images; next != (Image *) NULL; next=GetNextImageInList(next))
    if (PasskeyEncipherImage(next,passphrase,exception) == MagickFalse)
      return(MagickFalse);
  return(MagickTrue);
}

static MagickBooleanType IsDMRBlobFormat(const MagickInfo *magick_info)
{
  /*
    A blob must hold the entire image: MPC keeps its pixels in a second file,
    and DMR would route ImagesToBlob() back into this encoder.
  */
  if ((magick_info == (const MagickInfo *) NULL) ||
      (GetImageEncoder(magick_info) == (EncodeImageHandler *) NULL) ||
      (LocaleCompare(magick_info->name,"DMR") == 0) ||
      (LocaleCompare(magick_info->name,"MPC") == 0))
    return(MagickFalse);
  return(MagickTrue);
}

static void *DMRImagesToBlob(const ImageInfo *image_info,Image *images,size_t *extent,
  ExceptionInfo *exception)
{
  const char
    *option;

  const MagickInfo
    *magick_info;

  ExceptionInfo
    *sans_exception;

  ImageInfo
    *write_info;

  void
    *blob;

  /*
    Encode the images in the requested format, or else in their original format
    if it can represent all of them, or else in the default format.
  */
  write_info=CloneImageInfo(image_info);
  *write_info->filename='\0';
  *write_info->magick='\0';
  write_info->adjoin=MagickTrue;
  write_info->blob=(void *) NULL;
  write_info->length=0;
  write_info->file=(FILE *) NULL;
  write_info->stream=(StreamHandler) NULL;
  write_info->custom_stream=(CustomStreamInfo *) NULL;
  option=GetImageOption(image_info,"dmr:format");
  if ((option != (const char *) NULL) && (*option != '\0'))
    {
      magick_info=GetMagickInfo(option,exception);
      if (IsDMRBlobFormat(magick_info) == MagickFalse)
        {
          (void) ThrowMagickException(exception,GetMagickModule(),OptionError,
            "unable to store a blob in this image format","`%s'",option);
          write_info=DestroyImageInfo(write_info);
          return((void *) NULL);
        }
      if ((GetImageListLength(images) > 1) &&
          (GetMagickAdjoin(magick_info) == MagickFalse))
        (void) ThrowMagickException(exception,GetMagickModule(),OptionWarning,
          "image format stores only the first image of a sequence","`%s'",option);
      (void) CopyMagickString(write_info->magick,option,MagickPathExtent);
    }
  else
    {
      sans_exception=AcquireExceptionInfo();
      magick_info=GetMagickInfo(images->magick,sans_exception);
      sans_exception=DestroyExceptionInfo(sans_exception);
      if ((IsDMRBlobFormat(magick_info) != MagickFalse) &&
          ((GetImageListLength(images) == 1) ||
           (GetMagickAdjoin(magick_info) != MagickFalse)))
        (void) CopyMagickString(write_info->magick,images->magick,MagickPathExtent);
      else
        (void) CopyMagickString(write_info->magick,DMRDefaultBlobFormat,MagickPathExtent);
    }
  blob=ImagesToBlob(write_info,images,extent,exception);
  write_info=DestroyImageInfo(write_info);
  return(blob);
}

static MagickBooleanType ParseDMRTimeToLive(const char *time_to_live,
  time_t *ttl)
{
  static const struct
  {
    const char
      *name;

    double
      seconds;
  } units[] =
  {
    { "second", 1.0 },
    { "minute", 60.0 },
    { "hour", 3600.0 },
    { "day", 86400.0 },
    { "week", 604800.0 },
    { "month", 2628000.0 },
    { "year", 31536000.0 }
  };

  char
    *q;

  double
    max_ttl,
    value;

  size_t
    i;

  /*
    Time to live, e.g. 1440 (seconds), 2 hours, 3 days, ...  Reject anything
    else: a time to live of zero means "never expires", so it must not be what
    a typo turns into.
  */
  *ttl=(time_t) 0;
  value=InterpretLocaleValue(time_to_live,&q);
  if (q == time_to_live)
    return(MagickFalse);
  while (isspace((int) ((unsigned char) *q)) != 0)
    q++;
  if (*q != '\0')
    {
      for (i=0; i < (sizeof(units)/sizeof(units[0])); i++)
      {
        size_t
          length;

        length=strlen(units[i].name);
        if (LocaleNCompare(q,units[i].name,length) != 0)
          continue;
        q+=length;
        if ((*q == 's') || (*q == 'S'))
          q++;
        while (isspace((int) ((unsigned char) *q)) != 0)
          q++;
        value*=units[i].seconds;
        break;
      }
      if (*q != '\0')
        return(MagickFalse);
    }
  if (!(value >= 0.0))  /* negative or NaN */
    return(MagickFalse);
  max_ttl=(sizeof(time_t) > 4) ? 253402300799.0 : 2147483647.0;
  if (value > max_ttl)
    value=max_ttl;
  *ttl=(time_t) value;
  if ((double) *ttl < value)
    (*ttl)++;  /* round up: half a second is not "never expires" */
  return(MagickTrue);
}

static MagickBooleanType WriteDMRImage(const ImageInfo *image_info,Image *image,
  ExceptionInfo *exception)
{
#define ThrowDMRWriteException() \
do \
{ \
  DestroyDMRResources(); \
  return(MagickFalse); \
} while (0)

  char
    iri[MagickPathExtent],
    *message = (char *) NULL,
    *path = (char *) NULL;

  const char
    *option;

  Image
    *images;

  MagickBooleanType
    status = MagickFalse;

  MagickCache
    *cache = (MagickCache *) NULL;

  MagickCacheResource
    *resource = (MagickCacheResource *) NULL;

  MagickCacheResourceType
    type;

  StringInfo
    *passkey = (StringInfo *) NULL,
    *passphrase = (StringInfo *) NULL;

  time_t
    ttl = 0;

  assert(image_info != (const ImageInfo *) NULL);
  assert(image_info->signature == MagickCoreSignature);
  assert(image != (const Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image_info->filename);
  option=GetImageOption(image_info,"dmr:path");
  if (option == (const char *) NULL)
    {
      (void) ThrowMagickException(exception,GetMagickModule(),OptionError,
        "missing digital media repository path","`%s'",image_info->filename);
      ThrowDMRWriteException();
    }
  path=ConstantString(option);
  option=GetImageOption(image_info,"dmr:passkey");
  if (option != (const char *) NULL)
    {
      passkey=FileToStringInfo(option,~0UL,exception);
      if (passkey == (StringInfo *) NULL)
        {
          message=GetExceptionMessage(errno);
          (void) ThrowMagickException(exception,GetMagickModule(),OptionError,
            "unable to read passkey","`%s': %s",option,message);
          ThrowDMRWriteException();
        }
    }
  option=GetImageOption(image_info,"dmr:passphrase");
  if (option != (const char *) NULL)
    {
      passphrase=FileToStringInfo(option,~0UL,exception);
      if (passphrase == (StringInfo *) NULL)
        {
          message=GetExceptionMessage(errno);
          (void) ThrowMagickException(exception,GetMagickModule(),OptionError,
            "unable to read passphrase","`%s': %s",option,message);
          ThrowDMRWriteException();
        }
    }
  option=GetImageOption(image_info,"dmr:ttl");
  if ((option != (const char *) NULL) &&
      (ParseDMRTimeToLive(option,&ttl) == MagickFalse))
    {
      (void) ThrowMagickException(exception,GetMagickModule(),OptionError,"invalid time-to-live",
        "`%s'",option);
      ThrowDMRWriteException();
    }
  /*
    Without adjoin, this method is called once per image, and the IRI may hold
    a scene number, e.g. movies/image/frame-%03d.
  */
  (void) CopyMagickString(iri,image_info->filename,MagickPathExtent);
  if (image_info->adjoin == MagickFalse)
    (void) InterpretImageFilename(image_info,image,image_info->filename,(int) image->scene,iri,
      exception);
  if (IsDMRPathAuthorized(WritePolicyRights,path,iri,exception) == MagickFalse)
    ThrowDMRWriteException();
  cache=AcquireMagickCache(path,passkey);
  if (cache == (MagickCache *) NULL)
    {
      message=GetExceptionMessage(errno);
      (void) ThrowMagickException(exception,GetMagickModule(),OptionError,
        "unable to open digital media repository","`%s': %s",path,message);
      ThrowDMRWriteException();
    }
  resource=AcquireMagickCacheResource(cache,iri);
  if (resource == (MagickCacheResource *) NULL)
    {
      (void) ThrowMagickException(exception,GetMagickModule(),OptionError,
        "unable to acquire resource","`%s'",iri);
      ThrowDMRWriteException();
    }
  SetMagickCacheResourceTTL(resource,ttl);
  type=GetMagickCacheResourceType(resource);
  if ((passphrase != (StringInfo *) NULL) && ((type == BlobResourceType) ||
      (type == MetaResourceType)))
    (void) ThrowMagickException(exception,GetMagickModule(),OptionWarning,
      "only image resources are scrambled, resource is stored as-is","`%s'",iri);
  switch (type)
  {
    case BlobResourceType:
    case ImageResourceType:
    {
      size_t
        extent = 0;

      void
        *blob;

      /*
        Encoding and enciphering modify an image: work on a clone.
      */
      if (image_info->adjoin == MagickFalse)
        images=CloneImage(image,0,0,MagickTrue,exception);
      else
        images=CloneImageList(image,exception);
      if (images == (Image *) NULL)
        ThrowDMRWriteException();
      if (type == ImageResourceType)
        {
          status=MagickTrue;
          if (passphrase != (StringInfo *) NULL)
            status=EncipherDMRImages(images,passphrase,exception);
          if (status == MagickFalse)
            {
              images=DestroyImageList(images);
              ThrowDMRWriteException();
            }
          status=PutMagickCacheResourceImage(cache,resource,images);
          images=DestroyImageList(images);
          break;
        }
      blob=DMRImagesToBlob(image_info,images,&extent,exception);
      images=DestroyImageList(images);
      if (blob == (void *) NULL)
        ThrowDMRWriteException();
      status=PutMagickCacheResourceBlob(cache,resource,extent,blob);
      blob=RelinquishMagickMemory(blob);
      break;
    }
    case MetaResourceType:
    {
      const char
        *meta;

      /*
        An explicit -define dmr:meta overrides the image property, which may
        be left over from reading a metadata resource.
      */
      meta=GetImageOption(image_info,"dmr:meta");
      if (meta == (const char *) NULL)
        meta=GetImageProperty(image,"dmr:meta",exception);
      if (meta == (const char *) NULL)
        {
          (void) ThrowMagickException(exception,GetMagickModule(),OptionError,
            "no such metadata","`%s'",iri);
          ThrowDMRWriteException();
        }
      status=PutMagickCacheResourceMeta(cache,resource,meta);
      break;
    }
    default:
    {
      ThrowDMRResourceException(resource,"resource type not supported",iri,exception);
      ThrowDMRWriteException();
    }
  }
  if (status == MagickFalse)
    {
      ThrowDMRResourceException(resource,"unable to write resource",iri,exception);
      ThrowDMRWriteException();
    }
  DestroyDMRResources();
  return(status);
}
#endif
