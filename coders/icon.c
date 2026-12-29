/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%                        IIIII   CCCC   OOO   N   N                           %
%                          I    C      O   O  NN  N                           %
%                          I    C      O   O  N N N                           %
%                          I    C      O   O  N  NN                           %
%                        IIIII   CCCC   OOO   N   N                           %
%                                                                             %
%                                                                             %
%                   Read Microsoft Windows Icon Format                        %
%                                                                             %
%                              Software Design                                %
%                                   Cristy                                    %
%                                 July 1992                                   %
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
#include "MagickCore/colormap.h"
#include "MagickCore/colorspace.h"
#include "MagickCore/colorspace-private.h"
#include "MagickCore/exception.h"
#include "MagickCore/exception-private.h"
#include "MagickCore/image.h"
#include "MagickCore/image-private.h"
#include "MagickCore/list.h"
#include "MagickCore/log.h"
#include "MagickCore/magick.h"
#include "MagickCore/memory_.h"
#include "MagickCore/monitor.h"
#include "MagickCore/monitor-private.h"
#include "MagickCore/nt-base-private.h"
#include "MagickCore/option.h"
#include "MagickCore/pixel-accessor.h"
#include "MagickCore/quantize.h"
#include "MagickCore/quantum-private.h"
#include "MagickCore/static.h"
#include "MagickCore/string_.h"
#include "MagickCore/string-private.h"
#include "MagickCore/module.h"

/*
  Define declarations.
*/
#define IconRgbCompression (size_t) 0
#define MaxIcons  1024

/*
  Typedef declarations.
*/
typedef struct _IconEntry
{
  unsigned char
    width,
    height,
    colors,
    reserved;

  unsigned short int
    planes,
    bits_per_pixel;

  size_t
    size,
    offset;
} IconEntry;

typedef struct _IconDirectory
{
  size_t
    count;

  IconEntry
    **icons;
} IconDirectory;

/*
  Forward declarations.
*/
static MagickBooleanType
  WriteICONImage(const ImageInfo *,Image *,ExceptionInfo *);

static IconDirectory *RelinquishIconDirectory(IconDirectory *directory)
{
  ssize_t
    i;

  assert(directory != (IconDirectory *) NULL);

  if (directory->icons != (IconEntry **) NULL)
    {
      for (i=0; i < (ssize_t) directory->count; i++)
      {
        if (directory->icons[i] != (IconEntry *) NULL)
          directory->icons[i]=(IconEntry *) RelinquishMagickMemory(
            directory->icons[i]);
      }
      directory->icons=(IconEntry **) RelinquishMagickMemory(directory->icons);
    }
  directory=(IconDirectory *) RelinquishMagickMemory(directory);
  return(directory);
}

static IconDirectory *AcquireIconDirectory(size_t count)
{
  IconDirectory
    *directory;

  ssize_t
    i;

  directory=(IconDirectory*) AcquireMagickMemory(sizeof(*directory));
  if (directory == (IconDirectory*) NULL)
    return(directory);
  directory->icons=(IconEntry **) AcquireQuantumMemory(count,
    sizeof(*directory->icons));
  if (directory->icons == (IconEntry **) NULL)
    return(RelinquishIconDirectory(directory));
  memset(directory->icons,0,count*sizeof(*directory->icons));
  directory->count=0;
  for (i=0; i < (ssize_t) count; i++)
  {
    directory->icons[i]=(IconEntry *) AcquireMagickMemory(
      sizeof(**directory->icons));
    if (directory->icons[i] == (IconEntry *) NULL)
      return(RelinquishIconDirectory(directory));
    directory->count++;
  }
  return(directory);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   R e a d I C O N I m a g e                                                 %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  ReadICONImage() reads a Microsoft icon image file and returns it.  It
%  allocates the memory necessary for the new Image structure and returns a
%  pointer to the new image.
%
%  The format of the ReadICONImage method is:
%
%      Image *ReadICONImage(const ImageInfo *image_info,
%        ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image_info: the image info.
%
%    o exception: return any errors or warnings in this structure.
%
*/

static Image *Read1XImage(const ImageInfo *image_info,Image *image,
  ExceptionInfo *exception)
{
  MagickBooleanType
    status;

  MagickSizeType
    available;

  size_t
    columns,
    rows;

  ssize_t
    i;

  /*
    Read Windows 1.0 Icon.
  */
  (void) ReadBlobLSBLong(image);  /* hot spot X/Y */
  columns=(size_t) ReadBlobLSBShort(image);
  rows=(size_t) (ReadBlobLSBShort(image));
  (void) ReadBlobLSBShort(image);  /* width of bitmap in bytes */
  (void) ReadBlobLSBShort(image);  /* cursor color */
  if ((EOFBlob(image) != MagickFalse) ||
      ((rows != 32) && (rows != 64)) || ((columns != 32) && (columns != 64)))
    ThrowReaderException(CorruptImageError,"ImproperImageHeader");
  image->columns=columns;
  image->rows=rows;
  image->alpha_trait=BlendPixelTrait;
  if (image_info->ping != MagickFalse)
    {
      (void) CloseBlob(image);
      return(GetFirstImageInList(image));
    }
  if ((GetBlobRemainingSize(image,&available) != MagickFalse) &&
      ((MagickSizeType) (2*(columns/8)*rows) > available))
    ThrowReaderException(CorruptImageError,"InsufficientImageDataInFile");
  /*
    Convert bitmap scanline.
  */
  if (AcquireImageColormap(image,3,exception) == MagickFalse)
    ThrowReaderException(ResourceLimitError,"MemoryAllocationFailed");
  image->colormap[1].alpha=TransparentAlpha;
  status=SetImageExtent(image,columns,rows,exception);
  if (status != MagickFalse)
    status=ResetImagePixels(image,exception);
  if (status == MagickFalse)
    {
      (void) CloseBlob(image);
      return(DestroyImageList(image));
    }
  for (i=0; i < 2; i++)
  {
    ssize_t
      y;

    for (y=0; y < (ssize_t) image->rows; y++)
    {
      Quantum
        *q;

      ssize_t
        x;

      q=i == 0 ? QueueAuthenticPixels(image,0,y,image->columns,1,exception) :
        GetAuthenticPixels(image,0,y,image->columns,1,exception);
      if (q == (Quantum *) NULL)
        {
          status=MagickFalse;
          break;
        }
      for (x=0; x < ((ssize_t) image->columns-7); x+=8)
      {
        size_t
          bit,
          byte;

        byte=(size_t) ReadBlobByte(image);
        for (bit=0; bit < 8; bit++)
        {
          Quantum
            index;

          index=(Quantum) ((byte & (0x80 >> bit)) != 0 ? (i == 0 ? 0x01 : 0x02) : 0x00);
          if (i == 0)
            SetPixelIndex(image,index,q);
          else
            if (GetPixelIndex(image,q) != 0x01)
              SetPixelIndex(image,index,q);
          q+=(ptrdiff_t) GetPixelChannels(image);
        }
      }
      if (SyncAuthenticPixels(image,exception) == MagickFalse)
        {
          status=MagickFalse;
          break;
        }
      if (EOFBlob(image) != MagickFalse)
        break;
    }
    if ((status == MagickFalse) || (EOFBlob(image) != MagickFalse))
      break;
  }
  if (EOFBlob(image) != MagickFalse)
    ThrowFileException(exception,CorruptImageError,"UnexpectedEndOfFile",
      image->filename);
  if ((status != MagickFalse) && (SyncImage(image,exception) == MagickFalse))
    status=MagickFalse;
  if (CloseBlob(image) == MagickFalse)
    status=MagickFalse;
  if (status == MagickFalse)
    return(DestroyImageList(image));
  return(image);
}

static inline size_t GetICONSize(size_t directory_size,size_t image_size)
{
  if (image_size != 0)
    return(image_size);
  if (directory_size != 0)
    return(directory_size);
  return(256);
}

static Image *ReadICONImage(const ImageInfo *image_info,
  ExceptionInfo *exception)
{
#define ThrowICONReaderException(exception,message) \
{ \
  directory=RelinquishIconDirectory(directory); \
  ThrowReaderException(exception,message) \
}

  IconDirectory
    *directory;

  Image
    *image;

  MagickBooleanType
    status;

  MagickOffsetType
    offset;

  MagickSizeType
    extent;

  Quantum
    *q;

  short
    reserved,
    resource_type;

  size_t
    bit,
    byte,
    bytes_per_line,
    one,
    scanline_pad;

  ssize_t
    i,
    x,
    y;

  unsigned char
    *p;

  unsigned short
    icon_count;

  /*
    Open image file.
  */
  assert(image_info != (const ImageInfo *) NULL);
  assert(image_info->signature == MagickCoreSignature);
  (void) LogMagickEvent(CoderEvent,GetMagickModule(),"%s",image_info->filename);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  image=AcquireImage(image_info,exception);
  status=OpenBlob(image_info,image,ReadBinaryBlobMode,exception);
  if (status == MagickFalse)
    {
      image=DestroyImageList(image);
      return((Image *) NULL);
    }
  reserved=(short) ReadBlobLSBShort(image);
  if ((EOFBlob(image) == MagickFalse) &&
      ((reserved == 0x0001) || (reserved == 0x0101) || (reserved == 0x0201)))
    return(Read1XImage(image_info,image,exception));
  resource_type=(short) ReadBlobLSBShort(image);
  icon_count=ReadBlobLSBShort(image);
  if ((EOFBlob(image) != MagickFalse) || (reserved != 0) ||
      ((resource_type != 1) && (resource_type != 2)) ||
      (icon_count == 0) || (icon_count > MaxIcons))
    ThrowReaderException(CorruptImageError,"ImproperImageHeader");
  directory=AcquireIconDirectory((size_t) icon_count);
  if (directory == (IconDirectory *) NULL)
    ThrowReaderException(ResourceLimitError,"MemoryAllocationFailed");
  extent=0;
  for (i=0; i < (ssize_t) directory->count; i++)
  {
    directory->icons[i]->width=(unsigned char) ReadBlobByte(image);
    directory->icons[i]->height=(unsigned char) ReadBlobByte(image);
    directory->icons[i]->colors=(unsigned char) ReadBlobByte(image);
    directory->icons[i]->reserved=(unsigned char) ReadBlobByte(image);
    directory->icons[i]->planes=(unsigned short) ReadBlobLSBShort(image);
    directory->icons[i]->bits_per_pixel=(unsigned short)
      ReadBlobLSBShort(image);
    directory->icons[i]->size=ReadBlobLSBLong(image);
    directory->icons[i]->offset=ReadBlobLSBLong(image);
    if (EOFBlob(image) != MagickFalse)
      break;
    extent=MagickMax(extent,directory->icons[i]->size);
  }
  if ((EOFBlob(image) != MagickFalse) || (extent > GetBlobSize(image)))
    ThrowICONReaderException(CorruptImageError,"UnexpectedEndOfFile");
  one=1;
  for (i=0; i < (ssize_t) directory->count; i++)
  {
    MagickSizeType
      available;

    size_t
      size;

    ssize_t
      count,
      height,
      raw_height,
      width;

    unsigned short
      bits_per_pixel,
      planes;

    /*
      Verify Icon identifier.
    */
    offset=SeekBlob(image,(MagickOffsetType) directory->icons[i]->offset,
      SEEK_SET);
    if ((offset < 0) ||
        (offset != (MagickOffsetType) directory->icons[i]->offset))
      ThrowICONReaderException(CorruptImageError,"ImproperImageHeader");
    size=ReadBlobLSBLong(image);
    width=ReadBlobLSBSignedLong(image);
    raw_height=ReadBlobLSBSignedLong(image);
    height=raw_height/2;
    planes=ReadBlobLSBShort(image);
    bits_per_pixel=ReadBlobLSBShort(image);
    if (EOFBlob(image) != MagickFalse)
      ThrowICONReaderException(CorruptImageError,"UnexpectedEndOfFile");
    if (((planes == 18505) && (bits_per_pixel == 21060)) ||
        (size == 0x474e5089UL))
      {
        Image
          *icon_image;

        ImageInfo
          *read_info;

        size_t
          length;

        unsigned char
          *png;

        /*
          Icon image encoded as a compressed PNG image.
        */
        length=directory->icons[i]->size;
        if ((length < 16) || (~length < 16))
          ThrowICONReaderException(ResourceLimitError,"MemoryAllocationFailed");
        if ((GetBlobRemainingSize(image,&available) != MagickFalse) &&
            ((MagickSizeType) (length-16) > available))
          ThrowICONReaderException(CorruptImageError,
            "InsufficientImageDataInFile");
        png=(unsigned char *) AcquireQuantumMemory(length,sizeof(*png));
        if (png == (unsigned char *) NULL)
          ThrowICONReaderException(ResourceLimitError,"MemoryAllocationFailed");
        (void) memcpy(png,"\211PNG\r\n\032\n\000\000\000\015",12);
        png[12]=(unsigned char) planes;
        png[13]=(unsigned char) (planes >> 8);
        png[14]=(unsigned char) bits_per_pixel;
        png[15]=(unsigned char) (bits_per_pixel >> 8);
        count=ReadBlob(image,length-16,png+16);
        if (count != (ssize_t) (length-16))
          {
            png=(unsigned char *) RelinquishMagickMemory(png);
            ThrowICONReaderException(CorruptImageError,
              "InsufficientImageDataInFile");
          }
        read_info=CloneImageInfo(image_info);
        (void) CopyMagickString(read_info->magick,"PNG",MagickPathExtent);
        icon_image=BlobToImage(read_info,png,length,exception);
        read_info=DestroyImageInfo(read_info);
        png=(unsigned char *) RelinquishMagickMemory(png);
        if (icon_image == (Image *) NULL)
          {
            directory=RelinquishIconDirectory(directory);
            (void) CloseBlob(image);
            return(DestroyImageList(image));
          }
        DestroyBlob(icon_image);
        icon_image->blob=ReferenceBlob(image->blob);
        ReplaceImageInList(&image,icon_image);
        icon_image->scene=(size_t) i;
      }
    else
      {
        size_t
          number_colors,
          row_bits;

        (void) ReadBlobLSBLong(image); /* compression */
        (void) ReadBlobLSBLong(image); /* image_size */
        (void) ReadBlobLSBLong(image); /* x_pixels */
        (void) ReadBlobLSBLong(image); /* y_pixels */
        number_colors=ReadBlobLSBLong(image);
        (void) ReadBlobLSBLong(image); /* colors_important */
        if (EOFBlob(image) != MagickFalse)
          ThrowICONReaderException(CorruptImageError,"UnexpectedEndOfFile");
        if ((width < 0) || (raw_height < 0))
          ThrowICONReaderException(CorruptImageError,"ImproperImageHeader");
        if ((bits_per_pixel != 1) && (bits_per_pixel != 4) &&
            (bits_per_pixel != 8) && (bits_per_pixel != 16) &&
            (bits_per_pixel != 24) && (bits_per_pixel != 32))
          ThrowICONReaderException(CorruptImageError,"ImproperImageHeader");
        image->alpha_trait=BlendPixelTrait;
        image->columns=(size_t) GetICONSize(directory->icons[i]->width,
          (size_t) width);
        image->rows=(size_t) GetICONSize(directory->icons[i]->height,
          (size_t) height);
        image->depth=bits_per_pixel;
        if (image->depth > 16)
          image->depth=8;
        if (image->debug != MagickFalse)
          {
            (void) LogMagickEvent(CoderEvent,GetMagickModule(),
              " scene    = %.17g",(double) i);
            (void) LogMagickEvent(CoderEvent,GetMagickModule(),
              "   size   = %.17g",(double) size);
            (void) LogMagickEvent(CoderEvent,GetMagickModule(),
              "   width  = %.17g",(double) image->columns);
            (void) LogMagickEvent(CoderEvent,GetMagickModule(),
              "   height = %.17g",(double) image->rows);
            (void) LogMagickEvent(CoderEvent,GetMagickModule(),
              "   colors = %.17g",(double ) number_colors);
            (void) LogMagickEvent(CoderEvent,GetMagickModule(),
              "   planes = %.17g",(double) planes);
            (void) LogMagickEvent(CoderEvent,GetMagickModule(),
              "   bpp    = %.17g",(double) bits_per_pixel);
          }
        if ((HeapOverflowSanityCheckGetSize(image->columns,
              (size_t) bits_per_pixel,&row_bits) != MagickFalse) ||
            (row_bits > (MAGICK_SIZE_MAX-31U)))
          ThrowICONReaderException(CorruptImageError,"ImproperImageHeader");
        bytes_per_line=((row_bits+31U) & ~((size_t) 31U)) >> 3;
        scanline_pad=(((row_bits+31U) & ~((size_t) 31U))-row_bits) >> 3;
      /*
        Only palettized rasters (<= 8 bpp) carry per-pixel colormap indexes.
      */
      image->storage_class=DirectClass;
      image->colors=0;
      if (bits_per_pixel <= 8U)
        {
          image->storage_class=PseudoClass;
          image->colors=number_colors;
          if ((image->colors == 0) || (image->colors > 256))
            image->colors=one << bits_per_pixel;
        }
      else
        if (number_colors != 0)
          {
            if (((MagickSizeType) number_colors > (MAGICK_SIZE_MAX/4)) ||
                ((GetBlobRemainingSize(image,&available) != MagickFalse) &&
                 ((MagickSizeType) number_colors > (available/4))))
              ThrowICONReaderException(CorruptImageError,
                "InsufficientImageDataInFile");
            if (DiscardBlobBytes(image,(MagickSizeType) 4*
                  (MagickSizeType) number_colors) == MagickFalse)
              ThrowICONReaderException(CorruptImageError,
                "InsufficientImageDataInFile");
          }
      if (image->storage_class == PseudoClass)
        {
          ssize_t
            j;

          unsigned char
            *icon_colormap;

          /*
            Read Icon raster colormap.
          */
          if ((GetBlobRemainingSize(image,&available) != MagickFalse) &&
              ((MagickSizeType) image->colors > (available/4)))
            ThrowICONReaderException(CorruptImageError,
              "InsufficientImageDataInFile");
          if (AcquireImageColormap(image,image->colors,exception) == MagickFalse)
            ThrowICONReaderException(ResourceLimitError,
              "MemoryAllocationFailed");
          icon_colormap=(unsigned char *) AcquireQuantumMemory((size_t)
            image->colors,4UL*sizeof(*icon_colormap));
          if (icon_colormap == (unsigned char *) NULL)
            ThrowICONReaderException(ResourceLimitError,
              "MemoryAllocationFailed");
          count=ReadBlob(image,(size_t) (4*image->colors),icon_colormap);
          if (count != (ssize_t) (4*image->colors))
            {
              icon_colormap=(unsigned char *) RelinquishMagickMemory(
                icon_colormap);
              ThrowICONReaderException(CorruptImageError,
                "InsufficientImageDataInFile");
            }
          p=icon_colormap;
          for (j=0; j < (ssize_t) image->colors; j++)
          {
            image->colormap[j].blue=(Quantum) ScaleCharToQuantum(*p++);
            image->colormap[j].green=(Quantum) ScaleCharToQuantum(*p++);
            image->colormap[j].red=(Quantum) ScaleCharToQuantum(*p++);
            p++;
          }
          icon_colormap=(unsigned char *) RelinquishMagickMemory(icon_colormap);
        }
        if (image_info->ping != MagickFalse)
          {
            if (bits_per_pixel != 32)
              image->storage_class=DirectClass;
            goto next_icon;
          }
        /*
          Validate the XOR raster size before allocating the pixel cache.
        */
        if ((GetBlobRemainingSize(image,&available) != MagickFalse) &&
            ((MagickSizeType) image->rows > (available/bytes_per_line)))
          ThrowICONReaderException(CorruptImageError,
            "InsufficientImageDataInFile");
        status=SetImageExtent(image,image->columns,image->rows,exception);
        if (status != MagickFalse)
          status=ResetImagePixels(image,exception);
        if (status == MagickFalse)
          {
            directory=RelinquishIconDirectory(directory);
            (void) CloseBlob(image);
            return(DestroyImageList(image));
          }
        /*
          Convert Icon raster image to pixel packets.
        */
        switch (bits_per_pixel)
        {
          case 1:
          {
            /*
              Convert bitmap scanline.
            */
            for (y=(ssize_t) image->rows-1; y >= 0; y--)
            {
              q=QueueAuthenticPixels(image,0,y,image->columns,1,exception);
              if (q == (Quantum *) NULL)
                {
                  status=MagickFalse;
                  break;
                }
              for (x=0; x < ((ssize_t) image->columns-7); x+=8)
              {
                byte=(size_t) ReadBlobByte(image);
                for (bit=0; bit < 8; bit++)
                {
                  SetPixelIndex(image,(Quantum) ((byte & (0x80 >> bit)) != 0 ?
                    0x01 : 0x00),q);
                  q+=(ptrdiff_t) GetPixelChannels(image);
                }
              }
              if ((image->columns % 8) != 0)
                {
                  byte=(size_t) ReadBlobByte(image);
                  for (bit=0; bit < (image->columns % 8); bit++)
                  {
                    SetPixelIndex(image,(Quantum) ((byte & (0x80 >> bit)) != 0 ?
                      0x01 : 0x00),q);
                    q+=(ptrdiff_t) GetPixelChannels(image);
                  }
                }
              for (x=0; x < (ssize_t) scanline_pad; x++)
                (void) ReadBlobByte(image);
              if (SyncAuthenticPixels(image,exception) == MagickFalse)
                {
                  status=MagickFalse;
                  break;
                }
              if (EOFBlob(image) != MagickFalse)
                break;
              if (image->previous == (Image *) NULL)
                {
                  status=SetImageProgress(image,LoadImageTag,
                    (MagickOffsetType) image->rows-y-1,(MagickSizeType)
                    image->rows);
                  if (status == MagickFalse)
                    break;
                }
            }
            break;
          }
          case 4:
          {
            /*
              Read 4-bit Icon scanline.
            */
            for (y=(ssize_t) image->rows-1; y >= 0; y--)
            {
              q=QueueAuthenticPixels(image,0,y,image->columns,1,exception);
              if (q == (Quantum *) NULL)
                {
                  status=MagickFalse;
                  break;
                }
              for (x=0; x < ((ssize_t) image->columns-1); x+=2)
              {
                byte=(size_t) ReadBlobByte(image);
                SetPixelIndex(image,(Quantum) ((byte >> 4) & 0xf),q);
                q+=(ptrdiff_t) GetPixelChannels(image);
                SetPixelIndex(image,(Quantum) ((byte) & 0xf),q);
                q+=(ptrdiff_t) GetPixelChannels(image);
              }
              if ((image->columns % 2) != 0)
                {
                  byte=(size_t) ReadBlobByte(image);
                  SetPixelIndex(image,(Quantum) ((byte >> 4) & 0xf),q);
                  q+=(ptrdiff_t) GetPixelChannels(image);
                }
              for (x=0; x < (ssize_t) scanline_pad; x++)
                (void) ReadBlobByte(image);
              if (SyncAuthenticPixels(image,exception) == MagickFalse)
                {
                  status=MagickFalse;
                  break;
                }
              if (EOFBlob(image) != MagickFalse)
                break;
              if (image->previous == (Image *) NULL)
                {
                  status=SetImageProgress(image,LoadImageTag,
                    (MagickOffsetType) image->rows-y-1,(MagickSizeType)
                    image->rows);
                  if (status == MagickFalse)
                    break;
                }
            }
            break;
          }
          case 8:
          {
            /*
              Convert PseudoColor scanline.
            */
            for (y=(ssize_t) image->rows-1; y >= 0; y--)
            {
              q=QueueAuthenticPixels(image,0,y,image->columns,1,exception);
              if (q == (Quantum *) NULL)
                {
                  status=MagickFalse;
                  break;
                }
              for (x=0; x < (ssize_t) image->columns; x++)
              {
                byte=(size_t) ReadBlobByte(image);
                SetPixelIndex(image,(Quantum) byte,q);
                q+=(ptrdiff_t) GetPixelChannels(image);
              }
              for (x=0; x < (ssize_t) scanline_pad; x++)
                (void) ReadBlobByte(image);
              if (SyncAuthenticPixels(image,exception) == MagickFalse)
                {
                  status=MagickFalse;
                  break;
                }
              if (EOFBlob(image) != MagickFalse)
                break;
              if (image->previous == (Image *) NULL)
                {
                  status=SetImageProgress(image,LoadImageTag,
                    (MagickOffsetType) image->rows-y-1,(MagickSizeType)
                    image->rows);
                  if (status == MagickFalse)
                    break;
                }
            }
            break;
          }
          case 16:
          {
            /*
              Convert 5-5-5 DirectColor scanline.
            */
            for (y=(ssize_t) image->rows-1; y >= 0; y--)
            {
              q=QueueAuthenticPixels(image,0,y,image->columns,1,exception);
              if (q == (Quantum *) NULL)
                {
                  status=MagickFalse;
                  break;
                }
              for (x=0; x < (ssize_t) image->columns; x++)
              {
                byte=(size_t) ReadBlobByte(image);
                byte|=((size_t) ReadBlobByte(image) << 8);
                SetPixelRed(image,ScaleAnyToQuantum((byte >> 10) & 0x1f,31),q);
                SetPixelGreen(image,ScaleAnyToQuantum((byte >> 5) & 0x1f,31),q);
                SetPixelBlue(image,ScaleAnyToQuantum(byte & 0x1f,31),q);
                q+=(ptrdiff_t) GetPixelChannels(image);
              }
              for (x=0; x < (ssize_t) scanline_pad; x++)
                (void) ReadBlobByte(image);
              if (SyncAuthenticPixels(image,exception) == MagickFalse)
                {
                  status=MagickFalse;
                  break;
                }
              if (EOFBlob(image) != MagickFalse)
                break;
              if (image->previous == (Image *) NULL)
                {
                  status=SetImageProgress(image,LoadImageTag,
                    (MagickOffsetType) image->rows-y-1,(MagickSizeType)
                    image->rows);
                  if (status == MagickFalse)
                    break;
                }
            }
            break;
          }
          case 24:
          case 32:
          {
            /*
              Convert DirectColor scanline.
            */
            for (y=(ssize_t) image->rows-1; y >= 0; y--)
            {
              q=QueueAuthenticPixels(image,0,y,image->columns,1,exception);
              if (q == (Quantum *) NULL)
                {
                  status=MagickFalse;
                  break;
                }
              for (x=0; x < (ssize_t) image->columns; x++)
              {
                SetPixelBlue(image,ScaleCharToQuantum((unsigned char)
                  ReadBlobByte(image)),q);
                SetPixelGreen(image,ScaleCharToQuantum((unsigned char)
                  ReadBlobByte(image)),q);
                SetPixelRed(image,ScaleCharToQuantum((unsigned char)
                  ReadBlobByte(image)),q);
                if (bits_per_pixel == 32)
                  SetPixelAlpha(image,ScaleCharToQuantum((unsigned char)
                    ReadBlobByte(image)),q);
                q+=(ptrdiff_t) GetPixelChannels(image);
              }
              if (bits_per_pixel == 24)
                for (x=0; x < (ssize_t) scanline_pad; x++)
                  (void) ReadBlobByte(image);
              if (SyncAuthenticPixels(image,exception) == MagickFalse)
                {
                  status=MagickFalse;
                  break;
                }
              if (EOFBlob(image) != MagickFalse)
                break;
              if (image->previous == (Image *) NULL)
                {
                  status=SetImageProgress(image,LoadImageTag,
                    (MagickOffsetType) image->rows-y-1,(MagickSizeType)
                    image->rows);
                  if (status == MagickFalse)
                    break;
                }
            }
            break;
          }
          default:
            ThrowICONReaderException(CorruptImageError,"ImproperImageHeader");
        }
        if (status == MagickFalse)
          break;
        if (EOFBlob(image) != MagickFalse)
          {
            ThrowFileException(exception,CorruptImageError,
              "UnexpectedEndOfFile",image->filename);
            break;
          }
        if (bits_per_pixel <= 8)
          (void) SyncImage(image,exception);
        if (bits_per_pixel > 8)
          image->storage_class=DirectClass;  /* never export an unset index */
        if (bits_per_pixel != 32)
          {
            /*
              Read the ICON alpha mask.
            */
            image->storage_class=DirectClass;
            for (y=(ssize_t) image->rows-1; y >= 0; y--)
            {
              q=GetAuthenticPixels(image,0,y,image->columns,1,exception);
              if (q == (Quantum *) NULL)
                {
                  status=MagickFalse;
                  break;
                }
              for (x=0; x < ((ssize_t) image->columns-7); x+=8)
              {
                byte=(size_t) ReadBlobByte(image);
                for (bit=0; bit < 8; bit++)
                {
                  SetPixelAlpha(image,(((byte & (0x80 >> bit)) != 0) ?
                    TransparentAlpha : OpaqueAlpha),q);
                  q+=(ptrdiff_t) GetPixelChannels(image);
                }
              }
              if ((image->columns % 8) != 0)
                {
                  byte=(size_t) ReadBlobByte(image);
                  for (bit=0; bit < (image->columns % 8); bit++)
                  {
                    SetPixelAlpha(image,(((byte & (0x80 >> bit)) != 0) ?
                      TransparentAlpha : OpaqueAlpha),q);
                    q+=(ptrdiff_t) GetPixelChannels(image);
                  }
                }
              if ((image->columns % 32) != 0)
                for (x=0; x < (ssize_t) ((32-(image->columns % 32))/8); x++)
                  (void) ReadBlobByte(image);
              if (SyncAuthenticPixels(image,exception) == MagickFalse)
                {
                  status=MagickFalse;
                  break;
                }
              if (EOFBlob(image) != MagickFalse)
                break;
            }
          }
        if (status == MagickFalse)
          break;
        if (EOFBlob(image) != MagickFalse)
          {
            ThrowFileException(exception,CorruptImageError,
              "UnexpectedEndOfFile",image->filename);
            break;
          }
      }
  next_icon:
    /*
      Proceed to next image.
    */
    if (image_info->number_scenes != 0)
      if (image->scene >= (image_info->scene+image_info->number_scenes-1))
        break;
    if (i < ((ssize_t) directory->count-1))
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
        status=SetImageProgress(image,LoadImagesTag,TellBlob(image),
          GetBlobSize(image));
        if (status == MagickFalse)
          break;
      }
  }
  directory=RelinquishIconDirectory(directory);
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
%   R e g i s t e r I C O N I m a g e                                         %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  RegisterICONImage() adds attributes for the Icon image format to
%  the list of supported formats.  The attributes include the image format
%  tag, a method to read and/or write the format, whether the format
%  supports the saving of more than one frame to the same file or blob,
%  whether the format supports native in-memory I/O, and a brief
%  description of the format.
%
%  The format of the RegisterICONImage method is:
%
%      size_t RegisterICONImage(void)
%
*/
ModuleExport size_t RegisterICONImage(void)
{
  MagickInfo
    *entry;

  entry=AcquireMagickInfo("ICON","CUR","Microsoft icon");
  entry->decoder=(DecodeImageHandler *) ReadICONImage;
  entry->encoder=(EncodeImageHandler *) WriteICONImage;
  entry->flags^=CoderAdjoinFlag;
  entry->flags|=CoderDecoderSeekableStreamFlag;
  entry->flags|=CoderEncoderSeekableStreamFlag;
  (void) RegisterMagickInfo(entry);
  entry=AcquireMagickInfo("ICON","ICO","Microsoft icon");
  entry->decoder=(DecodeImageHandler *) ReadICONImage;
  entry->encoder=(EncodeImageHandler *) WriteICONImage;
  entry->flags|=CoderDecoderSeekableStreamFlag;
  entry->flags|=CoderEncoderSeekableStreamFlag;
  (void) RegisterMagickInfo(entry);
  entry=AcquireMagickInfo("ICON","ICN","Microsoft icon");
  entry->decoder=(DecodeImageHandler *) ReadICONImage;
  entry->encoder=(EncodeImageHandler *) WriteICONImage;
  entry->flags ^= CoderAdjoinFlag;
  entry->flags|=CoderDecoderSeekableStreamFlag;
  entry->flags|=CoderEncoderSeekableStreamFlag;
  (void) RegisterMagickInfo(entry);
  entry=AcquireMagickInfo("ICON","ICON","Microsoft icon");
  entry->decoder=(DecodeImageHandler *) ReadICONImage;
  entry->encoder=(EncodeImageHandler *) WriteICONImage;
  entry->flags^=CoderAdjoinFlag;
  entry->flags|=CoderDecoderSeekableStreamFlag;
  entry->flags|=CoderEncoderSeekableStreamFlag;
  (void) RegisterMagickInfo(entry);
  return(MagickImageCoderSignature);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   U n r e g i s t e r I C O N I m a g e                                     %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  UnregisterICONImage() removes format registrations made by the
%  ICON module from the list of supported formats.
%
%  The format of the UnregisterICONImage method is:
%
%      UnregisterICONImage(void)
%
*/
ModuleExport void UnregisterICONImage(void)
{
  (void) UnregisterMagickInfo("CUR");
  (void) UnregisterMagickInfo("ICO");
  (void) UnregisterMagickInfo("ICN");
  (void) UnregisterMagickInfo("ICON");
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   W r i t e I C O N I m a g e                                               %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  WriteICONImage() writes an image in Microsoft Windows bitmap encoded
%  image format, version 3 for Windows or (if the image has a matte channel)
%  version 4.
%
%  It encodes any subimage as a compressed PNG image ("BI_PNG)", when its
%  dimensions are larger than 256x256 and image->compression is undefined or
%  is defined as ZipCompression, or when its dimensions are at least the size
%  set with -define icon:png-compression-size.  The directory entry of each
%  subimage records its actual dimensions (0 represents 256 or larger).
%
%  The format of the WriteICONImage method is:
%
%      MagickBooleanType WriteICONImage(const ImageInfo *image_info,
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

static Image *AutoResizeImage(const Image *image,const char *option,
  MagickOffsetType *count,ExceptionInfo *exception)
{
#define MAX_SIZES 16

  char
    *q;

  const char
    *p;

  Image
    *images,
    *resized;

  size_t
    sizes[MAX_SIZES] = { 256, 192, 128, 96, 64, 48, 40, 32, 24, 16 };

  ssize_t
    i;

  images=NULL;
  *count=0;
  i=0;
  p=option;
  while ((*p != '\0') && (i < MAX_SIZES))
  {
    size_t
      size;

    while ((isspace((int) ((unsigned char) *p)) != 0))
      p++;
    size=(size_t) strtol(p,&q,10);
    if ((p == q) || (size < 16) || (size > 512))
      return((Image *) NULL);
    p=q;
    sizes[i++]=size;
    while ((isspace((int) ((unsigned char) *p)) != 0) || (*p == ','))
      p++;
  }
  if (i == 0)
    i=10; /* the number of sizes when they are not specified by the user */
  *count=i;
  for (i=0; i < *count; i++)
  {
    resized=ResizeImage(image,sizes[i],sizes[i],image->filter,exception);
    if (resized == (Image *) NULL)
      return(DestroyImageList(images));
    if (images == (Image *) NULL)
      images=resized;
    else
      AppendImageToList(&images,resized);
  }
  return(images);
}

static inline MagickBooleanType ShouldCompressAsPng(const Image* image,
  const size_t png_size)
{
  if ((png_size != 0) && (image->columns >= png_size) &&
      (image->rows >= png_size))
    return(MagickTrue);
  if ((image->columns > 256L) && (image->rows > 256L) &&
      ((image->compression == UndefinedCompression) ||
       (image->compression == ZipCompression)))
    return(MagickTrue);
  return(MagickFalse);
}

static MagickBooleanType HasICONPartialAlpha(const Image *image,
  MagickBooleanType *partial_alpha,ExceptionInfo *exception)
{
  const Quantum
    *p;

  ssize_t
    x,
    y;

  *partial_alpha=MagickFalse;
  if (image->alpha_trait == UndefinedPixelTrait)
    return(MagickTrue);
  for (y=0; y < (ssize_t) image->rows; y++)
  {
    p=GetVirtualPixels(image,0,y,image->columns,1,exception);
    if (p == (const Quantum *) NULL)
      return(MagickFalse);
    for (x=0; x < (ssize_t) image->columns; x++)
    {
      unsigned char
        alpha;

      alpha=ScaleQuantumToChar(GetPixelAlpha(image,p));
      if ((alpha != 0) && (alpha != 255))
        {
          *partial_alpha=MagickTrue;
          return(MagickTrue);
        }
      p+=(ptrdiff_t) GetPixelChannels(image);
    }
  }
  return(MagickTrue);
}

static MagickBooleanType WriteICONImage(const ImageInfo *image_info,
  Image *image,ExceptionInfo *exception)
{
#define ThrowICONWriterException(exception,message) \
{ \
  directory=RelinquishIconDirectory(directory); \
  if (images != (Image *) NULL) \
    images=DestroyImageList(images); \
  ThrowWriterException(exception,message) \
}

  const char
    *option;

  const Quantum
    *p;

  IconDirectory
    *directory;

  Image
    *images,
    *frame;

  MagickBooleanType
    adjoin,
    status;

  MagickOffsetType
    offset,
    scene;

  size_t
    bytes_per_line,
    number_scenes,
    png_size,
    scanline_pad,
    written_scenes;

  ssize_t
    count,
    i,
    x,
    y;

  unsigned char
    *pixels,
    *q;

  /*
    Open output image file.
  */
  assert(image_info != (const ImageInfo *) NULL);
  assert(image_info->signature == MagickCoreSignature);
  assert(image != (Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  (void) LogMagickEvent(CoderEvent,GetMagickModule(),"%s",image->filename);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  status=OpenBlob(image_info,image,WriteBinaryBlobMode,exception);
  if (status == MagickFalse)
    return(status);
  images=(Image *) NULL;
  adjoin=image_info->adjoin;
  option=GetImageOption(image_info,"icon:auto-resize");
  if (option != (const char *) NULL)
    {
      images=AutoResizeImage(image,option,&scene,exception);
      if (images == (Image *) NULL)
        ThrowWriterException(ImageError,"InvalidDimensions");
      adjoin=MagickTrue;
    }
  else
    {
      scene=0;
      frame=image;
      do
      {
        if ((frame->columns > 512L) || (frame->rows > 512L))
          ThrowWriterException(ImageError,"WidthOrHeightExceedsLimit");
        scene++;
        if (scene > 65535)
          ThrowWriterException(ResourceLimitError,"ListLengthExceedsLimit");
        frame=SyncNextImageInList(frame);
      } while ((frame != (Image *) NULL) && (adjoin != MagickFalse));
    }
  /*
    Dump out a ICON header template to be properly initialized later.
  */
  if ((WriteBlobLSBShort(image,0) != 2) ||
      (WriteBlobLSBShort(image,1) != 2) ||
      (WriteBlobLSBShort(image,(unsigned short) scene) != 2))
    {
      if (images != (Image *) NULL)
        images=DestroyImageList(images);
      ThrowWriterException(BlobError,"UnableToWriteBlob");
    }
  frame=(images != (Image *) NULL) ? images : image;
  number_scenes=0;
  do
  {
    number_scenes++;
    if (WriteBlobPadding(image,16,'\0') != 16)
      {
        if (images != (Image *) NULL)
          images=DestroyImageList(images);
        ThrowWriterException(BlobError,"UnableToWriteBlob");
      }
    frame=SyncNextImageInList(frame);
  } while ((frame != (Image *) NULL) && (adjoin != MagickFalse));
  scene=0;
  written_scenes=0;
  frame=(images != (Image *) NULL) ? images : image;
  directory=AcquireIconDirectory(number_scenes);
  if (directory == (IconDirectory *) NULL)
    {
      if (images != (Image *) NULL)
        images=DestroyImageList(images);
      ThrowWriterException(ResourceLimitError,"MemoryAllocationFailed");
    }
  png_size=0;
  option=GetImageOption(image_info,"icon:png-compression-size");
  if (option != (const char *) NULL)
    {
      double
        value;

      value=StringToDouble(option,(char **) NULL);
      if (value > 512.0)
        png_size=513;
      else
        if (value > 0.0)
          png_size=(size_t) value;
    }
  do
  {
    size_t
      size;

    unsigned short
      bits_per_pixel,
      planes;

    if (ShouldCompressAsPng(frame,png_size) != MagickFalse)
      {
        Image
          *write_image;

        ImageInfo
          *write_info;

        size_t
          length;

        unsigned char
          *png;

        write_image=CloneImage(frame,0,0,MagickTrue,exception);
        if (write_image == (Image *) NULL)
          {
            status=MagickFalse;
            break;
          }
        write_info=CloneImageInfo(image_info);
        length=0;
        /*
          Don't write any ancillary chunks except for gAMA,tRNS.
        */
        (void) SetImageArtifact(write_image,"png:include-chunk",
          "none,gama,tRNS");
        /*
          Only write PNG32 formatted PNG (32-bit RGBA), 8 bits per channel.
        */
        (void) CopyMagickString(write_info->magick,"PNG32",MagickPathExtent);
        png=(unsigned char *) ImageToBlob(write_info,write_image,&length,
          exception);
        write_image=DestroyImageList(write_image);
        write_info=DestroyImageInfo(write_info);
        if (png == (unsigned char *) NULL)
          {
            status=MagickFalse;
            break;
          }
        offset=TellBlob(image);
        if ((offset < 0) || ((MagickSizeType) offset > 0xffffffffUL) ||
            ((MagickSizeType) length > 0xffffffffUL))
          {
            png=(unsigned char *) RelinquishMagickMemory(png);
            ThrowICONWriterException(BlobError,"UnableToWriteBlob");
          }
        /*
          Dimensions are stored in a single byte, 0 represents 256 (or larger).
        */
        directory->icons[scene]->width=(unsigned char)
          (frame->columns < 256 ? frame->columns : 0);
        directory->icons[scene]->height=(unsigned char)
          (frame->rows < 256 ? frame->rows : 0);
        directory->icons[scene]->colors=0;
        directory->icons[scene]->reserved=0;
        directory->icons[scene]->planes=1;
        directory->icons[scene]->bits_per_pixel=32;
        directory->icons[scene]->size=(size_t) length;
        directory->icons[scene]->offset=(size_t) offset;
        count=WriteBlob(image,(size_t) length,png);
        png=(unsigned char *) RelinquishMagickMemory(png);
        if (count != (ssize_t) length)
          ThrowICONWriterException(BlobError,"UnableToWriteBlob");
      }
    else
      {
        size_t
          image_size,
          number_colors,
          x_pixels,
          y_pixels;

        ssize_t
          width,
          height;

        /*
          Initialize ICON raster file header.
        */
        if (frame->storage_class != DirectClass)
          {
            MagickBooleanType
              partial_alpha;

            partial_alpha=MagickFalse;
            if (frame->colors <= 256)
              {
                status=HasICONPartialAlpha(frame,&partial_alpha,exception);
                if (status == MagickFalse)
                  break;
              }
            /*
              Palettized DIB icons only have a 1-bit AND mask; promote images
              with partial alpha (or > 256 colors) to 32-bit BGRA before
              colorspace transformation so SyncImage() cannot flatten alpha.
            */
            if ((frame->colors > 256) || (partial_alpha != MagickFalse))
              {
                status=SetImageStorageClass(frame,DirectClass,exception);
                if (status == MagickFalse)
                  break;
              }
          }
        (void) TransformImageColorspace(frame,sRGBColorspace,exception);
        if (frame->storage_class == DirectClass)
          {
            /*
              Full color ICON raster.
            */
            number_colors=0;
            bits_per_pixel=32;
          }
        else
          {
            /*
              Colormapped ICON raster.
            */
            bits_per_pixel=8;
            if (frame->colors <= 16)
              bits_per_pixel=4;
            if (frame->colors <= 2)
              bits_per_pixel=1;
            number_colors=(size_t) 1 << bits_per_pixel;
            if (number_colors < frame->colors)
              {
                status=SetImageStorageClass(frame,DirectClass,exception);
                if (status == MagickFalse)
                  break;
                number_colors=0;
                bits_per_pixel=32;
              }
          }
        bytes_per_line=(((frame->columns*bits_per_pixel)+31U) &
          ~((size_t) 31U)) >> 3;
        width=(ssize_t) frame->columns;
        height=(ssize_t) frame->rows;
        planes=1;
        image_size=bytes_per_line*frame->rows;
        size=40;
        size+=(4*number_colors);
        size+=image_size;
        size+=(((frame->columns+31U) & ~((size_t) 31U)) >> 3)*frame->rows;
        x_pixels=0;
        y_pixels=0;
        switch (frame->units)
        {
          case UndefinedResolution:
          case PixelsPerInchResolution:
          {
            if ((frame->resolution.x > 0.0) &&
                ((100.0*frame->resolution.x/2.54) <= (double) 0xffffffffUL))
              x_pixels=(size_t) (100.0*frame->resolution.x/2.54);
            if ((frame->resolution.y > 0.0) &&
                ((100.0*frame->resolution.y/2.54) <= (double) 0xffffffffUL))
              y_pixels=(size_t) (100.0*frame->resolution.y/2.54);
            break;
          }
          case PixelsPerCentimeterResolution:
          {
            if ((frame->resolution.x > 0.0) &&
                ((100.0*frame->resolution.x) <= (double) 0xffffffffUL))
              x_pixels=(size_t) (100.0*frame->resolution.x);
            if ((frame->resolution.y > 0.0) &&
                ((100.0*frame->resolution.y) <= (double) 0xffffffffUL))
              y_pixels=(size_t) (100.0*frame->resolution.y);
            break;
          }
        }
        /*
          Convert MIFF to ICON raster pixels.
        */
        pixels=(unsigned char *) AcquireQuantumMemory(image_size,
          sizeof(*pixels));
        if (pixels == (unsigned char *) NULL)
          ThrowICONWriterException(ResourceLimitError,"MemoryAllocationFailed");
        (void) memset(pixels,0,image_size);
        switch (bits_per_pixel)
        {
          case 1:
          {
            size_t
              bit,
              byte;

            /*
              Convert PseudoClass image to a ICON monochrome image.
            */
            for (y=0; y < (ssize_t) frame->rows; y++)
            {
              p=GetVirtualPixels(frame,0,y,frame->columns,1,exception);
              if (p == (const Quantum *) NULL)
                {
                  status=MagickFalse;
                  break;
                }
              q=pixels+((ssize_t) frame->rows-y-1)*(ssize_t) bytes_per_line;
              bit=0;
              byte=0;
              for (x=0; x < (ssize_t) frame->columns; x++)
              {
                byte<<=1;
                byte|=(size_t) (GetPixelIndex(frame,p) != 0 ? 0x01 : 0x00);
                bit++;
                if (bit == 8)
                  {
                    *q++=(unsigned char) byte;
                    bit=0;
                    byte=0;
                  }
                p+=(ptrdiff_t) GetPixelChannels(frame);
              }
              if (bit != 0)
                *q++=(unsigned char) (byte << (8-bit));
              if (frame->previous == (Image *) NULL)
                {
                  status=SetImageProgress(frame,SaveImageTag,y,frame->rows);
                  if (status == MagickFalse)
                    break;
                }
            }
            break;
          }
          case 4:
          {
            size_t
              nibble,
              byte;

            /*
              Convert PseudoClass image to a ICON monochrome image.
            */
            for (y=0; y < (ssize_t) frame->rows; y++)
            {
              p=GetVirtualPixels(frame,0,y,frame->columns,1,exception);
              if (p == (const Quantum *) NULL)
                {
                  status=MagickFalse;
                  break;
                }
              q=pixels+((ssize_t) frame->rows-y-1)*(ssize_t) bytes_per_line;
              nibble=0;
              byte=0;
              for (x=0; x < (ssize_t) frame->columns; x++)
              {
                byte<<=4;
                byte|=((size_t) GetPixelIndex(frame,p) & 0x0f);
                nibble++;
                if (nibble == 2)
                  {
                    *q++=(unsigned char) byte;
                    nibble=0;
                    byte=0;
                  }
                p+=(ptrdiff_t) GetPixelChannels(frame);
              }
              if (nibble != 0)
                *q++=(unsigned char) (byte << 4);
              if (frame->previous == (Image *) NULL)
                {
                  status=SetImageProgress(frame,SaveImageTag,y,frame->rows);
                  if (status == MagickFalse)
                    break;
                }
            }
            break;
          }
          case 8:
          {
            /*
              Convert PseudoClass packet to ICON pixel.
            */
            for (y=0; y < (ssize_t) frame->rows; y++)
            {
              p=GetVirtualPixels(frame,0,y,frame->columns,1,exception);
              if (p == (const Quantum *) NULL)
                {
                  status=MagickFalse;
                  break;
                }
              q=pixels+((ssize_t) frame->rows-y-1)*(ssize_t) bytes_per_line;
              for (x=0; x < (ssize_t) frame->columns; x++)
              {
                *q++=(unsigned char) GetPixelIndex(frame,p);
                p+=(ptrdiff_t) GetPixelChannels(frame);
              }
              if (frame->previous == (Image *) NULL)
                {
                  status=SetImageProgress(frame,SaveImageTag,y,frame->rows);
                  if (status == MagickFalse)
                    break;
                }
            }
            break;
          }
          case 24:
          case 32:
          {
            /*
              Convert DirectClass packet to ICON BGR888 or BGRA8888 pixel.
            */
            for (y=0; y < (ssize_t) frame->rows; y++)
            {
              p=GetVirtualPixels(frame,0,y,frame->columns,1,exception);
              if (p == (const Quantum *) NULL)
                {
                  status=MagickFalse;
                  break;
                }
              q=pixels+((ssize_t) frame->rows-y-1)*(ssize_t) bytes_per_line;
              for (x=0; x < (ssize_t) frame->columns; x++)
              {
                *q++=ScaleQuantumToChar(GetPixelBlue(frame,p));
                *q++=ScaleQuantumToChar(GetPixelGreen(frame,p));
                *q++=ScaleQuantumToChar(GetPixelRed(frame,p));
                if (bits_per_pixel == 32)
                  {
                    if (frame->alpha_trait == UndefinedPixelTrait)
                      *q++=ScaleQuantumToChar(QuantumRange);
                    else
                      *q++=ScaleQuantumToChar(GetPixelAlpha(frame,p));
                  }
                p+=(ptrdiff_t) GetPixelChannels(frame);
              }
              if (bits_per_pixel == 24)
                for (x=3L*(ssize_t) frame->columns; x < (ssize_t) bytes_per_line; x++)
                  *q++=0x00;
              if (frame->previous == (Image *) NULL)
                {
                  status=SetImageProgress(frame,SaveImageTag,y,frame->rows);
                  if (status == MagickFalse)
                    break;
                }
            }
            break;
          }
        }
        if (status == MagickFalse)
          {
            pixels=(unsigned char *) RelinquishMagickMemory(pixels);
            break;
          }
        offset=TellBlob(image);
        if ((offset < 0) || ((MagickSizeType) offset > 0xffffffffUL) ||
            ((MagickSizeType) size > 0xffffffffUL))
          {
            pixels=(unsigned char *) RelinquishMagickMemory(pixels);
            ThrowICONWriterException(BlobError,"UnableToWriteBlob");
          }
        /*
          Write 40-byte version 3+ bitmap header.
        */
        /*
          Dimensions are stored in a single byte, 0 represents 256 (or larger).
        */
        directory->icons[scene]->width=(unsigned char)
          (frame->columns < 256 ? frame->columns : 0);
        directory->icons[scene]->height=(unsigned char)
          (frame->rows < 256 ? frame->rows : 0);
        directory->icons[scene]->colors=(unsigned char) number_colors;
        directory->icons[scene]->reserved=0;
        directory->icons[scene]->planes=planes;
        directory->icons[scene]->bits_per_pixel=bits_per_pixel;
        directory->icons[scene]->size=size;
        directory->icons[scene]->offset=(size_t) offset;
        if ((WriteBlobLSBLong(image,(unsigned int) 40) != 4) ||
            (WriteBlobLSBLong(image,(unsigned int) width) != 4) ||
            (WriteBlobLSBLong(image,(unsigned int) height*2) != 4) ||
            (WriteBlobLSBShort(image,planes) != 2) ||
            (WriteBlobLSBShort(image,bits_per_pixel) != 2) ||
            (WriteBlobLSBLong(image,(unsigned int) IconRgbCompression) != 4) ||
            (WriteBlobLSBLong(image,(unsigned int) image_size) != 4) ||
            (WriteBlobLSBLong(image,(unsigned int) x_pixels) != 4) ||
            (WriteBlobLSBLong(image,(unsigned int) y_pixels) != 4) ||
            (WriteBlobLSBLong(image,(unsigned int) number_colors) != 4) ||
            (WriteBlobLSBLong(image,(unsigned int) number_colors) != 4))
          {
            pixels=(unsigned char *) RelinquishMagickMemory(pixels);
            ThrowICONWriterException(BlobError,"UnableToWriteBlob");
          }
        if (frame->storage_class == PseudoClass)
          {
            unsigned char
              *icon_colormap;

            /*
              Dump colormap to file.
            */
            icon_colormap=(unsigned char *) AcquireQuantumMemory((size_t) 1UL
              << bits_per_pixel,4UL*sizeof(*icon_colormap));
            if (icon_colormap == (unsigned char *) NULL)
              {
                pixels=(unsigned char *) RelinquishMagickMemory(pixels);
                ThrowICONWriterException(ResourceLimitError,
                  "MemoryAllocationFailed");
              }
            q=icon_colormap;
            for (i=0; i < (ssize_t) frame->colors; i++)
            {
              *q++=ScaleQuantumToChar(ClampToQuantum(frame->colormap[i].blue));
              *q++=ScaleQuantumToChar(ClampToQuantum(frame->colormap[i].green));
              *q++=ScaleQuantumToChar(ClampToQuantum(frame->colormap[i].red));
              *q++=(unsigned char) 0x00;
            }
            for ( ; i < (ssize_t) 1UL << bits_per_pixel; i++)
            {
              *q++=(unsigned char) 0x00;
              *q++=(unsigned char) 0x00;
              *q++=(unsigned char) 0x00;
              *q++=(unsigned char) 0x00;
            }
            count=WriteBlob(image,(size_t) (4UL*(1UL << bits_per_pixel)),
              icon_colormap);
            icon_colormap=(unsigned char *) RelinquishMagickMemory(
              icon_colormap);
            if (count != (ssize_t) (4UL*(1UL << bits_per_pixel)))
              {
                pixels=(unsigned char *) RelinquishMagickMemory(pixels);
                ThrowICONWriterException(BlobError,"UnableToWriteBlob");
              }
          }
        count=WriteBlob(image,image_size,pixels);
        pixels=(unsigned char *) RelinquishMagickMemory(pixels);
        if (count != (ssize_t) image_size)
          ThrowICONWriterException(BlobError,"UnableToWriteBlob");
        /*
          Write matte mask.
        */
        scanline_pad=(((frame->columns+31U) & ~((size_t) 31U))-
          frame->columns) >> 3;
        for (y=((ssize_t) frame->rows - 1); y >= 0; y--)
        {
          unsigned char
            bit,
            byte;

          p=GetVirtualPixels(frame,0,y,frame->columns,1,exception);
          if (p == (const Quantum *) NULL)
            {
              status=MagickFalse;
              break;
            }
          bit=0;
          byte=0;
          for (x=0; x < (ssize_t) frame->columns; x++)
          {
            byte<<=1;
            if ((frame->alpha_trait != UndefinedPixelTrait) &&
                (ScaleQuantumToChar(GetPixelAlpha(frame,p)) == 0))
              byte|=0x01;
            bit++;
            if (bit == 8)
              {
                if (WriteBlobByte(image,(unsigned char) byte) != 1)
                  {
                    ThrowFileException(exception,BlobError,"UnableToWriteBlob",
                      image->filename);
                    status=MagickFalse;
                    break;
                  }
                bit=0;
                byte=0;
              }
            p+=(ptrdiff_t) GetPixelChannels(frame);
          }
          if (status == MagickFalse)
            break;
          if ((bit != 0) &&
              (WriteBlobByte(image,(unsigned char) (byte << (8-bit))) != 1))
            {
              ThrowFileException(exception,BlobError,"UnableToWriteBlob",
                image->filename);
              status=MagickFalse;
              break;
            }
          if (WriteBlobPadding(image,scanline_pad,'\0') !=
              (ssize_t) scanline_pad)
            {
              ThrowFileException(exception,BlobError,"UnableToWriteBlob",
                image->filename);
              status=MagickFalse;
              break;
            }
        }
      }
    if (GetBlobError(image) != MagickFalse)
      {
        if (status != MagickFalse)
          ThrowFileException(exception,BlobError,"UnableToWriteBlob",
            image->filename);
        status=MagickFalse;
      }
    if (status == MagickFalse)
      break;
    written_scenes++;
    if ((adjoin == MagickFalse) || (GetNextImageInList(frame) == (Image *) NULL))
      break;
    status=SetImageProgress(frame,SaveImagesTag,scene++,number_scenes);
    if (status == MagickFalse)
      break;
    frame=SyncNextImageInList(frame);
  } while (frame != (Image *) NULL);
  if (status != MagickFalse)
    {
      offset=SeekBlob(image,0,SEEK_SET);
      if (offset != 0)
        {
          ThrowFileException(exception,BlobError,"UnableToWriteBlob",
            image->filename);
          status=MagickFalse;
        }
    }
  if (status != MagickFalse)
    {
      if ((WriteBlobLSBShort(image,0) != 2) ||
          (WriteBlobLSBShort(image,1) != 2) ||
          (WriteBlobLSBShort(image,(unsigned short) written_scenes) != 2))
        {
          ThrowFileException(exception,BlobError,"UnableToWriteBlob",
            image->filename);
          status=MagickFalse;
        }
      for (scene=0; (status != MagickFalse) &&
           (scene < (MagickOffsetType) written_scenes); scene++)
      {
        if ((WriteBlobByte(image,directory->icons[scene]->width) != 1) ||
            (WriteBlobByte(image,directory->icons[scene]->height) != 1) ||
            (WriteBlobByte(image,directory->icons[scene]->colors) != 1) ||
            (WriteBlobByte(image,directory->icons[scene]->reserved) != 1) ||
            (WriteBlobLSBShort(image,directory->icons[scene]->planes) != 2) ||
            (WriteBlobLSBShort(image,directory->icons[scene]->bits_per_pixel) != 2) ||
            (WriteBlobLSBLong(image,(unsigned int)
              directory->icons[scene]->size) != 4) ||
            (WriteBlobLSBLong(image,(unsigned int)
              directory->icons[scene]->offset) != 4))
          {
            ThrowFileException(exception,BlobError,"UnableToWriteBlob",
              image->filename);
            status=MagickFalse;
          }
      }
    }
  directory=RelinquishIconDirectory(directory);
  if (GetBlobError(image) != MagickFalse)
    {
      if (status != MagickFalse)
        ThrowFileException(exception,BlobError,"UnableToWriteBlob",
          image->filename);
      status=MagickFalse;
    }
  if (CloseBlob(image) == MagickFalse)
    {
      if (status != MagickFalse)
        ThrowFileException(exception,BlobError,"UnableToWriteBlob",
          image->filename);
      status=MagickFalse;
    }
  images=DestroyImageList(images);
  return(status);
}
