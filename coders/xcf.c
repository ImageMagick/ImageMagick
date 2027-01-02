/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%                            X   X   CCCC  FFFFF                              %
%                             X X   C      F                                  %
%                              X    C      FFF                                %
%                             X X   C      F                                  %
%                            X   X   CCCC  F                                  %
%                                                                             %
%                                                                             %
%                        Read GIMP XCF Image Format                           %
%                                                                             %
%                              Software Design                                %
%                              Leonard Rosenthol                              %
%                               November 2001                                 %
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
#include "MagickCore/blob.h"
#include "MagickCore/blob-private.h"
#include "MagickCore/cache.h"
#include "MagickCore/color.h"
#include "MagickCore/composite.h"
#include "MagickCore/exception.h"
#include "MagickCore/exception-private.h"
#include "MagickCore/image.h"
#include "MagickCore/image-private.h"
#include "MagickCore/list.h"
#include "MagickCore/magick.h"
#include "MagickCore/memory_.h"
#include "MagickCore/pixel.h"
#include "MagickCore/pixel-accessor.h"
#include "MagickCore/property.h"
#include "MagickCore/quantize.h"
#include "MagickCore/quantum-private.h"
#include "MagickCore/resource_.h"
#include "MagickCore/static.h"
#include "MagickCore/string_.h"
#include "MagickCore/string-private.h"
#include "MagickCore/module.h"
#if defined(MAGICKCORE_ZLIB_DELEGATE)
#include <zlib.h>
#endif

/*
  Typedef declarations.
*/
typedef enum
{
  GIMP_RGB,
  GIMP_GRAY,
  GIMP_INDEXED
} GimpImageBaseType;

typedef enum
{
  PROP_END                   =  0,
  PROP_COLORMAP              =  1,
  PROP_ACTIVE_LAYER          =  2,
  PROP_ACTIVE_CHANNEL        =  3,
  PROP_SELECTION             =  4,
  PROP_FLOATING_SELECTION    =  5,
  PROP_OPACITY               =  6,
  PROP_MODE                  =  7,
  PROP_VISIBLE               =  8,
  PROP_LINKED                =  9,
  PROP_PRESERVE_TRANSPARENCY = 10,
  PROP_APPLY_MASK            = 11,
  PROP_EDIT_MASK             = 12,
  PROP_SHOW_MASK             = 13,
  PROP_SHOW_MASKED           = 14,
  PROP_OFFSETS               = 15,
  PROP_COLOR                 = 16,
  PROP_COMPRESSION           = 17,
  PROP_GUIDES                = 18,
  PROP_RESOLUTION            = 19,
  PROP_TATTOO                = 20,
  PROP_PARASITES             = 21,
  PROP_UNIT                  = 22,
  PROP_PATHS                 = 23,
  PROP_USER_UNIT             = 24,
  PROP_GROUP_ITEM            = 29,
  PROP_ITEM_PATH             = 30,
  PROP_FLOAT_OPACITY         = 33
} PropType;

typedef enum
{
  COMPRESS_NONE              =  0,
  COMPRESS_RLE               =  1,
  COMPRESS_ZLIB              =  2,
  COMPRESS_FRACTAL           =  3   /* unused */
} XcfCompressionType;

typedef struct
{
  size_t
    version,
    width,
    height,
    image_type,
    bytes_per_sample,
    bytes_per_pixel;

  MagickBooleanType
    floating_point,
    linear;

  unsigned char
    colormap[256][3];

  size_t
    colors;

  int
    compression;

  size_t
    file_size;

  size_t
    number_layers;
} XCFDocInfo;

typedef struct
{
  char
    name[1024];

  unsigned int
    active;

  size_t
    width,
    height,
    type,
    visible,
    linked,
    preserve_trans,
    apply_mask,
    show_mask,
    edit_mask,
    floating_offset,
    group,
    depth;

  double
    opacity;

  ssize_t
    offset_x,
    offset_y;

  size_t
    mode,
    tattoo;

  Image
    *image;
} XCFLayerInfo;

#define TILE_WIDTH   64
#define TILE_HEIGHT  64
#define GIMP_MIN_RESOLUTION  5e-3f
#define GIMP_MAX_RESOLUTION  65536.0f

typedef struct
{
  unsigned char
    red,
    green,
    blue,
    alpha;
} XCFPixelInfo;

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   I s X C F                                                                 %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  IsXCF() returns MagickTrue if the image format type, identified by the
%  magick string, is XCF (GIMP native format).
%
%  The format of the IsXCF method is:
%
%      MagickBooleanType IsXCF(const unsigned char *magick,const size_t length)
%
%  A description of each parameter follows:
%
%    o magick: compare image format pattern against these bytes.
%
%    o length: Specifies the length of the magick string.
%
%
*/
static MagickBooleanType IsXCF(const unsigned char *magick,const size_t length)
{
  if (length < 8)
    return(MagickFalse);
  if (LocaleNCompare((char *) magick,"gimp xcf",8) == 0)
    return(MagickTrue);
  return(MagickFalse);
}

typedef enum
{
  GIMP_LAYER_MODE_NORMAL_LEGACY,
  GIMP_LAYER_MODE_DISSOLVE,
  GIMP_LAYER_MODE_BEHIND_LEGACY,
  GIMP_LAYER_MODE_MULTIPLY_LEGACY,
  GIMP_LAYER_MODE_SCREEN_LEGACY,
  GIMP_LAYER_MODE_OVERLAY_LEGACY,
  GIMP_LAYER_MODE_DIFFERENCE_LEGACY,
  GIMP_LAYER_MODE_ADDITION_LEGACY,
  GIMP_LAYER_MODE_SUBTRACT_LEGACY,
  GIMP_LAYER_MODE_DARKEN_ONLY_LEGACY,
  GIMP_LAYER_MODE_LIGHTEN_ONLY_LEGACY,
  GIMP_LAYER_MODE_HSV_HUE_LEGACY,
  GIMP_LAYER_MODE_HSV_SATURATION_LEGACY,
  GIMP_LAYER_MODE_HSL_COLOR_LEGACY,
  GIMP_LAYER_MODE_HSV_VALUE_LEGACY,
  GIMP_LAYER_MODE_DIVIDE_LEGACY,
  GIMP_LAYER_MODE_DODGE_LEGACY,
  GIMP_LAYER_MODE_BURN_LEGACY,
  GIMP_LAYER_MODE_HARDLIGHT_LEGACY,
  GIMP_LAYER_MODE_SOFTLIGHT_LEGACY,
  GIMP_LAYER_MODE_GRAIN_EXTRACT_LEGACY,
  GIMP_LAYER_MODE_GRAIN_MERGE_LEGACY,
  GIMP_LAYER_MODE_COLOR_ERASE_LEGACY,
  GIMP_LAYER_MODE_OVERLAY,
  GIMP_LAYER_MODE_LCH_HUE,
  GIMP_LAYER_MODE_LCH_CHROMA,
  GIMP_LAYER_MODE_LCH_COLOR,
  GIMP_LAYER_MODE_LCH_LIGHTNESS,
  GIMP_LAYER_MODE_NORMAL,
  GIMP_LAYER_MODE_BEHIND,
  GIMP_LAYER_MODE_MULTIPLY,
  GIMP_LAYER_MODE_SCREEN,
  GIMP_LAYER_MODE_DIFFERENCE,
  GIMP_LAYER_MODE_ADDITION,
  GIMP_LAYER_MODE_SUBTRACT,
  GIMP_LAYER_MODE_DARKEN_ONLY,
  GIMP_LAYER_MODE_LIGHTEN_ONLY,
  GIMP_LAYER_MODE_HSV_HUE,
  GIMP_LAYER_MODE_HSV_SATURATION,
  GIMP_LAYER_MODE_HSL_COLOR,
  GIMP_LAYER_MODE_HSV_VALUE,
  GIMP_LAYER_MODE_DIVIDE,
  GIMP_LAYER_MODE_DODGE,
  GIMP_LAYER_MODE_BURN,
  GIMP_LAYER_MODE_HARDLIGHT,
  GIMP_LAYER_MODE_SOFTLIGHT,
  GIMP_LAYER_MODE_GRAIN_EXTRACT,
  GIMP_LAYER_MODE_GRAIN_MERGE,
  GIMP_LAYER_MODE_VIVID_LIGHT,
  GIMP_LAYER_MODE_PIN_LIGHT,
  GIMP_LAYER_MODE_LINEAR_LIGHT,
  GIMP_LAYER_MODE_HARD_MIX,
  GIMP_LAYER_MODE_EXCLUSION,
  GIMP_LAYER_MODE_LINEAR_BURN,
  GIMP_LAYER_MODE_LUMA_DARKEN_ONLY,
  GIMP_LAYER_MODE_LUMA_LIGHTEN_ONLY,
  GIMP_LAYER_MODE_LUMINANCE,
  GIMP_LAYER_MODE_COLOR_ERASE,
  GIMP_LAYER_MODE_ERASE,
  GIMP_LAYER_MODE_MERGE,
  GIMP_LAYER_MODE_SPLIT,
  GIMP_LAYER_MODE_PASS_THROUGH,
} GimpLayerMode;

/*
  Simple utility routine to convert between GIMP blending modes and
  ImageMagick compositing operators
*/
static CompositeOperator GIMPBlendModeToCompositeOperator(
  size_t blendMode)
{
  switch ( blendMode )
  {
    case GIMP_LAYER_MODE_NORMAL_LEGACY:
    case GIMP_LAYER_MODE_NORMAL:
      return(OverCompositeOp);
    case GIMP_LAYER_MODE_DISSOLVE:
      return(DissolveCompositeOp);
    case GIMP_LAYER_MODE_MULTIPLY_LEGACY:
    case GIMP_LAYER_MODE_MULTIPLY:
      return(MultiplyCompositeOp);
    case GIMP_LAYER_MODE_SCREEN_LEGACY:
    case GIMP_LAYER_MODE_SCREEN:
      return(ScreenCompositeOp);
    case GIMP_LAYER_MODE_OVERLAY:
      return(OverlayCompositeOp);
    case GIMP_LAYER_MODE_DIFFERENCE_LEGACY:
    case GIMP_LAYER_MODE_DIFFERENCE:
      return(DifferenceCompositeOp);
    case GIMP_LAYER_MODE_ADDITION_LEGACY:
    case GIMP_LAYER_MODE_ADDITION:
      return(LinearDodgeCompositeOp);
    case GIMP_LAYER_MODE_SUBTRACT_LEGACY:
    case GIMP_LAYER_MODE_SUBTRACT:
      return(MinusSrcCompositeOp);
    case GIMP_LAYER_MODE_DARKEN_ONLY_LEGACY:
    case GIMP_LAYER_MODE_DARKEN_ONLY:
    case GIMP_LAYER_MODE_LUMA_DARKEN_ONLY:
      return(DarkenCompositeOp);
    case GIMP_LAYER_MODE_LIGHTEN_ONLY_LEGACY:
    case GIMP_LAYER_MODE_LIGHTEN_ONLY:
    case GIMP_LAYER_MODE_LUMA_LIGHTEN_ONLY:
      return(LightenCompositeOp);
    case GIMP_LAYER_MODE_HSV_HUE_LEGACY:
    case GIMP_LAYER_MODE_HSV_HUE:
    case GIMP_LAYER_MODE_LCH_HUE:
      return(HueCompositeOp);
    case GIMP_LAYER_MODE_HSV_SATURATION_LEGACY:
    case GIMP_LAYER_MODE_HSV_SATURATION:
    case GIMP_LAYER_MODE_LCH_CHROMA:
      return(SaturateCompositeOp);
    case GIMP_LAYER_MODE_HSL_COLOR_LEGACY:
    case GIMP_LAYER_MODE_HSL_COLOR:
    case GIMP_LAYER_MODE_LCH_COLOR:
      return(ColorizeCompositeOp);
    case GIMP_LAYER_MODE_HSV_VALUE_LEGACY:
    case GIMP_LAYER_MODE_HSV_VALUE:
    case GIMP_LAYER_MODE_LCH_LIGHTNESS:
    case GIMP_LAYER_MODE_LUMINANCE:
      return(LuminizeCompositeOp);
    case GIMP_LAYER_MODE_DODGE_LEGACY:
    case GIMP_LAYER_MODE_DODGE:
      return(ColorDodgeCompositeOp);
    case GIMP_LAYER_MODE_BURN_LEGACY:
    case GIMP_LAYER_MODE_BURN:
      return(ColorBurnCompositeOp);
    case GIMP_LAYER_MODE_HARDLIGHT_LEGACY:
    case GIMP_LAYER_MODE_HARDLIGHT:
      return(HardLightCompositeOp);
    case GIMP_LAYER_MODE_OVERLAY_LEGACY:  /* GIMP uses soft light for it */
    case GIMP_LAYER_MODE_SOFTLIGHT_LEGACY:
    case GIMP_LAYER_MODE_SOFTLIGHT:
      return(PegtopLightCompositeOp);
    case GIMP_LAYER_MODE_GRAIN_EXTRACT_LEGACY:
    case GIMP_LAYER_MODE_GRAIN_EXTRACT:
    case GIMP_LAYER_MODE_GRAIN_MERGE_LEGACY:
    case GIMP_LAYER_MODE_GRAIN_MERGE:
      return(MathematicsCompositeOp);
    case GIMP_LAYER_MODE_EXCLUSION:
      return(ExclusionCompositeOp);
    case GIMP_LAYER_MODE_VIVID_LIGHT:
      return(VividLightCompositeOp);
    case GIMP_LAYER_MODE_PIN_LIGHT:
      return(PinLightCompositeOp);
    case GIMP_LAYER_MODE_LINEAR_LIGHT:
      return(LinearLightCompositeOp);
    case GIMP_LAYER_MODE_HARD_MIX:
      return(HardMixCompositeOp);
    case GIMP_LAYER_MODE_LINEAR_BURN:
      return(LinearBurnCompositeOp);
    case GIMP_LAYER_MODE_BEHIND_LEGACY:
    case GIMP_LAYER_MODE_BEHIND:
      return(DstOverCompositeOp);
    case GIMP_LAYER_MODE_DIVIDE_LEGACY:
    case GIMP_LAYER_MODE_DIVIDE:
      return(DivideCompositeOp);
    /* these are the ones we don't support...yet */
    default:
      return(OverCompositeOp);
  }
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
+   R e a d B l o b S t r i n g W i t h L o n g S i z e                       %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  ReadBlobStringWithLongSize reads characters from a blob or file
%  starting with a ssize_t length byte and then characters to that length
%
%  The format of the ReadBlobStringWithLongSize method is:
%
%      char *ReadBlobStringWithLongSize(Image *image,char *string,size_t max,
%        ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image: the image.
%
%    o string: the address of a character buffer.
%
%    o max: the size of the character buffer.
%
%    o exception: return any errors or warnings in this structure.
%
*/

static char *ReadBlobStringWithLongSize(Image *image,char *string,size_t max,
  ExceptionInfo *exception)
{
  int
    c;

  MagickOffsetType
    offset;

  ssize_t
    i;

  size_t
    length;

  assert(image != (Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(max != 0);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
  length=ReadBlobMSBLong(image);
  for (i=0; i < (ssize_t) MagickMin(length,max-1); i++)
  {
    c=ReadBlobByte(image);
    if (c == EOF)
      {
        string[i]='\0';
        return((char *) NULL);
      }
    string[i]=(char) c;
  }
  string[i]='\0';
  offset=SeekBlob(image,((MagickOffsetType) length-i),SEEK_CUR);
  if (offset < 0)
    (void) ThrowMagickException(exception,GetMagickModule(),
      CorruptImageError,"ImproperImageHeader","`%s'",image->filename);
  return(string);
}

static MagickOffsetType GetXCFOffset(Image *image, XCFDocInfo *inDocInfo)
{
  if (inDocInfo->version >= 11)
    return (MagickOffsetType) ReadBlobMSBLongLong(image);
  else
    return (MagickOffsetType) ReadBlobMSBLong(image);
}

/*
  A tile that is stored with run lengths has one plane for each byte of a pixel.
*/
static MagickBooleanType load_tile_rle(const unsigned char *xcfdata,
  const size_t data_length,const size_t bytes_per_pixel,const size_t extent,
  unsigned char *pixels)
{
  const unsigned char
    *xcfdatalimit;

  size_t
    i;

  xcfdatalimit=xcfdata+data_length;
  for (i=0; i < bytes_per_pixel; i++)
  {
    size_t
      size;

    unsigned char
      *q;

    q=pixels+i;
    size=extent/bytes_per_pixel;
    while (size > 0)
    {
      MagickBooleanType
        literal;

      size_t
        length;

      if (xcfdata >= xcfdatalimit)
        return(MagickFalse);
      length=(size_t) (*xcfdata++);
      literal=length >= 128 ? MagickTrue : MagickFalse;
      length=literal != MagickFalse ? 256-length : length+1;
      if (length == 128)
        {
          if ((xcfdatalimit-xcfdata) < 2)
            return(MagickFalse);
          length=((size_t) xcfdata[0] << 8) | xcfdata[1];
          xcfdata+=(ptrdiff_t) 2;
        }
      if ((length < 1) || (length > size) || ((size_t) (xcfdatalimit-xcfdata) <
          (literal != MagickFalse ? length : 1)))
        return(MagickFalse);
      size-=length;
      while (length-- > 0)
      {
        *q=(*xcfdata);
        if (literal != MagickFalse)
          xcfdata++;
        q+=(ptrdiff_t) bytes_per_pixel;
      }
      if (literal == MagickFalse)
        xcfdata++;
    }
  }
  return(MagickTrue);
}

#if defined(MAGICKCORE_ZLIB_DELEGATE)
static MagickBooleanType load_tile_zlib(const unsigned char *xcfdata,
  const size_t data_length,const size_t extent,unsigned char *pixels)
{
  int
    status;

  z_stream
    stream;

  (void) memset(&stream,0,sizeof(stream));
  stream.next_in=(Bytef *) xcfdata;
  stream.avail_in=(uInt) data_length;
  stream.next_out=(Bytef *) pixels;
  stream.avail_out=(uInt) extent;
  if (inflateInit(&stream) != Z_OK)
    return(MagickFalse);
  status=inflate(&stream,Z_FINISH);
  (void) inflateEnd(&stream);
  if ((status != Z_STREAM_END) && (stream.avail_out != 0))
    return(MagickFalse);
  return(MagickTrue);
}
#endif

/*
  The pixels are interleaved: gray, RGB or an index into the colormap, with or
  without alpha.
*/
static MagickBooleanType ImportTilePixels(Image *tile_image,
  const XCFDocInfo *inDocInfo,const XCFLayerInfo *inLayerInfo,
  const unsigned char *pixels,ExceptionInfo *exception)
{
  MagickBooleanType
    has_alpha,
    status;

  QuantumInfo
    *quantum_info;

  QuantumType
    quantum_type;

  size_t
    channels;

  ssize_t
    y;

  channels=inDocInfo->bytes_per_pixel/inDocInfo->bytes_per_sample;
  has_alpha=(channels == 2) || (channels == 4) ? MagickTrue : MagickFalse;
  if (inDocInfo->image_type == GIMP_RGB)
    quantum_type=has_alpha != MagickFalse ? RGBAQuantum : RGBQuantum;
  else
    quantum_type=has_alpha != MagickFalse ? GrayAlphaQuantum : GrayQuantum;
  quantum_info=AcquireQuantumInfo((const ImageInfo *) NULL,tile_image);
  if (quantum_info == (QuantumInfo *) NULL)
    ThrowBinaryException(ResourceLimitError,"MemoryAllocationFailed",
      tile_image->filename);
  status=SetQuantumDepth(tile_image,quantum_info,8*inDocInfo->bytes_per_sample);
  if ((status != MagickFalse) && (inDocInfo->floating_point != MagickFalse))
    status=SetQuantumFormat(tile_image,quantum_info,FloatingPointQuantumFormat);
  if (status != MagickFalse)
    status=SetQuantumEndian(tile_image,quantum_info,inDocInfo->version < 12 ?
      LSBEndian : MSBEndian);
  for (y=0; (y < (ssize_t) tile_image->rows) && (status != MagickFalse); y++)
  {
    Quantum
      *q;

    ssize_t
      x;

    q=GetAuthenticPixels(tile_image,0,y,tile_image->columns,1,exception);
    if (q == (Quantum *) NULL)
      {
        status=MagickFalse;
        break;
      }
    if (inDocInfo->image_type != GIMP_INDEXED)
      (void) ImportQuantumPixels(tile_image,(CacheView *) NULL,quantum_info,
        quantum_type,pixels,exception);
    for (x=0; x < (ssize_t) tile_image->columns; x++)
    {
      if (inDocInfo->image_type == GIMP_INDEXED)
        {
          const unsigned char
            *color;

          color=inDocInfo->colormap[MagickMin((size_t) pixels[(size_t) x*
            channels],inDocInfo->colors-1)];
          SetPixelRed(tile_image,ScaleCharToQuantum(color[0]),q);
          SetPixelGreen(tile_image,ScaleCharToQuantum(color[1]),q);
          SetPixelBlue(tile_image,ScaleCharToQuantum(color[2]),q);
          if (has_alpha != MagickFalse)
            SetPixelAlpha(tile_image,ScaleCharToQuantum(pixels[(size_t) x*
              channels+1]),q);
        }
      if (inDocInfo->linear != MagickFalse)
        {
          SetPixelRed(tile_image,ClampToQuantum(EncodePixelGamma(
            (MagickRealType) GetPixelRed(tile_image,q))),q);
          if (inDocInfo->image_type == GIMP_RGB)
            {
              SetPixelGreen(tile_image,ClampToQuantum(EncodePixelGamma(
                (MagickRealType) GetPixelGreen(tile_image,q))),q);
              SetPixelBlue(tile_image,ClampToQuantum(EncodePixelGamma(
                (MagickRealType) GetPixelBlue(tile_image,q))),q);
            }
        }
      SetPixelAlpha(tile_image,ClampToQuantum(inLayerInfo->opacity*
        (has_alpha != MagickFalse ? (double) GetPixelAlpha(tile_image,q) :
        (double) QuantumRange)),q);
      q+=(ptrdiff_t) GetPixelChannels(tile_image);
    }
    status=SyncAuthenticPixels(tile_image,exception);
    pixels+=(ptrdiff_t) (tile_image->columns*inDocInfo->bytes_per_pixel);
  }
  quantum_info=DestroyQuantumInfo(quantum_info);
  return(status);
}

static MagickBooleanType load_tile(Image *image,Image *tile_image,
  XCFDocInfo *inDocInfo,XCFLayerInfo *inLayerInfo,size_t data_length,
  ExceptionInfo *exception)
{
  MagickBooleanType
    status;

  size_t
    extent;

  ssize_t
    count;

  unsigned char
    *pixels,
    *xcfdata;

  extent=tile_image->columns*tile_image->rows*inDocInfo->bytes_per_pixel;
  if (inDocInfo->compression == COMPRESS_NONE)
    {
      if (extent > data_length)
        ThrowBinaryException(CorruptImageError,"NotEnoughPixelData",
          image->filename);
      data_length=extent;
    }
  xcfdata=(unsigned char *) AcquireQuantumMemory(data_length+extent,
    sizeof(*xcfdata));
  if (xcfdata == (unsigned char *) NULL)
    ThrowBinaryException(ResourceLimitError,"MemoryAllocationFailed",
      image->filename);
  pixels=xcfdata+data_length;
  (void) memset(pixels,0,extent);
  status=MagickFalse;
  count=ReadBlob(image,data_length,xcfdata);
  if (count > 0)
    switch (inDocInfo->compression)
    {
      case COMPRESS_NONE:
        pixels=xcfdata;
        status=count == (ssize_t) extent ? MagickTrue : MagickFalse;
        break;
      case COMPRESS_RLE:
        status=load_tile_rle(xcfdata,(size_t) count,inDocInfo->bytes_per_pixel,
          extent,pixels);
        break;
#if defined(MAGICKCORE_ZLIB_DELEGATE)
      case COMPRESS_ZLIB:
        status=load_tile_zlib(xcfdata,(size_t) count,extent,pixels);
        break;
#endif
      default:
        break;
    }
  if (status != MagickFalse)
    status=ImportTilePixels(tile_image,inDocInfo,inLayerInfo,pixels,exception);
  xcfdata=(unsigned char *) RelinquishMagickMemory(xcfdata);
  return(status);
}

static MagickBooleanType load_level(Image *image,XCFDocInfo *inDocInfo,
  XCFLayerInfo *inLayerInfo,ExceptionInfo *exception)
{
  Image*
    tile_image;

  MagickBooleanType
    status;

  MagickOffsetType
    saved_pos,
    offset,
    offset2;

  ssize_t
    destLeft = 0,
    destTop = 0,
    i;

  size_t
    width,
    height,
    ntiles,
    ntile_rows,
    ntile_cols,
    tile_image_width,
    tile_image_height;

  /* start reading the data */
  width=ReadBlobMSBLong(image);
  height=ReadBlobMSBLong(image);
  if ((width == 0) || (height == 0) || (width > inLayerInfo->image->columns) ||
      (height > inLayerInfo->image->rows))
    ThrowBinaryException(CorruptImageError,"ImproperImageHeader",
      image->filename);

  /*
    Read in the first tile offset.  If it is '0', then this tile level is empty
    and we can simply return.
  */
  offset=GetXCFOffset(image,inDocInfo);
  if (EOFBlob(image) != MagickFalse)
    ThrowBinaryException(CorruptImageError,"UnexpectedEndOfFile",
      image->filename);
  if (offset == 0)
    {
      (void) SetImageBackgroundColor(image,exception);
      return(MagickTrue);
    }
  /*
    Initialise the reference for the in-memory tile-compression
  */
  ntile_rows=(height+TILE_HEIGHT-1)/TILE_HEIGHT;
  ntile_cols=(width+TILE_WIDTH-1)/TILE_WIDTH;
  ntiles=ntile_rows*ntile_cols;
  for (i = 0; i < (ssize_t) ntiles; i++)
  {
    if ((offset <= 0) || ((MagickSizeType) offset >= inDocInfo->file_size))
      ThrowBinaryException(CorruptImageError,"NotEnoughTiles",image->filename);
    /*
      Save the current position as it is where the next tile offset is stored.
    */
    saved_pos=TellBlob(image);
    /* read in the offset of the next tile so we can calculate the amount
       of data needed for this tile*/
    offset2=GetXCFOffset(image,inDocInfo);
    if ((offset2 < 0) || ((MagickSizeType) offset2 >= inDocInfo->file_size))
      ThrowBinaryException(CorruptImageError,"InsufficientImageDataInFile",
        image->filename);
    /* if the offset is 0 then we need to read in the maximum possible
       allowing for negative compression */
    if (offset2 == 0)
      offset2=(MagickOffsetType) (offset+(MagickOffsetType) (TILE_WIDTH*
        TILE_HEIGHT*inDocInfo->bytes_per_pixel*3/2));
    /* seek to the tile offset */
    if ((offset > offset2) || (SeekBlob(image, offset, SEEK_SET) != offset))
      ThrowBinaryException(CorruptImageError,"InsufficientImageDataInFile",
        image->filename);
    /*
      Allocate the image for the tile.  NOTE: the last tile in a row or
      column may not be a full tile!
    */
    tile_image_width=(size_t) (destLeft == (ssize_t) ntile_cols-1 ?
      width % TILE_WIDTH : TILE_WIDTH);
    if (tile_image_width == 0)
      tile_image_width=TILE_WIDTH;
    tile_image_height=(size_t) (destTop == (ssize_t) ntile_rows-1 ?
      height % TILE_HEIGHT : TILE_HEIGHT);
    if (tile_image_height == 0)
      tile_image_height=TILE_HEIGHT;
    tile_image=CloneImage(inLayerInfo->image,tile_image_width,
      tile_image_height,MagickTrue,exception);
    if (tile_image == (Image *) NULL)
      ThrowBinaryException(ResourceLimitError,"MemoryAllocationFailed",
        image->filename);
    (void) SetImageBackgroundColor(tile_image,exception);

    /* read in the tile */
    status=load_tile(image,tile_image,inDocInfo,inLayerInfo,(size_t)
      (offset2-offset),exception);

    /* composite the tile onto the layer's image, and then destroy it */
    if (status != MagickFalse)
      (void) CompositeImage(inLayerInfo->image,tile_image,CopyCompositeOp,
        MagickTrue,destLeft * TILE_WIDTH,destTop*TILE_HEIGHT,exception);
    tile_image=DestroyImage(tile_image);

    if (status == MagickFalse)
      return(MagickFalse);
    /* adjust tile position */
    destLeft++;
    if (destLeft >= (ssize_t) ntile_cols)
      {
        destLeft = 0;
        destTop++;
      }
    /* restore the saved position so we'll be ready to
      *  read the next offset.
      */
    if (SeekBlob(image,saved_pos,SEEK_SET) != saved_pos)
      ThrowBinaryException(CorruptImageError,"InsufficientImageDataInFile",
        image->filename);
    /* read in the offset of the next tile */
    offset=GetXCFOffset(image,inDocInfo);
    if (EOFBlob(image) != MagickFalse)
      ThrowBinaryException(CorruptImageError,"UnexpectedEndOfFile",
        image->filename);
  }
  if (offset != 0)
    ThrowBinaryException(CorruptImageError,"CorruptImage",image->filename)
  return(MagickTrue);
}

static MagickBooleanType load_hierarchy(Image *image,XCFDocInfo *inDocInfo,
   XCFLayerInfo *inLayer, ExceptionInfo *exception)
{
  MagickOffsetType
    saved_pos,
    offset,
    junk;

  size_t
    channels,
    length;

  (void) ReadBlobMSBLong(image); /* width */
  (void) ReadBlobMSBLong(image); /* height */
  inDocInfo->bytes_per_pixel=ReadBlobMSBLong(image);
  /*
    One channel for gray or indexed images and three for RGB (+alpha).
  */
  channels=inDocInfo->image_type == GIMP_RGB ? 3 : 1;
  length=channels*inDocInfo->bytes_per_sample;
  if ((inDocInfo->bytes_per_pixel != length) &&
      (inDocInfo->bytes_per_pixel != (length+inDocInfo->bytes_per_sample)))
    ThrowBinaryException(CorruptImageError,"ImproperImageHeader",
      image->filename);

  /* load in the levels...we make sure that the number of levels
   *  calculated when the TileManager was created is the same
   *  as the number of levels found in the file.
   */
  offset=GetXCFOffset(image,inDocInfo);  /* top level */
  if ((offset <= 0) || ((MagickSizeType) offset >= GetBlobSize(image)))
    ThrowBinaryException(CorruptImageError,"InsufficientImageDataInFile",
      image->filename);

  /* discard offsets for layers below first, if any.
   */
  do
  {
    junk=GetXCFOffset(image,inDocInfo);
    if (EOFBlob(image) != MagickFalse)
      ThrowBinaryException(CorruptImageError,"UnexpectedEndOfFile",
        image->filename);
  }
  while (junk != 0);

  /* save the current position as it is where the
   *  next level offset is stored.
   */
  saved_pos=TellBlob(image);

  /* seek to the level offset */
  if (SeekBlob(image, offset, SEEK_SET) != offset)
    ThrowBinaryException(CorruptImageError,"InsufficientImageDataInFile",
      image->filename);

  /* read in the level */
  if (load_level (image, inDocInfo, inLayer, exception) == 0)
    return(MagickFalse);
  /* restore the saved position so we'll be ready to
   *  read the next offset.
   */
  if (SeekBlob(image,saved_pos,SEEK_SET) != saved_pos)
    ThrowBinaryException(CorruptImageError,"InsufficientImageDataInFile",
      image->filename);
  return(MagickTrue);
}

static MagickBooleanType ApplyLayerMask(Image *image,XCFDocInfo *inDocInfo,
  XCFLayerInfo *outLayer,ExceptionInfo *exception)
{
  MagickBooleanType
    status;

  MagickOffsetType
    offset;

  PropType
    prop_type;

  ssize_t
    y;

  XCFDocInfo
    mask_doc;

  XCFLayerInfo
    mask;

  /*
    The mask is a gray channel with the size of the layer.
  */
  (void) memset(&mask,0,sizeof(mask));
  mask.opacity=1.0;
  mask.width=ReadBlobMSBLong(image);
  mask.height=ReadBlobMSBLong(image);
  if ((mask.width != outLayer->image->columns) ||
      (mask.height != outLayer->image->rows))
    ThrowBinaryException(CorruptImageError,"ImproperImageHeader",
      image->filename);
  (void) ReadBlobStringWithLongSize(image,mask.name,sizeof(mask.name),
    exception);
  do
  {
    prop_type=(PropType) ReadBlobMSBLong(image);
    if (DiscardBlobBytes(image,ReadBlobMSBLong(image)) == MagickFalse)
      ThrowBinaryException(CorruptImageError,"UnexpectedEndOfFile",
        image->filename);
  } while (prop_type != PROP_END);
  offset=GetXCFOffset(image,inDocInfo);
  if ((offset <= 0) || ((MagickSizeType) offset >= inDocInfo->file_size) ||
      (SeekBlob(image,offset,SEEK_SET) != offset))
    ThrowBinaryException(CorruptImageError,"ImproperImageHeader",
      image->filename);
  mask.image=CloneImage(outLayer->image,mask.width,mask.height,MagickTrue,
    exception);
  if (mask.image == (Image *) NULL)
    return(MagickFalse);
  mask_doc=(*inDocInfo);
  mask_doc.image_type=GIMP_GRAY;
  mask_doc.linear=MagickFalse;
  status=SetImageColorspace(mask.image,GRAYColorspace,exception);
  if (status != MagickFalse)
    status=ResetImagePixels(mask.image,exception);
  if (status != MagickFalse)
    status=load_hierarchy(image,&mask_doc,&mask,exception);
  if (status == MagickFalse)
    {
      mask.image=DestroyImage(mask.image);
      return(MagickFalse);
    }
  /*
    Multiply the alpha of the layer by the mask.
  */
  for (y=0; y < (ssize_t) outLayer->image->rows; y++)
  {
    const Quantum
      *magick_restrict p;

    Quantum
      *magick_restrict q;

    ssize_t
      x;

    p=GetVirtualPixels(mask.image,0,y,mask.image->columns,1,exception);
    q=GetAuthenticPixels(outLayer->image,0,y,outLayer->image->columns,1,
      exception);
    if ((p == (const Quantum *) NULL) || (q == (Quantum *) NULL))
      {
        status=MagickFalse;
        break;
      }
    for (x=0; x < (ssize_t) outLayer->image->columns; x++)
    {
      SetPixelAlpha(outLayer->image,ClampToQuantum(QuantumScale*(double)
        GetPixelGray(mask.image,p)*(double) GetPixelAlpha(outLayer->image,q)),q);
      p+=(ptrdiff_t) GetPixelChannels(mask.image);
      q+=(ptrdiff_t) GetPixelChannels(outLayer->image);
    }
    status=SyncAuthenticPixels(outLayer->image,exception);
    if (status == MagickFalse)
      break;
  }
  mask.image=DestroyImage(mask.image);
  return(status);
}

static MagickBooleanType SetXCFPrecision(XCFDocInfo *doc_info,size_t precision)
{
  static const size_t
    precisions[] = { 150, 250, 300, 500, 600 };

  /*
    The development versions 4 to 6 of the format have other values.
  */
  if ((doc_info->version == 4) && (precision < 5))
    precision=precisions[precision];
  else
    if ((doc_info->version < 7) && (precision >= 400))
      precision+=100;
  switch (precision/100)
  {
    case 1: doc_info->bytes_per_sample=1; break;
    case 2: case 5: doc_info->bytes_per_sample=2; break;
    case 3: case 6: doc_info->bytes_per_sample=4; break;
    case 7: doc_info->bytes_per_sample=8; break;
    default: return(MagickFalse);
  }
  doc_info->floating_point=precision >= 500 ? MagickTrue : MagickFalse;
  switch (precision % 100)
  {
    case 0: doc_info->linear=MagickTrue; break;
    case 50: case 75: doc_info->linear=MagickFalse; break;
    default: return(MagickFalse);
  }
  if ((doc_info->image_type == GIMP_INDEXED) && (precision != 150))
    return(MagickFalse);
  return(MagickTrue);
}

static void InitXCFImage(const XCFDocInfo *inDocInfo,XCFLayerInfo *outLayer,
  ExceptionInfo *exception)
{
  outLayer->image->page.x=outLayer->offset_x;
  outLayer->image->page.y=outLayer->offset_y;
  outLayer->image->page.width=inDocInfo->width;
  outLayer->image->page.height=inDocInfo->height;
  (void) SetImageProperty(outLayer->image,"label",(char *) outLayer->name,
    exception);
}

/*
  The level of a layer has one offset for each tile.  Check that they fit in the
  file before the pixels of the layer are allocated.
*/
static MagickBooleanType CheckXCFTileOffsets(Image *image,
  XCFDocInfo *inDocInfo,const XCFLayerInfo *inLayerInfo,
  const MagickOffsetType hierarchy_offset,ExceptionInfo *exception)
{
  MagickBooleanType
    status;

  MagickOffsetType
    offset;

  MagickSizeType
    available,
    ntiles;

  if ((hierarchy_offset <= 0) ||
      ((MagickSizeType) hierarchy_offset >= inDocInfo->file_size) ||
      (SeekBlob(image,hierarchy_offset,SEEK_SET) != hierarchy_offset))
    ThrowBinaryException(CorruptImageError,"ImproperImageHeader",
      image->filename);
  (void) ReadBlobMSBLong(image); /* width */
  (void) ReadBlobMSBLong(image); /* height */
  (void) ReadBlobMSBLong(image); /* bytes per pixel */
  offset=GetXCFOffset(image,inDocInfo);
  if ((offset <= 0) || ((MagickSizeType) offset >= inDocInfo->file_size) ||
      (SeekBlob(image,offset,SEEK_SET) != offset))
    ThrowBinaryException(CorruptImageError,"InsufficientImageDataInFile",
      image->filename);
  (void) ReadBlobMSBLong(image); /* width */
  (void) ReadBlobMSBLong(image); /* height */
  status=GetBlobRemainingSize(image,&available);
  offset=GetXCFOffset(image,inDocInfo);
  if (EOFBlob(image) != MagickFalse)
    ThrowBinaryException(CorruptImageError,"UnexpectedEndOfFile",
      image->filename);
  /*
    The level is empty if the first offset is 0.
  */
  if ((offset == 0) || (status == MagickFalse))
    return(MagickTrue);
  ntiles=((MagickSizeType) inLayerInfo->width+TILE_WIDTH-1)/TILE_WIDTH;
  ntiles*=((MagickSizeType) inLayerInfo->height+TILE_HEIGHT-1)/TILE_HEIGHT;
  if (ntiles > (available/(inDocInfo->version >= 11 ? 8 : 4)))
    ThrowBinaryException(CorruptImageError,"InsufficientImageDataInFile",
      image->filename);
  return(MagickTrue);
}

static MagickBooleanType ReadOneLayer(const ImageInfo *image_info,Image* image,
  XCFDocInfo* inDocInfo,XCFLayerInfo *outLayer,const ssize_t layer,
  ExceptionInfo *exception)
{
  MagickBooleanType
    status;

  MagickOffsetType
    offset;

  unsigned int
    foundPropEnd = 0;

  MagickOffsetType
    hierarchy_offset,
    layer_mask_offset;

  /* clear the block! */
  (void) memset( outLayer, 0, sizeof( XCFLayerInfo ) );
  outLayer->opacity=1.0;
  outLayer->apply_mask=1;
  outLayer->depth=1;
  /* read in the layer width, height, type and name */
  outLayer->width = ReadBlobMSBLong(image);
  outLayer->height = ReadBlobMSBLong(image);
  outLayer->type = ReadBlobMSBLong(image);
  (void) ReadBlobStringWithLongSize(image, outLayer->name,
    sizeof(outLayer->name),exception);
  if (EOFBlob(image) != MagickFalse)
    ThrowBinaryException(CorruptImageError,"InsufficientImageDataInFile",
      image->filename);
  if ((outLayer->width == 0) || (outLayer->height == 0))
    ThrowBinaryException(CorruptImageError,"ImproperImageHeader",
      image->filename);
  /* read the layer properties! */
  foundPropEnd = 0;
  while ( (foundPropEnd == MagickFalse) && (EOFBlob(image) == MagickFalse) ) {
  PropType    prop_type = (PropType) ReadBlobMSBLong(image);
  size_t  prop_size = ReadBlobMSBLong(image);
    switch (prop_type)
    {
    case PROP_END:
      foundPropEnd = 1;
      break;
    case PROP_ACTIVE_LAYER:
      outLayer->active = 1;
      break;
    case PROP_FLOATING_SELECTION:
      outLayer->floating_offset = ReadBlobMSBLong(image);
      break;
    case PROP_OPACITY:
      outLayer->opacity=ReadBlobMSBLong(image)/255.0;
      break;
    case PROP_FLOAT_OPACITY:
      outLayer->opacity=ReadBlobFloat(image);
      break;
    case PROP_VISIBLE:
      outLayer->visible = ReadBlobMSBLong(image);
      break;
    case PROP_LINKED:
      outLayer->linked = ReadBlobMSBLong(image);
      break;
    case PROP_PRESERVE_TRANSPARENCY:
      outLayer->preserve_trans = ReadBlobMSBLong(image);
      break;
    case PROP_APPLY_MASK:
      outLayer->apply_mask = ReadBlobMSBLong(image);
      break;
    case PROP_EDIT_MASK:
      outLayer->edit_mask = ReadBlobMSBLong(image);
      break;
    case PROP_SHOW_MASK:
      outLayer->show_mask = ReadBlobMSBLong(image);
      break;
    case PROP_OFFSETS:
      outLayer->offset_x = ReadBlobMSBSignedLong(image);
      outLayer->offset_y = ReadBlobMSBSignedLong(image);
      break;
    case PROP_MODE:
      outLayer->mode = ReadBlobMSBLong(image);
      break;
    case PROP_TATTOO:
      outLayer->tattoo = ReadBlobMSBLong(image);
      break;
    case PROP_GROUP_ITEM:
      outLayer->group = 1;
      break;
    case PROP_ITEM_PATH:
      /* one index for each group around the layer and one for the layer */
      outLayer->depth = prop_size/4;
      if (DiscardBlobBytes(image,prop_size) == MagickFalse)
        ThrowFileException(exception,CorruptImageError,
          "UnexpectedEndOfFile",image->filename);
      break;
     case PROP_PARASITES:
     {
       if (DiscardBlobBytes(image,prop_size) == MagickFalse)
         ThrowFileException(exception,CorruptImageError,
           "UnexpectedEndOfFile",image->filename);

        /*
       ssize_t base = info->cp;
       GimpParasite *p;
       while (info->cp - base < prop_size)
       {
       p = xcf_load_parasite(info);
       gimp_drawable_parasite_attach(GIMP_DRAWABLE(layer), p);
       gimp_parasite_free(p);
       }
       if (info->cp - base != prop_size)
       g_message ("Error detected while loading a layer's parasites");
       */
     }
     break;
    default:
      /* g_message ("unexpected/unknown layer property: %d (skipping)",
         prop_type); */

      {
      unsigned char buf[16];
      ssize_t amount;

      /* read over it... */
      while ((prop_size > 0) && (EOFBlob(image) == MagickFalse))
        {
        amount = (ssize_t) MagickMin(16, prop_size);
        amount = ReadBlob(image, (size_t) amount, buf);
        if (amount <= 0)
          ThrowBinaryException(CorruptImageError,"CorruptImage",
            image->filename);
        prop_size -= (size_t) MagickMin(16, (size_t) amount);
        }
      }
      break;
    }
  }
  if (EOFBlob(image) != MagickFalse)
    ThrowBinaryException(CorruptImageError,"UnexpectedEndOfFile",
      image->filename);
  if (foundPropEnd == MagickFalse)
    return(MagickFalse);
  if (!((outLayer->opacity >= 0.0) && (outLayer->opacity <= 1.0)))
    ThrowBinaryException(CorruptImageError,"ImproperImageHeader",image->filename);
  /* allocate the image for this layer */
  if (image_info->number_scenes != 0)
    {
      ssize_t
        scene;

      scene=(ssize_t) inDocInfo->number_layers-layer-1;
      if (scene > (ssize_t) (image_info->scene+image_info->number_scenes-1))
        {
          outLayer->image=CloneImage(image,0,0,MagickTrue,exception);
          if (outLayer->image == (Image *) NULL)
            return(MagickFalse);
          InitXCFImage(inDocInfo,outLayer,exception);
          return(MagickTrue);
        }
    }
  if ((outLayer->width > GetBlobSize(image)) ||
      (outLayer->height > GetBlobSize(image)))
    ThrowBinaryException(CorruptImageError,"InsufficientImageDataInFile",
      image->filename);
  /* read the hierarchy and layer mask offsets */
  hierarchy_offset = GetXCFOffset(image,inDocInfo);
  layer_mask_offset = GetXCFOffset(image,inDocInfo);
  if (CheckXCFTileOffsets(image,inDocInfo,outLayer,hierarchy_offset,
      exception) == MagickFalse)
    return(MagickFalse);
  outLayer->image=CloneImage(image,outLayer->width, outLayer->height,MagickTrue,
    exception);
  if (outLayer->image == (Image *) NULL)
    return(MagickFalse);
  outLayer->width=outLayer->image->columns;
  status=SetImageExtent(outLayer->image,outLayer->image->columns,
    outLayer->image->rows,exception);
  if (status != MagickFalse)
    status=ResetImagePixels(outLayer->image,exception);
  if (status == MagickFalse)
    {
      outLayer->image=DestroyImageList(outLayer->image);
      return(MagickFalse);
    }
  /* clear the image based on the layer opacity */
  outLayer->image->background_color.alpha=
    ClampToQuantum(QuantumRange*outLayer->opacity);
  if (outLayer->opacity != 1.0)
    {
      outLayer->image->background_color.alpha_trait=BlendPixelTrait;
      outLayer->image->alpha_trait=BlendPixelTrait;
      (void) SetImageBackgroundColor(outLayer->image,exception);
    }

  InitXCFImage(inDocInfo,outLayer,exception);

  /* set the compositing mode */
  outLayer->image->compose = GIMPBlendModeToCompositeOperator( outLayer->mode );
  if ( outLayer->visible == MagickFalse )
    {
      /* BOGUS: should really be separate member var! */
      outLayer->image->compose = NoCompositeOp;
    }
  if (outLayer->image->compose == MathematicsCompositeOp)
    {
      if ((outLayer->mode == GIMP_LAYER_MODE_GRAIN_EXTRACT_LEGACY) ||
          (outLayer->mode == GIMP_LAYER_MODE_GRAIN_EXTRACT))
        (void) SetImageArtifact(outLayer->image,"compose:args","0,-1,1,0.5");
      else
        (void) SetImageArtifact(outLayer->image,"compose:args","0,1,1,-0.5");
    }

  /* read in the hierarchy */
  offset=SeekBlob(image, hierarchy_offset, SEEK_SET);
  if (offset != hierarchy_offset)
    ThrowBinaryException(CorruptImageError,"ImproperImageHeader",
      image->filename);
  if (load_hierarchy (image, inDocInfo, outLayer, exception) == 0)
    return(MagickFalse);

  /* read in the layer mask */
  if (layer_mask_offset == 0)
    outLayer->apply_mask=0;
  if (outLayer->apply_mask == 0)
    return(MagickTrue);
  if ((layer_mask_offset < 0) ||
      ((MagickSizeType) layer_mask_offset >= inDocInfo->file_size) ||
      (SeekBlob(image,layer_mask_offset,SEEK_SET) != layer_mask_offset))
    ThrowBinaryException(CorruptImageError,"ImproperImageHeader",
      image->filename);
  return(ApplyLayerMask(image,inDocInfo,outLayer,exception));
}

/*
  A layer group has pixels: its layers, already composed by GIMP.  The layers
  follow the group in the file.  Hide them, so they are not drawn twice and the
  visibility, opacity, mode and mask of the group hold for all of them.  If the
  group passes through, hide the group instead: its layers blend with the
  layers below the group.
*/
static void ComposeLayerGroup(XCFLayerInfo *layer,size_t *group_depth)
{
  if ((*group_depth != 0) && (layer->depth > *group_depth))
    {
      layer->image->compose=NoCompositeOp;
      return;
    }
  *group_depth=0;
  if (layer->group == 0)
    return;
  if ((layer->mode == GIMP_LAYER_MODE_PASS_THROUGH) &&
      (layer->visible != 0) && (layer->opacity == 1.0) &&
      (layer->apply_mask == 0))
    layer->image->compose=NoCompositeOp;
  else
    *group_depth=layer->depth;
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   R e a d X C F I m a g e                                                   %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  ReadXCFImage() reads a GIMP (GNU Image Manipulation Program) image
%  file and returns it.  It allocates the memory necessary for the new Image
%  structure and returns a pointer to the new image.
%
%  The format of the ReadXCFImage method is:
%
%      image=ReadXCFImage(image_info)
%
%  A description of each parameter follows:
%
%    o image_info: the image info.
%
%    o exception: return any errors or warnings in this structure.
%
*/
static Image *ReadXCFImage(const ImageInfo *image_info,ExceptionInfo *exception)
{
  char
    magick[15];

  Image
    *image;

  int
    foundPropEnd = 0;

  MagickBooleanType
    status;

  MagickOffsetType
    offset;

  ssize_t
    i;

  size_t
    length;

  ssize_t
    count;

  XCFDocInfo
    doc_info;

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
  image=AcquireImage(image_info,exception);
  status=OpenBlob(image_info,image,ReadBinaryBlobMode,exception);
  if (status == MagickFalse)
    {
      image=DestroyImageList(image);
      return((Image *) NULL);
    }
  count=ReadBlob(image,sizeof(magick)-1,(unsigned char *) magick);
  if ((count != (ssize_t) (sizeof(magick)-1)) ||
      (LocaleNCompare((char *) magick,"gimp xcf",8) != 0))
    ThrowReaderException(CorruptImageError,"ImproperImageHeader");
  magick[sizeof(magick)-1]='\0';
  (void) memset(&doc_info,0,sizeof(XCFDocInfo));
  image->endian=MSBEndian;
  doc_info.version=StringToUnsignedLong(magick+10);
  doc_info.width=ReadBlobMSBLong(image);
  doc_info.height=ReadBlobMSBLong(image);
  if ((doc_info.width > 262144) || (doc_info.height > 262144))
    ThrowReaderException(CorruptImageError,"ImproperImageHeader");
  doc_info.image_type=ReadBlobMSBLong(image);
  if ((doc_info.image_type != GIMP_RGB) && (doc_info.image_type != GIMP_GRAY) &&
      (doc_info.image_type != GIMP_INDEXED))
    ThrowReaderException(CorruptImageError,"ImproperImageHeader");
  if (SetXCFPrecision(&doc_info,doc_info.version >= 4 ? ReadBlobMSBLong(image) :
        150) == MagickFalse)
    ThrowReaderException(CoderError,"DataStorageTypeIsNotSupported");
  /*
    Initialize image attributes.
  */
  image->columns=doc_info.width;
  image->rows=doc_info.height;
  doc_info.file_size=(size_t) GetBlobSize(image);
  image->compression=NoCompression;
  image->depth=8*doc_info.bytes_per_sample;
  if ((image->columns > GetBlobSize(image)) ||
      (image->rows > GetBlobSize(image)))
    ThrowReaderException(CorruptImageError,"InsufficientImageDataInFile");
  status=SetImageExtent(image,image->columns,image->rows,exception);
  if (status == MagickFalse)
    return(DestroyImageList(image));
  status=ResetImagePixels(image,exception);
  if (status != MagickFalse)
    status=SetImageColorspace(image,doc_info.image_type == GIMP_GRAY ?
      GRAYColorspace : sRGBColorspace,exception);
  if (status == MagickFalse)
    return(DestroyImageList(image));
  (void) SetImageBackgroundColor(image,exception);
  (void) SetImageAlpha(image,OpaqueAlpha,exception);
  /*
    Read properties.
  */
  while ((foundPropEnd == MagickFalse) && (EOFBlob(image) == MagickFalse))
  {
    PropType prop_type = (PropType) ReadBlobMSBLong(image);
    size_t prop_size = ReadBlobMSBLong(image);

    switch (prop_type)
    {
      case PROP_END:
        foundPropEnd=1;
        break;
      case PROP_COLORMAP:
      {
        /* Cannot rely on prop_size here--the value is set incorrectly
           by some Gimp versions.
        */
        size_t num_colors = ReadBlobMSBLong(image);
        if (doc_info.image_type == GIMP_INDEXED)
          {
            length=3*num_colors;
            if ((num_colors == 0) || (length > sizeof(doc_info.colormap)))
              ThrowReaderException(CorruptImageError,"ImproperImageHeader");
            count=ReadBlob(image,length,&doc_info.colormap[0][0]);
            if (count != (ssize_t) length)
              ThrowReaderException(CorruptImageError,"UnexpectedEndOfFile");
            doc_info.colors=num_colors;
            break;
          }
        if (DiscardBlobBytes(image,3*num_colors) == MagickFalse)
          ThrowFileException(exception,CorruptImageError,
            "UnexpectedEndOfFile",image->filename);
    /*
      if (info->file_version == 0)
      {
        gint i;

        g_message (_("XCF warning: version 0 of XCF file format\n"
           "did not save indexed colormaps correctly.\n"
           "Substituting grayscale map."));
        info->cp +=
          xcf_read_int32 (info->fp, (guint32*) &gimage->num_cols, 1);
        gimage->cmap = g_new (guchar, gimage->num_cols*3);
        xcf_seek_pos (info, info->cp + gimage->num_cols);
        for (i = 0; i<gimage->num_cols; i++)
          {
            gimage->cmap[i*3+0] = i;
            gimage->cmap[i*3+1] = i;
            gimage->cmap[i*3+2] = i;
          }
      }
      else
      {
        info->cp +=
          xcf_read_int32 (info->fp, (guint32*) &gimage->num_cols, 1);
        gimage->cmap = g_new (guchar, gimage->num_cols*3);
        info->cp +=
          xcf_read_int8 (info->fp,
                   (guint8*) gimage->cmap, gimage->num_cols*3);
      }
     */
        break;
      }
      case PROP_COMPRESSION:
      {
        doc_info.compression = ReadBlobByte(image);
        if ((doc_info.compression != COMPRESS_NONE) &&
            (doc_info.compression != COMPRESS_RLE) &&
            (doc_info.compression != COMPRESS_ZLIB) &&
            (doc_info.compression != COMPRESS_FRACTAL))
          ThrowReaderException(CorruptImageError,"UnrecognizedImageCompression");
        if (doc_info.compression == COMPRESS_FRACTAL)
          ThrowReaderException(CoderError,"FractalCompressNotSupported");
#if !defined(MAGICKCORE_ZLIB_DELEGATE)
        if (doc_info.compression == COMPRESS_ZLIB)
          ThrowReaderException(CoderError,"ZipCompressNotSupported");
#endif
      }
      break;

      case PROP_GUIDES:
      {
         /* just skip it - we don't care about guides */
        if (DiscardBlobBytes(image,prop_size) == MagickFalse)
          ThrowFileException(exception,CorruptImageError,
            "UnexpectedEndOfFile",image->filename);
      }
      break;

    case PROP_RESOLUTION:
      {
        float
          x,
          y;

        x=ReadBlobFloat(image);
        y=ReadBlobFloat(image);
        if ((x >= GIMP_MIN_RESOLUTION) && (x <= GIMP_MAX_RESOLUTION) &&
            (y >= GIMP_MIN_RESOLUTION) && (y <= GIMP_MAX_RESOLUTION))
          {
            image->resolution.x=(double) x;
            image->resolution.y=(double) y;
            image->units=PixelsPerInchResolution;
          }
      }
      break;

    case PROP_TATTOO:
      {
        /* we need to read it, even if we ignore it */
        /*size_t  tattoo_state = */ (void) ReadBlobMSBLong(image);
      }
      break;

    case PROP_PARASITES:
      {
        /* BOGUS: we may need these for IPTC stuff */
        if (DiscardBlobBytes(image,prop_size) == MagickFalse)
          ThrowFileException(exception,CorruptImageError,
            "UnexpectedEndOfFile",image->filename);
        /*
      gssize_t         base = info->cp;
      GimpParasite *p;

      while (info->cp - base < prop_size)
        {
          p = xcf_load_parasite (info);
          gimp_image_parasite_attach (gimage, p);
          gimp_parasite_free (p);
        }
      if (info->cp - base != prop_size)
        g_message ("Error detected while loading an image's parasites");
      */
          }
      break;

    case PROP_UNIT:
      {
        /* BOGUS: ignore for now... */
      /*size_t unit =  */ (void) ReadBlobMSBLong(image);
      }
      break;

    case PROP_PATHS:
      {
      /* BOGUS: just skip it for now */
        if (DiscardBlobBytes(image,prop_size) == MagickFalse)
          ThrowFileException(exception,CorruptImageError,"UnexpectedEndOfFile",
            image->filename);

        /*
      PathList *paths = xcf_load_bzpaths (gimage, info);
      gimp_image_set_paths (gimage, paths);
      */
      }
      break;

    case PROP_USER_UNIT:
      {
        char  unit_string[1000];
        /*BOGUS: ignored for now */
        /*float  factor = (float) */ (void) ReadBlobMSBLong(image);
        /* size_t digits =  */ (void) ReadBlobMSBLong(image);
        for (i=0; i<5; i++)
         (void) ReadBlobStringWithLongSize(image, unit_string,
           sizeof(unit_string),exception);
      }
     break;

      default:
      {
        unsigned char buf[16];
        ssize_t amount;

      /* read over it... */
      while ((prop_size > 0) && (EOFBlob(image) == MagickFalse))
      {
        amount=(ssize_t) MagickMin(16, prop_size);
        amount=(ssize_t) ReadBlob(image,(size_t) amount,buf);
        if (amount <= 0)
          ThrowReaderException(CorruptImageError,"CorruptImage");
        prop_size -= (size_t) MagickMin(16,(size_t) amount);
      }
    }
    break;
  }
  }
  if ((foundPropEnd == MagickFalse) ||
      ((doc_info.image_type == GIMP_INDEXED) && (doc_info.colors == 0)))
    ThrowReaderException(CorruptImageError,"ImproperImageHeader");

  if ((image_info->ping != MagickFalse) && (image_info->number_scenes != 0))
    {
      ; /* do nothing, were just pinging! */
    }
  else
    {
      MagickBooleanType
        foundAllLayers = MagickFalse;

      MagickOffsetType
        oldPos = TellBlob(image);

      size_t
        group_depth = 0,
        number_layers = 0;

      ssize_t
        current_layer = 0;

      XCFLayerInfo
        *layer_info;

      /*
        The read pointer.
      */
      do
      {
        offset=GetXCFOffset(image,&doc_info);
        if (offset == 0)
          foundAllLayers=MagickTrue;
        else
          {
            number_layers++;
            if (AcquireMagickResource(ListLengthResource,number_layers) == MagickFalse)
              ThrowReaderException(ResourceLimitError,"ListLengthExceedsLimit");
          }
        if (EOFBlob(image) != MagickFalse)
          ThrowReaderException(CorruptImageError,"UnexpectedEndOfFile");
    } while (foundAllLayers == MagickFalse);
    doc_info.number_layers=number_layers;
    offset=SeekBlob(image,oldPos,SEEK_SET); /* restore the position! */
    if (offset < 0)
      ThrowReaderException(CorruptImageError,"ImproperImageHeader");
    if (number_layers == 0)
      goto close_image;
    /* allocate our array of layer info blocks */
    length=(size_t) number_layers;
    layer_info=(XCFLayerInfo *) AcquireQuantumMemory(length,
      sizeof(*layer_info));
    if (layer_info == (XCFLayerInfo *) NULL)
      ThrowReaderException(ResourceLimitError,"MemoryAllocationFailed");
    (void) memset(layer_info,0,number_layers*sizeof(XCFLayerInfo));
    for ( ; ; )
    {
      MagickBooleanType
        layer_ok;

      MagickOffsetType
        saved_pos;

      /* read in the offset of the next layer */
      offset=GetXCFOffset(image,&doc_info);
      /* if the offset is 0 then we are at the end
      *  of the layer list.
      */
      if (offset == 0)
        break;
      if (current_layer >= (ssize_t) number_layers)
        {
          ssize_t j;

          for (j=0; j < current_layer; j++)
            if (layer_info[j].image != (Image *) NULL)
              layer_info[j].image=DestroyImage(layer_info[j].image);
          layer_info=(XCFLayerInfo *) RelinquishMagickMemory(layer_info);
          ThrowReaderException(CorruptImageError,"ImproperImageHeader");
        }
      /* save the current position as it is where the
      *  next layer offset is stored.
      */
      saved_pos=TellBlob(image);
      /* seek to the layer offset */
      layer_ok=MagickFalse;
      if (SeekBlob(image,offset,SEEK_SET) == offset)
        {
          /* read in the layer */
          layer_ok=ReadOneLayer(image_info,image,&doc_info,
            &layer_info[current_layer],current_layer,exception);
        }
      if (layer_ok == MagickFalse)
        {
          ssize_t j;

          for (j=0; j <= current_layer; j++)
            if (layer_info[j].image != (Image *) NULL)
              layer_info[j].image=DestroyImage(layer_info[j].image);
          layer_info=(XCFLayerInfo *) RelinquishMagickMemory(layer_info);
          ThrowReaderException(CorruptImageError,"NotEnoughPixelData");
        }
      /* layers that are selected by their index stay visible */
      if (image_info->number_scenes == 0)
        ComposeLayerGroup(&layer_info[current_layer],&group_depth);
      /* restore the saved position so we'll be ready to
      *  read the next offset.
      */
      offset=SeekBlob(image, saved_pos, SEEK_SET);
      current_layer++;
    }
    {
      /* NOTE: XCF layers are REVERSED from composite order! */
      ssize_t  j;

      /* now reverse the order of the layers as they are put
          into subimages
      */
      for (j=(ssize_t) number_layers-1; j >= 0; j--)
        AppendImageToList(&image,layer_info[j].image);
    }

    layer_info=(XCFLayerInfo *) RelinquishMagickMemory(layer_info);
  }

close_image:
  (void) CloseBlob(image);
  if (GetNextImageInList(image) != (Image *) NULL)
    DestroyImage(RemoveFirstImageFromList(&image));
  if (doc_info.image_type == GIMP_GRAY)
    image->type=GrayscaleType;
  return(GetFirstImageInList(image));
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   R e g i s t e r X C F I m a g e                                           %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  RegisterXCFImage() adds attributes for the XCF image format to
%  the list of supported formats.  The attributes include the image format
%  tag, a method to read and/or write the format, whether the format
%  supports the saving of more than one frame to the same file or blob,
%  whether the format supports native in-memory I/O, and a brief
%  description of the format.
%
%  The format of the RegisterXCFImage method is:
%
%      size_t RegisterXCFImage(void)
%
*/
ModuleExport size_t RegisterXCFImage(void)
{
  MagickInfo
    *entry;

  entry=AcquireMagickInfo("XCF","XCF","GIMP image");
  entry->decoder=(DecodeImageHandler *) ReadXCFImage;
  entry->magick=(IsImageFormatHandler *) IsXCF;
  entry->flags|=CoderDecoderSeekableStreamFlag;
  (void) RegisterMagickInfo(entry);
  return(MagickImageCoderSignature);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   U n r e g i s t e r X C F I m a g e                                       %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  UnregisterXCFImage() removes format registrations made by the
%  XCF module from the list of supported formats.
%
%  The format of the UnregisterXCFImage method is:
%
%      UnregisterXCFImage(void)
%
*/
ModuleExport void UnregisterXCFImage(void)
{
  (void) UnregisterMagickInfo("XCF");
}
