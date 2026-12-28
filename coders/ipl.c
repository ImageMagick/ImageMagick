/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%                             IIIII  PPPP   L                                 %
%                               I    P   P  L                                 %
%                               I    PPPP   L                                 %
%                               I    P      L                                 %
%                             IIIII  P      LLLLL                             %
%                                                                             %
%                                                                             %
%                 Read/Write Scanalytics IPLab Image Format                   %
%                                                                             %
%                              Software Design                                %
%                                Sean Burke                                   %
%                                 May 2008                                    %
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
#include "MagickCore/colorspace.h"
#include "MagickCore/colorspace-private.h"
#include "MagickCore/exception.h"
#include "MagickCore/exception-private.h"
#include "MagickCore/image.h"
#include "MagickCore/image-private.h"
#include "MagickCore/list.h"
#include "MagickCore/magick.h"
#include "MagickCore/memory_.h"
#include "MagickCore/monitor.h"
#include "MagickCore/monitor-private.h"
#include "MagickCore/option.h"
#include "MagickCore/property.h"
#include "MagickCore/quantum-private.h"
#include "MagickCore/static.h"
#include "MagickCore/string_.h"
#include "MagickCore/module.h"

/* 
Typedef declarations
 */

typedef struct _IPLInfo
{
  unsigned int
    tag,
    size,
    time,
    z,
    width,
    height,
    colors,
    depth,
    byteType;
} IPLInfo;

static MagickBooleanType
  WriteIPLImage(const ImageInfo *,Image *,ExceptionInfo *);

/*
static void increase (void *pixel, int byteType){
  switch(byteType){
    case 0:(*((unsigned char *) pixel))++; break;
    case 1:(*((signed int *) pixel))++; break;
    case 2:(*((unsigned int *) pixel))++; break;
    case 3:(*((signed long *) pixel))++; break;
    default:(*((unsigned int *) pixel))++; break;
  }  
}
*/

/*
 %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
 %                                                                             %
 %                                                                             %
 %                                                                             %
 %   I s I P L                                                                 %
 %                                                                             %
 %                                                                             %
 %                                                                             %
 %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
 %
 %  IsIPL() returns MagickTrue if the image format type, identified by the
 %  magick string, is IPL.
 %
 %  The format of the IsIPL method is:
 %
 %      MagickBooleanType IsIPL(const unsigned char *magick,const size_t length)
 %
 %  A description of each parameter follows:
 %
 %    o magick: compare image format pattern against these bytes.
 %
 %    o length: Specifies the length of the magick string.
 %
 */
static MagickBooleanType IsIPL(const unsigned char *magick,const size_t length)
{
  if (length < 4)
    return(MagickFalse);
  if (LocaleNCompare((const char *) magick,"data",4) == 0)
    return(MagickTrue);
  return(MagickFalse);
}

/*
 %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
 %                                                                             %
 %                                                                             %
 %                                                                             %
 %    R e a d I P L I m a g e                                                  %
 %                                                                             %
 %                                                                             %
 %                                                                             %
 %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
 %
 %  ReadIPLImage() reads a Scanalytics IPLab image file and returns it.  It 
 %  allocates the memory necessary for the new Image structure and returns a 
 %  pointer to the new image.
 %
 %  According to the IPLab spec, the data is blocked out in five dimensions:
 %  { t, z, c, y, x }.  When we return the image, the latter three are folded
 %  into the standard "Image" structure.  The "scenes" (image_info->scene) 
 %  correspond to the order: { {t0,z0}, {t0, z1}, ..., {t1,z0}, {t1,z1}... }
 %  The number of scenes is t*z.
 %
 %  The format of the ReadIPLImage method is:
 %
 %      Image *ReadIPLImage(const ImageInfo *image_info,ExceptionInfo *exception)
 %
 %  A description of each parameter follows:
 %
 %    o image_info: The image info.
 %
 %    o exception: return any errors or warnings in this structure. 
 %
 */

static void SetHeaderFromIPL(Image *image,const IPLInfo *ipl)
{
  image->columns=ipl->width;
  image->rows=ipl->height;
  image->depth=ipl->depth;
  image->resolution.x=1;
  image->resolution.y=1;
  image->colorspace=(ipl->colors == 1UL) ? GRAYColorspace : sRGBColorspace;
}

static MagickBooleanType ReadIPLPlane(Image *image,QuantumInfo *quantum_info,
  const QuantumType quantum_type,const MagickBooleanType queue_pixels,
  ExceptionInfo *exception)
{
  Quantum
    *q;

  size_t
    extent;

  ssize_t
    count,
    y;

  unsigned char
    *pixels;

  extent=GetQuantumExtent(image,quantum_info,quantum_type);
  pixels=(unsigned char *) GetQuantumPixels(quantum_info);
  for (y=0; y < (ssize_t) image->rows; y++)
  {
    count=ReadBlob(image,extent,pixels);
    if (count != (ssize_t) extent)
      {
        ThrowFileException(exception,CorruptImageError,"UnexpectedEndOfFile",
          image->filename);
        return(MagickFalse);
      }
    if (queue_pixels != MagickFalse)
      q=QueueAuthenticPixels(image,0,y,image->columns,1,exception);
    else
      q=GetAuthenticPixels(image,0,y,image->columns,1,exception);
    if (q == (Quantum *) NULL)
      return(MagickFalse);
    (void) ImportQuantumPixels(image,(CacheView *) NULL,quantum_info,
      quantum_type,pixels,exception);
    if (SyncAuthenticPixels(image,exception) == MagickFalse)
      return(MagickFalse);
  }
  return(MagickTrue);
}


static Image *ReadIPLImage(const ImageInfo *image_info,ExceptionInfo *exception)
{
  
  /* 
  Declare variables 
   */
  Image *image;

  MagickBooleanType status;
  unsigned char magick[12];
  ssize_t count;
  size_t t_count=0;
  IPLInfo
    ipl_info;
  QuantumFormatType
    quantum_format;
  QuantumInfo
    *quantum_info;
  QuantumType
    quantum_type;

  MagickSizeType
    available;

  size_t
    channels,
    extent,
    frames;

  /*
   Open Image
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
  
  /*
   Read IPL image
   */

  /* 
    Determine endianness 
   If we get back "iiii", we have LSB,"mmmm", MSB
   */
  count=ReadBlob(image,4,magick);
  if (count != 4)
    ThrowReaderException(CorruptImageError, "ImproperImageHeader");
  if((LocaleNCompare((char *) magick,"iiii",4) == 0))  
    image->endian=LSBEndian;
  else{
    if((LocaleNCompare((char *) magick,"mmmm",4) == 0)) 
      image->endian=MSBEndian;
    else{
      ThrowReaderException(CorruptImageError, "ImproperImageHeader");
    }
  }
  /* Skip o'er the next 8 bytes (garbage) */
  count=ReadBlob(image,8,magick);
  if (count != 8)
    ThrowReaderException(CorruptImageError,"ImproperImageHeader");
  /*
   Excellent, now we read the header unimpeded.
   */
  count=ReadBlob(image,4,magick); 
  if((count != 4) || (LocaleNCompare((char *) magick,"data",4) != 0))
    ThrowReaderException(CorruptImageError, "ImproperImageHeader");
  (void) memset(&ipl_info,0,sizeof(ipl_info));
  ipl_info.size=ReadBlobLong(image); 
  ipl_info.width=ReadBlobLong(image); 
  ipl_info.height=ReadBlobLong(image); 
  ipl_info.colors=ReadBlobLong(image); 
  ipl_info.z=ReadBlobLong(image); 
  ipl_info.time=ReadBlobLong(image); 
  ipl_info.byteType=ReadBlobLong(image); 
  if (EOFBlob(image) != MagickFalse)
    ThrowReaderException(CorruptImageError,"UnexpectedEndOfFile");
  if ((ipl_info.width == 0UL) || (ipl_info.height == 0UL) ||
      ((ipl_info.colors != 1UL) && (ipl_info.colors != 3UL)) ||
      (ipl_info.z == 0UL))
    ThrowReaderException(CorruptImageError,"ImproperImageHeader");

  /* Initialize Quantum Info */

  switch (ipl_info.byteType) {
    case 0: 
      ipl_info.depth=8;
      quantum_format = UnsignedQuantumFormat;
      break;
    case 1: 
      ipl_info.depth=16;
      quantum_format = SignedQuantumFormat;
      break;
    case 2: 
      ipl_info.depth=16;
      quantum_format = UnsignedQuantumFormat;
      break;
    case 3: 
      ipl_info.depth=32;
      quantum_format = SignedQuantumFormat;
      break;
    case 4: ipl_info.depth=32;
      quantum_format = FloatingPointQuantumFormat;
      break;
    case 5: 
      ipl_info.depth=8;
      quantum_format = UnsignedQuantumFormat;
      break;
    case 6: 
      ipl_info.depth=16;
      quantum_format = UnsignedQuantumFormat;
      break;
    case 10:  
      ipl_info.depth=64;
      quantum_format = FloatingPointQuantumFormat;
      break; 
    default: 
      ipl_info.depth=16;
      quantum_format = UnsignedQuantumFormat;
      break;
  }
  channels=(size_t) ipl_info.colors;
  if (ipl_info.time > 0UL)
    {
      if (HeapOverflowSanityCheckGetSize((size_t) ipl_info.z,
          (size_t) ipl_info.time,&frames) != MagickFalse)
        ThrowReaderException(CorruptImageError,"ImproperImageHeader");
    }
  else
    frames=1UL;
  if (HeapOverflowSanityCheckGetSize(ipl_info.width,ipl_info.height,&extent) != MagickFalse)
    ThrowReaderException(CorruptImageError,"ImproperImageHeader");
  if (HeapOverflowSanityCheckGetSize(extent,channels,&extent) != MagickFalse)
    ThrowReaderException(CorruptImageError,"ImproperImageHeader");
  if (HeapOverflowSanityCheckGetSize(extent,frames,&extent) != MagickFalse)
    ThrowReaderException(CorruptImageError,"ImproperImageHeader");
  if (HeapOverflowSanityCheckGetSize(extent,ipl_info.depth/8,&extent) != MagickFalse)
    ThrowReaderException(CorruptImageError,"ImproperImageHeader");
  if ((GetBlobRemainingSize(image,&available) != MagickFalse) &&
      ((MagickSizeType) extent > available))
    ThrowReaderException(CorruptImageError,"InsufficientImageDataInFile");

  /*
    Set number of scenes of image
  */
  SetHeaderFromIPL(image, &ipl_info);

  /* Thats all we need if we are pinging. */
  if (image_info->ping != MagickFalse)
    {
      (void) CloseBlob(image);
      return(GetFirstImageInList(image));
    }
  quantum_type=GetQuantumType(image,exception);
  do
  {
    SetHeaderFromIPL(image,&ipl_info);
    status=SetImageExtent(image,image->columns,image->rows,exception);
    if (status == MagickFalse)
      return(DestroyImageList(image));
    quantum_info=AcquireQuantumInfo(image_info,image);
    if (quantum_info == (QuantumInfo *) NULL)
      ThrowReaderException(ResourceLimitError,"MemoryAllocationFailed");
    status=SetQuantumFormat(image,quantum_info,quantum_format);
    if (status != MagickFalse)
      status=SetQuantumDepth(image,quantum_info,image->depth);
    if (status == MagickFalse)
      {
        quantum_info=DestroyQuantumInfo(quantum_info);
        ThrowReaderException(ResourceLimitError,"MemoryAllocationFailed");
      }
    /*
      Convert IPL binary planes to pixel packets.
    */
    if (ipl_info.colors == 1UL)
      status=ReadIPLPlane(image,quantum_info,GrayQuantum,MagickTrue,exception);
    else
      {
        status=ReadIPLPlane(image,quantum_info,RedQuantum,MagickTrue,exception);
        if (status != MagickFalse)
          status=ReadIPLPlane(image,quantum_info,GreenQuantum,MagickFalse,
            exception);
        if (status != MagickFalse)
          status=ReadIPLPlane(image,quantum_info,BlueQuantum,MagickFalse,
            exception);
      }
    quantum_info=DestroyQuantumInfo(quantum_info);
    if (status == MagickFalse)
      break;
    SetQuantumImageType(image,quantum_type);
    t_count++;
    if (EOFBlob(image) != MagickFalse)
      {
        ThrowFileException(exception,CorruptImageError,"UnexpectedEndOfFile",
          image->filename);
        status=MagickFalse;
        break;
      }
    if (t_count < frames)
      {
        /*
          Proceed to next image.
        */
        AcquireNextImage(image_info,image,exception);
        if (GetNextImageInList(image) == (Image *) NULL)
          {
            status=MagickFalse;
            break;
          }
        image=SyncNextImageInList(image);
        status=SetImageProgress(image,LoadImagesTag,TellBlob(image),
          GetBlobSize(image));
        if (status == MagickFalse)
          break;
      }
  } while (t_count < frames);
  if (CloseBlob(image) == MagickFalse)
    status=MagickFalse;
  if (status == MagickFalse)
    return(DestroyImageList(image));
  return(GetFirstImageInList(image));
}

/*
 %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
 %                                                                             %
 %                                                                             %
 %                                                                             %
 %   R e g i s t e r I P L I m a g e                                           %
 %                                                                             %
 %                                                                             %
 %                                                                             %
 %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
 %
 % RegisterIPLImage() add attributes for the Scanalytics IPL image format to the
 % list of supported formats.  
 %
 %
 */
ModuleExport size_t RegisterIPLImage(void)
{
  MagickInfo
    *entry;
  
  entry=AcquireMagickInfo("IPL","IPL","IPL Image Sequence");
  entry->decoder=(DecodeImageHandler *) ReadIPLImage;
  entry->encoder=(EncodeImageHandler *) WriteIPLImage;
  entry->magick=(IsImageFormatHandler *) IsIPL;
  entry->flags|=CoderDecoderSeekableStreamFlag;
  entry->flags|=CoderEndianSupportFlag;
  (void) RegisterMagickInfo(entry);
  return(MagickImageCoderSignature);
}

/*
 %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
 %                                                                             %
 %                                                                             %
 %                                                                             %
 %   U n r e g i s t e r I P L I m a g e                                       %
 %                                                                             %
 %                                                                             %
 %                                                                             %
 %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
 %
 %  UnregisterIPLImage() removes format registrations made by the
 %  IPL module from the list of supported formats.
 %
 %  The format of the UnregisterIPLImage method is:
 %
 %      UnregisterIPLImage(void)
 %
 */
ModuleExport void UnregisterIPLImage(void)
{
  (void) UnregisterMagickInfo("IPL");
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   W r i t e I P L I m a g e                                                 %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  WriteIPLImage() writes an image to a file in Scanalytics IPLabimage format.
%
%  The format of the WriteIPLImage method is:
%
%      MagickBooleanType WriteIPLImage(const ImageInfo *image_info,Image *image)
%       Image *image,ExceptionInfo *exception)
%
%  A description of each parameter follows.
%
%    o image_info: The image info.
%
%    o image:  The image.
%
%    o exception: return any errors or warnings in this structure.
%
*/
static MagickBooleanType WriteIPLFrame(Image *image,QuantumInfo *quantum_info,
  const QuantumType quantum_type,ExceptionInfo *exception)
{
  const Quantum
    *p;

  size_t
    length;

  ssize_t
    y;

  unsigned char
    *pixels;

  pixels=(unsigned char *) GetQuantumPixels(quantum_info);
  for (y=0; y < (ssize_t) image->rows; y++)
  {
    p=GetVirtualPixels(image,0,y,image->columns,1,exception);
    if (p == (const Quantum *) NULL)
      return(MagickFalse);
    length=ExportQuantumPixels(image,(CacheView *) NULL,quantum_info,
      quantum_type,pixels,exception);
    if (WriteBlob(image,length,pixels) != (ssize_t) length)
      return(MagickFalse);
    if (((quantum_type == GrayQuantum) || (quantum_type == BlueQuantum)) &&
        (image->previous == (Image *) NULL))
      {
        if (SetImageProgress(image,SaveImageTag,(MagickOffsetType) y,
            image->rows) == MagickFalse)
          return(MagickFalse);
      }
  }
  return(MagickTrue);
}

static MagickBooleanType WriteIPLImage(const ImageInfo *image_info,Image *image,
  ExceptionInfo *exception)
{
  EndianType
    endian;

  Image
    *next;

  IPLInfo
    ipl_info;

  MagickBooleanType
    all_gray,
    has_hdri,
    status;

  MagickOffsetType
    scene;

  QuantumInfo
    *quantum_info;

  size_t
    extent,
    frames;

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
  if (((MagickSizeType) image->columns > 0xffffffffUL) ||
      ((MagickSizeType) image->rows > 0xffffffffUL))
    ThrowWriterException(ImageError,"WidthOrHeightExceedsLimit");
  all_gray=MagickTrue;
  has_hdri=MagickFalse;
  frames=0;
  for (next=image; next != (Image *) NULL; next=GetNextImageInList(next))
  {
    if ((next->columns != image->columns) || (next->rows != image->rows))
      ThrowWriterException(ImageError,"ImageSizeDiffers");
    if (IsGrayColorspace(next->colorspace) == MagickFalse)
      all_gray=MagickFalse;
    if (IsHighDynamicRangeImage(next,exception) != MagickFalse)
      has_hdri=MagickTrue;
    frames++;
    if (image_info->adjoin == MagickFalse)
      break;
  }
  if ((MagickSizeType) frames > 0xffffffffUL)
    ThrowWriterException(ResourceLimitError,"ListLengthExceedsLimit");
  quantum_info=AcquireQuantumInfo(image_info,image);
  if (quantum_info == (QuantumInfo *) NULL)
    ThrowWriterException(ResourceLimitError,"MemoryAllocationFailed");
  (void) memset(&ipl_info,0,sizeof(ipl_info));
  if ((quantum_info->format == UndefinedQuantumFormat) &&
      (has_hdri != MagickFalse))
    status=SetQuantumFormat(image,quantum_info,FloatingPointQuantumFormat);
  if (status != MagickFalse)
    {
      if (quantum_info->format == FloatingPointQuantumFormat)
        {
          if (quantum_info->depth <= 32)
            {
              status=SetQuantumDepth(image,quantum_info,32);
              ipl_info.byteType=4;
            }
          else
            {
              status=SetQuantumDepth(image,quantum_info,64);
              ipl_info.byteType=10;
            }
        }
      else
        switch (quantum_info->depth)
        {
          case 8:
            status=SetQuantumFormat(image,quantum_info,UnsignedQuantumFormat);
            ipl_info.byteType=0;
            break;

          case 16:
            if (quantum_info->format == SignedQuantumFormat)
              ipl_info.byteType=1;
            else
              {
                status=SetQuantumFormat(image,quantum_info,
                  UnsignedQuantumFormat);
                ipl_info.byteType=2;
              }
            break;

          case 32:
            status=SetQuantumFormat(image,quantum_info,SignedQuantumFormat);
            ipl_info.byteType=3;
            break;

          case 64:
            status=SetQuantumFormat(image,quantum_info,
              FloatingPointQuantumFormat);
            ipl_info.byteType=10;
            break;

          default:
            status=SetQuantumDepth(image,quantum_info,16);
            if (status != MagickFalse)
              status=SetQuantumFormat(image,quantum_info,UnsignedQuantumFormat);
            ipl_info.byteType=2;
            break;
        }
    }
  endian=(image_info->endian == MSBEndian) ? MSBEndian : LSBEndian;
  image->endian=endian;
  if (status != MagickFalse)
    status=SetQuantumEndian(image,quantum_info,endian);
  if (status == MagickFalse)
    {
      quantum_info=DestroyQuantumInfo(quantum_info);
      ThrowWriterException(ResourceLimitError,"MemoryAllocationFailed");
    }
  ipl_info.z=(unsigned int) frames;
  /* There is no current method for detecting whether we have T or Z stacks */
  ipl_info.time=1;
  ipl_info.width=(unsigned int) image->columns;
  ipl_info.height=(unsigned int) image->rows;
  ipl_info.colors=(all_gray != MagickFalse) ? 1U : 3U;
  if ((HeapOverflowSanityCheckGetSize(image->columns,image->rows,&extent) != MagickFalse) ||
      (HeapOverflowSanityCheckGetSize(extent,(size_t) ipl_info.colors,&extent) != MagickFalse) ||
      (HeapOverflowSanityCheckGetSize(extent,frames,&extent) != MagickFalse) ||
      (HeapOverflowSanityCheckGetSize(extent,quantum_info->depth/8,&extent) != MagickFalse) ||
      (extent > (size_t) (0xffffffffUL-28UL)))
    {
      quantum_info=DestroyQuantumInfo(quantum_info);
      ThrowWriterException(ImageError,"WidthOrHeightExceedsLimit");
    }
  ipl_info.size=(unsigned int) (28UL+extent);

  /*
    Write IPL header.
  */
  /*
    Shockingly (maybe not if you have used IPLab), IPLab itself CANNOT read
    MSBEndian files! The reader above can, but they cannot. For compatability
    reasons, I will leave the code in here, but it is all but useless if you want
    to use IPLab.
  */
  if ((WriteBlob(image,4,(const unsigned char *)
        (endian == MSBEndian ? "mmmm" : "iiii")) != 4) ||
      (WriteBlobLong(image,4) != 4) ||
      (WriteBlob(image,4,(const unsigned char *) "100f") != 4) ||
      (WriteBlob(image,4,(const unsigned char *) "data") != 4) ||
      (WriteBlobLong(image,ipl_info.size) != 4) ||
      (WriteBlobLong(image,ipl_info.width) != 4) ||
      (WriteBlobLong(image,ipl_info.height) != 4) ||
      (WriteBlobLong(image,ipl_info.colors) != 4) ||
      (WriteBlobLong(image,ipl_info.z) != 4) ||
      (WriteBlobLong(image,ipl_info.time) != 4) ||
      (WriteBlobLong(image,ipl_info.byteType) != 4))
    status=MagickFalse;
  scene=0;
  if (status != MagickFalse)
    do
    {
      /*
        Convert MIFF to IPL raster pixels.
      */
      if ((ipl_info.colors == 3U) &&
          (IssRGBCompatibleColorspace(image->colorspace) == MagickFalse))
        (void) TransformImageColorspace(image,sRGBColorspace,exception);
      if (SetQuantumExtent(image,quantum_info) == MagickFalse)
        {
          (void) ThrowMagickException(exception,GetMagickModule(),
            CorruptImageError,"AnErrorHasOccurredWritingToFile","`%s'",
            image->filename);
          status=MagickFalse;
          break;
        }
      if (ipl_info.colors == 1U)
        {
          status=WriteIPLFrame(image,quantum_info,GrayQuantum,exception);
          if (status == MagickFalse)
            break;
        }
      else
        {
          /* Red frame */
          status=WriteIPLFrame(image,quantum_info,RedQuantum,exception);
          if (status == MagickFalse)
            break;
          /* Green frame */
          status=WriteIPLFrame(image,quantum_info,GreenQuantum,exception);
          if (status == MagickFalse)
            break;
          /* Blue frame */
          status=WriteIPLFrame(image,quantum_info,BlueQuantum,exception);
          if (status == MagickFalse)
            break;
        }
      if ((image_info->adjoin == MagickFalse) ||
          (GetNextImageInList(image) == (Image *) NULL))
        break;
      image=SyncNextImageInList(image);
      status=SetImageProgress(image,SaveImagesTag,scene++,frames);
      if (status == MagickFalse)
        break;
    } while (image_info->adjoin != MagickFalse);
  quantum_info=DestroyQuantumInfo(quantum_info);
  if (status != MagickFalse)
    {
      image->endian=endian;
      if ((WriteBlob(image,4,(const unsigned char *) "fini") != 4) ||
          (WriteBlobLong(image,0) != 4))
        status=MagickFalse;
    }
  if (CloseBlob(image) == MagickFalse)
    status=MagickFalse;
  if (GetBlobError(image) != MagickFalse)
    status=MagickFalse;
  return(status);
}
