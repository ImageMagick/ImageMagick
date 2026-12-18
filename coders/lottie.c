/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%                   L       OOO   TTTTT  TTTTT  IIIII  EEEEE                  %
%                   L      O   O    T      T      I    E                      %
%                   L      O   O    T      T      I    EEE                    %
%                   L      O   O    T      T      I    E                      %
%                   LLLLL   OOO     T      T    IIIII  EEEEE                  %
%                                                                             %
%                                                                             %
%                          Read dotLottie Animations                          %
%                                                                             %
%                                December 2026                                %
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
#include "MagickCore/attribute.h"
#include "MagickCore/blob.h"
#include "MagickCore/blob-private.h"
#include "MagickCore/colorspace.h"
#include "MagickCore/constitute.h"
#include "MagickCore/exception.h"
#include "MagickCore/exception-private.h"
#include "MagickCore/geometry.h"
#include "MagickCore/image.h"
#include "MagickCore/image-private.h"
#include "MagickCore/list.h"
#include "MagickCore/log.h"
#include "MagickCore/magick.h"
#include "MagickCore/memory_.h"
#include "MagickCore/module.h"
#include "MagickCore/monitor.h"
#include "MagickCore/monitor-private.h"
#include "MagickCore/option.h"
#include "MagickCore/pixel.h"
#include "MagickCore/property.h"
#include "MagickCore/resource_.h"
#include "MagickCore/static.h"
#include "MagickCore/string_.h"
#include "MagickCore/string-private.h"
#include "MagickCore/utility.h"
#if defined(MAGICKCORE_THORVG_DELEGATE) && defined(MAGICKCORE_ZIP_DELEGATE)
#include <thorvg_capi.h>
#include <zip.h>

/*
  Define declarations.
*/
#define LottieMaxDepth  256

/*
  Typedef declarations.
*/
typedef struct _LottieInfo
{
  zip_t
    *archive;

  const char
    *p;             /* next character of the JSON source */

  char
    *json;          /* sanitized JSON */

  size_t
    length,
    extent;

  MagickBooleanType
    expressions;
} LottieInfo;

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   R e a d L O T T I E I m a g e                                             %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  ReadLOTTIEImage() reads a dotLottie archive and returns its animation as an
%  image sequence.  ThorVG renders the frames.
%
%  The format of the ReadLOTTIEImage method is:
%
%      Image *ReadLOTTIEImage(const ImageInfo *image_info,
%        ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image_info: the image info.
%
%    o exception: return any errors or warnings in this structure.
%
%  The animation is untrusted.  Left to itself, the renderer opens any image or
%  font path the JSON names (also from within an embedded SVG) and runs any
%  script it contains.  SanitizeLottieValue() therefore copies the JSON to the
%  renderer with images and fonts embedded from the archive and everything that
%  refers to the outside world removed.
%
*/

static inline void SkipLottieSpace(LottieInfo *lottie_info)
{
  lottie_info->p+=(ptrdiff_t) strspn(lottie_info->p," \t\r\n");
}

static MagickBooleanType IsLottieToken(LottieInfo *lottie_info,const char token)
{
  /*
    Consume the token if it is next.
  */
  SkipLottieSpace(lottie_info);
  if (*lottie_info->p != token)
    return(MagickFalse);
  lottie_info->p++;
  return(MagickTrue);
}

static MagickBooleanType AppendLottie(LottieInfo *lottie_info,const char *text,
  const size_t length)
{
  if (length >= (MAGICK_SSIZE_MAX/2-lottie_info->length))
    return(MagickFalse);
  if ((lottie_info->length+length+1) > lottie_info->extent)
    {
      lottie_info->extent=2*(lottie_info->length+length+1);
      lottie_info->json=(char *) ResizeQuantumMemory(lottie_info->json,
        lottie_info->extent,sizeof(*lottie_info->json));
      if (lottie_info->json == (char *) NULL)
        {
          lottie_info->length=0;
          lottie_info->extent=0;
          return(MagickFalse);
        }
    }
  (void) memcpy(lottie_info->json+lottie_info->length,text,length);
  lottie_info->length+=length;
  lottie_info->json[lottie_info->length]='\0';
  return(MagickTrue);
}

static char *GetLottieString(LottieInfo *lottie_info)
{
  char
    *q,
    *string;

  const char
    *p;

  /*
    Parse a JSON string and return it with its escapes decoded.
  */
  if (IsLottieToken(lottie_info,'"') == MagickFalse)
    return((char *) NULL);
  for (p=lottie_info->p; *p != '"'; p++)
  {
    if ((unsigned char) *p < 0x20)
      return((char *) NULL);
    if (*p == '\\')
      {
        p++;
        if ((unsigned char) *p < 0x20)
          return((char *) NULL);
      }
  }
  string=(char *) AcquireQuantumMemory((size_t) (p-lottie_info->p)+1,
    sizeof(*string));
  if (string == (char *) NULL)
    return((char *) NULL);
  q=string;
  for (p=lottie_info->p; *p != '"'; p++)
  {
    ssize_t
      i;

    unsigned int
      code;

    if (*p != '\\')
      {
        *q++=(*p);
        continue;
      }
    p++;
    switch (*p)
    {
      case '"':
      case '\\':
      case '/': *q++=(*p); break;
      case 'b': *q++='\b'; break;
      case 'f': *q++='\f'; break;
      case 'n': *q++='\n'; break;
      case 'r': *q++='\r'; break;
      case 't': *q++='\t'; break;
      case 'u':
      {
        code=0;
        for (i=1; i <= 4; i++)
        {
          if (isxdigit((int) ((unsigned char) p[i])) == 0)
            return(DestroyString(string));
          code=16*code+(unsigned int) (isdigit((int) ((unsigned char) p[i])) ?
            p[i]-'0' : (p[i] | 0x20)-'a'+10);
        }
        p+=(ptrdiff_t) 4;
        if (code < 0x80)
          *q++=(char) code;
        else
          if (code < 0x800)
            {
              *q++=(char) (0xc0 | (code >> 6));
              *q++=(char) (0x80 | (code & 0x3f));
            }
          else
            {
              *q++=(char) (0xe0 | (code >> 12));
              *q++=(char) (0x80 | ((code >> 6) & 0x3f));
              *q++=(char) (0x80 | (code & 0x3f));
            }
        break;
      }
      default:
        return(DestroyString(string));
    }
  }
  *q='\0';
  lottie_info->p=p+1;
  return(string);
}

static void *GetLottieEntry(LottieInfo *lottie_info,const char *folder,
  const char *name,const char *extension,size_t *length)
{
  char
    path[MagickPathExtent];

  unsigned char
    *data;

  zip_file_t
    *file;

  zip_int64_t
    count;

  zip_stat_t
    attributes;

  /*
    Inflate an archive entry to a null-terminated string.
  */
  *length=0;
  (void) FormatLocaleString(path,MagickPathExtent,"%s%s%s",folder,name,
    extension);
  zip_stat_init(&attributes);
  if ((zip_stat(lottie_info->archive,path,0,&attributes) != 0) ||
      ((attributes.valid & ZIP_STAT_SIZE) == 0) ||
      (attributes.size >= (zip_uint64_t) UINT_MAX) ||
      (attributes.size >= GetMagickResourceLimit(MemoryResource)))
    return((void *) NULL);
  file=zip_fopen(lottie_info->archive,path,0);
  if (file == (zip_file_t *) NULL)
    return((void *) NULL);
  data=(unsigned char *) AcquireQuantumMemory((size_t) attributes.size+1,
    sizeof(*data));
  if (data != (unsigned char *) NULL)
    {
      while (*length < (size_t) attributes.size)
      {
        count=zip_fread(file,data+(*length),attributes.size-*length);
        if (count <= 0)
          break;
        *length+=(size_t) count;
      }
      data[*length]='\0';
      if (*length != (size_t) attributes.size)
        data=(unsigned char *) RelinquishMagickMemory(data);
    }
  (void) zip_fclose(file);
  return((void *) data);
}

static void *GetLottieAsset(LottieInfo *lottie_info,const char *path,
  const char *type,const char *folder,const char *legacy_folder,size_t *length)
{
  const char
    *name;

  void
    *data;

  /*
    Return an embedded asset, or look for it in the archive by its base name.
  */
  *length=0;
  if (LocaleNCompare(path,"data:",5) == 0)
    {
      const char
        *payload;

      payload=strstr(path,";base64,");
      if ((LocaleNCompare(path+5,type,strlen(type)) != 0) ||
          (payload == (const char *) NULL))
        return((void *) NULL);
      return((void *) Base64Decode(payload+8,length));
    }
  name=strrchr(path,'/');
  name=name == (const char *) NULL ? path : name+1;
  data=GetLottieEntry(lottie_info,folder,name,"",length);
  if (data == (void *) NULL)
    data=GetLottieEntry(lottie_info,legacy_folder,name,"",length);
  return(data);
}

static MagickBooleanType AppendLottieAsset(LottieInfo *lottie_info,
  const char *key,const char *type,const void *data,const size_t length)
{
  char
    *encoding,
    text[MagickPathExtent];

  MagickBooleanType
    status;

  size_t
    encode_length;

  encoding=Base64Encode((const unsigned char *) data,length,&encode_length);
  if (encoding == (char *) NULL)
    return(MagickFalse);
  (void) FormatLocaleString(text,MagickPathExtent,"\"%s\":\"data:%s;base64,",
    key,type);
  status=AppendLottie(lottie_info,text,strlen(text));
  if (status != MagickFalse)
    status=AppendLottie(lottie_info,encoding,encode_length);
  if (status != MagickFalse)
    status=AppendLottie(lottie_info,"\"",1);
  encoding=DestroyString(encoding);
  return(status);
}

static void *GetLottiePNG(const void *data,size_t *length)
{
  ExceptionInfo
    *sans_exception;

  Image
    *image;

  ImageInfo
    *read_info;

  void
    *blob;

  /*
    Decode the image here, subject to our own security policy, rather than
    trust the renderer with it.  Only these raster formats are welcome.
  */
  blob=(void *) NULL;
  read_info=AcquireImageInfo();
  if ((*length > 8) && (memcmp(data,"\211PNG\r\n\032\n",8) == 0))
    (void) CopyMagickString(read_info->magick,"PNG",MagickPathExtent);
  else
    if ((*length > 3) && (memcmp(data,"\377\330\377",3) == 0))
      (void) CopyMagickString(read_info->magick,"JPEG",MagickPathExtent);
    else
      if ((*length > 12) && (memcmp(data,"RIFF",4) == 0) &&
          (memcmp((const char *) data+8,"WEBP",4) == 0))
        (void) CopyMagickString(read_info->magick,"WEBP",MagickPathExtent);
      else
        if ((*length > 6) && (memcmp(data,"GIF8",4) == 0))
          (void) CopyMagickString(read_info->magick,"GIF",MagickPathExtent);
        else
          {
            read_info=DestroyImageInfo(read_info);
            *length=0;
            return(blob);
          }
  sans_exception=AcquireExceptionInfo();
  image=BlobToImage(read_info,data,*length,sans_exception);
  *length=0;
  if (image != (Image *) NULL)
    {
      (void) StripImage(image,sans_exception);
      (void) TransformImageColorspace(image,sRGBColorspace,sans_exception);
      image->depth=8;
      (void) CopyMagickString(image->magick,"PNG32",MagickPathExtent);
      (void) CopyMagickString(read_info->magick,"PNG32",MagickPathExtent);
      read_info->adjoin=MagickFalse;
      blob=ImageToBlob(read_info,image,length,sans_exception);
      image=DestroyImageList(image);
    }
  sans_exception=DestroyExceptionInfo(sans_exception);
  read_info=DestroyImageInfo(read_info);
  return(blob);
}

static MagickBooleanType SanitizeLottieValue(LottieInfo *,const size_t);

static MagickBooleanType SanitizeLottieMember(LottieInfo *lottie_info,
  const char *key,const char *name,const size_t name_length,const size_t depth,
  MagickBooleanType *embed)
{
  char
    *value;

  MagickBooleanType
    status;

  size_t
    length;

  void
    *data;

  /*
    Copy one member of an object.  Within an animation a string is only ever:
      p      an image or audio file,
      u      the folder it is in,
      fPath  a font file, and
      x      a script.
  */
  SkipLottieSpace(lottie_info);
  if ((*lottie_info->p != '"') || ((strcmp(key,"p") != 0) &&
      (strcmp(key,"u") != 0) && (strcmp(key,"fPath") != 0) &&
      ((strcmp(key,"x") != 0) || (lottie_info->expressions != MagickFalse))))
    {
      if ((AppendLottie(lottie_info,name,name_length) == MagickFalse) ||
          (AppendLottie(lottie_info,":",1) == MagickFalse))
        return(MagickFalse);
      return(SanitizeLottieValue(lottie_info,depth));
    }
  value=GetLottieString(lottie_info);
  if (value == (char *) NULL)
    return(MagickFalse);
  status=MagickTrue;
  if (strcmp(key,"p") == 0)
    {
      data=GetLottieAsset(lottie_info,value,"image/","i/","images/",&length);
      if (data != (void *) NULL)
        {
          void
            *blob;

          blob=GetLottiePNG(data,&length);
          data=RelinquishMagickMemory(data);
          if (blob != (void *) NULL)
            {
              status=AppendLottieAsset(lottie_info,"p","image/png",blob,length);
              blob=RelinquishMagickMemory(blob);
              *embed=MagickTrue;
            }
        }
    }
  if (strcmp(key,"fPath") == 0)
    {
      data=GetLottieAsset(lottie_info,value,"font/","f/","fonts/",&length);
      if (data != (void *) NULL)
        {
          if ((length > 4) && (memcmp(data,"\000\001\000\000",4) == 0))
            status=AppendLottieAsset(lottie_info,"fPath","font/ttf",data,
              length);
          else
            if ((length > 4) && (memcmp(data,"OTTO",4) == 0))
              status=AppendLottieAsset(lottie_info,"fPath","font/otf",data,
                length);
          data=RelinquishMagickMemory(data);
        }
    }
  value=DestroyString(value);
  return(status);
}

static MagickBooleanType SanitizeLottieValue(LottieInfo *lottie_info,
  const size_t depth)
{
  char
    *string;

  const char
    *p;

  MagickBooleanType
    embed,
    status;

  size_t
    length;

  /*
    Copy a JSON value, less anything that refers to the outside world.
  */
  if (depth > LottieMaxDepth)
    return(MagickFalse);
  SkipLottieSpace(lottie_info);
  p=lottie_info->p;
  switch (*p)
  {
    case '{':
    {
      lottie_info->p++;
      if (AppendLottie(lottie_info,"{",1) == MagickFalse)
        return(MagickFalse);
      if (IsLottieToken(lottie_info,'}') != MagickFalse)
        return(AppendLottie(lottie_info,"}",1));
      embed=MagickFalse;
      do
      {
        size_t
          offset;

        SkipLottieSpace(lottie_info);
        p=lottie_info->p;
        string=GetLottieString(lottie_info);
        if (string == (char *) NULL)
          return(MagickFalse);
        length=(size_t) (lottie_info->p-p);
        offset=lottie_info->length;
        status=IsLottieToken(lottie_info,':');
        if (status != MagickFalse)
          status=SanitizeLottieMember(lottie_info,string,p,length,depth+1,
            &embed);
        string=DestroyString(string);
        if (status == MagickFalse)
          return(MagickFalse);
        if ((lottie_info->length != offset) &&
            (AppendLottie(lottie_info,",",1) == MagickFalse))
          return(MagickFalse);
      } while (IsLottieToken(lottie_info,',') != MagickFalse);
      if (IsLottieToken(lottie_info,'}') == MagickFalse)
        return(MagickFalse);
      if ((embed != MagickFalse) &&
          (AppendLottie(lottie_info,"\"e\":1,",6) == MagickFalse))
        return(MagickFalse);
      if (lottie_info->json[lottie_info->length-1] == ',')
        lottie_info->length--;
      return(AppendLottie(lottie_info,"}",1));
    }
    case '[':
    {
      lottie_info->p++;
      if (AppendLottie(lottie_info,"[",1) == MagickFalse)
        return(MagickFalse);
      if (IsLottieToken(lottie_info,']') != MagickFalse)
        return(AppendLottie(lottie_info,"]",1));
      do
      {
        if ((SanitizeLottieValue(lottie_info,depth+1) == MagickFalse) ||
            (AppendLottie(lottie_info,",",1) == MagickFalse))
          return(MagickFalse);
      } while (IsLottieToken(lottie_info,',') != MagickFalse);
      if (IsLottieToken(lottie_info,']') == MagickFalse)
        return(MagickFalse);
      lottie_info->length--;
      return(AppendLottie(lottie_info,"]",1));
    }
    case '"':
    {
      string=GetLottieString(lottie_info);
      if (string == (char *) NULL)
        return(MagickFalse);
      string=DestroyString(string);
      return(AppendLottie(lottie_info,p,(size_t) (lottie_info->p-p)));
    }
    default:
    {
      /*
        Number, true, false, or null.
      */
      length=strspn(p,"+-.0123456789Eaeflnrstu");
      if (length == 0)
        return(MagickFalse);
      lottie_info->p+=(ptrdiff_t) length;
      return(AppendLottie(lottie_info,p,length));
    }
  }
}

static MagickBooleanType SkipLottieValue(LottieInfo *lottie_info)
{
  LottieInfo
    skip_info;

  MagickBooleanType
    status;

  /*
    The manifest is small: parse the value and discard it.
  */
  skip_info=(*lottie_info);
  skip_info.json=(char *) NULL;
  skip_info.length=0;
  skip_info.extent=0;
  status=SanitizeLottieValue(&skip_info,0);
  if (skip_info.json != (char *) NULL)
    skip_info.json=(char *) RelinquishMagickMemory(skip_info.json);
  lottie_info->p=skip_info.p;
  return(status);
}

static MagickBooleanType FindLottieMember(LottieInfo *lottie_info,
  const char *name)
{
  char
    *key;

  int
    compare;

  /*
    Position to the value of the named member of an object.
  */
  if (IsLottieToken(lottie_info,'{') == MagickFalse)
    return(MagickFalse);
  do
  {
    key=GetLottieString(lottie_info);
    if (key == (char *) NULL)
      return(MagickFalse);
    compare=strcmp(key,name);
    key=DestroyString(key);
    if (IsLottieToken(lottie_info,':') == MagickFalse)
      return(MagickFalse);
    if (compare == 0)
      return(MagickTrue);
    if (SkipLottieValue(lottie_info) == MagickFalse)
      return(MagickFalse);
  } while (IsLottieToken(lottie_info,',') != MagickFalse);
  return(MagickFalse);
}

static char *GetLottieAnimation(const ImageInfo *image_info,const void *blob,
  const size_t length,size_t *json_length)
{
  char
    *animation,
    *id,
    *manifest;

  const char
    *option;

  LottieInfo
    lottie_info;

  MagickBooleanType
    status;

  size_t
    extent;

  zip_error_t
    error;

  zip_source_t
    *source;

  /*
    Return the sanitized JSON of the archive's initial animation.
  */
  *json_length=0;
  (void) memset(&lottie_info,0,sizeof(lottie_info));
  lottie_info.expressions=IsStringTrue(GetImageOption(image_info,
    "lottie:expressions"));
  zip_error_init(&error);
  source=zip_source_buffer_create(blob,(zip_uint64_t) length,0,&error);
  if (source != (zip_source_t *) NULL)
    {
      lottie_info.archive=zip_open_from_source(source,ZIP_RDONLY,&error);
      if (lottie_info.archive == (zip_t *) NULL)
        zip_source_free(source);
    }
  zip_error_fini(&error);
  if (lottie_info.archive == (zip_t *) NULL)
    return((char *) NULL);
  id=(char *) NULL;
  manifest=(char *) GetLottieEntry(&lottie_info,"manifest",".json","",&extent);
  option=GetImageOption(image_info,"lottie:animation");
  if (option != (const char *) NULL)
    id=ConstantString(option);
  if ((id == (char *) NULL) && (manifest != (char *) NULL))
    {
      /*
        Version 2 of the manifest can name the animation to start with.
      */
      lottie_info.p=manifest;
      if ((FindLottieMember(&lottie_info,"initial") != MagickFalse) &&
          (FindLottieMember(&lottie_info,"animation") != MagickFalse))
        id=GetLottieString(&lottie_info);
      lottie_info.p=manifest;
      if ((id == (char *) NULL) &&
          (FindLottieMember(&lottie_info,"animations") != MagickFalse) &&
          (IsLottieToken(&lottie_info,'[') != MagickFalse) &&
          (FindLottieMember(&lottie_info,"id") != MagickFalse))
        id=GetLottieString(&lottie_info);
    }
  if (manifest != (char *) NULL)
    manifest=(char *) RelinquishMagickMemory(manifest);
  animation=(char *) NULL;
  if (id != (char *) NULL)
    {
      animation=(char *) GetLottieEntry(&lottie_info,"a/",id,".json",&extent);
      if (animation == (char *) NULL)
        animation=(char *) GetLottieEntry(&lottie_info,"animations/",id,
          ".json",&extent);
      id=DestroyString(id);
    }
  if (animation != (char *) NULL)
    {
      lottie_info.p=animation;
      status=SanitizeLottieValue(&lottie_info,0);
      SkipLottieSpace(&lottie_info);
      if ((status == MagickFalse) || (*lottie_info.p != '\0') ||
          (lottie_info.length >= (size_t) UINT_MAX) ||
          (*lottie_info.json != '{'))
        if (lottie_info.json != (char *) NULL)
          lottie_info.json=(char *) RelinquishMagickMemory(lottie_info.json);
      animation=(char *) RelinquishMagickMemory(animation);
    }
  zip_discard(lottie_info.archive);
  *json_length=lottie_info.length;
  return(lottie_info.json);
}

static Image *ReadLOTTIEImage(const ImageInfo *image_info,
  ExceptionInfo *exception)
{
#define ThrowLOTTIEException(severity,tag) \
{ \
  if (canvas != (Tvg_Canvas) NULL) \
    (void) tvg_canvas_destroy(canvas); \
  if (animation != (Tvg_Animation) NULL) \
    (void) tvg_animation_del(animation); \
  if (engine != MagickFalse) \
    (void) tvg_engine_term(); \
  if (pixel_info != (MemoryInfo *) NULL) \
    pixel_info=RelinquishVirtualMemory(pixel_info); \
  ThrowReaderException(severity,tag); \
}

  char
    *json;

  const char
    *map,
    *option;

  const unsigned int
    lsb_first = 1;

  double
    frames_per_second;

  float
    duration,
    height,
    number_frames,
    width;

  Image
    *image;

  MagickBooleanType
    engine,
    status;

  MemoryInfo
    *pixel_info;

  size_t
    columns,
    last,
    length,
    rows,
    scenes;

  ssize_t
    i;

  time_t
    ttl;

  Tvg_Animation
    animation;

  Tvg_Canvas
    canvas;

  Tvg_Paint
    picture;

  uint32_t
    *pixels;

  void
    *blob;

  /*
    Open image file.
  */
  assert(image_info != (const ImageInfo *) NULL);
  assert(image_info->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",
      image_info->filename);
  animation=(Tvg_Animation) NULL;
  canvas=(Tvg_Canvas) NULL;
  engine=MagickFalse;
  pixel_info=(MemoryInfo *) NULL;
  image=AcquireImage(image_info,exception);
  status=OpenBlob(image_info,image,ReadBinaryBlobMode,exception);
  if (status == MagickFalse)
    {
      image=DestroyImageList(image);
      return((Image *) NULL);
    }
  /*
    Extract the animation from the archive.
  */
  length=(size_t) GetBlobSize(image);
  if (length == 0)
    ThrowReaderException(CorruptImageError,"ImproperImageHeader");
  blob=AcquireQuantumMemory(length,sizeof(unsigned char));
  if (blob == (void *) NULL)
    ThrowReaderException(ResourceLimitError,"MemoryAllocationFailed");
  if (ReadBlob(image,length,(unsigned char *) blob) != (ssize_t) length)
    {
      blob=RelinquishMagickMemory(blob);
      ThrowReaderException(CorruptImageError,"UnexpectedEndOfFile");
    }
  json=GetLottieAnimation(image_info,blob,length,&length);
  blob=RelinquishMagickMemory(blob);
  if (json == (char *) NULL)
    ThrowReaderException(CorruptImageError,"ImproperImageHeader");
  /*
    Load the animation.
  */
  if (tvg_engine_init(0) != TVG_RESULT_SUCCESS)
    {
      json=(char *) RelinquishMagickMemory(json);
      ThrowReaderException(CoderError,"UnableToReadImageData");
    }
  engine=MagickTrue;
  animation=tvg_animation_new();
  picture=tvg_animation_get_picture(animation);
  status=tvg_picture_load_data(picture,json,(uint32_t) length,"lottie+json",
    (const char *) NULL,true) == TVG_RESULT_SUCCESS ? MagickTrue : MagickFalse;
  json=(char *) RelinquishMagickMemory(json);
  duration=0.0f;
  height=0.0f;
  number_frames=0.0f;
  width=0.0f;
  if ((status == MagickFalse) ||
      (tvg_picture_get_size(picture,&width,&height) != TVG_RESULT_SUCCESS) ||
      (tvg_animation_get_total_frame(animation,&number_frames) !=
        TVG_RESULT_SUCCESS) ||
      (tvg_animation_get_duration(animation,&duration) != TVG_RESULT_SUCCESS))
    ThrowLOTTIEException(CorruptImageError,"UnableToReadImageData");
  if (!(width > 0.0f) || !(height > 0.0f))
    ThrowLOTTIEException(CorruptImageError,"NegativeOrZeroImageSize");
  if (!(width < (float) MAGICK_INT_MAX) || !(height < (float) MAGICK_INT_MAX))
    ThrowLOTTIEException(ResourceLimitError,"WidthOrHeightExceedsLimit");
  if (!(number_frames > 0.0f) || !(number_frames < (float) MAGICK_INT_MAX) ||
      !(duration > 0.0f) || !(duration < (float) MAGICK_INT_MAX))
    ThrowLOTTIEException(CorruptImageError,"ImproperImageHeader");
  columns=(size_t) ceil((double) width);
  rows=(size_t) ceil((double) height);
  if (image_info->size != (char *) NULL)
    {
      ssize_t
        x = 0,
        y = 0;

      /*
        This is a vector format: render at the requested size.
      */
      (void) ParseMetaGeometry(image_info->size,&x,&y,&columns,&rows);
      if ((columns == 0) || (rows == 0))
        ThrowLOTTIEException(OptionError,"NegativeOrZeroImageSize");
      if ((columns > (size_t) MAGICK_INT_MAX) ||
          (rows > (size_t) MAGICK_INT_MAX))
        ThrowLOTTIEException(ResourceLimitError,"WidthOrHeightExceedsLimit");
      if (tvg_picture_set_size(picture,(float) columns,(float) rows) !=
          TVG_RESULT_SUCCESS)
        ThrowLOTTIEException(CoderError,"UnableToReadImageData");
    }
  /*
    A lower frame rate drops frames, it does not change the playing time.
  */
  scenes=(size_t) MagickMax(floor((double) number_frames+0.5),1.0);
  option=GetImageOption(image_info,"lottie:fps");
  if (option != (const char *) NULL)
    {
      frames_per_second=StringToDouble(option,(char **) NULL);
      if (!(frames_per_second > 0.0))
        ThrowLOTTIEException(OptionError,"InvalidArgument");
      if ((frames_per_second*(double) duration) < (double) scenes)
        scenes=(size_t) MagickMax(floor(frames_per_second*(double) duration+
          0.5),1.0);
    }
  last=scenes;
  if ((image_info->number_scenes != 0) &&
      (image_info->scene < scenes) &&
      (image_info->number_scenes < (scenes-image_info->scene)))
    last=image_info->scene+image_info->number_scenes;
  if (AcquireMagickResource(ListLengthResource,last) == MagickFalse)
    ThrowLOTTIEException(ResourceLimitError,"ListLengthExceedsLimit");
  /*
    Render the animation.
  */
  map=(*(const char *) &lsb_first) == 1 ? "RGBA" : "ABGR";
  pixels=(uint32_t *) NULL;
  ttl=image->ttl;
  for (i=0; i < (ssize_t) last; i++)
  {
    if (i != 0)
      {
        /*
          Allocate next image structure.
        */
        AcquireNextImage(image_info,image,exception);
        if (GetNextImageInList(image) == (Image *) NULL)
          {
            status=MagickFalse;
            break;
          }
        image=SyncNextImageInList(image);
        image->ttl=ttl;  /* the time limit is for the entire animation */
      }
    image->columns=columns;
    image->rows=rows;
    image->depth=8;
    image->alpha_trait=BlendPixelTrait;
    image->dispose=BackgroundDispose;
    image->iterations=0;
    image->scene=(size_t) i;
    image->ticks_per_second=1000;
    image->delay=(size_t) (floor(1000.0*(double) duration*(i+1)/scenes+0.5)-
      floor(1000.0*(double) duration*i/scenes+0.5));
    if (image_info->ping != MagickFalse)
      continue;
    status=SetImageExtent(image,image->columns,image->rows,exception);
    if (status == MagickFalse)
      break;
    if (i == 0)
      {
        /*
          The dimensions are within limits, now create the canvas.  Unlike the
          pixel cache, it must fit in memory.
        */
        if (((MagickSizeType) columns*rows) >=
            (GetMagickResourceLimit(MemoryResource)/sizeof(*pixels)))
          ThrowLOTTIEException(ResourceLimitError,"MemoryAllocationFailed");
        pixel_info=AcquireVirtualMemory(columns,rows*sizeof(*pixels));
        if (pixel_info == (MemoryInfo *) NULL)
          ThrowLOTTIEException(ResourceLimitError,"MemoryAllocationFailed");
        pixels=(uint32_t *) GetVirtualMemoryBlob(pixel_info);
        (void) memset(pixels,0,columns*rows*sizeof(*pixels));
        canvas=tvg_swcanvas_create(TVG_ENGINE_OPTION_DEFAULT);
        if ((canvas == (Tvg_Canvas) NULL) ||
            (tvg_swcanvas_set_target(canvas,pixels,(uint32_t) columns,
              (uint32_t) columns,(uint32_t) rows,TVG_COLORSPACE_ABGR8888S) !=
              TVG_RESULT_SUCCESS) ||
            (tvg_canvas_add(canvas,picture) != TVG_RESULT_SUCCESS))
          ThrowLOTTIEException(CoderError,"UnableToReadImageData");
      }
    /*
      Ignore the status of set frame: it fails if the frame is unchanged.
    */
    (void) tvg_animation_set_frame(animation,(float) ((double) number_frames*i/
      scenes));
    if ((tvg_canvas_update(canvas) != TVG_RESULT_SUCCESS) ||
        (tvg_canvas_draw(canvas,true) != TVG_RESULT_SUCCESS) ||
        (tvg_canvas_sync(canvas) != TVG_RESULT_SUCCESS))
      ThrowLOTTIEException(CoderError,"UnableToReadImageData");
    status=ImportImagePixels(image,0,0,columns,rows,map,CharPixel,pixels,
      exception);
    if (status == MagickFalse)
      break;
    status=SetImageProgress(image,LoadImagesTag,(MagickOffsetType) i,last);
    if (status == MagickFalse)
      break;
  }
  /*
    Relinquish resources.
  */
  if (canvas != (Tvg_Canvas) NULL)
    (void) tvg_canvas_destroy(canvas);
  (void) tvg_animation_del(animation);
  (void) tvg_engine_term();
  if (pixel_info != (MemoryInfo *) NULL)
    pixel_info=RelinquishVirtualMemory(pixel_info);
  if (CloseBlob(image) == MagickFalse)
    status=MagickFalse;
  if (status == MagickFalse)
    return(DestroyImageList(image));
  return(GetFirstImageInList(image));
}
#endif

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   R e g i s t e r L O T T I E I m a g e                                     %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  RegisterLOTTIEImage() adds attributes for the LOTTIE image format to
%  the list of supported formats.  The attributes include the image format
%  tag, a method to read and/or write the format, whether the format
%  supports the saving of more than one frame to the same file or blob,
%  whether the format supports native in-memory I/O, and a brief
%  description of the format.
%
%  The format of the RegisterLOTTIEImage method is:
%
%      size_t RegisterLOTTIEImage(void)
%
*/
ModuleExport size_t RegisterLOTTIEImage(void)
{
  MagickInfo
    *entry;

  entry=AcquireMagickInfo("LOTTIE","LOTTIE","dotLottie animation");
#if defined(MAGICKCORE_THORVG_DELEGATE) && defined(MAGICKCORE_ZIP_DELEGATE)
  entry->decoder=(DecodeImageHandler *) ReadLOTTIEImage;
  {
    char
      version[MagickPathExtent];

    const char
      *thorvg_version;

    if (tvg_engine_version((uint32_t *) NULL,(uint32_t *) NULL,
         (uint32_t *) NULL,&thorvg_version) == TVG_RESULT_SUCCESS)
      {
        (void) FormatLocaleString(version,MagickPathExtent,"ThorVG %s",
          thorvg_version);
        entry->version=ConstantString(version);
      }
  }
#endif
  entry->flags|=CoderDecoderSeekableStreamFlag;
  entry->flags^=CoderDecoderThreadSupportFlag;
  entry->format_type=ExplicitFormatType;
  entry->mime_type=ConstantString("application/zip+dotlottie");
  (void) RegisterMagickInfo(entry);
  return(MagickImageCoderSignature);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   U n r e g i s t e r L O T T I E I m a g e                                 %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  UnregisterLOTTIEImage() removes format registrations made by the
%  LOTTIE module from the list of supported formats.
%
%  The format of the UnregisterLOTTIEImage method is:
%
%      UnregisterLOTTIEImage(void)
%
*/
ModuleExport void UnregisterLOTTIEImage(void)
{
  (void) UnregisterMagickInfo("LOTTIE");
}
