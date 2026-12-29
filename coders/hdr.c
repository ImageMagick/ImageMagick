/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%                            H   H  DDDD   RRRR                               %
%                            H   H  D   D  R   R                              %
%                            HHHHH  D   D  RRRR                               %
%                            H   H  D   D  R R                                %
%                            H   H  DDDD   R  R                               %
%                                                                             %
%                                                                             %
%                   Read/Write Radiance RGBE Image Format                     %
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
#include "MagickCore/pixel-accessor.h"
#include "MagickCore/property.h"
#include "MagickCore/quantum-private.h"
#include "MagickCore/static.h"
#include "MagickCore/string_.h"
#include "MagickCore/string-private.h"
#include "MagickCore/transform.h"
#include "MagickCore/module.h"

/*
  Define declarations.

  Radiance only run-length encodes scanlines that are 8 to 32767 pixels wide
  (the encoded scanline header stores the width in 15 bits).
*/
#define HDRMinimumScanlineLength  8
#define HDRMaximumScanlineLength  0x7fff
#define HDRIsRunlengthEncoded(columns) \
  (((columns) >= HDRMinimumScanlineLength) && \
   ((columns) <= HDRMaximumScanlineLength))

/*
  Forward declarations.
*/
static MagickBooleanType
  HDRReadRunlengthPixels(Image *,unsigned char *),
  HDRWriteRunlengthPixels(Image *,const unsigned char *),
  WriteHDRImage(const ImageInfo *,Image *,ExceptionInfo *);

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   I s H D R                                                                 %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  IsHDR() returns MagickTrue if the image format type, identified by the
%  magick string, is Radiance RGBE image format.
%
%  The format of the IsHDR method is:
%
%      MagickBooleanType IsHDR(const unsigned char *magick,
%        const size_t length)
%
%  A description of each parameter follows:
%
%    o magick: compare image format pattern against these bytes.
%
%    o length: Specifies the length of the magick string.
%
*/
static MagickBooleanType IsHDR(const unsigned char *magick,
  const size_t length)
{
  if ((length >= 10) &&
      (LocaleNCompare((const char *) magick,"#?RADIANCE",10) == 0))
    return(MagickTrue);
  if ((length >= 6) &&
      (LocaleNCompare((const char *) magick,"#?RGBE",6) == 0))
    return(MagickTrue);
  return(MagickFalse);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   R e a d H D R I m a g e                                                   %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  ReadHDRImage() reads the Radiance RGBE image format and returns it.  It
%  allocates the memory necessary for the new Image structure and returns a
%  pointer to the new image.
%
%  The format of the ReadHDRImage method is:
%
%      Image *ReadHDRImage(const ImageInfo *image_info,ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image_info: the image info.
%
%    o exception: return any errors or warnings in this structure.
%
*/
static Image *ReadHDRImage(const ImageInfo *image_info,ExceptionInfo *exception)
{
  char
    axis,
    direction,
    format[MagickPathExtent],
    keyword[MagickPathExtent],
    sign,
    tag[MagickPathExtent],
    value[MagickPathExtent];

  double
    scale;

  float
    chromaticity[6] = { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f },
    white_point[2] = { 0.0f, 0.0f };

  Image
    *image;

  int
    c,
    chromaticity_count = 0;

  MagickBooleanType
    status,
    value_expected;

  OrientationType
    orientation;

  Quantum
    *q;

  ssize_t
    i,
    x;

  ssize_t
    y;

  unsigned char
    pixel[4],
    *pixels;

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
  /*
    Decode image header.
  */
  image->columns=0;
  image->rows=0;
  *format='\0';
  orientation=TopLeftOrientation;
  sign='-';
  c=ReadBlobByte(image);
  if (c == EOF)
    ThrowReaderException(CorruptImageError,"ImproperImageHeader");
  while ((c != EOF) && (isgraph((int) ((unsigned char) c)) != 0) &&
         (image->columns == 0) && (image->rows == 0))
  {
    if (c == (int) '#')
      {
        char
          *comment;

        char
          *p;

        size_t
          length;

        /*
          Read comment-- any text between # and end-of-line.
        */
        length=MagickPathExtent;
        comment=AcquireString((char *) NULL);
        for (p=comment; comment != (char *) NULL; p++)
        {
          c=ReadBlobByte(image);
          if ((c == EOF) || (c == (int) '\n'))
            break;
          if ((size_t) (p-comment+1) >= length)
            {
              *p='\0';
              length<<=1;
              comment=(char *) ResizeQuantumMemory(comment,length+
                MagickPathExtent,sizeof(*comment));
              if (comment == (char *) NULL)
                break;
              p=comment+strlen(comment);
            }
          *p=(char) c;
        }
        if (comment == (char *) NULL)
          ThrowReaderException(ResourceLimitError,"MemoryAllocationFailed");
        *p='\0';
        (void) SetImageProperty(image,"comment",comment,exception);
        comment=DestroyString(comment);
        c=ReadBlobByte(image);
      }
    else
      if (isalnum((int) ((unsigned char) c)) == 0)
        {
          sign=(char) c;
          c=ReadBlobByte(image);
        }
      else
        {
          char
            *p;

          /*
            Determine a keyword and its value.
          */
          p=keyword;
          do
          {
            if ((size_t) (p-keyword) < (MagickPathExtent-1))
              *p++=(char) c;
            c=ReadBlobByte(image);
          } while ((c != EOF) &&
                   ((isalnum((int) ((unsigned char) c)) != 0) || (c == '_')));
          *p='\0';
          value_expected=MagickFalse;
          while ((c != EOF) &&
                 ((isspace((int) ((unsigned char) c)) != 0) || (c == '=')))
          {
            if (c == '=')
              value_expected=MagickTrue;
            c=ReadBlobByte(image);
          }
          if ((LocaleCompare(keyword,"X") == 0) ||
              (LocaleCompare(keyword,"Y") == 0))
            value_expected=MagickTrue;
          if (value_expected == MagickFalse)
            continue;
          p=value;
          while ((c != '\n') && (c != '\0') && (c != EOF))
          {
            if ((size_t) (p-value) < (MagickPathExtent-1))
              *p++=(char) c;
            c=ReadBlobByte(image);
          }
          *p='\0';
          /*
            Assign a value to the specified keyword.
          */
          switch (*keyword)
          {
            case 'F':
            case 'f':
            {
              if (LocaleCompare(keyword,"format") == 0)
                {
                  (void) CopyMagickString(format,value,MagickPathExtent);
                  break;
                }
              (void) FormatLocaleString(tag,MagickPathExtent,"hdr:%s",keyword);
              (void) SetImageProperty(image,tag,value,exception);
              break;
            }
            case 'G':
            case 'g':
            {
              if (LocaleCompare(keyword,"gamma") == 0)
                {
                  image->gamma=StringToDouble(value,(char **) NULL);
                  break;
                }
              (void) FormatLocaleString(tag,MagickPathExtent,"hdr:%s",keyword);
              (void) SetImageProperty(image,tag,value,exception);
              break;
            }
            case 'P':
            case 'p':
            {
              if (LocaleCompare(keyword,"primaries") == 0)
                {
                  chromaticity_count=MagickSscanf(value,"%g %g %g %g %g %g %g %g",
                    &chromaticity[0],&chromaticity[1],&chromaticity[2],
                    &chromaticity[3],&chromaticity[4],&chromaticity[5],
                    &white_point[0],&white_point[1]);
                  break;
                }
              (void) FormatLocaleString(tag,MagickPathExtent,"hdr:%s",keyword);
              (void) SetImageProperty(image,tag,value,exception);
              break;
            }
            case 'X':
            case 'x':
            case 'Y':
            case 'y':
            {
              if ((strcmp(keyword,"X") == 0) || (strcmp(keyword,"Y") == 0))
                {
                  int
                    height,
                    width;

                  /*
                    The first axis is the order of the scanlines, the second
                    one is the order of the pixels in a scanline.
                  */
                  if ((MagickSscanf(value,"%d %c%c %d",&height,&direction,&axis,
                        &width) == 4) &&
                      ((direction == '-') || (direction == '+')) &&
                      (axis == (*keyword == 'Y' ? 'X' : 'Y')))
                    {
                      if ((width <= 0) || (height <= 0))
                        ThrowReaderException(CorruptImageError,
                          "ImproperImageHeader");
                      image->columns=(size_t) width;
                      image->rows=(size_t) height;
                      if (axis == 'X')
                        orientation=sign == '+' ?
                          (direction == '+' ? BottomLeftOrientation :
                           BottomRightOrientation) :
                          (direction == '+' ? TopLeftOrientation :
                           TopRightOrientation);
                      else
                        orientation=sign == '+' ?
                          (direction == '+' ? LeftBottomOrientation :
                           LeftTopOrientation) :
                          (direction == '+' ? RightBottomOrientation :
                           RightTopOrientation);
                    }
                  break;
                }
              (void) FormatLocaleString(tag,MagickPathExtent,"hdr:%s",keyword);
              (void) SetImageProperty(image,tag,value,exception);
              break;
            }
            default:
            {
              (void) FormatLocaleString(tag,MagickPathExtent,"hdr:%s",keyword);
              (void) SetImageProperty(image,tag,value,exception);
              break;
            }
          }
        }
    if ((image->columns == 0) && (image->rows == 0))
      while ((c != EOF) && (isspace((int) ((unsigned char) c)) != 0))
        c=ReadBlobByte(image);
  }
  {
    ColorspaceType
      colorspace;

    if (LocaleCompare(format,"32-bit_rle_rgbe") == 0)
      colorspace=RGBColorspace;
    else if (LocaleCompare(format,"32-bit_rle_xyze") == 0)
      colorspace=XYZColorspace;
    else
      ThrowReaderException(CorruptImageError,"ImproperImageHeader");
    if ((image->columns == 0) || (image->rows == 0))
      ThrowReaderException(CorruptImageError,"ImproperImageHeader");
    /*
      Apply colorspace metadata without syncing the pixel cache yet so ping
      and the remaining-size check run before any cache allocation, and
      SetImageExtent() allocates the cache once in the target colorspace.
    */
    image->colorspace=colorspace;
    image->rendering_intent=UndefinedIntent;
    image->gamma=1.0;
    (void) memset(&image->chromaticity,0,sizeof(image->chromaticity));
    if (chromaticity_count == 8)
      {
        image->chromaticity.red_primary.x=chromaticity[0];
        image->chromaticity.red_primary.y=chromaticity[1];
        image->chromaticity.green_primary.x=chromaticity[2];
        image->chromaticity.green_primary.y=chromaticity[3];
        image->chromaticity.blue_primary.x=chromaticity[4];
        image->chromaticity.blue_primary.y=chromaticity[5];
        image->chromaticity.white_point.x=white_point[0];
        image->chromaticity.white_point.y=white_point[1];
      }
    image->compression=HDRIsRunlengthEncoded(image->columns) ?
      RLECompression : NoCompression;
    if (image_info->ping != MagickFalse)
      {
        if (orientation >= LeftTopOrientation)
          Swap(image->columns,image->rows);
        (void) CloseBlob(image);
        return(GetFirstImageInList(image));
      }
    {
      MagickSizeType
        available;

      /*
        Each flat scanline takes 4 * columns bytes; each new-style RLE scanline
        takes a 4-byte header plus four planes of at least 2 bytes per 127
        samples (strictly smaller than 4 * columns whenever RLE is enabled).
      */
      if (GetBlobRemainingSize(image,&available) != MagickFalse)
        {
          MagickSizeType
            min_row_bytes;

          min_row_bytes=image->compression == RLECompression ?
            (MagickSizeType) 4+8*((((MagickSizeType) image->columns-1)/127)+1) :
            (MagickSizeType) 4*image->columns;
          if ((MagickSizeType) image->rows > (available/min_row_bytes))
            ThrowReaderException(CorruptImageError,"InsufficientImageDataInFile");
        }
    }
    status=SetImageExtent(image,image->columns,image->rows,exception);
    if (status == MagickFalse)
      return(DestroyImageList(image));
  }
  /*
    Read RGBE (red+green+blue+exponent) pixels.
  */
  pixels=(unsigned char *) AcquireQuantumMemory(image->columns,4*sizeof(*pixels));
  if (pixels == (unsigned char *) NULL)
    ThrowReaderException(ResourceLimitError,"MemoryAllocationFailed");
  (void) memset(pixels,0,4*image->columns*sizeof(*pixels));
  for (y=0; y < (ssize_t) image->rows; y++)
  {
    ssize_t
      count;

    if (image->compression != RLECompression)
      {
        count=ReadBlob(image,4*image->columns*sizeof(*pixels),pixels);
        if (count != (ssize_t) (4*image->columns*sizeof(*pixels)))
          break;
      }
    else
      {
        count=ReadBlob(image,4*sizeof(*pixel),pixel);
        if (count != (ssize_t) (4*sizeof(*pixel)))
          break;
        if ((pixel[0] != 2) || (pixel[1] != 2) ||
            ((size_t) ((((size_t) pixel[2]) << 8) | pixel[3]) !=
             image->columns))
          {
            /*
              Not a new-style RLE scanline header: the data is stored flat.
            */
            (void) memcpy(pixels,pixel,4*sizeof(*pixel));
            count=ReadBlob(image,4*(image->columns-1)*sizeof(*pixels),
              pixels+4);
            if (count != (ssize_t) (4*(image->columns-1)*sizeof(*pixels)))
              break;
            image->compression=NoCompression;
          }
        else
          if (HDRReadRunlengthPixels(image,pixels) == MagickFalse)
            {
              pixels=(unsigned char *) RelinquishMagickMemory(pixels);
              ThrowReaderException(CorruptImageError,"UnableToReadImageData");
            }
      }
    q=QueueAuthenticPixels(image,0,y,image->columns,1,exception);
    if (q == (Quantum *) NULL)
      {
        status=MagickFalse;
        break;
      }
    i=0;
    for (x=0; x < (ssize_t) image->columns; x++)
    {
      if (image->compression == RLECompression)
        {
          pixel[0]=pixels[x];
          pixel[1]=pixels[x+(ssize_t) image->columns];
          pixel[2]=pixels[x+2*(ssize_t) image->columns];
          pixel[3]=pixels[x+3*(ssize_t) image->columns];
        }
      else
        {
          pixel[0]=pixels[i++];
          pixel[1]=pixels[i++];
          pixel[2]=pixels[i++];
          pixel[3]=pixels[i++];
        }
      SetPixelRed(image,0,q);
      SetPixelGreen(image,0,q);
      SetPixelBlue(image,0,q);
      if (pixel[3] != 0)
        {
          scale=pow(2.0,pixel[3]-(128.0+8.0));
          SetPixelRed(image,ClampToQuantum((double) QuantumRange*scale*
            (double) pixel[0]),q);
          SetPixelGreen(image,ClampToQuantum((double) QuantumRange*scale*
            (double) pixel[1]),q);
          SetPixelBlue(image,ClampToQuantum((double) QuantumRange*scale*
            (double) pixel[2]),q);
        }
      q+=(ptrdiff_t) GetPixelChannels(image);
    }
    if (SyncAuthenticPixels(image,exception) == MagickFalse)
      {
        status=MagickFalse;
        break;
      }
    status=SetImageProgress(image,LoadImageTag,(MagickOffsetType) y,
      image->rows);
    if (status == MagickFalse)
      break;
  }
  pixels=(unsigned char *) RelinquishMagickMemory(pixels);
  if ((status != MagickFalse) && (y < (ssize_t) image->rows))
    {
      /*
        A short read leaves the remaining rows uninitialized.  Do not rely on
        EOFBlob(), it does not detect the end of the standard input.
      */
      ThrowFileException(exception,CorruptImageError,"UnexpectedEndOfFile",
        image->filename);
      status=MagickFalse;
    }
  if ((orientation != TopLeftOrientation) && (status != MagickFalse))
    {
      Image
        *orient_image;

      orient_image=AutoOrientImage(image,orientation,exception);
      if (orient_image == (Image *) NULL)
        status=MagickFalse;
      else
        {
          DuplicateBlob(orient_image,image);
          ReplaceImageInList(&image,orient_image);
        }
    }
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
%   R e g i s t e r H D R I m a g e                                           %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  RegisterHDRImage() adds attributes for the Radiance RGBE image format to the
%  list of supported formats.  The attributes include the image format tag, a
%  method to read and/or write the format, whether the format supports the
%  saving of more than one frame to the same file or blob, whether the format
%  supports native in-memory I/O, and a brief description of the format.
%
%  The format of the RegisterHDRImage method is:
%
%      size_t RegisterHDRImage(void)
%
*/
ModuleExport size_t RegisterHDRImage(void)
{
  MagickInfo
    *entry;

  entry=AcquireMagickInfo("HDR","HDR","Radiance RGBE image format");
  entry->decoder=(DecodeImageHandler *) ReadHDRImage;
  entry->encoder=(EncodeImageHandler *) WriteHDRImage;
  entry->magick=(IsImageFormatHandler *) IsHDR;
  (void) RegisterMagickInfo(entry);
  return(MagickImageCoderSignature);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   U n r e g i s t e r H D R I m a g e                                       %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  UnregisterHDRImage() removes format registrations made by the
%  HDR module from the list of supported formats.
%
%  The format of the UnregisterHDRImage method is:
%
%      UnregisterHDRImage(void)
%
*/
ModuleExport void UnregisterHDRImage(void)
{
  (void) UnregisterMagickInfo("HDR");
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   W r i t e H D R I m a g e                                                 %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  WriteHDRImage() writes an image in the Radiance RGBE image format.
%
%  The format of the WriteHDRImage method is:
%
%      MagickBooleanType WriteHDRImage(const ImageInfo *image_info,
%        Image *image,ExceptionInfo *exception)
%
%  A description of each parameter follows.
%
%    o image_info: the image info.
%
%    o image:  The image.
%
*/

static MagickBooleanType HDRReadRunlengthPixels(Image *image,
  unsigned char *pixels)
{
  ssize_t
    count,
    i;

  unsigned char
    *end,
    *p,
    pixel[2];

  /*
    Decode one new-style RLE scanline: four planes (R,G,B,E), each exactly
    image->columns bytes long.  Any malformed run is an error rather than
    silently misaligning the remaining planes.
  */
  p=pixels;
  for (i=0; i < 4; i++)
  {
    end=pixels+(i+1)*(ssize_t) image->columns;
    while (p < end)
    {
      if (ReadBlob(image,2*sizeof(*pixel),pixel) != (ssize_t) (2*sizeof(*pixel)))
        return(MagickFalse);
      if (pixel[0] > 128)
        {
          count=(ssize_t) pixel[0]-128;
          if (count > (ssize_t) (end-p))
            return(MagickFalse);
          while (count-- > 0)
            *p++=pixel[1];
        }
      else
        {
          count=(ssize_t) pixel[0];
          if ((count == 0) || (count > (ssize_t) (end-p)))
            return(MagickFalse);
          *p++=pixel[1];
          if (--count > 0)
            {
              if (ReadBlob(image,(size_t) count*sizeof(*p),p) != count)
                return(MagickFalse);
              p+=count;
            }
        }
    }
  }
  return(MagickTrue);
}

static MagickBooleanType HDRWriteRunlengthPixels(Image *image,
  const unsigned char *pixels)
{
#define MinimumRunlength 4
#define MaximumRunlength 127
#define MaximumLiteral 128

  size_t
    beg,
    count,
    i,
    p,
    run;

  unsigned char
    pixel[2];

  /*
    Encode one plane of a scanline.  Runs of MinimumRunlength or more equal
    bytes are written as (128+length,value); everything else is written as
    literals (length,bytes...).
  */
  p=0;
  while (p < image->columns)
  {
    /*
      Find the next run that is long enough to be worth encoding.
    */
    run=1;
    for (beg=p; beg < image->columns; beg+=run)
    {
      for (run=1; ((beg+run) < image->columns) && (run < MaximumRunlength) &&
           (pixels[beg+run] == pixels[beg]); run++) ;
      if (run >= MinimumRunlength)
        break;
    }
    if (run < MinimumRunlength)
      run=0;
    /*
      A short run (2 or 3 bytes) filling the gap before the long run is
      cheaper as a run than as a literal.
    */
    if (((beg-p) > 1) && ((beg-p) < MinimumRunlength))
      {
        for (i=p+1; i < beg; i++)
          if (pixels[i] != pixels[p])
            break;
        if (i == beg)
          {
            pixel[0]=(unsigned char) (128+(beg-p));
            pixel[1]=pixels[p];
            if (WriteBlob(image,2*sizeof(*pixel),pixel) !=
                (ssize_t) (2*sizeof(*pixel)))
              return(MagickFalse);
            p=beg;
          }
      }
    /*
      Literal bytes up to the start of the long run.
    */
    while (p < beg)
    {
      count=beg-p;
      if (count > MaximumLiteral)
        count=MaximumLiteral;
      pixel[0]=(unsigned char) count;
      if (WriteBlob(image,sizeof(*pixel),pixel) != (ssize_t) sizeof(*pixel))
        return(MagickFalse);
      if (WriteBlob(image,count*sizeof(*pixel),pixels+p) != (ssize_t) count)
        return(MagickFalse);
      p+=count;
    }
    if (run >= MinimumRunlength)
      {
        pixel[0]=(unsigned char) (128+run);
        pixel[1]=pixels[beg];
        if (WriteBlob(image,2*sizeof(*pixel),pixel) !=
            (ssize_t) (2*sizeof(*pixel)))
          return(MagickFalse);
        p=beg+run;
      }
  }
  return(MagickTrue);
}

static MagickBooleanType WriteHDRImage(const ImageInfo *image_info,Image *image,
  ExceptionInfo *exception)
{
  char
    header[MagickPathExtent];

  const char
    *property;

  MagickBooleanType
    status;

  const Quantum
    *p;

  ssize_t
    i,
    x;

  size_t
    length;

  ssize_t
    count,
    y;

  unsigned char
    pixel[4],
    *pixels;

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
  if ((IsRGBColorspace(image->colorspace) == MagickFalse) &&
      (TransformImageColorspace(image,RGBColorspace,exception) == MagickFalse))
    {
      (void) CloseBlob(image);
      return(MagickFalse);
    }
  /*
    Write header.
  */
  (void) memset(header,' ',MagickPathExtent);
  length=CopyMagickString(header,"#?RADIANCE\n",MagickPathExtent);
  (void) WriteBlob(image,length,(unsigned char *) header);
  property=GetImageProperty(image,"comment",exception);
  if ((property != (const char *) NULL) &&
      (strchr(property,'\n') == (char *) NULL))
    {
      count=FormatLocaleString(header,MagickPathExtent,"#%.*s\n",
        MagickPathExtent-3,property);
      (void) WriteBlob(image,(size_t) count,(unsigned char *) header);
    }
  property=GetImageProperty(image,"hdr:exposure",exception);
  if (property != (const char *) NULL)
    {
      count=FormatLocaleString(header,MagickPathExtent,"EXPOSURE=%g\n",
        StringToDouble(property,(char **) NULL));
      (void) WriteBlob(image,(size_t) count,(unsigned char *) header);
    }
  if (image->gamma != 0.0)
    {
      count=FormatLocaleString(header,MagickPathExtent,"GAMMA=%g\n",
        image->gamma);
      (void) WriteBlob(image,(size_t) count,(unsigned char *) header);
    }
  count=FormatLocaleString(header,MagickPathExtent,
    "PRIMARIES=%g %g %g %g %g %g %g %g\n",
    image->chromaticity.red_primary.x,image->chromaticity.red_primary.y,
    image->chromaticity.green_primary.x,image->chromaticity.green_primary.y,
    image->chromaticity.blue_primary.x,image->chromaticity.blue_primary.y,
    image->chromaticity.white_point.x,image->chromaticity.white_point.y);
  (void) WriteBlob(image,(size_t) count,(unsigned char *) header);
  length=CopyMagickString(header,"FORMAT=32-bit_rle_rgbe\n\n",MagickPathExtent);
  (void) WriteBlob(image,length,(unsigned char *) header);
  count=FormatLocaleString(header,MagickPathExtent,"-Y %.17g +X %.17g\n",
    (double) image->rows,(double) image->columns);
  (void) WriteBlob(image,(size_t) count,(unsigned char *) header);
  /*
    Write HDR pixels.
  */
  pixels=(unsigned char *) AcquireQuantumMemory(image->columns+128,4*
    sizeof(*pixels));
  if (pixels == (unsigned char *) NULL)
    ThrowWriterException(ResourceLimitError,"MemoryAllocationFailed");
  (void) memset(pixels,0,4*(image->columns+128)*sizeof(*pixels));
  for (y=0; y < (ssize_t) image->rows; y++)
  {
    p=GetVirtualPixels(image,0,y,image->columns,1,exception);
    if (p == (const Quantum *) NULL)
      {
        status=MagickFalse;
        break;
      }
    if (HDRIsRunlengthEncoded(image->columns))
      {
        pixel[0]=2;
        pixel[1]=2;
        pixel[2]=(unsigned char) (image->columns >> 8);
        pixel[3]=(unsigned char) (image->columns & 0xff);
        count=WriteBlob(image,4*sizeof(*pixel),pixel);
        if (count != (ssize_t) (4*sizeof(*pixel)))
          {
            status=MagickFalse;
            break;
          }
      }
    i=0;
    for (x=0; x < (ssize_t) image->columns; x++)
    {
      double
        maximum;

      pixel[0]=0;
      pixel[1]=0;
      pixel[2]=0;
      pixel[3]=0;
      maximum=QuantumScale*(double) GetPixelRed(image,p);
      if ((QuantumScale*(double) GetPixelGreen(image,p)) > maximum)
        maximum=QuantumScale*(double) GetPixelGreen(image,p);
      if ((QuantumScale*(double) GetPixelBlue(image,p)) > maximum)
        maximum=QuantumScale*(double) GetPixelBlue(image,p);
      if (maximum > MagickEpsilon)
        {
          double
            scale;

          int
            exponent;

          scale=frexp(maximum,&exponent)*256.0/maximum;
          if (GetPixelRed(image,p) > 0)
            pixel[0]=(unsigned char) (scale*QuantumScale*(double)
              GetPixelRed(image,p));
          if (GetPixelGreen(image,p) > 0)
            pixel[1]=(unsigned char) (scale*QuantumScale*
              (double) GetPixelGreen(image,p));
          if (GetPixelBlue(image,p) > 0)
            pixel[2]=(unsigned char) (scale*QuantumScale*(double)
              GetPixelBlue(image,p));
          pixel[3]=(unsigned char) (exponent+128);
        }
      if (HDRIsRunlengthEncoded(image->columns))
        {
          pixels[x]=pixel[0];
          pixels[x+(ssize_t) image->columns]=pixel[1];
          pixels[x+2*(ssize_t) image->columns]=pixel[2];
          pixels[x+3*(ssize_t) image->columns]=pixel[3];
        }
      else
        {
          pixels[i++]=pixel[0];
          pixels[i++]=pixel[1];
          pixels[i++]=pixel[2];
          pixels[i++]=pixel[3];
        }
      p+=(ptrdiff_t) GetPixelChannels(image);
    }
    if (HDRIsRunlengthEncoded(image->columns))
      {
        for (i=0; i < 4; i++)
        {
          status=HDRWriteRunlengthPixels(image,
            &pixels[i*(ssize_t) image->columns]);
          if (status == MagickFalse)
            break;
        }
      }
    else
      {
        count=WriteBlob(image,4*image->columns*sizeof(*pixels),pixels);
        if (count != (ssize_t) (4*image->columns*sizeof(*pixels)))
          {
            status=MagickFalse;
            break;
          }
      }
    if (status == MagickFalse)
      break;
    status=SetImageProgress(image,SaveImageTag,(MagickOffsetType) y,
      image->rows);
    if (status == MagickFalse)
      break;
  }
  pixels=(unsigned char *) RelinquishMagickMemory(pixels);
  if (CloseBlob(image) == MagickFalse)
    status=MagickFalse;
  return(status);
}
