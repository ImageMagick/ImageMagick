/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%                         CCCC  U   U  BBBB   EEEEE                           %
%                        C      U   U  B   B  E                               %
%                        C      U   U  BBBB   EEE                             %
%                        C      U   U  B   B  E                               %
%                         CCCC   UUU   BBBB   EEEEE                           %
%                                                                             %
%                                                                             %
%                           Cube LUT Image Format                             %
%                                                                             %
%                              Software Design                                %
%                                   Cristy                                    %
%                                 July 2018                                   %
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
% See Cube LUT specification 1.0 @
% https://wwwimages2.adobe.com/content/dam/acom/en/products/speedgrade/cc/pdfs/cube-lut-specification-1.0.pdf
%
*/

/*
  Include declarations.
*/
#include "MagickCore/studio.h"
#include "MagickCore/blob.h"
#include "MagickCore/blob-private.h"
#include "MagickCore/cache.h"
#include "MagickCore/colorspace.h"
#include "MagickCore/exception.h"
#include "MagickCore/exception-private.h"
#include "MagickCore/image.h"
#include "MagickCore/image-private.h"
#include "MagickCore/list.h"
#include "MagickCore/magick.h"
#include "MagickCore/memory_.h"
#include "MagickCore/module.h"
#include "MagickCore/monitor.h"
#include "MagickCore/monitor-private.h"
#include "MagickCore/pixel-accessor.h"
#include "MagickCore/property.h"
#include "MagickCore/quantum-private.h"
#include "MagickCore/resource_.h"
#include "MagickCore/static.h"
#include "MagickCore/string_.h"
#include "MagickCore/string-private.h"
#include "MagickCore/thread-private.h"
#include "MagickCore/token.h"

/*
  Define declarations.
*/
#define FlattenCube(level,b,g,r)  \
  ((ssize_t) (b)*(ssize_t) (level)*(ssize_t) (level)+(ssize_t) (g)*  \
    (ssize_t) (level)+(ssize_t) (r))

/*
  Typedef declarations.
*/
typedef struct _CubePixel
{
  float
    r,
    g,
    b;
} CubePixel;

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   R e a d C U B E I m a g e                                                 %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  ReadCUBEImage() creates a Cube color lookup table image and returns it.  It
%  allocates the memory necessary for the new Image structure and returns a
%  pointer to the new image.
%
%  The format of the ReadCUBEImage method is:
%
%      Image *ReadCUBEImage(const ImageInfo *image_info,
%        ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image_info: the image info.
%
%    o exception: return any errors or warnings in this structure.
%
*/

static inline float CubeLerp(const float a,const float b,const float t)
{
  return(a+t*(b-a));
}

static inline float CubeSanitize(const float value)
{
  /*
    Reject NaN (and let ClampToQuantum deal with +/-inf).
  */
  return(value != value ? 0.0f : value);
}

static void SampleCube(const CubePixel *cube,const size_t level,
  const double r,const double g,const double b,CubePixel *result)
{
  const CubePixel
    *c000,
    *c001,
    *c010,
    *c011,
    *c100,
    *c101,
    *c110,
    *c111;

  float
    fb,
    fg,
    fr;

  ssize_t
    b0,
    b1,
    g0,
    g1,
    r0,
    r1;

  /*
    Trilinear interpolation of the cube at normalized coordinates (0..level-1).
  */
  r0=(ssize_t) floor(r);
  g0=(ssize_t) floor(g);
  b0=(ssize_t) floor(b);
  if (r0 > (ssize_t) level-1)
    r0=(ssize_t) level-1;
  if (g0 > (ssize_t) level-1)
    g0=(ssize_t) level-1;
  if (b0 > (ssize_t) level-1)
    b0=(ssize_t) level-1;
  r1=(r0+1 < (ssize_t) level) ? r0+1 : r0;
  g1=(g0+1 < (ssize_t) level) ? g0+1 : g0;
  b1=(b0+1 < (ssize_t) level) ? b0+1 : b0;
  fr=(float) (r-(double) r0);
  fg=(float) (g-(double) g0);
  fb=(float) (b-(double) b0);
  c000=cube+FlattenCube(level,b0,g0,r0);
  c100=cube+FlattenCube(level,b0,g0,r1);
  c010=cube+FlattenCube(level,b0,g1,r0);
  c110=cube+FlattenCube(level,b0,g1,r1);
  c001=cube+FlattenCube(level,b1,g0,r0);
  c101=cube+FlattenCube(level,b1,g0,r1);
  c011=cube+FlattenCube(level,b1,g1,r0);
  c111=cube+FlattenCube(level,b1,g1,r1);
  result->r=CubeLerp(
    CubeLerp(CubeLerp(c000->r,c100->r,fr),CubeLerp(c010->r,c110->r,fr),fg),
    CubeLerp(CubeLerp(c001->r,c101->r,fr),CubeLerp(c011->r,c111->r,fr),fg),fb);
  result->g=CubeLerp(
    CubeLerp(CubeLerp(c000->g,c100->g,fr),CubeLerp(c010->g,c110->g,fr),fg),
    CubeLerp(CubeLerp(c001->g,c101->g,fr),CubeLerp(c011->g,c111->g,fr),fg),fb);
  result->b=CubeLerp(
    CubeLerp(CubeLerp(c000->b,c100->b,fr),CubeLerp(c010->b,c110->b,fr),fg),
    CubeLerp(CubeLerp(c001->b,c101->b,fr),CubeLerp(c011->b,c111->b,fr),fg),fb);
}

static void SampleLUT(const CubePixel *lut,const size_t extent,const double r,
  const double g,const double b,CubePixel *result)
{
  double
    offset;

  ssize_t
    i,
    j;

  /*
    Each channel of a 1D LUT is an independent linearly interpolated curve.
  */
  offset=MagickMin(MagickMax(r,0.0),(double) extent-1.0);
  i=(ssize_t) floor(offset);
  j=MagickMin(i+1,(ssize_t) extent-1);
  result->r=CubeLerp(lut[i].r,lut[j].r,(float) (offset-(double) i));
  offset=MagickMin(MagickMax(g,0.0),(double) extent-1.0);
  i=(ssize_t) floor(offset);
  j=MagickMin(i+1,(ssize_t) extent-1);
  result->g=CubeLerp(lut[i].g,lut[j].g,(float) (offset-(double) i));
  offset=MagickMin(MagickMax(b,0.0),(double) extent-1.0);
  i=(ssize_t) floor(offset);
  j=MagickMin(i+1,(ssize_t) extent-1);
  result->b=CubeLerp(lut[i].b,lut[j].b,(float) (offset-(double) i));
}

static Image *ReadCUBEImage(const ImageInfo *image_info,
  ExceptionInfo *exception)
{
  char
    *buffer,
    token[MagickPathExtent],
    value[MagickPathExtent];

  CubePixel
    *cube;

  Image
    *image;

  MagickBooleanType
    is_lut,
    status;

  MemoryInfo
    *cube_info;

  char
    *p;

  double
    scale;

  size_t
    cube_level,
    hald_level,
    number_entries;

  ssize_t
    b,
    i,
    n;

  /*
    Read CUBE color lookup table.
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
  cube_level=0;
  cube_info=(MemoryInfo *) NULL;
  cube=(CubePixel *) NULL;
  is_lut=MagickFalse;
  number_entries=0;
  n=0;
  buffer=AcquireString("");
  *buffer='\0';
  p=buffer;
  while (ReadBlobString(image,p) != (char *) NULL)
  {
    const char
      *q;

    q=p;
    (void) GetNextToken(q,&q,MagickPathExtent,token);
    if ((*token == '#') || (*token == '\0'))
      continue;
    if (((LocaleCompare(token,"LUT_1D_SIZE") == 0) ||
         (LocaleCompare(token,"LUT_3D_SIZE") == 0)) &&
        (cube_info == (MemoryInfo *) NULL))
      {
        (void) GetNextToken(q,&q,MagickPathExtent,value);
        cube_level=(size_t) StringToLong(value);
        is_lut=LocaleCompare(token,"LUT_1D_SIZE") == 0 ? MagickTrue :
          MagickFalse;
        if ((cube_level < 2) ||
            (cube_level > (size_t) (is_lut != MagickFalse ? 65536 : 256)))
          {
            buffer=DestroyString(buffer);
            ThrowReaderException(CorruptImageError,"ImproperImageHeader");
          }
        number_entries=cube_level;
        if (is_lut == MagickFalse)
          number_entries=cube_level*cube_level*cube_level;
        cube_info=AcquireVirtualMemory(number_entries,sizeof(*cube));
        if (cube_info == (MemoryInfo *) NULL)
          {
            buffer=DestroyString(buffer);
            ThrowReaderException(ResourceLimitError,"MemoryAllocationFailed");
          }
        cube=(CubePixel *) GetVirtualMemoryBlob(cube_info);
        (void) memset(cube,0,number_entries*sizeof(*cube));
      }
    else
      if (LocaleCompare(token,"TITLE") == 0)
        {
          (void) GetNextToken(q,&q,MagickPathExtent,value);
          (void) SetImageProperty(image,"title",value,exception);
        }
      else
        if (cube_level != 0)
          {
            char
              *r;

            /*
              Skip other keywords (DOMAIN_MIN, DOMAIN_MAX, LUT_*_INPUT_RANGE,
              ...); only lines that start with a number are table data.
            */
            if ((isdigit((int) ((unsigned char) *token)) == 0) &&
                (*token != '-') && (*token != '+') && (*token != '.'))
              continue;
            if (n >= (ssize_t) number_entries)
              break;
            r=p;
            cube[n].r=CubeSanitize(StringToFloat(r,&r));
            cube[n].g=CubeSanitize(StringToFloat(r,&r));
            cube[n].b=CubeSanitize(StringToFloat(r,&r));
            n++;
          }
        else
          if (('+' < *p) && (*p < ':'))
            break;
  }
  buffer=DestroyString(buffer);
  if (cube_level == 0)
    {
      if (cube_info != (MemoryInfo *) NULL)
        cube_info=RelinquishVirtualMemory(cube_info);
      ThrowReaderException(CorruptImageError,"ImproperImageHeader");
    }
  if (n < (ssize_t) number_entries)
    (void) ThrowMagickException(exception,GetMagickModule(),CorruptImageWarning,
      "InsufficientImageDataInFile","`%s'",image->filename);
  /*
    Convert CUBE image to HALD.
  */
  status=MagickTrue;
  hald_level=image_info->scene;
  if ((hald_level < 2) || (hald_level > 256))
    hald_level=8;
  image->columns=(size_t) (hald_level*hald_level*hald_level);
  image->rows=(size_t) (hald_level*hald_level*hald_level);
  status=SetImageExtent(image,image->columns,image->rows,exception);
  if (status == MagickFalse)
    {
      cube_info=RelinquishVirtualMemory(cube_info);
      return(DestroyImageList(image));
    }
  scale=MagickSafeReciprocal(((double) hald_level*hald_level)-1.0)*
    ((double) cube_level-1.0);
  for (b=0; b < (ssize_t) (hald_level*hald_level); b++)
  {
    ssize_t
      g;

    if (status == MagickFalse)
      continue;
    for (g=0; g < (ssize_t) (hald_level*hald_level); g++)
    {
      Quantum
        *magick_restrict q;

      ssize_t
        r;

      if (status == MagickFalse)
        continue;
      q=QueueAuthenticPixels(image,(g % (ssize_t) hald_level)*((ssize_t)
        hald_level*(ssize_t) hald_level),(b*(ssize_t) hald_level)+((g/(ssize_t)
        hald_level) % ((ssize_t) hald_level*(ssize_t) hald_level)),
        hald_level*hald_level,1,exception);
      if (q == (Quantum *) NULL)
        {
          status=MagickFalse;
          continue;
        }
      for (r=0; r < (ssize_t) (hald_level*hald_level); r++)
      {
        CubePixel
          result;

        if (is_lut != MagickFalse)
          SampleLUT(cube,cube_level,scale*(double) r,scale*(double) g,
            scale*(double) b,&result);
        else
          SampleCube(cube,cube_level,scale*(double) r,scale*(double) g,
            scale*(double) b,&result);
        SetPixelRed(image,ClampToQuantum(QuantumRange*result.r),q);
        SetPixelGreen(image,ClampToQuantum(QuantumRange*result.g),q);
        SetPixelBlue(image,ClampToQuantum(QuantumRange*result.b),q);
        q+=(ptrdiff_t) GetPixelChannels(image);
      }
      if (SyncAuthenticPixels(image,exception) == MagickFalse)
        status=MagickFalse;
    }
  }
  cube_info=RelinquishVirtualMemory(cube_info);
  if (CloseBlob(image) == MagickFalse)
    status=MagickFalse;
  if (status == MagickFalse)
    return(DestroyImageList(image));
  if (image_info->scene != 0)
    {
      if (AcquireMagickResource(ListLengthResource,image_info->scene) == MagickFalse)
        ThrowReaderException(ResourceLimitError,"ListLengthExceedsLimit");
      for (i=0; i < (ssize_t) image_info->scene; i++)
        AppendImageToList(&image,CloneImage(image,0,0,MagickTrue,exception));
    }
  return(GetFirstImageInList(image));
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   R e g i s t e r C U B E I m a g e                                         %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  RegisterCUBEImage() adds attributes for the Cube color lookup table image
%  format to the list of supported formats.  The attributes include the image
%  format tag, a method to read and/or write the format, whether the format
%  supports the saving of more than one frame to the same file or blob, whether
%  the format supports native in-memory I/O, and a brief description of the
%  format.
%
%  The format of the RegisterCUBEImage method is:
%
%      size_t RegisterCUBEImage(void)
%
*/
ModuleExport size_t RegisterCUBEImage(void)
{
  MagickInfo
    *entry;

  entry=AcquireMagickInfo("CUBE","CUBE","Cube LUT");
  entry->decoder=(DecodeImageHandler *) ReadCUBEImage;
  entry->flags&=~CoderAdjoinFlag;
  entry->format_type=ImplicitFormatType;
  entry->flags|=CoderRawSupportFlag;
  entry->flags|=CoderEndianSupportFlag;
  (void) RegisterMagickInfo(entry);
  return(MagickImageCoderSignature);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   U n r e g i s t e r C U B E I m a g e                                     %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  UnregisterCUBEImage() removes format registrations made by the
%  CUBE module from the list of supported formats.
%
%  The format of the UnregisterCUBEImage method is:
%
%      UnregisterCUBEImage(void)
%
*/
ModuleExport void UnregisterCUBEImage(void)
{
  (void) UnregisterMagickInfo("CUBE");
}
