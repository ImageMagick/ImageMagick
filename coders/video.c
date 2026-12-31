/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%                     V   V  IIIII  DDDD   EEEEE   OOO                        %
%                     V   V    I    D   D  E      O   O                       %
%                     V   V    I    D   D  EEE    O   O                       %
%                      V V     I    D   D  E      O   O                       %
%                       V    IIIII  DDDD   EEEEE   OOO                        %
%                                                                             %
%                                                                             %
%                       Read/Write VIDEO Image Format                         %
%                                                                             %
%                              Software Design                                %
%                                   Cristy                                    %
%                                 July 1999                                   %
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
#include "MagickCore/cache.h"
#include "MagickCore/channel.h"
#include "MagickCore/constitute.h"
#include "MagickCore/constitute-private.h"
#include "MagickCore/delegate.h"
#include "MagickCore/delegate-private.h"
#include "MagickCore/exception.h"
#include "MagickCore/exception-private.h"
#include "MagickCore/geometry.h"
#include "MagickCore/image.h"
#include "MagickCore/image-private.h"
#include "MagickCore/layer.h"
#include "MagickCore/list.h"
#include "MagickCore/locale_.h"
#include "MagickCore/log.h"
#include "MagickCore/magick.h"
#include "MagickCore/memory_.h"
#include "MagickCore/module.h"
#include "MagickCore/option.h"
#include "MagickCore/pixel-accessor.h"
#include "MagickCore/policy.h"
#include "MagickCore/policy-private.h"
#include "MagickCore/resource_.h"
#include "MagickCore/quantum-private.h"
#include "MagickCore/static.h"
#include "MagickCore/string_.h"
#include "MagickCore/transform.h"
#include "MagickCore/utility.h"
#include "MagickCore/utility-private.h"

/*
  Global declarations.
*/
static const char
  *intermediate_formats[] =
  {
    "pam",
    "webp"
  };

/*
  Forward declarations.
*/
static MagickBooleanType
  WriteVIDEOImage(const ImageInfo *,Image *,ExceptionInfo *);

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   I s V I D E O                                                             %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  IsVIDEO() returns MagickTrue if the image format type, identified by the
%  magick string, is VIDEO.
%
%  The format of the IsVIDEO method is:
%
%      MagickBooleanType IsVIDEO(const unsigned char *magick,
%        const size_t length)
%
%  A description of each parameter follows:
%
%    o magick: compare image format pattern against these bytes.
%
%    o length: Specifies the length of the magick string.
%
*/

static MagickBooleanType IsPNG(const unsigned char *magick,const size_t length)
{
  if (length < 8)
    return(MagickFalse);
  if (memcmp(magick,"\211PNG\r\n\032\n",8) == 0)
    return(MagickTrue);
  return(MagickFalse);
}

static MagickBooleanType IsVIDEO(const unsigned char *magick,const size_t length)
{
  if (length < 4)
    return(MagickFalse);
  if (memcmp(magick,"\000\000\001\263",4) == 0)
    return(MagickTrue);
  return(MagickFalse);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   R e a d V I D E O I m a g e                                               %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  ReadVIDEOImage() reads an binary file in the VIDEO video stream format and
%  returns it.  It allocates the memory necessary for the new Image structure
%  and returns a pointer to the new image.
%
%  The format of the ReadVIDEOImage method is:
%
%      Image *ReadVIDEOImage(const ImageInfo *image_info,
%        ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image_info: the image info.
%
%    o exception: return any errors or warnings in this structure.
%
*/

static const char *GetIntermediateFormat(const ImageInfo *image_info)
{
  const char
    *option;

  option=GetImageOption(image_info,"video:intermediate-format");
  if (LocaleCompare(option,"pam") == 0)
    return(intermediate_formats[0]);
  if (LocaleCompare(image_info->magick,"APNG") == 0)
    return(intermediate_formats[0]);  /* APNG is lossless */
#if defined(MAGICKCORE_WEBP_DELEGATE)
  return(intermediate_formats[1]);
#else
  return(intermediate_formats[0]);
#endif
}

static Image *ReadVIDEOImage(const ImageInfo *image_info,ExceptionInfo *exception)
{
  const DelegateInfo
    *delegate_info;

  const char
    *delegate_name;

  Image
    *image,
    *images,
    *next;

  ImageInfo
    *read_info;

  MagickBooleanType
    status;

  /*
    Open image file.
  */
  assert(image_info != (const ImageInfo *) NULL);
  assert(image_info->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image_info->filename);
  image=AcquireImage(image_info,exception);
  status=OpenBlob(image_info,image,ReadBinaryBlobMode,exception);
  if (status == MagickFalse)
    {
      image=DestroyImageList(image);
      return((Image *) NULL);
    }
  (void) CloseBlob(image);
  image=DestroyImageList(image);
  /*
    Convert VIDEO to PAM with delegate.
  */
  images=(Image *) NULL;
  read_info=CloneImageInfo(image_info);
  delegate_name="video:decode";
  delegate_info=GetDelegateInfo(delegate_name,(char *) NULL,exception);
  if (delegate_info == (const DelegateInfo *) NULL)
    {
      delegate_name="mpeg:decode";  /* legacy */
      delegate_info=GetDelegateInfo(delegate_name,(char *) NULL,exception);
    }
  if ((delegate_info != (const DelegateInfo *) NULL) &&
      (IsRightsAuthorized(DelegatePolicyDomain,ExecutePolicyRights,delegate_name) == MagickFalse))
    {
      /*
        The delegate is run directly rather than through InvokeDelegate(), so enforce the delegate
        policy on its name here.
      */
      (void) ThrowMagickException(exception,GetMagickModule(),PolicyError,"NotAuthorized","`%s'",
        delegate_name);
      read_info=DestroyImageInfo(read_info);
      return((Image *) NULL);
    }
  if (delegate_info == (const DelegateInfo *) NULL)
    (void) ThrowMagickException(exception,GetMagickModule(),MissingDelegateError,
      "DelegateLibrarySupportNotBuiltIn","`%s' (video decoder)",image_info->magick);
  else
    {
      char
        command[MagickPathExtent],
        message[MagickPathExtent],
        *options,
        *rate;

      const char
        *intermediate_format,
        *option;

      int
        exit_code;

      options=AcquireString("");
      option=GetImageOption(image_info,"video:vsync");
      if (image_info->number_scenes > 0)
        {
          /*
            A huge count means the range is open-ended, so leave it unlimited.
          */
          if (image_info->number_scenes <= (size_t) INT_MAX)
            (void) FormatLocaleString(options,MagickPathExtent,"-vframes %i",
              (int) image_info->number_scenes);
          if (image_info->scene > 0)
            {
              /*
                Skip to the first requested frame; place holders stand in for the skipped frames
                below. By default FFmpeg outputs a constant frame rate: apply it before counting so
                that frames are numbered as they are when the whole video is read.
              */
              (void) FormatLocaleString(command,MagickPathExtent,
                " -filter:v \"%sselect=gte(n\\,%.20g),setpts=PTS-STARTPTS\"",
                (option == (const char *) NULL) || (LocaleCompare(option,"auto") == 0) ||
                (LocaleCompare(option,"cfr") == 0) ? "fps=source_fps," : "",
                (double) image_info->scene);
              (void) ConcatenateMagickString(options,command,MagickPathExtent);
            }
        }
      if (option != (const char *) NULL)
        {
          FormatSanitizedDelegateOption(command,MagickPathExtent," -fps_mode \"%s\"",
            " -fps_mode '%s'",option);
          (void) ConcatenateMagickString(options,command,MagickPathExtent);
        }
      option=GetImageOption(image_info,"video:pixel-format");
      if (option != (const char *) NULL)
        {
          FormatSanitizedDelegateOption(command,MagickPathExtent," -pix_fmt \"%s\"",
            " -pix_fmt '%s'",option);
          (void) ConcatenateMagickString(options,command,MagickPathExtent);
        }
      else
        if (LocaleNCompare(image_info->magick,"APNG",MagickPathExtent) == 0)
          (void) ConcatenateMagickString(options," -pix_fmt rgba",MagickPathExtent);
      intermediate_format=GetIntermediateFormat(image_info);
      (void) FormatLocaleString(command,MagickPathExtent," -vcodec %s",intermediate_format);
      (void) ConcatenateMagickString(options,command,MagickPathExtent);
      (void) AcquireUniqueFilename(read_info->unique);
      (void) AcquireUniqueSymbolicLink(image_info->filename,read_info->filename);
      (void) FormatLocaleString(command,MagickPathExtent,GetDelegateCommands(delegate_info),
        read_info->filename,options,read_info->unique);
      exit_code=ExternalDelegateCommand(MagickFalse,image_info->verbose,command,message,exception);
      rate=strstr(options,"fps=source_fps,");
      if ((exit_code > 0) && (rate != (char *) NULL))
        {
          /*
            FFmpeg 4 has no source_fps: retry, counting the decoded frames.
          */
          (void) memmove(rate,rate+15,strlen(rate+15)+1);
          (void) FormatLocaleString(command,MagickPathExtent,GetDelegateCommands(delegate_info),
            read_info->filename,options,read_info->unique);
          exit_code=ExternalDelegateCommand(MagickFalse,image_info->verbose,command,message,
            exception);
        }
      options=DestroyString(options);
      (void) RelinquishUniqueFileResource(read_info->filename);
      if (exit_code == 0)
        {
          (void) CopyMagickString(read_info->magick,intermediate_format,MagickPathExtent);
          (void) CopyMagickString(read_info->filename,read_info->unique,MagickPathExtent);
          images=ReadImageWithoutPostProcessing(read_info,exception);
        }
      else
        (void) ThrowMagickException(exception,GetMagickModule(),DelegateError,"VideoDelegateFailed",
          "`%s'",*message != '\0' ? message : image_info->filename);
      (void) RelinquishUniqueFileResource(read_info->unique);
      if (images != (Image *) NULL)
        {
          if (image_info->number_scenes != 0)
            {
              Image
                *clone_image;

              ssize_t
                i;

              /*
                Add place holder images to meet the subimage specification requirement.
              */
              if (AcquireMagickResource(ListLengthResource,image_info->scene) == MagickFalse)
                {
                  (void) ThrowMagickException(exception,GetMagickModule(),ResourceLimitError,
                    "ListLengthExceedsLimit","`%s'",image_info->filename);
                  images=DestroyImageList(images);
                  read_info=DestroyImageInfo(read_info);
                  return((Image *) NULL);
                }
              for (i=0; i < (ssize_t) image_info->scene; i++)
              {
                clone_image=CloneImage(images,1,1,MagickTrue,exception);
                if (clone_image != (Image *) NULL)
                  PrependImageToList(&images,clone_image);
              }
            }
          for (next=images; next != (Image *) NULL; next=next->next)
          {
            (void) CopyMagickString(next->filename,image_info->filename,MagickPathExtent);
            (void) CopyMagickString(next->magick,image_info->magick,MagickPathExtent);
          }
        }
    }
  read_info=DestroyImageInfo(read_info);
  return(images);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   R e g i s t e r V I D E O I m a g e                                       %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  RegisterVIDEOImage() adds attributes for the VIDEO image format to
%  the list of supported formats.  The attributes include the image format
%  tag, a method to read and/or write the format, whether the format
%  supports the saving of more than one frame to the same file or blob,
%  whether the format supports native in-memory I/O, and a brief
%  description of the format.
%
%  The format of the RegisterVIDEOImage method is:
%
%      size_t RegisterVIDEOImage(void)
%
*/
ModuleExport size_t RegisterVIDEOImage(void)
{
  MagickInfo
    *entry;

  entry=AcquireMagickInfo("VIDEO","3GP","Media Container");
  entry->decoder=(DecodeImageHandler *) ReadVIDEOImage;
  entry->flags&=~CoderBlobSupportFlag;
  entry->flags|=CoderDecoderSeekableStreamFlag;
  (void) RegisterMagickInfo(entry);
  entry=AcquireMagickInfo("VIDEO","3G2","Media Container");
  entry->decoder=(DecodeImageHandler *) ReadVIDEOImage;
  entry->flags&=~CoderBlobSupportFlag;
  entry->flags|=CoderDecoderSeekableStreamFlag;
  (void) RegisterMagickInfo(entry);
  entry=AcquireMagickInfo("VIDEO","APNG","Animated Portable Network Graphics");
  entry->decoder=(DecodeImageHandler *) ReadVIDEOImage;
  entry->encoder=(EncodeImageHandler *) WriteVIDEOImage;
  entry->magick=(IsImageFormatHandler *) IsPNG;
  entry->mime_type=ConstantString("image/apng");
  entry->flags&=~CoderBlobSupportFlag;
  entry->flags|=CoderDecoderSeekableStreamFlag;
  (void) RegisterMagickInfo(entry);
  entry=AcquireMagickInfo("VIDEO","AVI","Microsoft Audio/Visual Interleaved");
  entry->decoder=(DecodeImageHandler *) ReadVIDEOImage;
  entry->mime_type=ConstantString("video/x-msvideo");
  entry->flags&=~CoderBlobSupportFlag;
  entry->flags|=CoderDecoderSeekableStreamFlag;
  (void) RegisterMagickInfo(entry);
  entry=AcquireMagickInfo("VIDEO","FLV","Flash Video Stream");
  entry->decoder=(DecodeImageHandler *) ReadVIDEOImage;
  entry->encoder=(EncodeImageHandler *) WriteVIDEOImage;
  entry->flags&=~CoderBlobSupportFlag;
  entry->flags|=CoderDecoderSeekableStreamFlag;
  (void) RegisterMagickInfo(entry);
  entry=AcquireMagickInfo("VIDEO","MKV","Multimedia Container");
  entry->decoder=(DecodeImageHandler *) ReadVIDEOImage;
  entry->encoder=(EncodeImageHandler *) WriteVIDEOImage;
  entry->flags&=~CoderBlobSupportFlag;
  entry->flags|=CoderDecoderSeekableStreamFlag;
  (void) RegisterMagickInfo(entry);
  entry=AcquireMagickInfo("VIDEO","MOV","Apple QuickTime Movie");
  entry->decoder=(DecodeImageHandler *) ReadVIDEOImage;
  entry->encoder=(EncodeImageHandler *) WriteVIDEOImage;
  entry->flags&=~CoderBlobSupportFlag;
  entry->flags|=CoderDecoderSeekableStreamFlag;
  (void) RegisterMagickInfo(entry);
  entry=AcquireMagickInfo("VIDEO","MPEG","MPEG Video Stream");
  entry->decoder=(DecodeImageHandler *) ReadVIDEOImage;
  entry->encoder=(EncodeImageHandler *) WriteVIDEOImage;
  entry->magick=(IsImageFormatHandler *) IsVIDEO;
  entry->flags&=~CoderBlobSupportFlag;
  entry->flags|=CoderDecoderSeekableStreamFlag;
  (void) RegisterMagickInfo(entry);
  entry=AcquireMagickInfo("VIDEO","MPG","MPEG Video Stream");
  entry->decoder=(DecodeImageHandler *) ReadVIDEOImage;
  entry->encoder=(EncodeImageHandler *) WriteVIDEOImage;
  entry->magick=(IsImageFormatHandler *) IsVIDEO;
  entry->flags&=~CoderBlobSupportFlag;
  entry->flags|=CoderDecoderSeekableStreamFlag;
  (void) RegisterMagickInfo(entry);
  entry=AcquireMagickInfo("VIDEO","MP4","MPEG-4 Video Stream");
  entry->decoder=(DecodeImageHandler *) ReadVIDEOImage;
  entry->encoder=(EncodeImageHandler *) WriteVIDEOImage;
  entry->flags&=~CoderBlobSupportFlag;
  entry->flags|=CoderDecoderSeekableStreamFlag;
  (void) RegisterMagickInfo(entry);
  entry=AcquireMagickInfo("VIDEO","M2V","MPEG Video Stream");
  entry->decoder=(DecodeImageHandler *) ReadVIDEOImage;
  entry->encoder=(EncodeImageHandler *) WriteVIDEOImage;
  entry->magick=(IsImageFormatHandler *) IsVIDEO;
  entry->flags&=~CoderBlobSupportFlag;
  entry->flags|=CoderDecoderSeekableStreamFlag;
  (void) RegisterMagickInfo(entry);
  entry=AcquireMagickInfo("VIDEO","M4V","Raw MPEG-4 Video");
  entry->decoder=(DecodeImageHandler *) ReadVIDEOImage;
  entry->encoder=(EncodeImageHandler *) WriteVIDEOImage;
  entry->flags&=~CoderBlobSupportFlag;
  entry->flags|=CoderDecoderSeekableStreamFlag;
  (void) RegisterMagickInfo(entry);
  entry=AcquireMagickInfo("VIDEO","WEBM","Open Web Media");
  entry->decoder=(DecodeImageHandler *) ReadVIDEOImage;
  entry->encoder=(EncodeImageHandler *) WriteVIDEOImage;
  entry->flags&=~CoderBlobSupportFlag;
  entry->flags|=CoderDecoderSeekableStreamFlag;
  (void) RegisterMagickInfo(entry);
  entry=AcquireMagickInfo("VIDEO","WMV","Windows Media Video");
  entry->decoder=(DecodeImageHandler *) ReadVIDEOImage;
  entry->encoder=(EncodeImageHandler *) WriteVIDEOImage;
  entry->flags&=~CoderBlobSupportFlag;
  entry->flags|=CoderDecoderSeekableStreamFlag;
  (void) RegisterMagickInfo(entry);
  return(MagickImageCoderSignature);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   U n r e g i s t e r V I D E O I m a g e                                   %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  UnregisterVIDEOImage() removes format registrations made by the
%  VIDEO module from the list of supported formats.
%
%  The format of the UnregisterVIDEOImage method is:
%
%      UnregisterVIDEOImage(void)
%
*/
ModuleExport void UnregisterVIDEOImage(void)
{
  (void) UnregisterMagickInfo("WMV");
  (void) UnregisterMagickInfo("WEBM");
  (void) UnregisterMagickInfo("MOV");
  (void) UnregisterMagickInfo("M4V");
  (void) UnregisterMagickInfo("M2V");
  (void) UnregisterMagickInfo("MP4");
  (void) UnregisterMagickInfo("MPG");
  (void) UnregisterMagickInfo("MPEG");
  (void) UnregisterMagickInfo("MKV");
  (void) UnregisterMagickInfo("FLV");
  (void) UnregisterMagickInfo("AVI");
  (void) UnregisterMagickInfo("APNG");
  (void) UnregisterMagickInfo("3G2");
  (void) UnregisterMagickInfo("3GP");
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   W r i t e V I D E O I m a g e                                             %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  WriteVIDEOImage() writes an image to a file in VIDEO video stream format.
%  Lawrence Livermore National Laboratory (LLNL) contributed code to adjust
%  the VIDEO parameters to correspond to the compression quality setting.
%
%  The format of the WriteVIDEOImage method is:
%
%      MagickBooleanType WriteVIDEOImage(const ImageInfo *image_info,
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
static MagickBooleanType CopyDelegateFile(const char *source,const char *destination,
  ExceptionInfo *exception)
{
  int
    destination_file,
    source_file;

  MagickBooleanType
    status;

  size_t
    i,
    quantum;

  ssize_t
    count;

  struct stat
    attributes;

  unsigned char
    *buffer;

  assert(source != (const char *) NULL);
  assert(destination != (char *) NULL);
  /*
    Copy source file to destination.
  */
  if (IsPathAuthorized(WritePolicyRights,destination) == MagickFalse)
    ThrowPolicyException(destination,MagickFalse);
  /*
    Open the source first so a missing source never truncates an existing destination.
  */
  source_file=open_utf8(source,O_RDONLY | O_CLOEXEC | O_BINARY,0);
  if (source_file == -1)
    {
      (void) ThrowMagickException(exception,GetMagickModule(),FileOpenError,"UnableToOpenFile",
        "`%s'",source);
      return(MagickFalse);
    }
  if (strcmp(destination,"-") == 0)
    {
      destination_file=fileno(stdout);
#if defined(MAGICKCORE_WINDOWS_SUPPORT) || defined(__OS2__)
      (void) setmode(destination_file,O_BINARY);
#endif
    }
  else
    destination_file=open_utf8(destination,O_WRONLY | O_CLOEXEC | O_BINARY | O_CREAT | O_TRUNC,
      S_MODE);
  if (destination_file == -1)
    {
      (void) close_utf8(source_file);
      (void) ThrowMagickException(exception,GetMagickModule(),FileOpenError,"UnableToOpenFile",
        "`%s'",destination);
      return(MagickFalse);
    }
  quantum=(size_t) MagickMaxBufferExtent;
  if ((fstat(source_file,&attributes) == 0) && (attributes.st_size > 0))
    quantum=(size_t) MagickMin((double) attributes.st_size,MagickMaxBufferExtent);
  buffer=(unsigned char *) AcquireQuantumMemory(quantum,sizeof(*buffer));
  if (buffer == (unsigned char *) NULL)
    {
      (void) close_utf8(source_file);
      if (strcmp(destination,"-") != 0)
        (void) close_utf8(destination_file);
      (void) ThrowMagickException(exception,GetMagickModule(),ResourceLimitError,
        "MemoryAllocationFailed","`%s'",source);
      return(MagickFalse);
    }
  status=MagickTrue;
  i=0;
  for ( ; ; )
  {
    size_t
      offset;

    count=(ssize_t) read(source_file,buffer,quantum);
    if (count == 0)
      break;
    if (count < 0)
      {
        status=MagickFalse;
        break;
      }
    for (offset=0; offset < (size_t) count; )
    {
      ssize_t
        written;

      written=(ssize_t) write(destination_file,buffer+offset,(size_t) count-offset);
      if (written <= 0)
        {
          status=MagickFalse;
          break;
        }
      offset+=(size_t) written;
    }
    if (status == MagickFalse)
      break;
    i+=(size_t) count;
  }
  if (strcmp(destination,"-") != 0)
    if (close_utf8(destination_file) != 0)
      status=MagickFalse;
  (void) close_utf8(source_file);
  buffer=(unsigned char *) RelinquishMagickMemory(buffer);
  if (status == MagickFalse)
    (void) ThrowMagickException(exception,GetMagickModule(),FileOpenError,"UnableToWriteFile",
      "`%s'",destination);
  return((status != MagickFalse) && (i != 0) ? MagickTrue : MagickFalse);
}

#define APNGMinimumDelay 0.000016
#define VideoFrameRate 25.0  /* FFmpeg's default rate for an image sequence */

static double GetFrameDuration(const Image *image)
{
  return((double) image->delay / MagickMax((double) image->ticks_per_second,1.0));
}

static ssize_t GetFrameRepeat(const Image *image,double *remainder)
{
  double
    extent,
    repeat;

  /*
    Number of video frames that show this image for its delay. Carry the rounding error to the next
    image so that it does not accumulate.
  */
  extent=VideoFrameRate*GetFrameDuration(image)+(*remainder);
  repeat=MagickMax(floor(extent+0.5),1.0);
  *remainder=MagickMax(extent-repeat,-0.5);
  return(CastDoubleToSsizeT(repeat));
}

static MagickBooleanType WriteAPNGTimestamps(FILE *file,const size_t first,const size_t end,
  Image **frame,double *timestamp)
{
  size_t
    middle;

  if (end-first == 1)
    {
      if (FormatLocaleFile(file,"%.0f",*timestamp) < 0)
        return(MagickFalse);
      /* APNG's 16-bit denominator limits its smallest positive delay. */
      *timestamp+=1.0e6*MagickMax(APNGMinimumDelay,GetFrameDuration(*frame));
      *frame=GetNextImageInList(*frame);
      return(MagickTrue);
    }
  /* Use a balanced expression so FFmpeg need not scan all frame times. */
  middle=first+(end-first)/2;
  if ((FormatLocaleFile(file,"if(lt(N\\,%.20g)\\,",(double) middle) < 0) ||
      (WriteAPNGTimestamps(file,first,middle,frame,timestamp) == MagickFalse) ||
      (FormatLocaleFile(file,"\\,") < 0) ||
      (WriteAPNGTimestamps(file,middle,end,frame,timestamp) == MagickFalse) ||
      (FormatLocaleFile(file,")") < 0))
    return(MagickFalse);
  return(MagickTrue);
}

static MagickBooleanType WriteAPNGTiming(const char *path,Image *image,const size_t count,
  ExceptionInfo *exception)
{
  double
    timestamp;

  FILE
    *file;

  MagickBooleanType
    status;

  /* A filter script keeps long animations out of the delegate command line. */
  file=fopen_utf8(path,"wb");
  if (file == (FILE *) NULL)
    {
      (void) ThrowMagickException(exception,GetMagickModule(),FileOpenError,"UnableToOpenFile",
        "`%s'",path);
      return(MagickFalse);
    }
  timestamp=0.0;
  status=MagickFalse;
  if (FormatLocaleFile(file,"settb=1/1000000,setpts=") >= 0)
    status=WriteAPNGTimestamps(file,0,count,&image,&timestamp);
  if (fclose(file) != 0)
    status=MagickFalse;
  if (status == MagickFalse)
    (void) ThrowMagickException(exception,GetMagickModule(),FileOpenError,"UnableToWriteFile",
      "`%s'",path);
  return(status);
}

static MagickBooleanType IsCanvasCovered(const Image *image)
{
  if ((image->page.width == 0) || (image->page.height == 0))
    return(MagickTrue);
  return((image->page.x == 0) && (image->page.y == 0) &&
    (image->page.width == image->columns) && (image->page.height == image->rows) ? MagickTrue :
    MagickFalse);
}

static MagickBooleanType IsOverlayFrame(const Image *previous,const Image *image,
  ExceptionInfo *exception)
{
  const Quantum
    *p,
    *q;

  ssize_t
    x,
    y;

  /*
    Is the previous frame visible around or below the image?  Images of different sizes that cover
    their canvas are not frames of an animation.
  */
  if ((image->columns != previous->columns) || (image->rows != previous->rows) ||
      (image->page.x != previous->page.x) || (image->page.y != previous->page.y))
    return((IsCanvasCovered(image) == MagickFalse) ||
      (IsCanvasCovered(previous) == MagickFalse) ? MagickTrue : MagickFalse);
  if (previous->dispose == PreviousDispose)
    return(MagickTrue);
  if (image->alpha_trait == UndefinedPixelTrait)
    return(MagickFalse);
  if ((previous->dispose != NoneDispose) && ((previous->dispose != UndefinedDispose) ||
      (LocaleCompare(image->magick,"GIF") != 0) ||
      (LocaleCompare(image->magick_filename,previous->magick_filename) != 0)))
    return(MagickFalse);
  for (y=0; y < (ssize_t) image->rows; y++)
  {
    p=GetVirtualPixels(previous,0,y,previous->columns,1,exception);
    q=GetVirtualPixels(image,0,y,image->columns,1,exception);
    if ((p == (const Quantum *) NULL) || (q == (const Quantum *) NULL))
      break;
    for (x=0; x < (ssize_t) image->columns; x++)
    {
      if ((GetPixelAlpha(previous,p) >= (Quantum) (QuantumRange/2)) &&
          (GetPixelAlpha(image,q) <= (Quantum) TransparentAlpha))
        return(MagickTrue);
      p+=(ptrdiff_t) GetPixelChannels(previous);
      q+=(ptrdiff_t) GetPixelChannels(image);
    }
  }
  return(MagickFalse);
}

static MagickBooleanType WriteVIDEOImage(const ImageInfo *image_info,Image *image,
  ExceptionInfo *exception)
{
  char
    basename[MagickPathExtent],
    filename[MagickPathExtent];

  const char
    *delegate_name,
    *intermediate_format;

  const DelegateInfo
    *delegate_info;

  double
    delay,
    remainder;

  Image
    *clone_images,
    *p;

  ImageInfo
    *write_info;

  int
    file;

  MagickBooleanType
    status,
    variable_frame_rate;

  size_t
    count,
    length,
    scene;

  ssize_t
    i,
    length_of_delay_loop;

  unsigned char
    *blob;

  /*
    Open output image file.
  */
  assert(image_info != (const ImageInfo *) NULL);
  assert(image_info->signature == MagickCoreSignature);
  assert(image != (Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
  /*
    Write intermediate files.
  */
  for (p=GetNextImageInList(image); p != (Image *) NULL; p=GetNextImageInList(p))
    if (IsOverlayFrame(GetPreviousImageInList(p),p,exception) != MagickFalse)
      break;
  if (p != (Image *) NULL)
    clone_images=CoalesceImages(image,exception);
  else
    clone_images=CloneImageList(image,exception);
  if (clone_images == (Image *) NULL)
    return(MagickFalse);
  /*
    FFmpeg takes the pixel format from the first image.
  */
  if (clone_images->alpha_trait == UndefinedPixelTrait)
    for (p=GetNextImageInList(clone_images); p != (Image *) NULL; p=GetNextImageInList(p))
      if (p->alpha_trait != UndefinedPixelTrait)
        {
          (void) SetImageAlphaChannel(clone_images,OpaqueAlphaChannel,exception);
          break;
        }
  *basename='\0';
  file=AcquireUniqueFileResource(basename);
  if (file == -1)
    {
      (void) ThrowMagickException(exception,GetMagickModule(),FileOpenError,
        "UnableToCreateTemporaryFile","`%s'",image->filename);
      clone_images=DestroyImageList(clone_images);
      return(MagickFalse);
    }
  (void) close_utf8(file);
  (void) FormatLocaleString(clone_images->filename,MagickPathExtent,"%s",basename);
  count=0;
  remainder=0.0;
  write_info=CloneImageInfo(image_info);
  write_info->file=(FILE *) NULL;
  *write_info->magick='\0';
  status=MagickTrue;
  intermediate_format=GetIntermediateFormat(image_info);
  for (p=clone_images; p != (Image *) NULL; p=GetNextImageInList(p))
  {
    char
      previous_image[MagickPathExtent];

    blob=(unsigned char *) NULL;
    length=0;
    scene=p->scene;
    if (LocaleNCompare(image_info->magick,"APNG",MagickPathExtent) == 0)
      length_of_delay_loop=1;
    else
      length_of_delay_loop=GetFrameRepeat(p,&remainder);
    for (i=0; i < length_of_delay_loop; i++)
    {
      p->scene=count;
      count++;
      status=MagickFalse;
      switch (i)
      {
        case 0:
        {
          Image
            *frame;

          (void) FormatLocaleString(p->filename,MagickPathExtent,"%s%.17g.%s",basename,
            (double) p->scene,intermediate_format);
          (void) FormatLocaleString(filename,MagickPathExtent,"%s%.17g.%s",basename,
            (double) p->scene,intermediate_format);
          (void) FormatLocaleString(previous_image,MagickPathExtent,"%s%.17g.%s",basename,
            (double) p->scene,intermediate_format);
          frame=CloneImage(p,0,0,MagickTrue,exception);
          if (frame == (Image *) NULL)
            break;
          /* PAM, and so FFmpeg, allows at most 16 bits per sample. */
          frame->depth=MagickMin(frame->depth,16);
          status=WriteImage(write_info,frame,exception);
          frame=DestroyImage(frame);
          break;
        }
        case 1:
        {
          blob=(unsigned char *) FileToBlob(previous_image,SIZE_MAX,&length,exception);
          magick_fallthrough;
        }
        default:
        {
          (void) FormatLocaleString(filename,MagickPathExtent,"%s%.17g.%s",basename,
            (double) p->scene,intermediate_format);
          if (length > 0)
            status=BlobToFile(filename,blob,length,exception);
          break;
        }
      }
      if (image->debug != MagickFalse)
        {
          if (status != MagickFalse)
            (void) LogMagickEvent(CoderEvent,GetMagickModule(),
              "%.17g. Wrote %s file for scene %.17g:",(double) i,intermediate_format,
              (double) p->scene);
          else
            (void) LogMagickEvent(CoderEvent,GetMagickModule(),
              "%.17g. Failed to write %s file for scene %.17g:",(double) i,intermediate_format,
              (double) p->scene);
          (void) LogMagickEvent(CoderEvent,GetMagickModule(),"%s",filename);
        }
      if (status == MagickFalse)
        break;
    }
    p->scene=scene;
    if (blob != (unsigned char *) NULL)
      blob=(unsigned char *) RelinquishMagickMemory(blob);
    if (status == MagickFalse)
      break;
  }
  /*
    Convert PAM to VIDEO.
  */
  delegate_name="video:encode";
  delegate_info=GetDelegateInfo((char *) NULL,delegate_name,exception);
  if (delegate_info == (const DelegateInfo *) NULL)
    {
      delegate_name="mpeg:encode";  /* legacy */
      delegate_info=GetDelegateInfo((char *) NULL,delegate_name,exception);
    }
  if (status == MagickFalse)
    delegate_info=(const DelegateInfo *) NULL;
  else
    if (delegate_info == (const DelegateInfo *) NULL)
      {
        (void) ThrowMagickException(exception,GetMagickModule(),MissingDelegateError,
          "DelegateLibrarySupportNotBuiltIn","`%s' (video encoder)",image_info->magick);
        status=MagickFalse;
      }
    else
      if (IsRightsAuthorized(DelegatePolicyDomain,ExecutePolicyRights,delegate_name) == MagickFalse)
        {
          /*
            The delegate is run directly rather than through InvokeDelegate(), so enforce the
            delegate policy on its name here.
          */
          (void) ThrowMagickException(exception,GetMagickModule(),PolicyError,"NotAuthorized",
            "`%s'",delegate_name);
          delegate_info=(const DelegateInfo *) NULL;
          status=MagickFalse;
        }
  variable_frame_rate=MagickFalse;
  if ((delegate_info != (const DelegateInfo *) NULL) &&
      (LocaleNCompare(image_info->magick,"APNG",MagickPathExtent) == 0))
    {
      delay=GetFrameDuration(clone_images);
      for (p=GetNextImageInList(clone_images); p != (Image *) NULL; p=GetNextImageInList(p))
        if (GetFrameDuration(p) != delay)
          {
            variable_frame_rate=MagickTrue;
            break;
          }
      if (variable_frame_rate != MagickFalse)
        {
          status=WriteAPNGTiming(basename,clone_images,count,exception);
          if (status == MagickFalse)
            delegate_info=(const DelegateInfo *) NULL;
        }
    }
  if (delegate_info != (const DelegateInfo *) NULL)
    {
      char
        command[MagickPathExtent],
        message[MagickPathExtent],
        *options,
        timing[MagickPathExtent];

      const char
        *option;

      int
        exit_code;

      *timing='\0';
      options=AcquireString("");
      (void) FormatLocaleString(options,MagickPathExtent,"-plays %i",
        (int) clone_images->iterations);
      option=GetImageOption(image_info,"video:pixel-format");
      if (option != (const char *) NULL)
        {
          FormatSanitizedDelegateOption(command,MagickPathExtent," -pix_fmt \"%s\"",
            " -pix_fmt '%s'",option);
          (void) ConcatenateMagickString(options,command,MagickPathExtent);
        }
      if (variable_frame_rate != MagickFalse)
        {
          double
            final_delay;

          FormatSanitizedDelegateOption(timing,MagickPathExtent," -filter_script:v \"%s\" -vsync 0",
            " -filter_script:v '%s' -vsync 0",basename);
          /* The final frame has no following timestamp to set its duration. */
          final_delay=GetFrameDuration(GetLastImageInList(clone_images));
          (void) FormatLocaleString(command,MagickPathExtent,
            " -enc_time_base 1/1000000 -final_delay %.6f",MagickMax(APNGMinimumDelay,final_delay));
          (void) ConcatenateMagickString(options,command,MagickPathExtent);
        }
      else
        if (LocaleNCompare(image_info->magick,"APNG",MagickPathExtent) == 0)
          {
            double
              time_per_frame;

            time_per_frame=GetFrameDuration(clone_images);
            if (time_per_frame > 0.0)
              {
                (void) FormatLocaleString(command,MagickPathExtent,
                  " -filter:v \"setpts=(25*%.17g)*PTS\" -r 1/%.17g",time_per_frame,time_per_frame);
                (void) ConcatenateMagickString(options,command,MagickPathExtent);
              }
          }
      (void) AcquireUniqueFilename(write_info->unique);
      length=strlen(options);
      (void) ConcatenateMagickString(options,timing,MagickPathExtent);
      (void) FormatLocaleString(command,MagickPathExtent,GetDelegateCommands(delegate_info),
        basename,intermediate_format,options,write_info->unique,image_info->magick);
      exit_code=ExternalDelegateCommand(MagickFalse,image_info->verbose,command,message,exception);
      if ((exit_code > 0) && (variable_frame_rate != MagickFalse))
        {
          /*
            FFmpeg 9 removed -filter_script and -vsync; retry with the options that replaced them.
          */
          options[length]='\0';
          FormatSanitizedDelegateOption(timing,MagickPathExtent,
            " -/filter:v \"%s\" -fps_mode passthrough"," -/filter:v '%s' -fps_mode passthrough",
            basename);
          (void) ConcatenateMagickString(options,timing,MagickPathExtent);
          (void) FormatLocaleString(command,MagickPathExtent,GetDelegateCommands(delegate_info),
            basename,intermediate_format,options,write_info->unique,image_info->magick);
          exit_code=ExternalDelegateCommand(MagickFalse,image_info->verbose,command,message,
            exception);
        }
      options=DestroyString(options);
      status=exit_code == 0 ? MagickTrue : MagickFalse;
      (void) FormatLocaleString(filename,MagickPathExtent,"%s.%s",write_info->unique,
        image_info->magick);
      if (status != MagickFalse)
        status=CopyDelegateFile(filename,image->filename,exception);
      else
        (void) ThrowMagickException(exception,GetMagickModule(),DelegateError,"VideoDelegateFailed",
          "`%s'",*message != '\0' ? message : image->filename);
      /*
        A failed delegate can leave a partial file behind.
      */
      (void) RelinquishUniqueFileResource(filename);
      (void) RelinquishUniqueFileResource(write_info->unique);
  }
  write_info=DestroyImageInfo(write_info);
  /*
    Relinquish resources.
  */
  for (scene=0; scene < count; scene++)
  {
    (void) FormatLocaleString(filename,MagickPathExtent,"%s%.17g.%s",basename,(double) scene,
      intermediate_format);
    (void) RelinquishUniqueFileResource(filename);
  }
  (void) RelinquishUniqueFileResource(basename);
  clone_images=DestroyImageList(clone_images);
  return(status);
}
