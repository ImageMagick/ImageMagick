/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%                              JJJ  X   X  L                                  %
%                               J    X X   L                                  %
%                               J     X    L                                  %
%                            J  J    X X   L                                  %
%                             JJ    X   X  LLLLL                              %
%                                                                             %
%                                                                             %
%                          JPEG XL (ISO/IEC 18181)                            %
%                                                                             %
%                               Dirk Lemstra                                  %
%                               December 2020                                 %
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
#include "MagickCore/cache.h"
#include "MagickCore/channel.h"
#include "MagickCore/colorspace-private.h"
#include "MagickCore/exception.h"
#include "MagickCore/exception-private.h"
#include "MagickCore/image.h"
#include "MagickCore/image-private.h"
#include "MagickCore/layer.h"
#include "MagickCore/list.h"
#include "MagickCore/magick.h"
#include "MagickCore/memory_.h"
#include "MagickCore/monitor.h"
#include "MagickCore/monitor-private.h"
#include "MagickCore/option.h"
#include "MagickCore/profile-private.h"
#include "MagickCore/property.h"
#include "MagickCore/resource_.h"
#include "MagickCore/static.h"
#include "MagickCore/string_.h"
#include "MagickCore/string-private.h"
#include "MagickCore/module.h"
#if defined(MAGICKCORE_JXL_DELEGATE)
#include <jxl/decode.h>
#include <jxl/encode.h>
#include <jxl/thread_parallel_runner.h>
#include <jxl/version.h>
#endif

/*
  Typedef declarations.
*/
typedef struct MemoryManagerInfo
{
  Image
    *image;

  ExceptionInfo
    *exception;
} MemoryManagerInfo;

#if defined(MAGICKCORE_JXL_DELEGATE)
/*
  Forward declarations.
*/
static MagickBooleanType
  WriteJXLImage(const ImageInfo *,Image *,ExceptionInfo *);

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   I s J X L                                                                 %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  IsJXL() returns MagickTrue if the image format type, identified by the
%  magick string, is JXL.
%
%  The format of the IsJXL  method is:
%
%      MagickBooleanType IsJXL(const unsigned char *magick,const size_t length)
%
%  A description of each parameter follows:
%
%    o magick: compare image format pattern against these bytes.
%
%    o length: Specifies the length of the magick string.
%
*/
static MagickBooleanType IsJXL(const unsigned char *magick,const size_t length)
{
  JxlSignature
    signature = JxlSignatureCheck(magick,length);

  if ((signature == JXL_SIG_NOT_ENOUGH_BYTES) || (signature == JXL_SIG_INVALID))
    return(MagickFalse);
  return(MagickTrue);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   R e a d J X L I m a g e                                                   %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  ReadJXLImage() reads a JXL image file and returns it.  It allocates
%  the memory necessary for the new Image structure and returns a pointer to
%  the new image.
%
%  The format of the ReadJXLImage method is:
%
%      Image *ReadJXLImage(const ImageInfo *image_info,
%        ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image_info: the image info.
%
%    o exception: return any errors or warnings in this structure.
%
*/

static void *JXLAcquireMemory(void *opaque,size_t size)
{
  unsigned char
    *data;

  data=(unsigned char *) AcquireQuantumMemory(size,sizeof(*data));
  if (data == (unsigned char *) NULL)
    {
      MemoryManagerInfo
        *memory_manager_info;

      memory_manager_info=(MemoryManagerInfo *) opaque;
      (void) ThrowMagickException(memory_manager_info->exception,
        GetMagickModule(),CoderError,"MemoryAllocationFailed","`%s'",
        memory_manager_info->image->filename);
    }
  return(data);
}

static inline StorageType JXLDataTypeToStorageType(Image *image,
  const JxlDataType data_type,ExceptionInfo *exception)
{
  switch (data_type)
  {
    case JXL_TYPE_FLOAT:
      return(FloatPixel);
    case JXL_TYPE_FLOAT16:
      (void) SetImageProperty(image,"quantum:format","floating-point",
        exception);
      return(FloatPixel);
    case JXL_TYPE_UINT16:
      return(ShortPixel);
    case JXL_TYPE_UINT8:
      return(CharPixel);
    default:
      return(UndefinedPixel);
  }
}

static inline JxlOrientation OrientationToJXLOrientation(
  const OrientationType orientation)
{
  switch (orientation)
  {
    default:
    case TopLeftOrientation:
      return(JXL_ORIENT_IDENTITY);
    case TopRightOrientation:
      return(JXL_ORIENT_FLIP_HORIZONTAL);
    case BottomRightOrientation:
      return(JXL_ORIENT_ROTATE_180);
    case BottomLeftOrientation:
      return(JXL_ORIENT_FLIP_VERTICAL);
    case LeftTopOrientation:
      return(JXL_ORIENT_TRANSPOSE);
    case RightTopOrientation:
      return(JXL_ORIENT_ROTATE_90_CW);
    case RightBottomOrientation:
      return(JXL_ORIENT_ANTI_TRANSPOSE);
    case LeftBottomOrientation:
      return(JXL_ORIENT_ROTATE_90_CCW);
  }
}

static inline OrientationType JXLOrientationToOrientation(
  const JxlOrientation orientation)
{
  switch (orientation)
  {
    default:
    case JXL_ORIENT_IDENTITY:
      return(TopLeftOrientation);
    case JXL_ORIENT_FLIP_HORIZONTAL:
      return(TopRightOrientation);
    case JXL_ORIENT_ROTATE_180:
      return(BottomRightOrientation);
    case JXL_ORIENT_FLIP_VERTICAL:
      return(BottomLeftOrientation);
    case JXL_ORIENT_TRANSPOSE:
      return(LeftTopOrientation);
    case JXL_ORIENT_ROTATE_90_CW:
      return(RightTopOrientation);
    case JXL_ORIENT_ANTI_TRANSPOSE:
      return(RightBottomOrientation);
    case JXL_ORIENT_ROTATE_90_CCW:
      return(LeftBottomOrientation);
  }
}

static void JXLRelinquishMemory(void *magick_unused(opaque),void *address)
{
  magick_unreferenced(opaque);
  (void) RelinquishMagickMemory(address);
}

static inline void JXLSetMemoryManager(JxlMemoryManager *memory_manager,
  MemoryManagerInfo *memory_manager_info,Image *image,ExceptionInfo *exception)
{
  memory_manager_info->image=image;
  memory_manager_info->exception=exception;
  memory_manager->opaque=memory_manager_info;
  memory_manager->alloc=JXLAcquireMemory;
  memory_manager->free=JXLRelinquishMemory;
}

static inline void JXLSetFormat(Image *image,JxlPixelFormat *pixel_format,
  ExceptionInfo *exception)
{
  const char
    *property;

  pixel_format->num_channels=((image->alpha_trait & BlendPixelTrait) != 0) ?
    4U : 3U;
  if (IsGrayColorspace(image->colorspace) != MagickFalse)
    pixel_format->num_channels=((image->alpha_trait & BlendPixelTrait) != 0) ?
      2U : 1U;
  pixel_format->data_type=(image->depth > 16) ? JXL_TYPE_FLOAT :
    (image->depth > 8) ? JXL_TYPE_UINT16 : JXL_TYPE_UINT8;
  property=GetImageProperty(image,"quantum:format",exception);
  if (property != (char *) NULL)
    {
      QuantumFormatType format = (QuantumFormatType) ParseCommandOption(
        MagickQuantumFormatOptions,MagickFalse,property);
      if ((format == FloatingPointQuantumFormat) &&
          (pixel_format->data_type == JXL_TYPE_UINT16))
        {
          /*
            Request 32-bit floats: the pixels are imported as FloatPixel, a
            half-float buffer would be under-sized and misinterpreted.
          */
          pixel_format->data_type=JXL_TYPE_FLOAT;
          (void) SetImageProperty(image,"quantum:format","floating-point",
            exception);
        }
    }
}

static inline void JXLInitImage(Image *image,JxlBasicInfo *basic_info,
  ExceptionInfo *exception)
{
  image->columns=basic_info->xsize;
  image->rows=basic_info->ysize;
  image->depth=basic_info->bits_per_sample;
  if (basic_info->exponent_bits_per_sample != 0)
    {
      /*
        Floating-point samples, e.g. half floats, can exceed the range of an
        integer buffer.
      */
      (void) SetImageProperty(image,"quantum:format","floating-point",
        exception);
    }
  if (basic_info->num_color_channels == 1)
    image->colorspace=GRAYColorspace;
  if (basic_info->alpha_bits != 0)
    image->alpha_trait=BlendPixelTrait;
  image->orientation=JXLOrientationToOrientation(basic_info->orientation);
  if (basic_info->have_animation == JXL_TRUE)
    {
      if ((basic_info->animation.tps_numerator > 0) &&
          (basic_info->animation.tps_denominator > 0))
        image->ticks_per_second=(ssize_t) basic_info->animation.tps_numerator;
      image->iterations=basic_info->animation.num_loops;
    }
}

static inline size_t JXLGetDelay(const JxlBasicInfo *basic_info,
  const uint32_t duration)
{
  uint64_t
    delay;

  /*
    The image ticks per second is tps_numerator, the duration is in units of
    tps_denominator ticks.
  */
  delay=(uint64_t) duration;
  if ((basic_info->have_animation == JXL_TRUE) &&
      (basic_info->animation.tps_numerator > 0) &&
      (basic_info->animation.tps_denominator > 0))
    delay*=(uint64_t) basic_info->animation.tps_denominator;
  return((size_t) MagickMin(delay,(uint64_t) MAGICK_SSIZE_MAX));
}

static inline size_t JXLGetMaxBoxSize(void)
{
  return(MagickMin(GetMaxProfileSize(),(size_t) 16*1024*1024));
}

static inline void JXLReleaseBoxBuffer(JxlDecoder *jxl_info,
  StringInfo *profile)
{
  size_t
    length,
    remaining;

  /*
    Release the box buffer and trim the profile to the bytes written.
  */
  remaining=JxlDecoderReleaseBoxBuffer(jxl_info);
  if (profile != (StringInfo *) NULL)
    {
      length=GetStringInfoLength(profile);
      if (remaining <= length)
        SetStringInfoLength(profile,length-remaining);
      (void) memset(GetStringInfoDatum(profile)+GetStringInfoLength(profile),0,
        MagickPathExtent);
    }
}

static inline void JXLCopyColorInfo(Image *image,const Image *source,
  ExceptionInfo *exception)
{
  const StringInfo
    *profile;

  image->colorspace=source->colorspace;
  image->gamma=source->gamma;
  image->chromaticity=source->chromaticity;
  image->rendering_intent=source->rendering_intent;
  profile=GetImageProfile(source,"icc");
  if (profile != (const StringInfo *) NULL)
    (void) SetImageProfile(image,"icc",profile,exception);
}

static inline MagickBooleanType JXLPatchExifProfile(StringInfo *exif_profile)
{
  size_t
    exif_length;

  StringInfo
    *snippet;

  unsigned char
    *exif_datum;

  unsigned int
    offset=0;

  if (GetStringInfoLength(exif_profile) < 4)
    return(MagickFalse);

  /*
    Extract and cache Exif profile.
  */
  snippet=SplitStringInfo(exif_profile,4);
  offset|=(unsigned int) (*(GetStringInfoDatum(snippet)+0)) << 24;
  offset|=(unsigned int) (*(GetStringInfoDatum(snippet)+1)) << 16;
  offset|=(unsigned int) (*(GetStringInfoDatum(snippet)+2)) << 8;
  offset|=(unsigned int) (*(GetStringInfoDatum(snippet)+3)) << 0;
  snippet=DestroyStringInfo(snippet);
  /*
    Strip any EOI marker if payload starts with a JPEG marker.
  */
  exif_length=GetStringInfoLength(exif_profile);
  exif_datum=GetStringInfoDatum(exif_profile);
  if ((exif_length > 2) && 
      ((memcmp(exif_datum,"\xff\xd8",2) == 0) ||
        (memcmp(exif_datum,"\xff\xe1",2) == 0)) &&
      (memcmp(exif_datum+exif_length-2,"\xff\xd9",2) == 0))
    SetStringInfoLength(exif_profile,exif_length-2);
  /*
    Skip to actual Exif payload.
  */
  if (offset < GetStringInfoLength(exif_profile))
    (void) DestroyStringInfo(SplitStringInfo(exif_profile,offset));
  return(MagickTrue);
}

static inline void JXLAddProfilesToImages(Image *images,
  StringInfo **exif_profile,StringInfo **xmp_profile,ExceptionInfo *exception)
{
  Image
    *image,
    *next;

  if ((*exif_profile == (StringInfo *) NULL) &&
      (*xmp_profile == (StringInfo *) NULL))
    return;
  image=GetFirstImageInList(images);
  if (*exif_profile != (StringInfo *) NULL)
    {
      if (JXLPatchExifProfile(*exif_profile) != MagickFalse)
        {
          (void) SetImageProfilePrivate(image,*exif_profile,exception);
          *exif_profile=(StringInfo *) NULL;
        }
      else
        *exif_profile=DestroyStringInfo(*exif_profile);
    }
  if (*xmp_profile != (StringInfo *) NULL)
    {
      (void) SetImageProfilePrivate(image,*xmp_profile,exception);
      *xmp_profile=(StringInfo *) NULL;
    }
  /*
    The boxes can precede or follow the codestream, the profiles apply to every
    frame of an animation.
  */
  next=GetNextImageInList(image);
  for ( ; next != (Image *) NULL; next=GetNextImageInList(next))
    (void) CloneImageProfiles(next,image);
}

static Image *ReadJXLImage(const ImageInfo *image_info,
  ExceptionInfo *exception)
{
  Image
    *image;

  JxlBasicInfo
    basic_info;

  JxlDecoder
    *jxl_info;

  JxlDecoderStatus
    events_wanted,
    jxl_status;

  JxlMemoryManager
    memory_manager;

  JxlPixelFormat
    pixel_format;

  MagickBooleanType
    status;

  MemoryManagerInfo
    memory_manager_info;

  size_t
    extent = 0,
    image_count = 0,
    input_length = 0,
    input_size;

  StringInfo
    *box_profile = (StringInfo *) NULL,
    *exif_profile = (StringInfo *) NULL,
    *xmp_profile = (StringInfo *) NULL;

  unsigned char
    *pixels,
    *output_buffer = (unsigned char *) NULL;

  void
    *runner = NULL;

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
  image=AcquireImage(image_info, exception);
  status=OpenBlob(image_info,image,ReadBinaryBlobMode,exception);
  if (status == MagickFalse)
    {
      image=DestroyImageList(image);
      return((Image *) NULL);
    }
  /*
    Initialize JXL delegate library.
  */
  (void) memset(&basic_info,0,sizeof(basic_info));
  (void) memset(&pixel_format,0,sizeof(pixel_format));
  JXLSetMemoryManager(&memory_manager,&memory_manager_info,image,exception);
  jxl_info=JxlDecoderCreate(&memory_manager);
  if (jxl_info == (JxlDecoder *) NULL)
    ThrowReaderException(CoderError,"MemoryAllocationFailed");
  (void) JxlDecoderSetKeepOrientation(jxl_info,JXL_TRUE);
  (void) JxlDecoderSetUnpremultiplyAlpha(jxl_info,JXL_TRUE);
  (void) JxlDecoderSetDecompressBoxes(jxl_info,JXL_TRUE);
  events_wanted=(JxlDecoderStatus) (JXL_DEC_BASIC_INFO | JXL_DEC_BOX |
    JXL_DEC_FRAME);
  if (image_info->ping == MagickFalse)
    {
      events_wanted=(JxlDecoderStatus) (events_wanted | JXL_DEC_FULL_IMAGE |
        JXL_DEC_COLOR_ENCODING);
      runner=JxlThreadParallelRunnerCreate(NULL,(size_t) GetMagickResourceLimit(
        ThreadResource));
      if (runner == (void *) NULL)
        {
          JxlDecoderDestroy(jxl_info);
          ThrowReaderException(CoderError,"MemoryAllocationFailed");
        }
      jxl_status=JxlDecoderSetParallelRunner(jxl_info,JxlThreadParallelRunner,
        runner);
      if (jxl_status != JXL_DEC_SUCCESS)
        {
          JxlThreadParallelRunnerDestroy(runner);
          JxlDecoderDestroy(jxl_info);
          ThrowReaderException(CoderError,"MemoryAllocationFailed");
        }
    }
  if (JxlDecoderSubscribeEvents(jxl_info,(int) events_wanted) != JXL_DEC_SUCCESS)
    {
      if (runner != NULL)
        JxlThreadParallelRunnerDestroy(runner);
      JxlDecoderDestroy(jxl_info);
      ThrowReaderException(CoderError,"UnableToReadImageData");
    }
  input_size=MagickMaxBufferExtent;
  pixels=(unsigned char *) AcquireQuantumMemory(input_size,sizeof(*pixels));
  if (pixels == (unsigned char *) NULL)
    {
      if (runner != NULL)
        JxlThreadParallelRunnerDestroy(runner);
      JxlDecoderDestroy(jxl_info);
      ThrowReaderException(CoderError,"MemoryAllocationFailed");
    }
  /*
    Decode JXL byte stream.
  */
  jxl_status=JXL_DEC_NEED_MORE_INPUT;
  while ((jxl_status != JXL_DEC_SUCCESS) && (jxl_status != JXL_DEC_ERROR))
  {
    jxl_status=JxlDecoderProcessInput(jxl_info);
    switch (jxl_status)
    {
      case JXL_DEC_NEED_MORE_INPUT:
      {
        size_t
          remaining;

        ssize_t
          count;

        remaining=JxlDecoderReleaseInput(jxl_info);
        if (remaining > input_length)
          remaining=input_length;
        if (remaining > 0)
          (void) memmove(pixels,pixels+input_length-remaining,remaining);
        count=ReadBlob(image,input_size-remaining,pixels+remaining);
        if (count <= 0)
          {
            /*
              End of file: hand back any unconsumed bytes, then close input.
            */
            if (remaining > 0)
              (void) JxlDecoderSetInput(jxl_info,(const uint8_t *) pixels,
                remaining);
            JxlDecoderCloseInput(jxl_info);
            input_length=remaining;
            break;
          }
        input_length=remaining+(size_t) count;
        jxl_status=JxlDecoderSetInput(jxl_info,(const uint8_t *) pixels,
          input_length);
        if (jxl_status == JXL_DEC_SUCCESS)
          jxl_status=JXL_DEC_NEED_MORE_INPUT;
        break;
      }
      case JXL_DEC_BASIC_INFO:
      {
        jxl_status=JxlDecoderGetBasicInfo(jxl_info,&basic_info);
        if (jxl_status != JXL_DEC_SUCCESS)
          break;
        if ((basic_info.have_animation == JXL_TRUE) &&
            (basic_info.animation.have_timecodes == JXL_TRUE))
          {
            /*
              We currently don't support animations with time codes.
            */
            (void) ThrowMagickException(exception,GetMagickModule(),
              MissingDelegateError,"NoDecodeDelegateForThisImageFormat","`%s'",
              image->filename);
            jxl_status=JXL_DEC_ERROR;
            break;
          }
        JXLInitImage(image,&basic_info,exception);
        jxl_status=JXL_DEC_BASIC_INFO;
        status=SetImageExtent(image,image->columns,image->rows,exception);
        if (status == MagickFalse)
          {
            jxl_status=JXL_DEC_ERROR;
            break;
          }
        break;
      }
      case JXL_DEC_COLOR_ENCODING:
      {
        JxlColorEncoding
          color_encoding;

        size_t
          profile_size;

        StringInfo
          *profile;

        (void) memset(&color_encoding,0,sizeof(color_encoding));
        JXLSetFormat(image,&pixel_format,exception);
        if ((basic_info.uses_original_profile == JXL_FALSE) &&
            (pixel_format.data_type != JXL_TYPE_FLOAT) &&
            (pixel_format.data_type != JXL_TYPE_FLOAT16))
          {
            JxlColorEncoding
              original;

            /*
              XYB image whose original profile is an ICC: libjxl would fall
              back to linear sRGB, request non-linear sRGB for integer samples
              instead.
            */
            (void) memset(&original,0,sizeof(original));
#if JPEGXL_NUMERIC_VERSION >= JPEGXL_COMPUTE_NUMERIC_VERSION(0,9,0)
            if (JxlDecoderGetColorAsEncodedProfile(jxl_info,
                  JXL_COLOR_PROFILE_TARGET_ORIGINAL,&original) != JXL_DEC_SUCCESS)
#else
            if (JxlDecoderGetColorAsEncodedProfile(jxl_info,&pixel_format,
                  JXL_COLOR_PROFILE_TARGET_ORIGINAL,&original) != JXL_DEC_SUCCESS)
#endif
              {
                JxlColorEncodingSetToSRGB(&original,
                  basic_info.num_color_channels == 1 ? JXL_TRUE : JXL_FALSE);
                (void) JxlDecoderSetPreferredColorProfile(jxl_info,&original);
              }
          }
#if JPEGXL_NUMERIC_VERSION >= JPEGXL_COMPUTE_NUMERIC_VERSION(0,9,0)
        jxl_status=JxlDecoderGetColorAsEncodedProfile(jxl_info,
          JXL_COLOR_PROFILE_TARGET_DATA,&color_encoding);
#else
        jxl_status=JxlDecoderGetColorAsEncodedProfile(jxl_info,&pixel_format,
          JXL_COLOR_PROFILE_TARGET_DATA,&color_encoding);
#endif
        if (jxl_status == JXL_DEC_SUCCESS)
          {
            if (color_encoding.transfer_function == JXL_TRANSFER_FUNCTION_LINEAR)
              {
                image->colorspace=RGBColorspace;
                image->gamma=1.0;
              }
            if (color_encoding.color_space == JXL_COLOR_SPACE_GRAY)
              {
                image->colorspace=GRAYColorspace;
                if (color_encoding.transfer_function == JXL_TRANSFER_FUNCTION_LINEAR)
                  {
                    image->colorspace=LinearGRAYColorspace;
                    image->gamma=1.0;
                  }
              }
            if (color_encoding.white_point == JXL_WHITE_POINT_CUSTOM)
              {
                image->chromaticity.white_point.x=
                  color_encoding.white_point_xy[0];
                image->chromaticity.white_point.y=
                  color_encoding.white_point_xy[1];
              }
            if (color_encoding.primaries == JXL_PRIMARIES_CUSTOM)
              {
                image->chromaticity.red_primary.x=
                  color_encoding.primaries_red_xy[0];
                image->chromaticity.red_primary.y=
                  color_encoding.primaries_red_xy[1];
                image->chromaticity.green_primary.x=
                  color_encoding.primaries_green_xy[0];
                image->chromaticity.green_primary.y=
                  color_encoding.primaries_green_xy[1];
                image->chromaticity.blue_primary.x=
                  color_encoding.primaries_blue_xy[0];
                image->chromaticity.blue_primary.y=
                  color_encoding.primaries_blue_xy[1];
              }
            if (color_encoding.transfer_function == JXL_TRANSFER_FUNCTION_GAMMA)
              image->gamma=color_encoding.gamma;
            switch (color_encoding.rendering_intent)
            {
              case JXL_RENDERING_INTENT_PERCEPTUAL:
              {
                image->rendering_intent=PerceptualIntent;
                break;
              }
              case JXL_RENDERING_INTENT_RELATIVE:
              {
                image->rendering_intent=RelativeIntent;
                break;
              }
              case JXL_RENDERING_INTENT_SATURATION: 
              {
                image->rendering_intent=SaturationIntent;
                break;
              }
              case JXL_RENDERING_INTENT_ABSOLUTE: 
              {
                image->rendering_intent=AbsoluteIntent;
                break;
              }
              default:
              {
                image->rendering_intent=UndefinedIntent;
                break;
              }
            }
          }
        else
          if (jxl_status != JXL_DEC_ERROR)
            break;
        /*
          The decoded pixels can use a different profile than the original.
        */
#if JPEGXL_NUMERIC_VERSION >= JPEGXL_COMPUTE_NUMERIC_VERSION(0,9,0)
        jxl_status=JxlDecoderGetICCProfileSize(jxl_info,
          JXL_COLOR_PROFILE_TARGET_DATA,&profile_size);
#else
        jxl_status=JxlDecoderGetICCProfileSize(jxl_info,&pixel_format,
          JXL_COLOR_PROFILE_TARGET_DATA,&profile_size);
#endif
        if (jxl_status != JXL_DEC_SUCCESS)
          break;
        profile=AcquireProfileStringInfo("icc",profile_size,exception);
        if (profile != (StringInfo *) NULL)
          {
  #if JPEGXL_NUMERIC_VERSION >= JPEGXL_COMPUTE_NUMERIC_VERSION(0,9,0)
            jxl_status=JxlDecoderGetColorAsICCProfile(jxl_info,
              JXL_COLOR_PROFILE_TARGET_DATA,GetStringInfoDatum(profile),
              profile_size);
#else
            jxl_status=JxlDecoderGetColorAsICCProfile(jxl_info,&pixel_format,
              JXL_COLOR_PROFILE_TARGET_DATA,GetStringInfoDatum(profile),
              profile_size);
#endif
            if (jxl_status == JXL_DEC_SUCCESS)
              (void) SetImageProfilePrivate(image,profile,exception);
            else
              profile=DestroyStringInfo(profile);
          }
        if (jxl_status == JXL_DEC_SUCCESS)
          jxl_status=JXL_DEC_COLOR_ENCODING;
        break;
      }
      case JXL_DEC_FRAME:
      {
        JxlFrameHeader
          frame_header;

        if (image_count++ != 0)
          {
            /*
              Allocate next image structure.
            */
            AcquireNextImage(image_info,image,exception);
            if (GetNextImageInList(image) == (Image *) NULL)
              {
                jxl_status=JXL_DEC_ERROR;
                break;
              }
            image=SyncNextImageInList(image);
            JXLInitImage(image,&basic_info,exception);
            JXLCopyColorInfo(image,image->previous,exception);
            status=SetImageExtent(image,image->columns,image->rows,exception);
            if (status == MagickFalse)
              {
                jxl_status=JXL_DEC_ERROR;
                break;
              }
          }
        (void) memset(&frame_header,0,sizeof(frame_header));
        if (JxlDecoderGetFrameHeader(jxl_info,&frame_header) == JXL_DEC_SUCCESS)
          image->delay=JXLGetDelay(&basic_info,frame_header.duration);
        if ((basic_info.have_animation == JXL_TRUE) &&
            (basic_info.alpha_bits != 0))
          image->dispose=BackgroundDispose;
        break;
      }
      case JXL_DEC_NEED_IMAGE_OUT_BUFFER:
      {
        status=SetImageExtent(image,image->columns,image->rows,exception);
        if (status == MagickFalse)
          {
            jxl_status=JXL_DEC_ERROR;
            break;
          }
        (void) ResetImagePixels(image,exception);
        JXLSetFormat(image,&pixel_format,exception);
        if (extent == 0)
          {
            jxl_status=JxlDecoderImageOutBufferSize(jxl_info,&pixel_format,
              &extent);
            if (jxl_status != JXL_DEC_SUCCESS)
              break;
            output_buffer=(unsigned char *) AcquireQuantumMemory(extent,
              sizeof(*output_buffer));
            if (output_buffer == (unsigned char *) NULL)
              {
                (void) ThrowMagickException(exception,GetMagickModule(),
                  CoderError,"MemoryAllocationFailed","`%s'",image->filename);
                jxl_status=JXL_DEC_ERROR;
                break;
              }
          }
        jxl_status=JxlDecoderSetImageOutBuffer(jxl_info,&pixel_format,
          output_buffer,extent);
        if (jxl_status == JXL_DEC_SUCCESS)
          jxl_status=JXL_DEC_NEED_IMAGE_OUT_BUFFER;
        break;
      }
      case JXL_DEC_FULL_IMAGE:
      {
        const char
          *map = "RGB";

        StorageType
          type;

        if (output_buffer == (unsigned char *) NULL)
          {
            (void) ThrowMagickException(exception,GetMagickModule(),
              CorruptImageError,"UnableToReadImageData","`%s'",image->filename);
            jxl_status=JXL_DEC_ERROR;
            break;
          }
        type=JXLDataTypeToStorageType(image,pixel_format.data_type,exception);
        if (type == UndefinedPixel)
          {
            (void) ThrowMagickException(exception,GetMagickModule(),
              CorruptImageError,"Unsupported data type","`%s'",image->filename);
            jxl_status=JXL_DEC_ERROR;
            break;
          }
        if ((image->alpha_trait & BlendPixelTrait) != 0)
          map="RGBA";
        if (IsGrayColorspace(image->colorspace) != MagickFalse)
          {
            map="I";
            if ((image->alpha_trait & BlendPixelTrait) != 0)
              map="IA";
          }
        status=ImportImagePixels(image,0,0,image->columns,image->rows,map,
          type,output_buffer,exception);
        if (status == MagickFalse)
          jxl_status=JXL_DEC_ERROR;
        break;
      }
      case JXL_DEC_BOX:
      {
        JxlBoxType
          type;

        uint64_t
          size;

        JXLReleaseBoxBuffer(jxl_info,box_profile);
        box_profile=(StringInfo *) NULL;
        jxl_status=JxlDecoderGetBoxType(jxl_info,type,JXL_TRUE);
        if (jxl_status != JXL_DEC_SUCCESS)
          break;
        jxl_status=JxlDecoderGetBoxSizeRaw(jxl_info,&size);
        if (jxl_status != JXL_DEC_SUCCESS)
          break;
        if ((size <= 8) || ((size-8) > (uint64_t) JXLGetMaxBoxSize()))
          {
            /*
              Box without payload, unbounded or too large, keep decoding.
            */
            jxl_status=JXL_DEC_BOX;
            break;
          }
        size-=8;
        if (LocaleNCompare(type,"Exif",sizeof(type)) == 0)
          {
            /*
              Read Exif profile.
            */
            if (exif_profile == (StringInfo *) NULL)
              {
                exif_profile=AcquireProfileStringInfo("exif",(size_t) size,
                  exception);
                if (exif_profile != (StringInfo *) NULL)
                  {
                    box_profile=exif_profile;
                    jxl_status=JxlDecoderSetBoxBuffer(jxl_info,
                      GetStringInfoDatum(exif_profile),(size_t) size);
                  }
              }
          }
        if (LocaleNCompare(type,"xml ",sizeof(type)) == 0)
          {
            /*
              Read XMP profile.
            */
            if (xmp_profile == (StringInfo *) NULL)
              {
                xmp_profile=AcquireProfileStringInfo("xmp",(size_t) size,
                  exception);
                if (xmp_profile != (StringInfo *) NULL)
                  {
                    box_profile=xmp_profile;
                    jxl_status=JxlDecoderSetBoxBuffer(jxl_info,
                      GetStringInfoDatum(xmp_profile),(size_t) size);
                  }
              }
          }
        if (jxl_status == JXL_DEC_SUCCESS)
          jxl_status=JXL_DEC_BOX;
        break;
      }
      case JXL_DEC_BOX_NEED_MORE_OUTPUT:
      {
        size_t
          length,
          remaining;

        /*
          The decompressed box is larger than the raw box, grow the profile.
        */
        if (box_profile == (StringInfo *) NULL)
          {
            jxl_status=JXL_DEC_ERROR;
            break;
          }
        length=GetStringInfoLength(box_profile);
        remaining=JxlDecoderReleaseBoxBuffer(jxl_info);
        if (remaining > length)
          {
            jxl_status=JXL_DEC_ERROR;
            break;
          }
        if (length > (JXLGetMaxBoxSize()/2))
          {
            /*
              Too large, skip the remainder of the box.
            */
            if (box_profile == exif_profile)
              exif_profile=DestroyStringInfo(exif_profile);
            else
              xmp_profile=DestroyStringInfo(xmp_profile);
            box_profile=(StringInfo *) NULL;
            break;
          }
        SetStringInfoLength(box_profile,length*2);
        jxl_status=JxlDecoderSetBoxBuffer(jxl_info,GetStringInfoDatum(
          box_profile)+(length-remaining),length*2-(length-remaining));
        if (jxl_status == JXL_DEC_SUCCESS)
          jxl_status=JXL_DEC_BOX_NEED_MORE_OUTPUT;
        break;
      }
      case JXL_DEC_SUCCESS:
      case JXL_DEC_ERROR:
        break;
      default:
      {
        (void) ThrowMagickException(exception,GetMagickModule(),
          CorruptImageError,"Unsupported status type","`%d'",jxl_status);
        jxl_status=JXL_DEC_ERROR;
        break;
      }
    }
  }
  JXLReleaseBoxBuffer(jxl_info,box_profile);
  JXLAddProfilesToImages(image,&exif_profile,&xmp_profile,exception);
  output_buffer=(unsigned char *) RelinquishMagickMemory(output_buffer);
  pixels=(unsigned char *) RelinquishMagickMemory(pixels);
  if (runner != NULL)
    JxlThreadParallelRunnerDestroy(runner);
  JxlDecoderDestroy(jxl_info);
  if (jxl_status == JXL_DEC_ERROR)
    ThrowReaderException(CorruptImageError,"UnableToReadImageData");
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
%   R e g i s t e r J X L I m a g e                                           %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  RegisterJXLImage() adds properties for the JXL image format to
%  the list of supported formats.  The properties include the image format
%  tag, a method to read and/or write the format, whether the format
%  supports the saving of more than one frame to the same file or blob,
%  whether the format supports native in-memory I/O, and a brief
%  description of the format.
%
%  The format of the RegisterJXLImage method is:
%
%      size_t RegisterJXLImage(void)
%
*/
ModuleExport size_t RegisterJXLImage(void)
{
  char
    version[MagickPathExtent];

  MagickInfo
    *entry;

  *version='\0';
#if defined(MAGICKCORE_JXL_DELEGATE)
  (void) FormatLocaleString(version,MagickPathExtent,"libjxl %u.%u.%u",
    (JxlDecoderVersion()/1000000),(JxlDecoderVersion()/1000) % 1000,
    (JxlDecoderVersion() % 1000));
#endif
  entry=AcquireMagickInfo("JXL", "JXL", "JPEG XL (ISO/IEC 18181)");
#if defined(MAGICKCORE_JXL_DELEGATE)
  entry->decoder=(DecodeImageHandler *) ReadJXLImage;
  entry->encoder=(EncodeImageHandler *) WriteJXLImage;
  entry->magick=(IsImageFormatHandler *) IsJXL;
#endif
  entry->mime_type=ConstantString("image/jxl");
  if (*version != '\0')
    entry->version=ConstantString(version);
  (void) RegisterMagickInfo(entry);
  return(MagickImageCoderSignature);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   U n r e g i s t e r J X L I m a g e                                       %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  UnregisterJXLImage() removes format registrations made by the
%  JXL module from the list of supported formats.
%
%  The format of the UnregisterJXLImage method is:
%
%      UnregisterJXLImage(void)
%
*/
ModuleExport void UnregisterJXLImage(void)
{
  (void) UnregisterMagickInfo("JXL");
}

#if defined(MAGICKCORE_JXL_DELEGATE)
/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%  W r i t e J X L I m a g e                                                  %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  WriteJXLImage() writes a JXL image file and returns it.  It
%  allocates the memory necessary for the new Image structure and returns a
%  pointer to the new image.
%
%  The format of the WriteJXLImage method is:
%
%      MagickBooleanType WriteJXLImage(const ImageInfo *image_info,
%        Image *image)
%
%  A description of each parameter follows:
%
%    o image_info: the image info.
%
%    o image:  The image.
%
*/

static inline float JXLGetDistance(float quality)
{
#if JPEGXL_NUMERIC_VERSION >= JPEGXL_COMPUTE_NUMERIC_VERSION(0,9,0)
  return(JxlEncoderDistanceFromQuality(quality));
#else
  return(quality >= 100.0f ? 0.0f : quality >= 30.0 ? 0.1f+(100.0f-quality)*
    0.09f : 53.0f/3000.0f*quality*quality-23.0f/20.0f*quality+25.0f);
#endif
}

static inline MagickBooleanType JXLParseOption(const char *option,
  const double minimum,const double maximum,double *value)
{
  char
    *sentinel;

  double
    number;

  number=StringToDouble(option,&sentinel);
  if ((sentinel == option) || (IsNaN(number) != 0) || (number < minimum) ||
      (number > maximum))
    return(MagickFalse);
  *value=number;
  return(MagickTrue);
}

static inline MagickBooleanType JXLIsFullFrame(const Image *image,
  const size_t columns,const size_t rows)
{
  /*
    Does the frame cover the entire canvas?
  */
  if ((image->page.x > 0) || (image->page.y > 0))
    return(MagickFalse);
  if (((ssize_t) image->columns+image->page.x) < (ssize_t) columns)
    return(MagickFalse);
  if (((ssize_t) image->rows+image->page.y) < (ssize_t) rows)
    return(MagickFalse);
  return(MagickTrue);
}

static inline void JXLGetCanvasSize(const Image *images,size_t *columns,
  size_t *rows)
{
  const Image
    *frame;

  /*
    Use the page of the first frame, otherwise the extent of all the frames.
  */
  *columns=images->page.width;
  *rows=images->page.height;
  if ((*columns != 0) && (*rows != 0))
    return;
  *columns=images->columns;
  *rows=images->rows;
  for (frame=images; frame != (Image *) NULL; frame=GetNextImageInList(frame))
  {
    *columns=MagickMax(*columns,frame->page.width);
    *rows=MagickMax(*rows,frame->page.height);
    if (((ssize_t) frame->columns+frame->page.x) > (ssize_t) *columns)
      *columns=(size_t) ((ssize_t) frame->columns+frame->page.x);
    if (((ssize_t) frame->rows+frame->page.y) > (ssize_t) *rows)
      *rows=(size_t) ((ssize_t) frame->rows+frame->page.y);
  }
}

static inline uint32_t JXLGetDuration(const Image *image,
  const JxlBasicInfo *basic_info)
{
  double
    duration;

  /*
    The ticks per second of the codestream are those of the first frame.
  */
  duration=(double) image->delay;
  if ((image->ticks_per_second > 0) && ((uint32_t) image->ticks_per_second !=
       basic_info->animation.tps_numerator))
    duration=floor(duration*basic_info->animation.tps_numerator/
      image->ticks_per_second+0.5);
  /*
    A frame without a duration is a layer of the next frame, not a frame of its
    own: the decoder merges it unless it is the last one.
  */
  if ((duration < 1.0) && (GetNextImageInList(image) != (Image *) NULL))
    duration=1.0;
  if (duration >= (double) UINT32_MAX)
    return(UINT32_MAX);
  return((uint32_t) duration);
}

static JxlEncoderStatus JXLSetFrameHeader(
  JxlEncoderFrameSettings *frame_settings,const JxlBasicInfo *basic_info,
  const Image *image,const uint32_t duration,const JxlBlendMode blend_mode,
  const uint32_t source,const uint32_t save_as_reference)
{
  JxlBlendInfo
    alpha_blend_info;

  JxlEncoderStatus
    jxl_status;

  JxlFrameHeader
    frame_header;

  JxlEncoderInitFrameHeader(&frame_header);
  frame_header.duration=duration;
  frame_header.layer_info.blend_info.blendmode=blend_mode;
  frame_header.layer_info.blend_info.source=source;
  frame_header.layer_info.save_as_reference=save_as_reference;
  if ((image->columns != (size_t) basic_info->xsize) ||
      (image->rows != (size_t) basic_info->ysize) ||
      (image->page.x != 0) || (image->page.y != 0))
    {
      frame_header.layer_info.have_crop=JXL_TRUE;
      frame_header.layer_info.crop_x0=(int32_t) image->page.x;
      frame_header.layer_info.crop_y0=(int32_t) image->page.y;
      frame_header.layer_info.xsize=(uint32_t) image->columns;
      frame_header.layer_info.ysize=(uint32_t) image->rows;
    }
  jxl_status=JxlEncoderSetFrameHeader(frame_settings,&frame_header);
  if ((jxl_status != JXL_ENC_SUCCESS) || (basic_info->num_extra_channels == 0))
    return(jxl_status);
  JxlEncoderInitBlendInfo(&alpha_blend_info);
  alpha_blend_info.blendmode=blend_mode;
  alpha_blend_info.source=source;
  return(JxlEncoderSetExtraChannelBlendInfo(frame_settings,0,
    &alpha_blend_info));
}

static inline MagickBooleanType JXLSameFrameType(const Image *image,
  const Image *frame)
{
  if (image->depth != frame->depth)
    return(MagickFalse);
  if (image->alpha_trait != frame->alpha_trait)
    return(MagickFalse);
  if (image->colorspace != frame->colorspace)
    return(MagickFalse);
  return(MagickTrue);
}

static inline MagickBooleanType JXLMatchICCProfile(const Image *image,
  const StringInfo *icc_profile)
{
  const unsigned char
    *datum;

  /*
    The data color space of the profile must match the color channels.
  */
  if (GetStringInfoLength(icc_profile) < 128)
    return(MagickFalse);
  datum=GetStringInfoDatum(icc_profile);
  if (memcmp(datum+36,"acsp",4) != 0)
    return(MagickFalse);
  if (IsGrayColorspace(image->colorspace) != MagickFalse)
    return(memcmp(datum+16,"GRAY",4) == 0 ? MagickTrue : MagickFalse);
  return(memcmp(datum+16,"RGB ",4) == 0 ? MagickTrue : MagickFalse);
}

static MagickBooleanType JXLIsNativeProfile(const Image *image,
  const StringInfo *icc_profile)
{
  const unsigned char
    pixel[3] = { 0, 0, 0 };

  JxlBasicInfo
    basic_info;

  JxlColorEncoding
    data,
    original;

  JxlDecoder
    *decoder;

  JxlEncoder
    *encoder;

  JxlEncoderFrameSettings
    *frame_settings;

  JxlEncoderStatus
    jxl_status;

  JxlPixelFormat
    pixel_format;

  MagickBooleanType
    status;

  size_t
    extent,
    length;

  unsigned char
    *codestream;

  /*
    Do decoders return the pixels of a XYB image in the color space of the ICC
    profile?  They do if libjxl has a native color encoding for it, e.g. sRGB,
    Display P3, or Adobe RGB.  There is no direct query, encode a single pixel
    and inspect its header.  Assume they do if the query itself fails.
  */
  status=MagickTrue;
  encoder=JxlEncoderCreate((const JxlMemoryManager *) NULL);
  if (encoder == (JxlEncoder *) NULL)
    return(status);
  (void) memset(&pixel_format,0,sizeof(pixel_format));
  pixel_format.num_channels=IsGrayColorspace(image->colorspace) != MagickFalse ?
    1U : 3U;
  pixel_format.data_type=JXL_TYPE_UINT8;
  JxlEncoderInitBasicInfo(&basic_info);
  basic_info.xsize=1;
  basic_info.ysize=1;
  basic_info.num_color_channels=pixel_format.num_channels;
  basic_info.uses_original_profile=JXL_FALSE;
  codestream=(unsigned char *) NULL;
  length=0;
  jxl_status=JxlEncoderSetBasicInfo(encoder,&basic_info);
  if (jxl_status == JXL_ENC_SUCCESS)
    jxl_status=JxlEncoderSetICCProfile(encoder,(const uint8_t *)
      GetStringInfoDatum(icc_profile),GetStringInfoLength(icc_profile));
  if (jxl_status == JXL_ENC_SUCCESS)
    {
      jxl_status=JXL_ENC_ERROR;
      frame_settings=JxlEncoderFrameSettingsCreate(encoder,
        (JxlEncoderFrameSettings *) NULL);
      if (frame_settings != (JxlEncoderFrameSettings *) NULL)
        jxl_status=JxlEncoderAddImageFrame(frame_settings,&pixel_format,pixel,
          pixel_format.num_channels*sizeof(*pixel));
    }
  if (jxl_status == JXL_ENC_SUCCESS)
    {
      JxlEncoderCloseInput(encoder);
      extent=GetStringInfoLength(icc_profile)+MagickPathExtent;
      codestream=(unsigned char *) AcquireQuantumMemory(extent,
        sizeof(*codestream));
      jxl_status=JXL_ENC_NEED_MORE_OUTPUT;
      while ((codestream != (unsigned char *) NULL) &&
             (jxl_status == JXL_ENC_NEED_MORE_OUTPUT))
      {
        size_t
          available;

        unsigned char
          *p;

        p=codestream+length;
        available=extent-length;
        jxl_status=JxlEncoderProcessOutput(encoder,&p,&available);
        length=extent-available;
        if (jxl_status == JXL_ENC_NEED_MORE_OUTPUT)
          {
            extent*=2;
            codestream=(unsigned char *) ResizeQuantumMemory(codestream,extent,
              sizeof(*codestream));
          }
      }
    }
  JxlEncoderDestroy(encoder);
  if (codestream == (unsigned char *) NULL)
    return(status);
  decoder=JxlDecoderCreate((const JxlMemoryManager *) NULL);
  if (decoder != (JxlDecoder *) NULL)
    {
      if ((jxl_status == JXL_ENC_SUCCESS) &&
          (JxlDecoderSubscribeEvents(decoder,JXL_DEC_COLOR_ENCODING) ==
           JXL_DEC_SUCCESS) &&
          (JxlDecoderSetInput(decoder,codestream,length) == JXL_DEC_SUCCESS) &&
          (JxlDecoderProcessInput(decoder) == JXL_DEC_COLOR_ENCODING))
        {
          (void) memset(&original,0,sizeof(original));
          (void) memset(&data,0,sizeof(data));
#if JPEGXL_NUMERIC_VERSION >= JPEGXL_COMPUTE_NUMERIC_VERSION(0,9,0)
          if ((JxlDecoderGetColorAsEncodedProfile(decoder,
                JXL_COLOR_PROFILE_TARGET_ORIGINAL,&original) !=
               JXL_DEC_SUCCESS) ||
              (JxlDecoderGetColorAsEncodedProfile(decoder,
                JXL_COLOR_PROFILE_TARGET_DATA,&data) != JXL_DEC_SUCCESS) ||
#else
          if ((JxlDecoderGetColorAsEncodedProfile(decoder,&pixel_format,
                JXL_COLOR_PROFILE_TARGET_ORIGINAL,&original) !=
               JXL_DEC_SUCCESS) ||
              (JxlDecoderGetColorAsEncodedProfile(decoder,&pixel_format,
                JXL_COLOR_PROFILE_TARGET_DATA,&data) != JXL_DEC_SUCCESS) ||
#endif
              (original.color_space != data.color_space) ||
              (original.white_point != data.white_point) ||
              (original.primaries != data.primaries) ||
              (original.transfer_function != data.transfer_function))
            status=MagickFalse;
        }
      JxlDecoderDestroy(decoder);
    }
  codestream=(unsigned char *) RelinquishMagickMemory(codestream);
  return(status);
}

static JxlEncoderStatus JXLWriteMetadata(const Image *image,
  JxlEncoder *jxl_info, const StringInfo *icc_profile,ExceptionInfo *exception)
{
  JxlColorEncoding
    color_encoding;

  JxlEncoderStatus
    jxl_status;

  if ((icc_profile != (StringInfo *) NULL) &&
      (JXLMatchICCProfile(image,icc_profile) != MagickFalse))
    {
      jxl_status=JxlEncoderSetICCProfile(jxl_info,(const uint8_t *)
        GetStringInfoDatum(icc_profile),GetStringInfoLength(icc_profile));
      if (jxl_status == JXL_ENC_SUCCESS)
        return(jxl_status);
      (void) ThrowMagickException(exception,GetMagickModule(),CoderWarning,
        "UnableToCopyProfile","`%s'",image->filename);
    }
  (void) memset(&color_encoding,0,sizeof(color_encoding));
  color_encoding.color_space=JXL_COLOR_SPACE_RGB;
  if (IsRGBColorspace(image->colorspace) == MagickFalse)
    JxlColorEncodingSetToSRGB(&color_encoding,
      IsGrayColorspace(image->colorspace) != MagickFalse);
  else
    JxlColorEncodingSetToLinearSRGB(&color_encoding,
      IsGrayColorspace(image->colorspace) != MagickFalse);
  jxl_status=JxlEncoderSetColorEncoding(jxl_info,&color_encoding);
  return(jxl_status);
}

static MagickBooleanType WriteJXLImage(const ImageInfo *image_info,Image *image,
  ExceptionInfo *exception)
{
  const char
    *option;

  const StringInfo
    *icc_profile = (StringInfo *) NULL,
    *exif_profile = (StringInfo *) NULL,
    *xmp_profile = (StringInfo *) NULL;

  double
    distance = -1.0;

  JxlBasicInfo
    basic_info;

  JxlEncoder
    *jxl_info;

  JxlEncoderFrameSettings
    *frame_settings;

  JxlEncoderStatus
    jxl_status;

  JxlMemoryManager
    memory_manager;

  JxlPixelFormat
    pixel_format;

  MagickBooleanType
    status;

  MemoryInfo
    *pixel_info = (MemoryInfo *) NULL;

  MemoryManagerInfo
    memory_manager_info;

  size_t
    canvas_columns,
    canvas_rows,
    channels_size,
    sample_size;

  uint32_t
    canvas_source = 0;

  unsigned char
    *pixels;

  void
    *runner;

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
  status=OpenBlob(image_info,image,WriteBinaryBlobMode,exception);
  if (status == MagickFalse)
    return(status);
  if (IssRGBCompatibleColorspace(image->colorspace) == MagickFalse)
    (void) TransformImageColorspace(image,sRGBColorspace,exception);
  canvas_columns=image->columns;
  canvas_rows=image->rows;
  if ((image_info->adjoin != MagickFalse) &&
      (GetNextImageInList(image) != (Image *) NULL))
    {
      Image
        *frame;

      ColorspaceType
        colorspace;

      MagickBooleanType
        exposed,
        has_alpha;

      size_t
        depth;

      JXLGetCanvasSize(image,&canvas_columns,&canvas_rows);
      colorspace=image->colorspace;
      depth=image->depth;
      exposed=MagickTrue;
      has_alpha=MagickFalse;
      for (frame=image; frame != (Image *) NULL; frame=GetNextImageInList(frame))
      {
        if ((frame->alpha_trait & BlendPixelTrait) != 0)
          has_alpha=MagickTrue;
        if (frame->depth > depth)
          depth=frame->depth;
        /*
          Do not reduce a color frame to the colorspace of a gray first frame.
        */
        if (frame->colorspace != colorspace)
          colorspace=sRGBColorspace;
        /*
          The canvas is transparent before the first frame and where a frame is
          disposed to the background, this requires an alpha channel when the
          frame does not cover it.
        */
        if (JXLIsFullFrame(frame,canvas_columns,canvas_rows) == MagickFalse)
          {
            if (exposed != MagickFalse)
              has_alpha=MagickTrue;
          }
        else
          if (frame->dispose != PreviousDispose)
            exposed=MagickFalse;
        if (frame->dispose == BackgroundDispose)
          exposed=MagickTrue;
      }
      for (frame=image; frame != (Image *) NULL; frame=GetNextImageInList(frame))
      {
        frame->depth=depth;
        if (has_alpha != MagickFalse)
          {
            if ((frame->alpha_trait & BlendPixelTrait) == 0)
              (void) SetImageAlphaChannel(frame,OpaqueAlphaChannel,exception);
          }
        if (frame->colorspace != colorspace)
          (void) TransformImageColorspace(frame,colorspace,exception);
      }
    }
  /*
    Initialize JXL delegate library.
  */
  (void) memset(&basic_info,0,sizeof(basic_info));
  (void) memset(&pixel_format,0,sizeof(pixel_format));
  JXLSetMemoryManager(&memory_manager,&memory_manager_info,image,exception);
  jxl_info=JxlEncoderCreate(&memory_manager);
  if (jxl_info == (JxlEncoder *) NULL)
    ThrowWriterException(CoderError,"MemoryAllocationFailed");
  runner=JxlThreadParallelRunnerCreate(NULL,(size_t) GetMagickResourceLimit(
    ThreadResource));
  if (runner == (void *) NULL)
    {
      JxlEncoderDestroy(jxl_info);
      ThrowWriterException(CoderError,"MemoryAllocationFailed");
    }
  jxl_status=JxlEncoderSetParallelRunner(jxl_info,JxlThreadParallelRunner,
    runner);
  if (jxl_status != JXL_ENC_SUCCESS)
    {
      JxlThreadParallelRunnerDestroy(runner);
      JxlEncoderDestroy(jxl_info);
      ThrowWriterException(CoderError,"UnableToWriteImageData");
    }
  JXLSetFormat(image,&pixel_format,exception);
  if (pixel_format.data_type == JXL_TYPE_FLOAT16)
    {
      /*
        The pixels are exported as 32-bit floats, not as half floats.
      */
      pixel_format.data_type=JXL_TYPE_FLOAT;
    }
  option=GetImageOption(image_info,"jxl:distance");
  if (option != (const char *) NULL)
    {
      if (JXLParseOption(option,0.0,25.0,&distance) == MagickFalse)
        (void) ThrowMagickException(exception,GetMagickModule(),OptionWarning,
          "InvalidSetting","`%s'",option);
    }
  else
    {
      option=GetImageOption(image_info,"jxl:quality");
      if (option != (const char *) NULL)
        {
          double
            quality;

          if (JXLParseOption(option,0.0,100.0,&quality) == MagickFalse)
            (void) ThrowMagickException(exception,GetMagickModule(),
              OptionWarning,"InvalidSetting","`%s'",option);
          else
            distance=(double) JXLGetDistance((float) quality);
        }
    }
  if (distance < 0.0)
    {
      if (image_info->quality == 100)
        distance=0.0;
      else
        if (image_info->quality != 0)
          distance=(double) JXLGetDistance((float) image_info->quality);
    }
  JxlEncoderInitBasicInfo(&basic_info);
  basic_info.xsize=(uint32_t) canvas_columns;
  basic_info.ysize=(uint32_t) canvas_rows;
  basic_info.bits_per_sample=8;
  if (pixel_format.data_type == JXL_TYPE_UINT16)
    basic_info.bits_per_sample=16;
  else
    if (pixel_format.data_type == JXL_TYPE_FLOAT)
      {
        basic_info.bits_per_sample=32;
        basic_info.exponent_bits_per_sample=8;
      }
  if (IsGrayColorspace(image->colorspace) != MagickFalse)
    basic_info.num_color_channels=1;
  if ((image->alpha_trait & BlendPixelTrait) != 0)
    {
      basic_info.alpha_bits=basic_info.bits_per_sample;
      basic_info.alpha_exponent_bits=basic_info.exponent_bits_per_sample;
      basic_info.num_extra_channels=1;
    }
  if (distance == 0.0)
    basic_info.uses_original_profile=JXL_TRUE;
  icc_profile=GetImageProfile(image,"icc");
  if ((distance != 0.0) && (icc_profile != (const StringInfo *) NULL) &&
      (image->colorspace != RGBColorspace) &&
      (image->colorspace != LinearGRAYColorspace) &&
      (JXLMatchICCProfile(image,icc_profile) != MagickFalse) &&
      (JXLIsNativeProfile(image,icc_profile) == MagickFalse))
    {
      /*
        Decoders return the pixels of a XYB image as sRGB when its ICC profile
        has no native color encoding, e.g. a scanner profile, and the profile
        is lost.  Keep the pixels in the color space of the profile instead.
        Linear images remain XYB, their shadows quantize poorly otherwise.
      */
      basic_info.uses_original_profile=JXL_TRUE;
    }
  if ((image_info->adjoin != MagickFalse) &&
      (GetNextImageInList(image) != (Image *) NULL))
    {
      basic_info.have_animation=JXL_TRUE;
      basic_info.animation.num_loops=(uint32_t) image->iterations;
      basic_info.animation.tps_numerator=(image->ticks_per_second > 0) ?
        (uint32_t) image->ticks_per_second : 100U;
      basic_info.animation.tps_denominator=1;
    }
  basic_info.orientation=OrientationToJXLOrientation(image->orientation);
  jxl_status=JxlEncoderSetBasicInfo(jxl_info,&basic_info);
  if (jxl_status != JXL_ENC_SUCCESS)
    {
      JxlThreadParallelRunnerDestroy(runner);
      JxlEncoderDestroy(jxl_info);
      ThrowWriterException(CoderError,"UnableToWriteImageData");
    }
  frame_settings=JxlEncoderFrameSettingsCreate(jxl_info,
    (JxlEncoderFrameSettings *) NULL);
  if (frame_settings == (JxlEncoderFrameSettings *) NULL)
    {
      JxlThreadParallelRunnerDestroy(runner);
      JxlEncoderDestroy(jxl_info);
      ThrowWriterException(CoderError,"MemoryAllocationFailed");
    }
  if (distance == 0.0)
    {
      (void) JxlEncoderSetFrameDistance(frame_settings,0.0f);
      (void) JxlEncoderSetFrameLossless(frame_settings,JXL_TRUE);
    }
  else
    {
      if (distance > 0.0)
        (void) JxlEncoderSetFrameDistance(frame_settings,(float) distance);
      if (basic_info.uses_original_profile != JXL_FALSE)
        {
          /*
            VarDCT is tuned for XYB, use lossy modular for any other colors.
          */
          (void) JxlEncoderFrameSettingsSetOption(frame_settings,
            JXL_ENC_FRAME_SETTING_MODULAR,1);
        }
    }
  option=GetImageOption(image_info,"jxl:effort");
  if (option != (const char *) NULL)
    {
      double
        effort;

      if ((JXLParseOption(option,0.0,100.0,&effort) == MagickFalse) ||
          (JxlEncoderFrameSettingsSetOption(frame_settings,
           JXL_ENC_FRAME_SETTING_EFFORT,(int64_t) effort) !=
           JXL_ENC_SUCCESS))
        (void) ThrowMagickException(exception,GetMagickModule(),OptionWarning,
          "InvalidSetting","`%s'",option);
    }
  option=GetImageOption(image_info,"jxl:decoding-speed");
  if (option != (const char *) NULL)
    {
      double
        speed;

      if ((JXLParseOption(option,0.0,100.0,&speed) == MagickFalse) ||
          (JxlEncoderFrameSettingsSetOption(frame_settings,
           JXL_ENC_FRAME_SETTING_DECODING_SPEED,(int64_t) speed) !=
           JXL_ENC_SUCCESS))
        (void) ThrowMagickException(exception,GetMagickModule(),OptionWarning,
          "InvalidSetting","`%s'",option);
    }
  exif_profile=GetImageProfile(image,"exif");
  xmp_profile=GetImageProfile(image,"xmp");
  if ((exif_profile != (StringInfo *) NULL) ||
      (xmp_profile != (StringInfo *) NULL))
    {
      (void) JxlEncoderUseBoxes(jxl_info);
      if ((exif_profile != (StringInfo *) NULL) &&
          (GetStringInfoLength(exif_profile) > 6))
        {
          /*
            Add Exif profile.  The box starts with the offset of the TIFF
            header, 6 when the profile carries the "Exif\0\0" APP1 prefix.
          */
          StringInfo
            *profile;

          profile=BlobToStringInfo(
            (memcmp(GetStringInfoDatum(exif_profile),"Exif\0\0",6) == 0) ?
            "\0\0\0\6" : "\0\0\0\0",4);
          if (profile != (StringInfo *) NULL)
            {
              ConcatenateStringInfo(profile,exif_profile);
              (void) JxlEncoderAddBox(jxl_info,"Exif",
                GetStringInfoDatum(profile),GetStringInfoLength(profile),0);
              profile=DestroyStringInfo(profile);
            }
        }
      if (xmp_profile != (StringInfo *) NULL)
        {
          /*
            Add XMP profile.
          */
          (void) JxlEncoderAddBox(jxl_info,"xml ",GetStringInfoDatum(
            xmp_profile),GetStringInfoLength(xmp_profile),0);
        }
      (void) JxlEncoderCloseBoxes(jxl_info);
    }
  jxl_status=JXLWriteMetadata(image,jxl_info,icc_profile,exception);
  if (jxl_status != JXL_ENC_SUCCESS)
    {
      JxlThreadParallelRunnerDestroy(runner);
      JxlEncoderDestroy(jxl_info);
      ThrowWriterException(CoderError,"UnableToWriteImageData");
    }
  /*
    Write image as a JXL stream.
  */
  sample_size=sizeof(char);
  if (pixel_format.data_type == JXL_TYPE_FLOAT)
    sample_size=sizeof(float);
  else
    if (pixel_format.data_type == JXL_TYPE_UINT16)
      sample_size=sizeof(short);
  if (IsGrayColorspace(image->colorspace) != MagickFalse)
    channels_size=(((image->alpha_trait & BlendPixelTrait) != 0) ? 2U : 1U)*
      sample_size;
  else
    channels_size=(((image->alpha_trait & BlendPixelTrait) != 0) ? 4U : 3U)*
      sample_size;
  do
  {
    Image
      *next;

    size_t
      bytes_per_row;

    if (HeapOverflowSanityCheckGetSize(image->columns,channels_size,
          &bytes_per_row) != MagickFalse)
      {
        (void) ThrowMagickException(exception,GetMagickModule(),CoderError,
          "MemoryAllocationFailed","`%s'",image->filename);
        status=MagickFalse;
        break;
      }
    pixel_info=AcquireVirtualMemory(bytes_per_row,image->rows*sizeof(*pixels));
    if (pixel_info == (MemoryInfo *) NULL)
      {
        (void) ThrowMagickException(exception,GetMagickModule(),CoderError,
          "MemoryAllocationFailed","`%s'",image->filename);
        status=MagickFalse;
        break;
      }

    if (basic_info.have_animation == JXL_TRUE)
      {
        /*
          Reference 1 holds the canvas the next frame is drawn on, reference 0
          is never saved and is an empty canvas.  Keep the canvas as it was
          when the frame is disposed to the previous one.
        */
        jxl_status=JXLSetFrameHeader(frame_settings,&basic_info,image,
          JXLGetDuration(image,&basic_info),canvas_source == 0 ?
          JXL_BLEND_REPLACE : JXL_BLEND_BLEND,canvas_source,
          image->dispose == PreviousDispose ? 2 : 1);
        if (jxl_status != JXL_ENC_SUCCESS)
          break;
      }
    pixels=(unsigned char *) GetVirtualMemoryBlob(pixel_info);
    if (IsGrayColorspace(image->colorspace) != MagickFalse)
      status=ExportImagePixels(image,0,0,image->columns,image->rows,
        ((image->alpha_trait & BlendPixelTrait) != 0) ? "IA" : "I",
        JXLDataTypeToStorageType(image,pixel_format.data_type,exception),
        pixels,exception);
    else
      status=ExportImagePixels(image,0,0,image->columns,image->rows,
        ((image->alpha_trait & BlendPixelTrait) != 0) ? "RGBA" : "RGB",
        JXLDataTypeToStorageType(image,pixel_format.data_type,exception),
        pixels,exception);
    if (status == MagickFalse)
      {
        (void) ThrowMagickException(exception,GetMagickModule(),CoderError,
          "MemoryAllocationFailed","`%s'",image->filename);
        status=MagickFalse;
        break;
      }
    jxl_status=JxlEncoderAddImageFrame(frame_settings,&pixel_format,pixels,
      bytes_per_row*image->rows);
    if (jxl_status != JXL_ENC_SUCCESS)
      break;
    if (image_info->adjoin == MagickFalse)
      break;
    next=GetNextImageInList(image);
    if (next == (Image*) NULL)
      break;
    if (JXLSameFrameType(image,next) == MagickFalse)
      {
        (void) ThrowMagickException(exception,GetMagickModule(),ImageError,
          "FramesNotSameDimensions","`%s'",image->filename);
        status=MagickFalse;
        break;
      }
    if (image->dispose == BackgroundDispose)
      {
        if (JXLIsFullFrame(image,canvas_columns,canvas_rows) != MagickFalse)
          canvas_source=0;
        else
          {
            /*
              Clear the area of the frame with a layer that is not displayed.
            */
            (void) memset(pixels,0,bytes_per_row*image->rows);
            jxl_status=JXLSetFrameHeader(frame_settings,&basic_info,image,0,
              JXL_BLEND_REPLACE,1,1);
            if (jxl_status == JXL_ENC_SUCCESS)
              jxl_status=JxlEncoderAddImageFrame(frame_settings,&pixel_format,
                pixels,bytes_per_row*image->rows);
            if (jxl_status != JXL_ENC_SUCCESS)
              break;
            canvas_source=1;
          }
      }
    else
      if (image->dispose != PreviousDispose)
        canvas_source=1;
    pixel_info=RelinquishVirtualMemory(pixel_info);
    image=SyncNextImageInList(image);
  } while (image_info->adjoin != MagickFalse);
  if (pixel_info != (MemoryInfo *) NULL)
    pixel_info=RelinquishVirtualMemory(pixel_info);
  if ((status != MagickFalse) && (jxl_status == JXL_ENC_SUCCESS))
    {
      unsigned char
        *output_buffer;

      JxlEncoderCloseInput(jxl_info);
      output_buffer=(unsigned char *) AcquireQuantumMemory(
        MagickMaxBufferExtent,sizeof(*output_buffer));
      if (output_buffer == (unsigned char *) NULL)
        {
          JxlThreadParallelRunnerDestroy(runner);
          JxlEncoderDestroy(jxl_info);
          ThrowWriterException(CoderError,"MemoryAllocationFailed");
        }
      jxl_status=JXL_ENC_NEED_MORE_OUTPUT;
      while (jxl_status == JXL_ENC_NEED_MORE_OUTPUT)
      {
        size_t
          extent;

        ssize_t
          count;

        unsigned char
          *p;

        /*
          Encode the pixel stream.
        */
        extent=MagickMaxBufferExtent;
        p=output_buffer;
        jxl_status=JxlEncoderProcessOutput(jxl_info,&p,&extent);
        count=WriteBlob(image,MagickMaxBufferExtent-extent,output_buffer);
        if (count != (ssize_t) (MagickMaxBufferExtent-extent))
          {
            jxl_status=JXL_ENC_ERROR;
            break;
          }
      }
      output_buffer=(unsigned char *) RelinquishMagickMemory(output_buffer);
    }
  JxlThreadParallelRunnerDestroy(runner);
  JxlEncoderDestroy(jxl_info);
  if ((status != MagickFalse) && (jxl_status != JXL_ENC_SUCCESS))
    ThrowWriterException(CoderError,"UnableToWriteImageData");
  if (CloseBlob(image) == MagickFalse)
    status=MagickFalse;
  return(status);
}
#endif
