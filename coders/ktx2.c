/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%                   Read/Write Khronos Texture (KTX2) Format                  %
%                                                                             %
%                              Software Design                                %
%                                  Cristy                                     %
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
#include "MagickCore/artifact.h"
#include "MagickCore/attribute.h"
#include "MagickCore/blob.h"
#include "MagickCore/blob-private.h"
#include "MagickCore/cache.h"
#include "MagickCore/colorspace.h"
#include "MagickCore/colorspace-private.h"
#include "MagickCore/exception.h"
#include "MagickCore/exception-private.h"
#include "MagickCore/image.h"
#include "MagickCore/image-private.h"
#include "MagickCore/list.h"
#include "MagickCore/magick.h"
#include "MagickCore/memory_.h"
#include "MagickCore/memory-private.h"
#include "MagickCore/module.h"
#include "MagickCore/monitor.h"
#include "MagickCore/monitor-private.h"
#include "MagickCore/option.h"
#include "MagickCore/pixel.h"
#include "MagickCore/pixel-accessor.h"
#include "MagickCore/property.h"
#include "MagickCore/quantum-private.h"
#include "MagickCore/resize.h"
#include "MagickCore/resource_.h"
#include "MagickCore/static.h"
#include "MagickCore/string_.h"
#include "MagickCore/string-private.h"
#include "MagickCore/version.h"
#if defined(MAGICKCORE_KTX_DELEGATE)
#include <ktx.h>
#endif
#include "coders/ktx2.h"

#if defined(MAGICKCORE_KTX_DELEGATE)
/*
  Define declarations.
*/
#define KTX2_FORMAT_R8_UNORM  9
#define KTX2_FORMAT_R8_SRGB  15
#define KTX2_FORMAT_R8G8B8_UNORM  23
#define KTX2_FORMAT_R8G8B8_SRGB  29
#define KTX2_FORMAT_R8G8B8A8_UNORM  37
#define KTX2_FORMAT_R8G8B8A8_SRGB  43
#define KTX2_FORMAT_R16_UNORM  70
#define KTX2_FORMAT_R16_SFLOAT  76
#define KTX2_FORMAT_R16G16B16_UNORM  84
#define KTX2_FORMAT_R16G16B16_SFLOAT  90
#define KTX2_FORMAT_R16G16B16A16_UNORM  91
#define KTX2_FORMAT_R16G16B16A16_SFLOAT  97
#define KTX2_FORMAT_R32_SFLOAT  100
#define KTX2_FORMAT_R32G32B32_SFLOAT  106
#define KTX2_FORMAT_R32G32B32A32_SFLOAT  109

#define KTX2_DDS_HEADER_EXTENT  148
#define KTX2_HEADER_EXTENT  80
#define KTX2_LEVEL_EXTENT  24
#define KTX2_MAX_CHANNELS  4

/*
  Enumerated declarations.
*/
typedef enum
{
  KTX2UndefinedEncoding,
  KTX2NormalizedEncoding,
  KTX2FloatEncoding,
  KTX2SharedExponentEncoding,
  KTX2BlockEncoding
} KTX2Encoding;

/*
  Typedef declarations.
*/
typedef struct _KTX2FormatInfo
{
  ktx_uint32_t
    format;

  KTX2Encoding
    encoding;

  size_t
    extent,     /* bytes per pixel, or bytes per 4x4 block */
    word,       /* bytes per word, or the DXGI format of a block */
    depth;

  unsigned char
    offset[KTX2_MAX_CHANNELS],  /* bit offset of the red, green, ... sample */
    bits[KTX2_MAX_CHANNELS];    /* sample width, 0 if the channel is absent */
} KTX2FormatInfo;

/*
  Constant declarations.
*/
static const KTX2FormatInfo
  KTX2Formats[] =
  {
    { 2, KTX2NormalizedEncoding, 2, 2, 8, { 12, 8, 4, 0 }, { 4, 4, 4, 4 } },
    { 3, KTX2NormalizedEncoding, 2, 2, 8, { 4, 8, 12, 0 }, { 4, 4, 4, 4 } },
    { 4, KTX2NormalizedEncoding, 2, 2, 8, { 11, 5, 0, 0 }, { 5, 6, 5, 0 } },
    { 5, KTX2NormalizedEncoding, 2, 2, 8, { 0, 5, 11, 0 }, { 5, 6, 5, 0 } },
    { 6, KTX2NormalizedEncoding, 2, 2, 8, { 11, 6, 1, 0 }, { 5, 5, 5, 1 } },
    { 7, KTX2NormalizedEncoding, 2, 2, 8, { 1, 6, 11, 0 }, { 5, 5, 5, 1 } },
    { 8, KTX2NormalizedEncoding, 2, 2, 8, { 10, 5, 0, 15 }, { 5, 5, 5, 1 } },
    { 9, KTX2NormalizedEncoding, 1, 1, 8, { 0, 0, 0, 0 }, { 8, 0, 0, 0 } },
    { 15, KTX2NormalizedEncoding, 1, 1, 8, { 0, 0, 0, 0 }, { 8, 0, 0, 0 } },
    { 16, KTX2NormalizedEncoding, 2, 1, 8, { 0, 8, 0, 0 }, { 8, 8, 0, 0 } },
    { 22, KTX2NormalizedEncoding, 2, 1, 8, { 0, 8, 0, 0 }, { 8, 8, 0, 0 } },
    { 23, KTX2NormalizedEncoding, 3, 1, 8, { 0, 8, 16, 0 }, { 8, 8, 8, 0 } },
    { 29, KTX2NormalizedEncoding, 3, 1, 8, { 0, 8, 16, 0 }, { 8, 8, 8, 0 } },
    { 30, KTX2NormalizedEncoding, 3, 1, 8, { 16, 8, 0, 0 }, { 8, 8, 8, 0 } },
    { 36, KTX2NormalizedEncoding, 3, 1, 8, { 16, 8, 0, 0 }, { 8, 8, 8, 0 } },
    { 37, KTX2NormalizedEncoding, 4, 1, 8, { 0, 8, 16, 24 }, { 8, 8, 8, 8 } },
    { 43, KTX2NormalizedEncoding, 4, 1, 8, { 0, 8, 16, 24 }, { 8, 8, 8, 8 } },
    { 44, KTX2NormalizedEncoding, 4, 1, 8, { 16, 8, 0, 24 }, { 8, 8, 8, 8 } },
    { 50, KTX2NormalizedEncoding, 4, 1, 8, { 16, 8, 0, 24 }, { 8, 8, 8, 8 } },
    { 58, KTX2NormalizedEncoding, 4, 4, 16, { 20, 10, 0, 30 }, { 10, 10, 10, 2 } },
    { 64, KTX2NormalizedEncoding, 4, 4, 16, { 0, 10, 20, 30 }, { 10, 10, 10, 2 } },
    { 70, KTX2NormalizedEncoding, 2, 2, 16, { 0, 0, 0, 0 }, { 16, 0, 0, 0 } },
    { 76, KTX2FloatEncoding, 2, 2, 16, { 0, 0, 0, 0 }, { 16, 0, 0, 0 } },
    { 77, KTX2NormalizedEncoding, 4, 2, 16, { 0, 16, 0, 0 }, { 16, 16, 0, 0 } },
    { 83, KTX2FloatEncoding, 4, 2, 16, { 0, 16, 0, 0 }, { 16, 16, 0, 0 } },
    { 84, KTX2NormalizedEncoding, 6, 2, 16, { 0, 16, 32, 0 }, { 16, 16, 16, 0 } },
    { 90, KTX2FloatEncoding, 6, 2, 16, { 0, 16, 32, 0 }, { 16, 16, 16, 0 } },
    { 91, KTX2NormalizedEncoding, 8, 2, 16, { 0, 16, 32, 48 }, { 16, 16, 16, 16 } },
    { 97, KTX2FloatEncoding, 8, 2, 16, { 0, 16, 32, 48 }, { 16, 16, 16, 16 } },
    { 100, KTX2FloatEncoding, 4, 4, 32, { 0, 0, 0, 0 }, { 32, 0, 0, 0 } },
    { 103, KTX2FloatEncoding, 8, 4, 32, { 0, 32, 0, 0 }, { 32, 32, 0, 0 } },
    { 106, KTX2FloatEncoding, 12, 4, 32, { 0, 32, 64, 0 }, { 32, 32, 32, 0 } },
    { 109, KTX2FloatEncoding, 16, 4, 32, { 0, 32, 64, 96 }, { 32, 32, 32, 32 } },
    { 122, KTX2FloatEncoding, 4, 4, 16, { 0, 11, 22, 0 }, { 11, 11, 10, 0 } },
    { 123, KTX2SharedExponentEncoding, 4, 4, 16, { 0, 9, 18, 0 }, { 9, 9, 9, 0 } },
    /* BC1, BC2, BC3, BC5, and BC7 blocks */
    { 131, KTX2BlockEncoding, 8, 71, 8, { 0, 0, 0, 0 }, { 8, 8, 8, 0 } },
    { 132, KTX2BlockEncoding, 8, 71, 8, { 0, 0, 0, 0 }, { 8, 8, 8, 0 } },
    { 133, KTX2BlockEncoding, 8, 71, 8, { 0, 0, 0, 0 }, { 8, 8, 8, 8 } },
    { 134, KTX2BlockEncoding, 8, 71, 8, { 0, 0, 0, 0 }, { 8, 8, 8, 8 } },
    { 135, KTX2BlockEncoding, 16, 74, 8, { 0, 0, 0, 0 }, { 8, 8, 8, 8 } },
    { 136, KTX2BlockEncoding, 16, 74, 8, { 0, 0, 0, 0 }, { 8, 8, 8, 8 } },
    { 137, KTX2BlockEncoding, 16, 77, 8, { 0, 0, 0, 0 }, { 8, 8, 8, 8 } },
    { 138, KTX2BlockEncoding, 16, 77, 8, { 0, 0, 0, 0 }, { 8, 8, 8, 8 } },
    { 141, KTX2BlockEncoding, 16, 83, 8, { 0, 0, 0, 0 }, { 8, 8, 8, 0 } },
    { 145, KTX2BlockEncoding, 16, 98, 8, { 0, 0, 0, 0 }, { 8, 8, 8, 8 } },
    { 146, KTX2BlockEncoding, 16, 98, 8, { 0, 0, 0, 0 }, { 8, 8, 8, 8 } },
    /* 4-bit formats with leading alpha */
    { 1000340000, KTX2NormalizedEncoding, 2, 2, 8, { 8, 4, 0, 12 }, { 4, 4, 4, 4 } },
    { 1000340001, KTX2NormalizedEncoding, 2, 2, 8, { 0, 4, 8, 12 }, { 4, 4, 4, 4 } },
    { 0, KTX2UndefinedEncoding, 0, 0, 0, { 0, 0, 0, 0 }, { 0, 0, 0, 0 } }
  };

/*
  Forward declarations.
*/
static MagickBooleanType
  WriteKTX2Image(const ImageInfo *,Image *,ExceptionInfo *);
#endif

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   I s K T X 2                                                               %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  IsKTX2() returns MagickTrue if the image format type, identified by the
%  magick string, is KTX2.
%
%  The format of the IsKTX2 method is:
%
%      MagickBooleanType IsKTX2(const unsigned char *magick,const size_t length)
%
%  A description of each parameter follows:
%
%    o magick: compare image format pattern against these bytes.
%
%    o length: Specifies the length of the magick string.
%
*/
static MagickBooleanType IsKTX2(const unsigned char *magick,const size_t length)
{
  if (length < 12)
    return(MagickFalse);
  if (memcmp(magick,"\253KTX 20\273\r\n\032\n",12) == 0)
    return(MagickTrue);
  return(MagickFalse);
}

#if defined(MAGICKCORE_KTX_DELEGATE)
/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   R e a d K T X 2 I m a g e                                                 %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  ReadKTX2Image() reads a Khronos Texture version 2 image file and returns it.
%  It allocates the memory necessary for the new Image structure and returns a
%  pointer to the new image.  Array layers, cube map faces, and depth slices are
%  returned as an image sequence.
%
%  The format of the ReadKTX2Image method is:
%
%      Image *ReadKTX2Image(const ImageInfo *image_info,
%        ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image_info: the image info.
%
%    o exception: return any errors or warnings in this structure.
%
*/

static const KTX2FormatInfo *GetKTX2FormatInfo(const ktx_uint32_t format)
{
  ssize_t
    i;

  for (i=0; KTX2Formats[i].encoding != KTX2UndefinedEncoding; i++)
    if (KTX2Formats[i].format == format)
      return(KTX2Formats+i);
  return((const KTX2FormatInfo *) NULL);
}

static inline double GetKTX2Sample(const KTX2FormatInfo *format_info,const unsigned char *p,
  const size_t channel)
{
  size_t
    bits,
    offset;

  unsigned int
    sample;

  /*
    Samples are little endian, as is the host: the KTX delegate library does
    not support KTX2 on a big endian host.
  */
  bits=(size_t) format_info->bits[channel];
  offset=(size_t) format_info->offset[channel];
  p+=(ptrdiff_t) ((offset/(8*format_info->word))*format_info->word);
  offset%=8*format_info->word;
  switch (format_info->word)
  {
    case 1:
    {
      sample=(unsigned int) *p;
      break;
    }
    case 2:
    {
      unsigned short
        word;

      (void) memcpy(&word,p,sizeof(word));
      sample=(unsigned int) word;
      break;
    }
    default:
    {
      (void) memcpy(&sample,p,sizeof(sample));
      break;
    }
  }
  if (bits < 32)
    sample=(sample >> offset) & ((1U << bits)-1U);
  switch (format_info->encoding)
  {
    case KTX2FloatEncoding:
    {
      float
        value;

      if (bits == 32)
        {
          (void) memcpy(&value,&sample,sizeof(value));
          return((double) value);
        }
      /*
        The 10 and 11 bit floats are unsigned half floats with less precision.
      */
      if (bits < 16)
        sample<<=(15-bits);
      return((double) HalfToSinglePrecision((unsigned short) sample));
    }
    case KTX2SharedExponentEncoding:
    {
      unsigned int
        word;

      (void) memcpy(&word,p,sizeof(word));
      return(ldexp((double) sample,(int) (word >> 27)-24));
    }
    default:
      break;
  }
  return((double) sample/(double) ((1U << bits)-1U));
}

static void GetKTX2Swizzle(ktxTexture2 *texture,const KTX2FormatInfo *format_info,char *swizzle)
{
  char
    components[KTX2_MAX_CHANNELS+1];

  unsigned int
    length;

  void
    *value;

  /*
    A single channel texture without a swizzle is a grayscale image.
  */
  (void) CopyMagickString(swizzle,format_info->bits[1] == 0 ? "rrr1" : "rgba",KTX2_MAX_CHANNELS+1);
  if (ktxHashList_FindValue(&texture->kvDataHead,KTX_SWIZZLE_KEY,&length,&value) != KTX_SUCCESS)
    return;
  if ((length < KTX2_MAX_CHANNELS) || (value == (void *) NULL))
    return;
  /*
    The value comes from the file and is not necessarily NUL-terminated.
  */
  (void) memcpy(components,value,KTX2_MAX_CHANNELS);
  components[KTX2_MAX_CHANNELS]='\0';
  if (strspn(components,"rgba01") < KTX2_MAX_CHANNELS)
    return;
  (void) memcpy(swizzle,components,KTX2_MAX_CHANNELS);
}

static MagickBooleanType IsKTX2Alpha(ktxTexture2 *texture,const KTX2FormatInfo *format_info,
  const char *swizzle)
{
  /*
    Does the texture have an alpha channel?
  */
  if (ktxTexture2_NeedsTranscoding(texture) != KTX_FALSE)
    {
      const uint32_t
        *descriptor;

      ktx_uint32_t
        channel;

      descriptor=(const uint32_t *) texture->pDfd+1;
      if (ktxTexture2_GetColorModel_e(texture) == KHR_DF_MODEL_ETC1S)
        {
          if (KHR_DFDSAMPLECOUNT(descriptor) < 2)
            return(MagickFalse);
          channel=(ktx_uint32_t) KHR_DFDSVAL(descriptor,1,CHANNELID);
          return((channel == KHR_DF_CHANNEL_ETC1S_AAA) ||
            (channel == KHR_DF_CHANNEL_ETC1S_GGG) ? MagickTrue : MagickFalse);
        }
      channel=(ktx_uint32_t) KHR_DFDSVAL(descriptor,0,CHANNELID);
      return((channel == KHR_DF_CHANNEL_UASTC_RGBA) ||
        (channel == KHR_DF_CHANNEL_UASTC_RRRG) ? MagickTrue : MagickFalse);
    }
  if (swizzle[3] == 'a')
    return(format_info->bits[3] != 0 ? MagickTrue : MagickFalse);
  return(swizzle[3] != '1' ? MagickTrue : MagickFalse);
}

static MagickBooleanType SetKTX2ImageAttributes(ktxTexture2 *texture,
  const KTX2FormatInfo *format_info,const MagickBooleanType alpha,
  const MagickBooleanType gray,Image *image,ExceptionInfo *exception)
{
  khr_df_transfer_e
    transfer;

  image->endian=LSBEndian;
  image->depth=format_info->depth;
  if (alpha != MagickFalse)
    image->alpha_trait=BlendPixelTrait;
  if (texture->supercompressionScheme == KTX_SS_ZSTD)
    image->compression=ZstdCompression;
  else
    if (texture->supercompressionScheme == KTX_SS_ZLIB)
      image->compression=ZipCompression;
  if (texture->orientation.y == KTX_ORIENT_Y_UP)
    image->orientation=texture->orientation.x == KTX_ORIENT_X_LEFT ? BottomRightOrientation :
      BottomLeftOrientation;
  else
    image->orientation=texture->orientation.x == KTX_ORIENT_X_LEFT ? TopRightOrientation :
      TopLeftOrientation;
  transfer=ktxTexture2_GetTransferFunction_e(texture);
  if (transfer == KHR_DF_TRANSFER_LINEAR)
    return(SetImageColorspace(image,gray != MagickFalse ? LinearGRAYColorspace : RGBColorspace,
      exception));
  if (gray != MagickFalse)
    return(SetImageColorspace(image,GRAYColorspace,exception));
  return(MagickTrue);
}

static inline MagickSizeType GetKTX2Integer(const unsigned char *p,const size_t extent)
{
  MagickSizeType
    value;

  ssize_t
    i;

  value=0;
  for (i=(ssize_t) extent-1; i >= 0; i--)
    value=(value << 8) | p[i];
  return(value);
}

static MagickBooleanType IsKTX2LevelIndexValid(const unsigned char *blob,const size_t length)
{
  MagickSizeType
    extent,
    limit,
    offset,
    scheme;

  size_t
    number_levels;

  ssize_t
    i;

  /*
    The KTX delegate library trusts the level index, so verify it first: levels
    are in the file, smallest first, and do not overlap.
  */
  if (length < KTX2_HEADER_EXTENT)
    return(MagickFalse);
  number_levels=(size_t) GetKTX2Integer(blob+40,4);
  if (number_levels == 0)
    number_levels=1;
  if (number_levels > 32)
    return(MagickFalse);
  limit=(MagickSizeType) (KTX2_HEADER_EXTENT+KTX2_LEVEL_EXTENT*number_levels);
  if (limit > (MagickSizeType) length)
    return(MagickFalse);
  scheme=GetKTX2Integer(blob+44,4);
  for (i=(ssize_t) number_levels-1; i >= 0; i--)
  {
    const unsigned char
      *p;

    MagickSizeType
      uncompressed_extent;

    p=blob+KTX2_HEADER_EXTENT+KTX2_LEVEL_EXTENT*i;
    offset=GetKTX2Integer(p,8);
    extent=GetKTX2Integer(p+8,8);
    uncompressed_extent=GetKTX2Integer(p+16,8);
    if ((offset < limit) || (offset > (MagickSizeType) length) || (extent == 0) ||
        (extent > ((MagickSizeType) length-offset)))
      return(MagickFalse);
    if ((scheme == KTX_SS_NONE) && (uncompressed_extent != extent))
      return(MagickFalse);
    if (uncompressed_extent > (MagickSizeType) (MAGICK_SSIZE_MAX/64))
      return(MagickFalse);
    limit=offset+extent;
  }
  return(MagickTrue);
}

static MagickBooleanType IsKTX2TextureValid(const ktxTexture2 *texture,
  const KTX2FormatInfo *format_info,const unsigned char *blob)
{
  const uint32_t
    *descriptor;

  ssize_t
    i;

  uint32_t
    dimension;

  /*
    Verify that the data format descriptor and the extent of each level agree with the format.
  */
  if (format_info->format != (ktx_uint32_t) texture->vkFormat)
    return(MagickTrue);
  descriptor=(const uint32_t *) texture->pDfd+1;
  dimension=format_info->encoding == KTX2BlockEncoding ? 3 : 0;
  if ((KHR_DFDVAL(descriptor,TEXELBLOCKDIMENSION0) != dimension) ||
      (KHR_DFDVAL(descriptor,TEXELBLOCKDIMENSION1) != dimension) ||
      (KHR_DFDVAL(descriptor,TEXELBLOCKDIMENSION2) != 0) ||
      (KHR_DFDVAL(descriptor,TEXELBLOCKDIMENSION3) != 0))
    return(MagickFalse);
  for (i=0; i < (ssize_t) texture->numLevels; i++)
  {
    size_t
      columns,
      extent,
      number_images,
      rows;

    columns=(size_t) MagickMax(texture->baseWidth >> i,1);
    rows=(size_t) MagickMax(texture->baseHeight >> i,1);
    if (format_info->encoding == KTX2BlockEncoding)
      {
        columns=(columns-1)/4+1;
        rows=(rows-1)/4+1;
      }
    number_images=(size_t) texture->numLayers*texture->numFaces;
    if ((HeapOverflowSanityCheckGetSize(columns,rows,&extent) != MagickFalse) ||
        (HeapOverflowSanityCheckGetSize(extent,format_info->extent,&extent) != MagickFalse) ||
        (HeapOverflowSanityCheckGetSize(extent,number_images,&extent) != MagickFalse) ||
        (HeapOverflowSanityCheckGetSize(extent,(size_t) MagickMax(texture->baseDepth >> i,1),&extent) != MagickFalse))
      return(MagickFalse);
    if (GetKTX2Integer(blob+KTX2_HEADER_EXTENT+KTX2_LEVEL_EXTENT*i+16,8) != (MagickSizeType) extent)
      return(MagickFalse);
  }
  return(MagickTrue);
}

static Image *ReadKTX2BlockImage(const ImageInfo *image_info,const KTX2FormatInfo *format_info,
  const size_t columns,const size_t rows,const unsigned char *blocks,const size_t extent,
  ExceptionInfo *exception)
{
  static const unsigned char
    magick[KTX2_DDS_HEADER_EXTENT] =
    {
      'D', 'D', 'S', ' ', 124, 0, 0, 0, 0x07, 0x10, 0x00, 0x00
    };

  Image
    *image;

  ImageInfo
    *read_info;

  ssize_t
    i;

  unsigned char
    *dds;

  /*
    Delegate block decompression to the DDS coder.
  */
  dds=(unsigned char *) AcquireQuantumMemory(extent+KTX2_DDS_HEADER_EXTENT,sizeof(*dds));
  if (dds == (unsigned char *) NULL)
    {
      (void) ThrowMagickException(exception,GetMagickModule(),ResourceLimitError,
        "MemoryAllocationFailed","`%s'",image_info->filename);
      return((Image *) NULL);
    }
  (void) memcpy(dds,magick,sizeof(magick));
  for (i=0; i < 4; i++)
  {
    dds[12+i]=(unsigned char) ((rows >> (8*i)) & 0xff);
    dds[16+i]=(unsigned char) ((columns >> (8*i)) & 0xff);
  }
  dds[76]=32;  /* pixel format extent */
  dds[80]=0x04;  /* pixel format has a FourCC code */
  (void) memcpy(dds+84,"DX10",4);
  dds[109]=0x10;  /* texture capability */
  dds[128]=(unsigned char) format_info->word;
  dds[132]=3;  /* 2D texture */
  dds[140]=1;  /* array size */
  (void) memcpy(dds+KTX2_DDS_HEADER_EXTENT,blocks,extent);
  read_info=CloneImageInfo(image_info);
  SetImageInfoBlob(read_info,(void *) NULL,0);
  (void) CopyMagickString(read_info->magick,"DDS",MagickPathExtent);
  *read_info->filename='\0';
  read_info->number_scenes=0;
  read_info->scene=0;
  image=BlobToImage(read_info,dds,extent+KTX2_DDS_HEADER_EXTENT,exception);
  read_info=DestroyImageInfo(read_info);
  dds=(unsigned char *) RelinquishMagickMemory(dds);
  if ((image != (Image *) NULL) && ((image->columns != columns) || (image->rows != rows)))
    image=DestroyImageList(image);
  return(image);
}

static MagickBooleanType ReadKTX2Pixels(const ImageInfo *image_info,
  const KTX2FormatInfo *format_info,const char *swizzle,const MagickBooleanType gray,
  const MagickBooleanType premultiplied,const unsigned char *pixels,const size_t extent,
  Image *image,ExceptionInfo *exception)
{
  Image
    *block_image;

  MagickBooleanType
    status;

  ssize_t
    y;

  block_image=(Image *) NULL;
  if (format_info->encoding == KTX2BlockEncoding)
    {
      block_image=ReadKTX2BlockImage(image_info,format_info,image->columns,image->rows,pixels,
        extent,exception);
      if (block_image == (Image *) NULL)
        return(MagickFalse);
    }
  status=MagickTrue;
  for (y=0; y < (ssize_t) image->rows; y++)
  {
    const Quantum
      *s;

    const unsigned char
      *p;

    Quantum
      *q;

    ssize_t
      x;

    s=(const Quantum *) NULL;
    p=pixels;
    if (block_image != (Image *) NULL)
      {
        s=GetVirtualPixels(block_image,0,y,block_image->columns,1,exception);
        if (s == (const Quantum *) NULL)
          {
            status=MagickFalse;
            break;
          }
      }
    else
      p+=(ptrdiff_t) ((size_t) y*image->columns*format_info->extent);
    q=QueueAuthenticPixels(image,0,y,image->columns,1,exception);
    if (q == (Quantum *) NULL)
      {
        status=MagickFalse;
        break;
      }
    for (x=0; x < (ssize_t) image->columns; x++)
    {
      double
        pixel[KTX2_MAX_CHANNELS],
        sample[KTX2_MAX_CHANNELS];

      ssize_t
        i;

      /*
        Get samples: absent color channels are 0 and absent alpha is 1.
      */
      if (s != (const Quantum *) NULL)
        {
          sample[0]=QuantumScale*(double) GetPixelRed(block_image,s);
          sample[1]=QuantumScale*(double) GetPixelGreen(block_image,s);
          sample[2]=QuantumScale*(double) GetPixelBlue(block_image,s);
          sample[3]=1.0;
          if (format_info->bits[3] != 0)
            sample[3]=QuantumScale*(double) GetPixelAlpha(block_image,s);
          s+=(ptrdiff_t) GetPixelChannels(block_image);
        }
      else
        {
          for (i=0; i < KTX2_MAX_CHANNELS; i++)
          {
            sample[i]=i == 3 ? 1.0 : 0.0;
            if (format_info->bits[i] != 0)
              sample[i]=GetKTX2Sample(format_info,p,(size_t) i);
          }
          p+=(ptrdiff_t) format_info->extent;
        }
      for (i=0; i < KTX2_MAX_CHANNELS; i++)
        switch (swizzle[i])
        {
          case 'r': pixel[i]=sample[0]; break;
          case 'g': pixel[i]=sample[1]; break;
          case 'b': pixel[i]=sample[2]; break;
          case 'a': pixel[i]=sample[3]; break;
          case '1': pixel[i]=1.0; break;
          default: pixel[i]=0.0; break;
        }
      if ((premultiplied != MagickFalse) && (pixel[3] > MagickEpsilon))
        for (i=0; i < 3; i++)
          pixel[i]/=pixel[3];
      if (gray != MagickFalse)
        SetPixelGray(image,ClampToQuantum((double) QuantumRange*pixel[0]),q);
      else
        {
          SetPixelRed(image,ClampToQuantum((double) QuantumRange*pixel[0]),q);
          SetPixelGreen(image,ClampToQuantum((double) QuantumRange*pixel[1]),q);
          SetPixelBlue(image,ClampToQuantum((double) QuantumRange*pixel[2]),q);
        }
      if (image->alpha_trait != UndefinedPixelTrait)
        SetPixelAlpha(image,ClampToQuantum((double) QuantumRange*pixel[3]),q);
      q+=(ptrdiff_t) GetPixelChannels(image);
    }
    if (SyncAuthenticPixels(image,exception) == MagickFalse)
      {
        status=MagickFalse;
        break;
      }
    if (image->previous == (Image *) NULL)
      {
        status=SetImageProgress(image,LoadImageTag,(MagickOffsetType) y,image->rows);
        if (status == MagickFalse)
          break;
      }
  }
  if (block_image != (Image *) NULL)
    block_image=DestroyImageList(block_image);
  return(status);
}

static Image *ReadKTX2Image(const ImageInfo *image_info,ExceptionInfo *exception)
{
#define ThrowKTX2ReaderException(severity,tag) \
{ \
  if (texture != (ktxTexture2 *) NULL) \
    ktxTexture2_Destroy(texture); \
  if (blob != (unsigned char *) NULL) \
    blob=(unsigned char *) RelinquishMagickMemory(blob); \
  ThrowReaderException(severity,tag); \
}

  char
    swizzle[KTX2_MAX_CHANNELS+1];

  const char
    *option;

  const KTX2FormatInfo
    *format_info;

  Image
    *image;

  khr_df_model_e
    model;

  ktxTexture2
    *texture;

  ktx_error_code_e
    ktx_status;

  MagickBooleanType
    alpha,
    gray,
    premultiplied,
    status;

  MagickSizeType
    extent,
    number_images,
    number_levels;

  size_t
    length,
    level;

  ssize_t
    count,
    n;

  unsigned char
    *blob;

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
  /*
    Read KTX2 container.
  */
  texture=(ktxTexture2 *) NULL;
  blob=(unsigned char *) NULL;
  extent=GetBlobSize(image);
  if ((extent < KTX2_HEADER_EXTENT) || (extent != (MagickSizeType) ((size_t) extent)))
    ThrowKTX2ReaderException(CorruptImageError,"ImproperImageHeader");
  length=(size_t) extent;
  blob=(unsigned char *) AcquireQuantumMemory(length,sizeof(*blob));
  if (blob == (unsigned char *) NULL)
    ThrowKTX2ReaderException(ResourceLimitError,"MemoryAllocationFailed");
  count=ReadBlob(image,length,blob);
  if (count != (ssize_t) length)
    ThrowKTX2ReaderException(CorruptImageError,"UnexpectedEndOfFile");
  if ((IsKTX2(blob,length) == MagickFalse) ||
      (IsKTX2LevelIndexValid(blob,length) == MagickFalse))
    ThrowKTX2ReaderException(CorruptImageError,"ImproperImageHeader");
  ktx_status=ktxTexture2_CreateFromMemory(blob,length,KTX_TEXTURE_CREATE_NO_FLAGS,&texture);
  if (ktx_status != KTX_SUCCESS)
    {
      texture=(ktxTexture2 *) NULL;
      (void) ThrowMagickException(exception,GetMagickModule(),CoderError,
        ktxErrorString(ktx_status),"`%s'",image->filename);
      ThrowKTX2ReaderException(CorruptImageError,"ImproperImageHeader");
    }
  if ((texture->baseWidth == 0) || (texture->baseHeight == 0) || (texture->baseDepth == 0) ||
      (texture->numLevels == 0) || (texture->numLevels > 32) || (texture->numLayers == 0) ||
      (texture->numFaces == 0))
    ThrowKTX2ReaderException(CorruptImageError,"NegativeOrZeroImageSize");
  number_images=(MagickSizeType) texture->numLayers*texture->baseDepth;
  if (number_images > (MagickSizeType) (MAGICK_SSIZE_MAX/texture->numFaces))
    ThrowKTX2ReaderException(ResourceLimitError,"ListLengthExceedsLimit");
  number_images*=texture->numFaces;
  if ((number_images > GetBlobSize(image)) &&
      (texture->supercompressionScheme == KTX_SS_NONE))
    ThrowKTX2ReaderException(CorruptImageError,"InsufficientImageDataInFile");
  /*
    A small supercompressed file can claim any number of images and each one
    needs an image structure, even if we only ping the texture.
  */
  if ((AcquireMagickResource(ListLengthResource,number_images) == MagickFalse) ||
      (number_images > (GetMagickResourceLimit(MemoryResource)/sizeof(*image))))
    ThrowKTX2ReaderException(ResourceLimitError,"ListLengthExceedsLimit");
  if (AcquireMagickResource(ListLengthResource,number_images) == MagickFalse)
    ThrowKTX2ReaderException(ResourceLimitError,"ListLengthExceedsLimit");
  /*
    Which encoding do we get once the texture is loaded?
  */
  model=ktxTexture2_GetColorModel_e(texture);
  if ((ktxTexture2_NeedsTranscoding(texture) != KTX_FALSE) ||
      (model == KHR_DF_MODEL_ASTC))
    format_info=GetKTX2FormatInfo(KTX2_FORMAT_R8G8B8A8_UNORM);
  else
    format_info=GetKTX2FormatInfo(texture->vkFormat);
  if (format_info == (const KTX2FormatInfo *) NULL)
    {
      (void) ThrowMagickException(exception,GetMagickModule(),CoderError,"ImageTypeNotSupported",
        "`%s': VkFormat %u",image->filename,(unsigned int) texture->vkFormat);
      ThrowKTX2ReaderException(CoderError,"UnableToReadImageData");
    }
  if (IsKTX2TextureValid(texture,format_info,blob) == MagickFalse)
    ThrowKTX2ReaderException(CorruptImageError,"ImproperImageHeader");
  (void) CopyMagickString(swizzle,"rgba",sizeof(swizzle));
  if (ktxTexture2_NeedsTranscoding(texture) == KTX_FALSE)
    GetKTX2Swizzle(texture,format_info,swizzle);
  alpha=IsKTX2Alpha(texture,format_info,swizzle);
  gray=(swizzle[0] == swizzle[1]) && (swizzle[1] == swizzle[2]) ? MagickTrue : MagickFalse;
  premultiplied=ktxTexture2_GetPremultipliedAlpha(texture) != KTX_FALSE ?
    MagickTrue : MagickFalse;
  (void) FormatImageProperty(image,"ktx2:vk-format","%u",(unsigned int) texture->vkFormat);
  (void) FormatImageProperty(image,"ktx2:supercompression-scheme","%u",(unsigned int)
    texture->supercompressionScheme);
  (void) FormatImageProperty(image,"ktx2:levels","%u",(unsigned int) texture->numLevels);
  (void) FormatImageProperty(image,"ktx2:layers","%u",(unsigned int) texture->numLayers);
  (void) FormatImageProperty(image,"ktx2:faces","%u",(unsigned int) texture->numFaces);
  (void) FormatImageProperty(image,"ktx2:slices","%u",(unsigned int) texture->baseDepth);
  image->columns=(size_t) texture->baseWidth;
  image->rows=(size_t) texture->baseHeight;
  if (SetKTX2ImageAttributes(texture,format_info,alpha,gray,image,exception) == MagickFalse)
    ThrowKTX2ReaderException(ResourceLimitError,"MemoryAllocationFailed");
  if (image_info->ping == MagickFalse)
    {
      MagickSizeType
        request;

      /*
        Enforce resource limits before the delegate library expands the texture.
      */
      status=SetImageExtent(image,image->columns,image->rows,exception);
      if (status == MagickFalse)
        {
          ktxTexture2_Destroy(texture);
          blob=(unsigned char *) RelinquishMagickMemory(blob);
          return(DestroyImageList(image));
        }
      request=(MagickSizeType) ktxTexture_GetDataSizeUncompressed(ktxTexture(texture));
      if (format_info->format != (ktx_uint32_t) texture->vkFormat)
        {
          MagickSizeType
            pixels;

          pixels=(MagickSizeType) image->columns*image->rows;
          if (pixels > (MAGICK_SSIZE_MAX/(8*number_images)))
            ThrowKTX2ReaderException(ResourceLimitError,"MemoryAllocationFailed");
          request=MagickMax(request,4*pixels*number_images);
        }
      if ((texture->supercompressionScheme == KTX_SS_NONE) &&
          (texture->dataSize > length))
        ThrowKTX2ReaderException(CorruptImageError,"InsufficientImageDataInFile");
      if ((request > (MagickSizeType) GetMaxMemoryRequest()) ||
          (request > GetMagickResourceLimit(MemoryResource)))
        ThrowKTX2ReaderException(ResourceLimitError,"MemoryAllocationFailed");
      /*
        Load the texture and expand it to a form we can read.
      */
      ktx_status=KTX_SUCCESS;
      if (ktxTexture2_NeedsTranscoding(texture) != KTX_FALSE)
        ktx_status=ktxTexture2_TranscodeBasis(texture,KTX_TTF_RGBA32,0);
      else
        {
          ktx_status=ktxTexture2_LoadImageData(texture,(ktx_uint8_t *) NULL,0);
          if ((ktx_status == KTX_SUCCESS) && (model == KHR_DF_MODEL_ASTC))
            ktx_status=ktxTexture2_DecodeAstc(texture);
        }
      if (ktx_status != KTX_SUCCESS)
        {
          (void) ThrowMagickException(exception,GetMagickModule(),CoderError,
            ktxErrorString(ktx_status),"`%s'",image->filename);
          ThrowKTX2ReaderException(CorruptImageError,"UnableToReadImageData");
        }
      /*
        An ASTC texture expands to 8-bit integers, or floats if high dynamic
        range.
      */
      format_info=GetKTX2FormatInfo(texture->vkFormat);
      if ((format_info == (const KTX2FormatInfo *) NULL) ||
          (texture->pData == (ktx_uint8_t *) NULL))
        ThrowKTX2ReaderException(CoderError,"UnableToReadImageData");
      image->depth=format_info->depth;
    }
  /*
    Convert texture to an image sequence.
  */
  number_levels=1;
  option=GetImageOption(image_info,"ktx2:skip-mipmaps");
  if (IsStringFalse(option) != MagickFalse)
    number_levels=(MagickSizeType) texture->numLevels;
  n=0;
  for (level=0; level < (size_t) number_levels; level++)
  {
    size_t
      columns,
      rows,
      slices;

    ssize_t
      i;

    columns=(size_t) MagickMax(texture->baseWidth >> level,1);
    rows=(size_t) MagickMax(texture->baseHeight >> level,1);
    slices=(size_t) MagickMax(texture->baseDepth >> level,1);
    if (texture->numFaces > 1)
      slices=(size_t) texture->numFaces;
    for (i=0; i < (ssize_t) (texture->numLayers*slices); i++)
    {
      ktx_size_t
        offset;

      size_t
        image_extent;

      if (n != 0)
        {
          /*
            Allocate next image structure.
          */
          if ((image_info->number_scenes != 0) && ((size_t) n >=
              (image_info->scene+image_info->number_scenes)))
            break;
          AcquireNextImage(image_info,image,exception);
          if (GetNextImageInList(image) == (Image *) NULL)
            {
              status=MagickFalse;
              break;
            }
          image=SyncNextImageInList(image);
          image->columns=columns;
          image->rows=rows;
          status=SetKTX2ImageAttributes(texture,format_info,alpha,gray,image,
            exception);
          if (status == MagickFalse)
            break;
        }
      n++;
      if (image_info->ping != MagickFalse)
        continue;
      status=SetImageExtent(image,columns,rows,exception);
      if (status == MagickFalse)
        break;
      ktx_status=ktxTexture2_GetImageOffset(texture,(ktx_uint32_t) level,
        (ktx_uint32_t) (i/(ssize_t) slices),(ktx_uint32_t) (i % (ssize_t) slices),&offset);
      if (format_info->encoding == KTX2BlockEncoding)
        image_extent=((columns+3)/4)*((rows+3)/4)*format_info->extent;
      else
        image_extent=columns*rows*format_info->extent;
      if ((ktx_status != KTX_SUCCESS) || (image_extent > texture->dataSize) ||
          (offset > (texture->dataSize-image_extent)))
        {
          (void) ThrowMagickException(exception,GetMagickModule(),CorruptImageError,
            "InsufficientImageDataInFile","`%s'",image->filename);
          status=MagickFalse;
          break;
        }
      status=ReadKTX2Pixels(image_info,format_info,swizzle,gray,premultiplied,texture->pData+
        offset,image_extent,image,exception);
      if (status == MagickFalse)
        break;
    }
    if (status == MagickFalse)
      break;
  }
  ktxTexture2_Destroy(texture);
  blob=(unsigned char *) RelinquishMagickMemory(blob);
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
%   R e g i s t e r K T X 2 I m a g e                                         %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  RegisterKTX2Image() adds properties for the KTX2 image format to the list of
%  supported formats.  The properties include the image format tag, a method to
%  read and/or write the format, whether the format supports the saving of more
%  than one frame to the same file or blob, whether the format supports native
%  in-memory I/O, and a brief description of the format.
%
%  The format of the RegisterKTX2Image method is:
%
%      size_t RegisterKTX2Image(void)
%
*/
ModuleExport size_t RegisterKTX2Image(void)
{
  MagickInfo
    *entry;

  entry=AcquireMagickInfo("KTX2","KTX2","Khronos Texture version 2");
#if defined(MAGICKCORE_KTX_DELEGATE)
  entry->decoder=(DecodeImageHandler *) ReadKTX2Image;
  entry->encoder=(EncodeImageHandler *) WriteKTX2Image;
#endif
  entry->magick=(IsImageFormatHandler *) IsKTX2;
  entry->mime_type=ConstantString("image/ktx2");
  entry->flags|=CoderDecoderSeekableStreamFlag;
  (void) RegisterMagickInfo(entry);
  return(MagickImageCoderSignature);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   U n r e g i s t e r K T X 2 I m a g e                                     %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  UnregisterKTX2Image() removes format registrations made by the KTX2 module
%  from the list of supported formats.
%
%  The format of the UnregisterKTX2Image method is:
%
%      UnregisterKTX2Image(void)
%
*/
ModuleExport void UnregisterKTX2Image(void)
{
  (void) UnregisterMagickInfo("KTX2");
}

#if defined(MAGICKCORE_KTX_DELEGATE)
/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   W r i t e K T X 2 I m a g e                                               %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  WriteKTX2Image() writes an image in the Khronos Texture version 2 format.  An
%  image sequence is written as a texture array or, optionally, as a cube map.
%
%  The format of the WriteKTX2Image method is:
%
%      MagickBooleanType WriteKTX2Image(const ImageInfo *image_info,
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

static MagickBooleanType WriteKTX2Pixels(const Image *image,const char *map,const size_t depth,
  const MagickBooleanType is_float,unsigned char *pixels,ExceptionInfo *exception)
{
  float
    *samples;

  MagickBooleanType
    status;

  size_t
    channels;

  ssize_t
    y;

  unsigned char
    *q;

  if (is_float == MagickFalse)
    return(ExportImagePixels(image,0,0,image->columns,image->rows,map,depth == 8 ? CharPixel :
      ShortPixel,pixels,exception));
  if (depth == 32)
    return(ExportImagePixels(image,0,0,image->columns,image->rows,map,FloatPixel,pixels,
      exception));
  /*
    Half precision floating-point.
  */
  channels=strlen(map);
  samples=(float *) AcquireQuantumMemory(image->columns,channels*sizeof(*samples));
  if (samples == (float *) NULL)
    {
      (void) ThrowMagickException(exception,GetMagickModule(),ResourceLimitError,
        "MemoryAllocationFailed","`%s'",image->filename);
      return(MagickFalse);
    }
  status=MagickTrue;
  q=pixels;
  for (y=0; y < (ssize_t) image->rows; y++)
  {
    ssize_t
      x;

    status=ExportImagePixels(image,0,y,image->columns,1,map,FloatPixel,samples,exception);
    if (status == MagickFalse)
      break;
    for (x=0; x < (ssize_t) (channels*image->columns); x++)
    {
      unsigned short
        value;

      value=SinglePrecisionToHalf((double) samples[x]);
      (void) memcpy(q,&value,sizeof(value));
      q+=(ptrdiff_t) sizeof(value);
    }
  }
  samples=(float *) RelinquishMagickMemory(samples);
  return(status);
}

static ktx_uint32_t GetKTX2WriteFormat(const size_t channels,const size_t depth,
  const MagickBooleanType is_float,const MagickBooleanType is_linear)
{
  if (depth == 32)
    return(channels == 1 ? KTX2_FORMAT_R32_SFLOAT : channels == 3 ? KTX2_FORMAT_R32G32B32_SFLOAT :
      KTX2_FORMAT_R32G32B32A32_SFLOAT);
  if (is_float != MagickFalse)
    return(channels == 1 ? KTX2_FORMAT_R16_SFLOAT : channels == 3 ? KTX2_FORMAT_R16G16B16_SFLOAT :
      KTX2_FORMAT_R16G16B16A16_SFLOAT);
  if (depth == 16)
    return(channels == 1 ? KTX2_FORMAT_R16_UNORM : channels == 3 ? KTX2_FORMAT_R16G16B16_UNORM :
      KTX2_FORMAT_R16G16B16A16_UNORM);
  if (is_linear != MagickFalse)
    return(channels == 1 ? KTX2_FORMAT_R8_UNORM : channels == 3 ? KTX2_FORMAT_R8G8B8_UNORM :
      KTX2_FORMAT_R8G8B8A8_UNORM);
  return(channels == 1 ? KTX2_FORMAT_R8_SRGB : channels == 3 ? KTX2_FORMAT_R8G8B8_SRGB :
    KTX2_FORMAT_R8G8B8A8_SRGB);
}

static ktx_error_code_e CompressKTX2Texture(const ImageInfo *image_info,const char *encode,
  ktxTexture2 *texture)
{
  ktx_error_code_e
    ktx_status;

  /*
    Block compress the texture with Basis Universal.
  */
  ktx_status=KTX_SUCCESS;
  if (encode != (const char *) NULL)
    {
      ktxBasisParams
        params;

      (void) memset(&params,0,sizeof(params));
      params.structSize=(ktx_uint32_t) sizeof(params);
      params.threadCount=(ktx_uint32_t) MagickMax(GetMagickResourceLimit(ThreadResource),1);
      params.compressionLevel=KTX_ETC1S_DEFAULT_COMPRESSION_LEVEL;
      if (LocaleCompare(encode,"uastc") == 0)
        {
          params.uastc=KTX_TRUE;
          params.uastcFlags=KTX_PACK_UASTC_LEVEL_DEFAULT;
        }
      else
        if (image_info->quality != UndefinedCompressionQuality)
          params.qualityLevel=(ktx_uint32_t) MagickMax((255*MagickMin(image_info->quality,100)+
            50)/100,1);
      ktx_status=ktxTexture2_CompressBasisEx(texture,&params);
      if ((ktx_status != KTX_SUCCESS) || (params.uastc == KTX_FALSE))
        return(ktx_status);
    }
  /*
    Supercompress the texture, this is lossless.
  */
  if (image_info->compression == ZstdCompression)
    ktx_status=ktxTexture2_DeflateZstd(texture,(ktx_uint32_t)
      (image_info->quality == UndefinedCompressionQuality ? 3 :
      MagickMax((22*MagickMin(image_info->quality,100))/100,1)));
  else
    if (image_info->compression == ZipCompression)
      ktx_status=ktxTexture2_DeflateZLIB(texture,(ktx_uint32_t)
        (image_info->quality == UndefinedCompressionQuality ? 6 :
        MagickMax((9*MagickMin(image_info->quality,100))/100,1)));
  return(ktx_status);
}

static ktx_error_code_e WriteKTX2Stream(ktxStream *stream,const void *data,const ktx_size_t size,
  const ktx_size_t count)
{
  size_t
    extent;

  if ((size == 0) || (count == 0))
    return(KTX_SUCCESS);
  if (HeapOverflowSanityCheckGetSize((size_t) size,(size_t) count,&extent) != MagickFalse)
    return(KTX_FILE_OVERFLOW);
  if (WriteBlob((Image *) stream->data.custom_ptr.address,extent,(const unsigned char *) data) != (ssize_t) extent)
    return(KTX_FILE_WRITE_ERROR);
  return(KTX_SUCCESS);
}

static ktx_error_code_e TellKTX2Stream(ktxStream *stream,ktx_off_t *offset)
{
  *offset=(ktx_off_t) TellBlob((const Image *) stream->data.custom_ptr.address);
  return(*offset < 0 ? KTX_FILE_ISPIPE : KTX_SUCCESS);
}

static MagickBooleanType WriteKTX2Image(const ImageInfo *image_info,Image *image,
  ExceptionInfo *exception)
{
#define ThrowKTX2WriterException(severity,tag) \
{ \
  if (texture != (ktxTexture2 *) NULL) \
    ktxTexture2_Destroy(texture); \
  ThrowWriterException(severity,tag); \
}

  char
    orientation[3];

  const char
    *encode,
    *map,
    *option;

  Image
    *next;

  ktxTexture2
    *texture;

  ktxTextureCreateInfo
    create_info;

  ktx_error_code_e
    ktx_status;

  ktxStream
    stream;

  MagickBooleanType
    alpha,
    gray,
    is_cubemap,
    is_float,
    is_linear,
    status;

  size_t
    channels,
    depth,
    extent,
    maximum_levels,
    number_images,
    number_levels;

  ssize_t
    n;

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
  texture=(ktxTexture2 *) NULL;
  encode=GetImageOption(image_info,"ktx2:encode");
  if ((encode != (const char *) NULL) && (LocaleCompare(encode,"none") == 0))
    encode=(const char *) NULL;
  if ((encode != (const char *) NULL) && (LocaleCompare(encode,"etc1s") != 0) &&
      (LocaleCompare(encode,"uastc") != 0))
    ThrowKTX2WriterException(OptionError,"UnrecognizedImageCompression");
  /*
    All images of a texture share the same size, colorspace, and sample type.
  */
  if ((image->columns > UINT_MAX) || (image->rows > UINT_MAX))
    ThrowKTX2WriterException(ImageError,"WidthOrHeightExceedsLimit");
  is_float=MagickFalse;
  option=GetImageOption(image_info,"quantum:format");
  if ((option != (const char *) NULL) && (encode == (const char *) NULL) &&
      (LocaleCompare(option,"floating-point") == 0))
    is_float=MagickTrue;
  is_linear=(is_float != MagickFalse) || (IsRGBColorspace(image->colorspace) != MagickFalse) ||
    (image->colorspace == LinearGRAYColorspace) ? MagickTrue : MagickFalse;
  alpha=MagickFalse;
  gray=MagickTrue;
  depth=8;
  number_images=0;
  for (next=image; next != (Image *) NULL; next=GetNextImageInList(next))
  {
    if ((next->columns != image->columns) || (next->rows != image->rows))
      ThrowKTX2WriterException(ImageError,"ImageSizeDiffers");
    if (is_linear != MagickFalse)
      {
        if ((IsRGBColorspace(next->colorspace) == MagickFalse) &&
            (next->colorspace != LinearGRAYColorspace))
          status=TransformImageColorspace(next,RGBColorspace,exception);
      }
    else
      if ((IssRGBColorspace(next->colorspace) == MagickFalse) &&
          (next->colorspace != GRAYColorspace))
        status=TransformImageColorspace(next,sRGBColorspace,exception);
    if (status == MagickFalse)
      ThrowKTX2WriterException(ResourceLimitError,"MemoryAllocationFailed");
    if (next->alpha_trait != UndefinedPixelTrait)
      alpha=MagickTrue;
    if (IdentifyImageCoderGray(next,exception) == MagickFalse)
      gray=MagickFalse;
    depth=MagickMax(depth,next->depth);
    number_images++;
    if (image_info->adjoin == MagickFalse)
      break;
  }
  if (encode != (const char *) NULL)
    {
      depth=8;
      gray=MagickFalse;
    }
  if (is_float != MagickFalse)
    depth=depth > 16 ? 32 : 16;
  else
    depth=depth > 8 ? 16 : 8;
  /*
    An alpha channel is always linear, so avoid 2-channel textures.
  */
  map="RGB";
  if (alpha != MagickFalse)
    map="RGBA";
  else
    if (gray != MagickFalse)
      map="R";
  channels=strlen(map);
  is_cubemap=IsStringTrue(GetImageOption(image_info,"ktx2:cubemap"));
  if ((is_cubemap != MagickFalse) && (((number_images % 6) != 0) ||
      (image->columns != image->rows)))
    ThrowKTX2WriterException(ImageError,"ImageTypeNotSupported");
  /*
    Determine the number of mipmap levels, the default is just the image.
  */
  maximum_levels=1;
  while ((MagickMax(image->columns,image->rows) >> maximum_levels) != 0)
    maximum_levels++;
  number_levels=1;
  option=GetImageOption(image_info,"ktx2:mipmaps");
  if (option != (const char *) NULL)
    {
      number_levels=(size_t) MagickMax(StringToLong(option),0)+1;
      if (IsStringTrue(option) != MagickFalse)
        number_levels=maximum_levels;
      number_levels=MagickMin(number_levels,maximum_levels);
    }
  /*
    Create texture.
  */
  if (HeapOverflowSanityCheckGetSize(image->columns,channels*(depth/8),&extent) != MagickFalse)
    ThrowKTX2WriterException(ResourceLimitError,"MemoryAllocationFailed");
  if (HeapOverflowSanityCheckGetSize(extent,image->rows,&extent) != MagickFalse)
    ThrowKTX2WriterException(ResourceLimitError,"MemoryAllocationFailed");
  if (HeapOverflowSanityCheckGetSize(extent,2*number_images,&extent) != MagickFalse)
    ThrowKTX2WriterException(ResourceLimitError,"MemoryAllocationFailed");
  if ((extent/2) > GetMaxMemoryRequest())
    ThrowKTX2WriterException(ResourceLimitError,"MemoryAllocationFailed");
  (void) memset(&create_info,0,sizeof(create_info));
  create_info.vkFormat=GetKTX2WriteFormat(channels,depth,is_float,is_linear);
  create_info.baseWidth=(ktx_uint32_t) image->columns;
  create_info.baseHeight=(ktx_uint32_t) image->rows;
  create_info.baseDepth=1;
  create_info.numDimensions=2;
  create_info.numLevels=(ktx_uint32_t) number_levels;
  create_info.numFaces=is_cubemap != MagickFalse ? 6 : 1;
  create_info.numLayers=(ktx_uint32_t) number_images/create_info.numFaces;
  create_info.isArray=create_info.numLayers > 1 ? KTX_TRUE : KTX_FALSE;
  create_info.generateMipmaps=KTX_FALSE;
  ktx_status=ktxTexture2_Create(&create_info,KTX_TEXTURE_CREATE_ALLOC_STORAGE,&texture);
  if (ktx_status != KTX_SUCCESS)
    {
      texture=(ktxTexture2 *) NULL;
      (void) ThrowMagickException(exception,GetMagickModule(),CoderError,
        ktxErrorString(ktx_status),"`%s'",image->filename);
      ThrowKTX2WriterException(CoderError,"UnableToEncodeImageFile");
    }
  if ((is_linear == MagickFalse) && (depth == 16))
    ktx_status=ktxTexture2_SetTransferFunction(texture,KHR_DF_TRANSFER_SRGB);
  /*
    Set texture metadata.
  */
  (void) CopyMagickString(orientation,"rd",sizeof(orientation));
  if (is_cubemap == MagickFalse)
    switch (image->orientation)
    {
      case TopRightOrientation: orientation[0]='l'; break;
      case BottomLeftOrientation: orientation[1]='u'; break;
      case BottomRightOrientation:
      {
        orientation[0]='l';
        orientation[1]='u';
        break;
      }
      default:
        break;
    }
  if (ktx_status == KTX_SUCCESS)
    ktx_status=ktxHashList_AddKVPair(&texture->kvDataHead,KTX_ORIENTATION_KEY,(unsigned int)
      sizeof(orientation),orientation);
  if ((ktx_status == KTX_SUCCESS) && (channels == 1))
    ktx_status=ktxHashList_AddKVPair(&texture->kvDataHead,KTX_SWIZZLE_KEY,5,"rrr1");
  if (ktx_status == KTX_SUCCESS)
    ktx_status=ktxHashList_AddKVPair(&texture->kvDataHead,KTX_WRITER_KEY,(unsigned int)
      sizeof("ImageMagick " MagickLibVersionText),"ImageMagick " MagickLibVersionText);
  if (ktx_status != KTX_SUCCESS)
    {
      (void) ThrowMagickException(exception,GetMagickModule(),CoderError,
        ktxErrorString(ktx_status),"`%s'",image->filename);
      ThrowKTX2WriterException(CoderError,"UnableToEncodeImageFile");
    }
  /*
    Convert images, and any mipmaps, to texture pixels.
  */
  next=image;
  for (n=0; n < (ssize_t) number_images; n++)
  {
    size_t
      level;

    for (level=0; level < number_levels; level++)
    {
      Image
        *level_image;

      ktx_size_t
        offset;

      level_image=next;
      if (level != 0)
        level_image=ResizeImage(next,MagickMax(next->columns >> level,1),
          MagickMax(next->rows >> level,1),next->filter,exception);
      if (level_image == (Image *) NULL)
        {
          status=MagickFalse;
          break;
        }
      ktx_status=ktxTexture2_GetImageOffset(texture,(ktx_uint32_t) level,(ktx_uint32_t) n/
        create_info.numFaces,(ktx_uint32_t) n % create_info.numFaces,&offset);
      status=MagickFalse;
      if (ktx_status == KTX_SUCCESS)
        status=WriteKTX2Pixels(level_image,map,depth,is_float,texture->pData+offset,exception);
      if (level_image != next)
        level_image=DestroyImage(level_image);
      if (status == MagickFalse)
        break;
    }
    if (status == MagickFalse)
      ThrowKTX2WriterException(CoderError,"UnableToEncodeImageFile");
    status=SetImageProgress(image,SaveImagesTag,n,number_images);
    if (status == MagickFalse)
      {
        ktxTexture2_Destroy(texture);
        (void) CloseBlob(image);
        return(MagickFalse);
      }
    next=GetNextImageInList(next);
  }
  /*
    Compress texture and stream it to the blob.
  */
  ktx_status=CompressKTX2Texture(image_info,encode,texture);
  if (ktx_status != KTX_SUCCESS)
    {
      (void) ThrowMagickException(exception,GetMagickModule(),CoderError,
        ktxErrorString(ktx_status),"`%s'",image->filename);
      ThrowKTX2WriterException(CoderError,"UnableToEncodeImageFile");
    }
  (void) memset(&stream,0,sizeof(stream));
  stream.type=eStreamTypeCustom;
  stream.data.custom_ptr.address=(void *) image;
  stream.write=WriteKTX2Stream;
  stream.getpos=TellKTX2Stream;
  ktx_status=ktxTexture2_WriteToStream(texture,&stream);
  if (ktx_status != KTX_SUCCESS)
    {
      (void) ThrowMagickException(exception,GetMagickModule(),CoderError,
        ktxErrorString(ktx_status),"`%s'",image->filename);
      ThrowKTX2WriterException(FileOpenError,"UnableToWriteFile");
    }
  ktxTexture2_Destroy(texture);
  if (CloseBlob(image) == MagickFalse)
    status=MagickFalse;
  return(status);
}
#endif
