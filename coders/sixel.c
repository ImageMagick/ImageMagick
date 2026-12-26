/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%                     SSSSS  IIIII  X   X  EEEEE  L                           %
%                     SS       I     X X   E      L                           %
%                      SSS     I      X    EEE    L                           %
%                        SS    I     X X   E      L                           %
%                     SSSSS  IIIII  X   X  EEEEE  LLLLL                       %
%                                                                             %
%                                                                             %
%                        Read/Write DEC SIXEL Format                          %
%                                                                             %
%                              Software Design                                %
%                               Hayaki Saito                                  %
%                              September 2014                                 %
%                    Based on kmiya's sixel (2014-03-28)                      %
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
#include "MagickCore/color.h"
#include "MagickCore/color-private.h"
#include "MagickCore/colormap.h"
#include "MagickCore/colormap-private.h"
#include "MagickCore/colorspace.h"
#include "MagickCore/colorspace-private.h"
#include "MagickCore/exception.h"
#include "MagickCore/exception-private.h"
#include "MagickCore/geometry.h"
#include "MagickCore/image.h"
#include "MagickCore/image-private.h"
#include "MagickCore/list.h"
#include "MagickCore/locale_.h"
#include "MagickCore/magick.h"
#include "MagickCore/memory_.h"
#include "MagickCore/monitor.h"
#include "MagickCore/monitor-private.h"
#include "MagickCore/pixel-accessor.h"
#include "MagickCore/quantize.h"
#include "MagickCore/quantum-private.h"
#include "MagickCore/resize.h"
#include "MagickCore/resource_.h"
#include "MagickCore/splay-tree.h"
#include "MagickCore/static.h"
#include "MagickCore/string_.h"
#include "MagickCore/thread-private.h"
#include "MagickCore/module.h"
#include "MagickCore/threshold.h"
#include "MagickCore/utility.h"

/*
  Definitions
*/
#define SIXEL_PALETTE_MAX 1024
#define SIXEL_OUTPUT_PACKET_SIZE 1024
#define SIXEL_UNSET ((sixel_pixel_t) 0xffff) /* pixel never drawn */
#define SIXEL_INITIAL_EXTENT 512
#define SIXEL_MIN_EXTENT_LIMIT 4096

/*
  Macros
*/
#define SIXEL_RGB(r, g, b) ((int) (((ssize_t) ((r) & 0xff) << 16) + (((g) & 0xff) << 8) +  ((b) & 0xff)))
#define SIXEL_PALVAL(n,a,m) ((int) (((ssize_t) (n) * (a) + ((m) / 2)) / (m)))
#define SIXEL_XRGB(r,g,b) SIXEL_RGB(SIXEL_PALVAL(r, 255, 100), SIXEL_PALVAL(g, 255, 100), SIXEL_PALVAL(b, 255, 100))

typedef unsigned short sixel_pixel_t;

/*
  Structure declarations.
*/
typedef struct sixel_node {
  int
    color,
    left,
    right;

  sixel_pixel_t
    *map;

  struct sixel_node
    *next;
} sixel_node_t;

typedef struct sixel_output {
  Image
    *image;

  int
    active_palette,
    pos,
    save_count,
    save_pixel;

  sixel_node_t
    *node_free,
    *node_top;

  unsigned char
    buffer[MagickMax(SIXEL_OUTPUT_PACKET_SIZE*2,MagickPathExtent)],
    has_8bit_control; /* 0: 7bit terminal, 1: 8bit terminal */
} sixel_output_t;

static int const sixel_default_color_table[] = {
  SIXEL_XRGB(0,  0,  0),   /*  0 Black    */
  SIXEL_XRGB(20, 20, 80),  /*  1 Blue     */
  SIXEL_XRGB(80, 13, 13),  /*  2 Red      */
  SIXEL_XRGB(20, 80, 20),  /*  3 Green    */
  SIXEL_XRGB(80, 20, 80),  /*  4 Magenta  */
  SIXEL_XRGB(20, 80, 80),  /*  5 Cyan     */
  SIXEL_XRGB(80, 80, 20),  /*  6 Yellow   */
  SIXEL_XRGB(53, 53, 53),  /*  7 Gray 50% */
  SIXEL_XRGB(26, 26, 26),  /*  8 Gray 25% */
  SIXEL_XRGB(33, 33, 60),  /*  9 Blue*    */
  SIXEL_XRGB(60, 26, 26),  /* 10 Red*     */
  SIXEL_XRGB(33, 60, 33),  /* 11 Green*   */
  SIXEL_XRGB(60, 33, 60),  /* 12 Magenta* */
  SIXEL_XRGB(33, 60, 60),  /* 13 Cyan*    */
  SIXEL_XRGB(60, 60, 33),  /* 14 Yellow*  */
  SIXEL_XRGB(80, 80, 80),  /* 15 Gray 75% */
};

/*
  Forward declarations.
*/
static MagickBooleanType
  WriteSIXELImage(const ImageInfo *,Image *,ExceptionInfo *);

static int hue_to_rgb(int n1,int n2,int hue)
{
  const int
    HLSMAX=100;

  if (hue < 0)
    hue += HLSMAX;
  if (hue > HLSMAX)
    hue -= HLSMAX;
  if (hue < (HLSMAX/6))
    return(n1 + (((ssize_t) (n2-n1)*hue+(HLSMAX/12))/(HLSMAX/6)));
  if (hue < (HLSMAX/2))
    return(n2);
  if (hue < ((HLSMAX*2)/3))
    return(n1+(((ssize_t) (n2-n1)*(((HLSMAX*2)/3)-hue)+(HLSMAX/12))/(HLSMAX/6)));
  return(n1);
}

static int hls_to_rgb(int hue, int lum, int sat)
{
  const int
    HLSMAX = 100,
    RGBMAX = 255;

  int
    b,
    g,
    magic1,
    magic2,
    r;

  if (sat == 0)
    r=g=b=(lum*(ssize_t) RGBMAX)/HLSMAX;
  else
    {
      if (lum <= (HLSMAX / 2))
        magic2=(int) (((ssize_t) lum*((ssize_t) HLSMAX+sat)+(HLSMAX/2))/HLSMAX);
      else
        magic2=(int) (lum+sat-(((ssize_t) lum*sat)+(HLSMAX/2))/HLSMAX);
      magic1=(int) (2*(ssize_t) lum-magic2);
      b=(hue_to_rgb(magic1,magic2,(ssize_t) hue+(HLSMAX/3))*(ssize_t) RGBMAX+
        (HLSMAX/2))/HLSMAX;
      r=(hue_to_rgb(magic1,magic2,hue)*(ssize_t) RGBMAX+(ssize_t) (HLSMAX/2))/
        HLSMAX;
      g=(hue_to_rgb(magic1,magic2,(ssize_t) hue-(HLSMAX/3))*(ssize_t) RGBMAX+
        (HLSMAX/2))/HLSMAX;
    }
  return(SIXEL_RGB(r,g,b));
}

static unsigned char *get_params(unsigned char *p,int *param,int *len)
{
  int
    n;

  *len=0;
  while (*p != '\0')
  {
    while ((*p == ' ') || (*p == '\t'))
      p++;
    if (isdigit((int) ((unsigned char) *p)))
      {
        for (n=0; isdigit((int) ((unsigned char) *p)); p++)
        {
          int
            digit;

          digit=(int) (*p-'0');
          if (n > ((INT_MAX-digit)/10))
            n=INT_MAX;  /* saturate, but keep consuming the digits */
          else
            n=n*10+digit;
        }
        if (*len < 10)
          param[(*len)++]=n;
        while ((*p == ' ') || (*p == '\t'))
          p++;
        if (*p == ';')
          p++;
      }
    else if (*p == ';')
      {
        if (*len < 10)
          param[(*len)++]=0;
        p++;
      }
    else
      break;
  }
  return(p);
}

/*
  Grow the working canvas so it is at least need_width x need_height.  When
  exact is false each dimension doubles until it fits.  The old canvas is
  always released on failure so the caller only has to return.
*/
static MagickBooleanType sixel_grow_canvas(Image *image,
  sixel_pixel_t **canvas,ssize_t *width,ssize_t *height,
  const ssize_t need_width,const ssize_t need_height,
  const MagickBooleanType exact,ExceptionInfo *exception)
{
  MagickSizeType
    guard,
    limit_height,
    limit_width;

  size_t
    extent;

  sixel_pixel_t
    *buffer;

  ssize_t
    i,
    new_height,
    new_width,
    y;

  /*
    A tiny file must not be able to request an enormous canvas.  Run-length
    encoding legitimately expands data, so allow a generous floor.
  */
  guard=(MagickSizeType) MagickMax(GetBlobSize(image),
    (MagickSizeType) SIXEL_MIN_EXTENT_LIMIT);
  if (((MagickSizeType) need_width > guard) ||
      ((MagickSizeType) need_height > guard))
    {
      *canvas=(sixel_pixel_t *) RelinquishMagickMemory(*canvas);
      (void) ThrowMagickException(exception,GetMagickModule(),CorruptImageError,
        "InsufficientImageDataInFile","`%s'",image->filename);
      return(MagickFalse);
    }
  limit_width=GetMagickResourceLimit(WidthResource);
  limit_height=GetMagickResourceLimit(HeightResource);
  new_width=(*width);
  new_height=(*height);
  if (need_width > new_width)
    {
      if (exact != MagickFalse)
        new_width=need_width;
      else
        while (new_width < need_width)
          new_width*=2;
      if ((MagickSizeType) new_width > limit_width)
        new_width=need_width;
    }
  if (need_height > new_height)
    {
      if (exact != MagickFalse)
        new_height=need_height;
      else
        while (new_height < need_height)
          new_height*=2;
      if ((MagickSizeType) new_height > limit_height)
        new_height=need_height;
    }
  if (((MagickSizeType) new_width > limit_width) ||
      ((MagickSizeType) new_height > limit_height))
    {
      *canvas=(sixel_pixel_t *) RelinquishMagickMemory(*canvas);
      (void) ThrowMagickException(exception,GetMagickModule(),ImageError,
        "WidthOrHeightExceedsLimit","`%s'",image->filename);
      return(MagickFalse);
    }
  if (HeapOverflowSanityCheckGetSize((size_t) new_width,(size_t) new_height,
        &extent) != MagickFalse)
    {
      *canvas=(sixel_pixel_t *) RelinquishMagickMemory(*canvas);
      (void) ThrowMagickException(exception,GetMagickModule(),
        ResourceLimitError,"MemoryAllocationFailed","`%s'",image->filename);
      return(MagickFalse);
    }
  buffer=(sixel_pixel_t *) AcquireQuantumMemory(extent,sizeof(*buffer));
  if (buffer == (sixel_pixel_t *) NULL)
    {
      *canvas=(sixel_pixel_t *) RelinquishMagickMemory(*canvas);
      (void) ThrowMagickException(exception,GetMagickModule(),
        ResourceLimitError,"MemoryAllocationFailed","`%s'",image->filename);
      return(MagickFalse);
    }
  for (i=0; i < (ssize_t) extent; i++)
    buffer[i]=SIXEL_UNSET;
  for (y=0; y < (*height); y++)
    (void) memcpy(buffer+new_width*y,(*canvas)+(*width)*y,(size_t) (*width)*
      sizeof(*buffer));
  *canvas=(sixel_pixel_t *) RelinquishMagickMemory(*canvas);
  *canvas=buffer;
  *width=new_width;
  *height=new_height;
  return(MagickTrue);
}

/* convert sixel data into indexed pixel bytes and palette data */
static MagickBooleanType sixel_decode(Image *image,unsigned char *p,
  sixel_pixel_t **pixels,size_t *pwidth,size_t *pheight,
  unsigned char **palette,size_t *ncolors,ExceptionInfo *exception)
{
  int
    b,
    c,
    color_index,
    g,
    max_color_index,
    n,
    param[10],
    r,
    repeat_count,
    sixel_palet[SIXEL_PALETTE_MAX],
    sixel_vertical_mask;

  MagickBooleanType
    has_transparent,
    transparent_background;

  size_t
    extent;

  sixel_pixel_t
    *dmbuf,
    *imbuf;

  ssize_t
    attributed_ph,
    attributed_pv,
    dmsx,
    dmsy,
    i,
    imsx,
    imsy,
    max_x,
    max_y,
    offset,
    position_x,
    position_y,
    transparent_index,
    x,
    y;

  position_x=position_y=0;
  max_x=max_y=0;
  attributed_ph=attributed_pv=0;
  repeat_count=1;
  color_index=0;
  max_color_index=2;
  transparent_background=MagickFalse;
  has_transparent=MagickFalse;
  memset(param,0,sizeof(param));
  imsx=SIXEL_INITIAL_EXTENT;
  imsy=SIXEL_INITIAL_EXTENT;
  imbuf=(sixel_pixel_t *) AcquireQuantumMemory((size_t) imsx,(size_t) imsy*
    sizeof(*imbuf));
  if (imbuf == (sixel_pixel_t *) NULL)
    {
      (void) ThrowMagickException(exception,GetMagickModule(),
        ResourceLimitError,"MemoryAllocationFailed","`%s'",image->filename);
      return(MagickFalse);
    }
  for (i=0; i < (imsx*imsy); i++)
    imbuf[i]=SIXEL_UNSET;
  for (n=0; n < 16; n++)
    sixel_palet[n]=sixel_default_color_table[n];
  /* colors 16-231 are a 6x6x6 color cube */
  for (r=0; r < 6; r++)
    for (g=0; g < 6; g++)
      for (b=0; b < 6; b++)
        sixel_palet[n++]=SIXEL_RGB(r*51,g*51,b*51);
  /* colors 232-255 are a grayscale ramp */
  for (i=0; i < 24; i++)
    sixel_palet[n++]=SIXEL_RGB(i*11,i*11,i*11);
  for (; n < SIXEL_PALETTE_MAX; n++)
    sixel_palet[n]=SIXEL_RGB(255,255,255);
  while (*p != '\0')
  {
    if (((p[0] == '\033') && (p[1] == 'P')) || (*p == 0x90))
      {
        /* DCS P1 ; P2 ; P3 q -- P2 == 1 means undrawn pixels are transparent */
        if (*p == '\033')
          p++;
        p=get_params(p+1,param,&n);
        if (*p == 'q')
          {
            p++;
            transparent_background=((n > 1) && (param[1] == 1)) ? MagickTrue :
              MagickFalse;
          }
      }
    else if (((p[0] == '\033') && (p[1] == '\\')) || (*p == 0x9C))
      break;
    else if (*p == '"')
      {
        /* DECGRA Set Raster Attributes " Pan; Pad; Ph; Pv */
        p=get_params(p+1,param,&n);
        if ((n > 2) && (param[2] > 0))
          attributed_ph=(ssize_t) (param[2] & 0xffff);
        if ((n > 3) && (param[3] > 0))
          attributed_pv=(ssize_t) (param[3] & 0xffff);
        if ((imsx < attributed_ph) || (imsy < attributed_pv))
          if (sixel_grow_canvas(image,&imbuf,&imsx,&imsy,attributed_ph,
                attributed_pv,MagickTrue,exception) == MagickFalse)
            return(MagickFalse);
      }
    else if (*p == '!')
      {
        /* DECGRI Graphics Repeat Introducer ! Pn Ch */
        p=get_params(p+1,param,&n);
        if ((n > 0) && (param[0] > 0))
          repeat_count=param[0];
      }
    else if (*p == '#')
      {
        /* DECGCI Graphics Color Introducer # Pc; Pu; Px; Py; Pz */
        p=get_params(p+1,param,&n);
        if (n > 0)
          {
            color_index=param[0];
            if (color_index >= SIXEL_PALETTE_MAX)
              color_index=SIXEL_PALETTE_MAX-1;
          }
        if (n > 4)
          {
            if (param[1] == 1)
              {
                /* HLS */
                if (param[2] > 360)
                  param[2]=360;
                if (param[3] > 100)
                  param[3]=100;
                if (param[4] > 100)
                  param[4]=100;
                sixel_palet[color_index]=hls_to_rgb((int) ((ssize_t) param[2]*
                  100/360),param[3],param[4]);
              }
            else if (param[1] == 2)
              {
                /* RGB, each component in percent */
                if (param[2] > 100)
                  param[2]=100;
                if (param[3] > 100)
                  param[3]=100;
                if (param[4] > 100)
                  param[4]=100;
                sixel_palet[color_index]=SIXEL_XRGB(param[2],param[3],
                  param[4]);
              }
          }
      }
    else if (*p == '$')
      {
        /* DECGCR Graphics Carriage Return */
        p++;
        position_x=0;
        repeat_count=1;
      }
    else if (*p == '-')
      {
        /* DECGNL Graphics Next Line */
        p++;
        position_x=0;
        position_y+=6;
        repeat_count=1;
      }
    else if ((*p >= '?') && (*p <= '\177'))
      {
        if ((imsx < (position_x+repeat_count)) || (imsy < (position_y+6)))
          if (sixel_grow_canvas(image,&imbuf,&imsx,&imsy,
                position_x+repeat_count,position_y+6,MagickFalse,
                exception) == MagickFalse)
            return(MagickFalse);
        if (color_index > max_color_index)
          max_color_index=color_index;
        if ((b=*(p++)-'?') == 0)
          position_x+=repeat_count;
        else
          {
            sixel_vertical_mask=0x01;
            if (repeat_count <= 1)
              {
                for (i=0; i < 6; i++)
                {
                  if ((b & sixel_vertical_mask) != 0)
                    {
                      offset=imsx*(position_y+i)+position_x;
                      if ((offset < 0) || (offset >= (imsx*imsy)))
                        {
                          imbuf=(sixel_pixel_t *) RelinquishMagickMemory(imbuf);
                          return(MagickFalse);
                        }
                      imbuf[offset]=(sixel_pixel_t) color_index;
                      if (max_x < position_x)
                        max_x=position_x;
                      if (max_y < (position_y+i))
                        max_y=position_y+i;
                    }
                  sixel_vertical_mask <<= 1;
                }
                position_x++;
              }
            else  /* repeat_count > 1 */
              {
                for (i=0; i < 6; i++)
                {
                  if ((b & sixel_vertical_mask) != 0)
                    {
                      c=sixel_vertical_mask << 1;
                      for (n=1; (i+n) < 6; n++)
                      {
                        if ((b & c) == 0)
                          break;
                        c <<= 1;
                      }
                      for (y=position_y+i; y < (position_y+i+n); ++y)
                      {
                        offset=imsx*y+position_x;
                        if ((offset < 0) || ((offset+repeat_count) > (imsx*imsy)))
                          {
                            imbuf=(sixel_pixel_t *)
                              RelinquishMagickMemory(imbuf);
                            return(MagickFalse);
                          }
                        for (x=0; x < repeat_count; x++)
                          imbuf[offset+x]=(sixel_pixel_t) color_index;
                      }
                      if (max_x < (position_x+repeat_count-1))
                        max_x=position_x+repeat_count-1;
                      if (max_y < (position_y+i+n-1))
                        max_y=position_y+i+n-1;
                      i+=(n-1);
                      sixel_vertical_mask <<= (n-1);
                    }
                  sixel_vertical_mask <<= 1;
                }
                position_x+=repeat_count;
              }
          }
        repeat_count=1;
      }
    else
      p++;
  }
  if (++max_x < attributed_ph)
    max_x=attributed_ph;
  if (++max_y < attributed_pv)
    max_y=attributed_pv;
  if ((imsx > max_x) || (imsy > max_y))
    {
      /*
        Crop the canvas to the extent of the image.
      */
      dmsx=max_x;
      dmsy=max_y;
      if (HeapOverflowSanityCheckGetSize((size_t) dmsx,(size_t) dmsy,
            &extent) != MagickFalse)
        {
          imbuf=(sixel_pixel_t *) RelinquishMagickMemory(imbuf);
          (void) ThrowMagickException(exception,GetMagickModule(),
            ResourceLimitError,"MemoryAllocationFailed","`%s'",image->filename);
          return(MagickFalse);
        }
      dmbuf=(sixel_pixel_t *) AcquireQuantumMemory(extent,sizeof(*dmbuf));
      if (dmbuf == (sixel_pixel_t *) NULL)
        {
          imbuf=(sixel_pixel_t *) RelinquishMagickMemory(imbuf);
          (void) ThrowMagickException(exception,GetMagickModule(),
            ResourceLimitError,"MemoryAllocationFailed","`%s'",image->filename);
          return(MagickFalse);
        }
      for (y=0; y < dmsy; ++y)
        (void) memcpy(dmbuf+dmsx*y,imbuf+imsx*y,(size_t) dmsx*sizeof(*dmbuf));
      imbuf=(sixel_pixel_t *) RelinquishMagickMemory(imbuf);
      imsx=dmsx;
      imsy=dmsy;
      imbuf=dmbuf;
    }
  /*
    Resolve pixels that were never drawn.  With P2 == 1 they are transparent
    and get an extra palette entry; otherwise they take the background color.
  */
  transparent_index=(ssize_t) max_color_index+1;
  for (i=0; i < (imsx*imsy); i++)
    if (imbuf[i] == SIXEL_UNSET)
      {
        if (transparent_background != MagickFalse)
          {
            imbuf[i]=(sixel_pixel_t) transparent_index;
            has_transparent=MagickTrue;
          }
        else
          imbuf[i]=0;
      }
  *pixels=imbuf;
  *pwidth=(size_t) imsx;
  *pheight=(size_t) imsy;
  *ncolors=(size_t) max_color_index+1+(has_transparent != MagickFalse ? 1 : 0);
  *palette=(unsigned char *) AcquireQuantumMemory(*ncolors,4);
  if (*palette == (unsigned char *) NULL)
    {
      (void) ThrowMagickException(exception,GetMagickModule(),
        ResourceLimitError,"MemoryAllocationFailed","`%s'",image->filename);
      return(MagickFalse);
    }
  for (i=0; i < (ssize_t) *ncolors; ++i)
  {
    if ((has_transparent != MagickFalse) && (i == transparent_index))
      {
        (*palette)[i*4+0]=0;
        (*palette)[i*4+1]=0;
        (*palette)[i*4+2]=0;
        (*palette)[i*4+3]=0x00;  /* transparent entry */
        continue;
      }
    (*palette)[i*4+0]=(unsigned char) ((sixel_palet[i] >> 16) & 0xff);
    (*palette)[i*4+1]=(unsigned char) ((sixel_palet[i] >> 8) & 0xff);
    (*palette)[i*4+2]=(unsigned char) (sixel_palet[i] & 0xff);
    (*palette)[i*4+3]=0xff;
  }
  return(MagickTrue);
}

static sixel_output_t *sixel_output_create(Image *image)
{
  sixel_output_t
    *output;

  output=(sixel_output_t *) AcquireMagickMemory(sizeof(sixel_output_t));
  if (output == (sixel_output_t *) NULL)
    return((sixel_output_t *) NULL);
  output->has_8bit_control=0;
  output->save_pixel=0;
  output->save_count=0;
  output->active_palette=(-1);
  output->node_top=(sixel_node_t *) NULL;
  output->node_free=(sixel_node_t *) NULL;
  output->image=image;
  output->pos=0;
  return(output);
}

static MagickBooleanType sixel_advance(sixel_output_t *context, int nwrite)
{
  if (nwrite <= 0)
    return(MagickFalse);
  if ((context->pos += nwrite) >= SIXEL_OUTPUT_PACKET_SIZE)
    {
      if (WriteBlob(context->image,SIXEL_OUTPUT_PACKET_SIZE,context->buffer) !=
          SIXEL_OUTPUT_PACKET_SIZE)
        return(MagickFalse);
      memmove(context->buffer,
              context->buffer + SIXEL_OUTPUT_PACKET_SIZE,(size_t)
              (context->pos -= SIXEL_OUTPUT_PACKET_SIZE));
    }
  return(MagickTrue);
}

static int sixel_put_flash(sixel_output_t *const context)
{
  int
    n,
    nwrite;

  if (context->save_count > 3)
    {
      /* DECGRI Graphics Repeat Introducer ! Pn Ch */
      nwrite=(int) FormatLocaleString((char *) context->buffer+context->pos,
        sizeof(context->buffer)-(size_t) context->pos,"!%d%c",
        context->save_count,(char) context->save_pixel);
      if (sixel_advance(context,nwrite) == MagickFalse)
        return(-1);
    }
  else
    {
      for (n = 0; n < context->save_count; n++)
      {
        context->buffer[context->pos]=(unsigned char)context->save_pixel;
        if (sixel_advance(context,1) == MagickFalse)
          return(-1);
      }
    }
  context->save_pixel=0;
  context->save_count=0;
  return(0);
}

static MagickBooleanType sixel_put_pixel(sixel_output_t *const context,int pix)
{
  if ((pix < 0) || (pix > '?'))
    pix=0;
  pix+='?';
  if (pix == context->save_pixel)
    context->save_count++;
  else
    {
      if (sixel_put_flash(context) < 0)
        return(MagickFalse);
      context->save_pixel=pix;
      context->save_count=1;
    }
  return(MagickTrue);
}

static void sixel_node_del(sixel_output_t *const context,sixel_node_t *np)
{
  sixel_node_t
    *tp;

  if ((tp = context->node_top) == np)
    context->node_top = np->next;
  else
    {
      while (tp->next != (struct sixel_node *) NULL)
      {
        if (tp->next == np)
          {
            tp->next=np->next;
            break;
          }
        tp=tp->next;
      }
    }
  np->next=context->node_free;
  context->node_free=np;
}

static int sixel_put_node(sixel_output_t *const context,int x,
  sixel_node_t *np)
{
  int
    nwrite;

  /* designate palette index */
  if (context->active_palette != np->color)
    {
      nwrite=(int) FormatLocaleString((char *) context->buffer+context->pos,
        sizeof(context->buffer)-(size_t) context->pos,"#%d",np->color);
      if (sixel_advance(context,nwrite) == MagickFalse)
        return(-1);
      context->active_palette=np->color;
    }
  for (; x < np->left; x++)
    if (sixel_put_pixel(context,0) == MagickFalse)
      return(-1);
  for (; x < np->right; x++)
    if (sixel_put_pixel(context,np->map[x]) == MagickFalse)
      return(-1);
  if (sixel_put_flash(context) < 0)
    return(-1);
  return(x);
}

static MagickBooleanType sixel_encode_impl(sixel_pixel_t *pixels,size_t width,
  size_t height,unsigned char *palette,size_t ncolors,int keycolor,
  sixel_output_t *context)
{
#define RelinquishNodesAndMap \
  while ((np = context->node_top) != NULL) \
  { \
    context->node_top=np->next; \
    np=(sixel_node_t *) RelinquishMagickMemory(np); \
  } \
  while ((np = context->node_free) != NULL) \
  { \
    context->node_free=np->next; \
    np=(sixel_node_t *) RelinquishMagickMemory(np); \
  } \
  map=(sixel_pixel_t *) RelinquishMagickMemory(map)

  int
    c,
    i,
    left,
    pix,
    n,
    nwrite,
    right,
    x,
    y;

  sixel_pixel_t
    *map;

  sixel_node_t
    *cursor,
    *np,
    *previous,
    top,
    *tp;

  size_t
    len;

  context->pos = 0;
  if (ncolors < 1)
    return(MagickFalse);
  if (HeapOverflowSanityCheckGetSize(ncolors,width,&len) != MagickFalse)
    return(MagickFalse);
  context->active_palette=(-1);
  map=(sixel_pixel_t *) AcquireQuantumMemory(len,sizeof(sixel_pixel_t));
  if (map == (sixel_pixel_t *) NULL)
    return (MagickFalse);
  (void) memset(map,0,len*sizeof(sixel_pixel_t));
  /*
    DCS P1;P2;P3 q: P2 == 1 leaves undrawn pixels transparent, which is what
    a keycolor needs; otherwise use P2 == 0 (background is filled).
  */
  nwrite=(int) FormatLocaleString((char *) context->buffer,
    sizeof(context->buffer),"%s0;%d;0q",context->has_8bit_control != 0 ?
    "\x90" : "\x1bP",keycolor >= 0 ? 1 : 0);
  if (sixel_advance(context,nwrite) == MagickFalse)
    {
      RelinquishNodesAndMap;
      return(MagickFalse);
    }
  nwrite=(int) FormatLocaleString((char *) context->buffer+context->pos,
    sizeof(context->buffer)-(size_t) context->pos,"\"1;1;%d;%d",(int) width,
    (int) height);
  if (sixel_advance(context,nwrite) == MagickFalse)
    {
      RelinquishNodesAndMap;
      return(MagickFalse);
    }
  for (n=0; n < (int) ncolors; n++)
  {
    /* DECGCI Graphics Color Introducer  # Pc ; Pu; Px; Py; Pz */
    nwrite=(int) FormatLocaleString((char *) context->buffer+context->pos,
      sizeof(context->buffer)-(size_t) context->pos,"#%d;2;%d;%d;%d",n,
      (palette[n*3+0]*100+127)/255,(palette[n*3+1]*100+127)/255,
      (palette[n*3+2]*100+127)/255);
    if (sixel_advance(context,nwrite) == MagickFalse)
      {
        RelinquishNodesAndMap;
        return(MagickFalse);
      }
  }
  for (y=i=0; y < (int) height; y++)
  {
    for (x=0; x < (int) width; x++)
    {
      pix=pixels[y*(ssize_t) width+x];
      if ((pix >= 0) && (pix < (int) ncolors) && (pix != keycolor))
        map[pix*(ssize_t) width+x]|=(1 << i);
    }
    if (++i < 6 && (y + 1) < (int) height)
      continue;
    for (c=0; c < (int) ncolors; c++)
    {
      /*
        The nodes of one color are generated left to right, so each is
        inserted at or after the one before it.  Resume the search there
        rather than at the head of the list, which made the insertion
        quadratic in the number of nodes.
      */
      cursor=(sixel_node_t *) NULL;
      for (left=0; left < (int) width; left++)
      {
        if (*(map+c*(ssize_t) width+left) == 0)
          continue;
        for (right=left+1; right < (int) width; right++)
        {
          if (*(map+c*(ssize_t) width+right) != 0)
            continue;
          for (n = 1; (right+n) < (int) width; n++)
          {
            if (*(map+c*(ssize_t) width+right+n) != 0)
              break;
          }
          if ((n >= 10) || (right+n >= (int) width))
            break;
          right=right+n-1;
        }

        if ((np = context->node_free) != (sixel_node_t *) NULL)
          context->node_free=np->next;
        else
          if ((np = (sixel_node_t *) AcquireMagickMemory(
                sizeof(sixel_node_t))) == (sixel_node_t *) NULL)
            {
              RelinquishNodesAndMap;
              return(MagickFalse);
            }
        np->color=c;
        np->left=left;
        np->right=right;
        np->map=map+c*(ssize_t) width;
        top.next=context->node_top;
        tp=cursor != (sixel_node_t *) NULL ? cursor : &top;
        while (tp->next != (struct sixel_node *) NULL)
        {
          if (np->left < tp->next->left)
            break;
          if ((np->left == tp->next->left) && (np->right > tp->next->right))
              break;
          tp=tp->next;
        }
        np->next=tp->next;
        tp->next=np;
        context->node_top=top.next;
        cursor=np;
        left=right-1;
      }
    }
    for (x = 0; (np = context->node_top) != (sixel_node_t *) NULL;)
    {
      if (x > np->left)
        {
          /* DECGCR Graphics Carriage Return */
          context->buffer[context->pos]='$';
          if (sixel_advance(context,1) == MagickFalse)
            {
              RelinquishNodesAndMap;
              return(MagickFalse);
            }
          x=0;
        }
      x=sixel_put_node(context,x,np);
      if (x < 0)
        {
          RelinquishNodesAndMap;
          return(MagickFalse);
        }
      sixel_node_del(context,np);
      /*
        Emit every remaining node that starts at or beyond the cursor.  The
        cursor only moves right, so a node skipped once stays skipped for the
        rest of this pass: unlink in place and carry on instead of rescanning
        from the head of the list after each node.
      */
      previous=(sixel_node_t *) NULL;
      np=context->node_top;
      while (np != (sixel_node_t *) NULL)
      {
        sixel_node_t
          *next;

        if (np->left < x)
          {
            previous=np;
            np=np->next;
            continue;
          }
        x=sixel_put_node(context,x,np);
        if (x < 0)
          {
            RelinquishNodesAndMap;
            return(MagickFalse);
          }
        next=np->next;
        if (previous == (sixel_node_t *) NULL)
          context->node_top=next;
        else
          previous->next=next;
        np->next=context->node_free;
        context->node_free=np;
        np=next;
      }
    }
    /* DECGNL Graphics Next Line */
    context->buffer[context->pos]='-';
    if (sixel_advance(context,1) == MagickFalse)
      {
        RelinquishNodesAndMap;
        return(MagickFalse);
      }
    i=0;
    (void) memset(map,0,len*sizeof(sixel_pixel_t));
  }
  if (context->has_8bit_control)
    {
      context->buffer[context->pos]=0x9c;
      nwrite=1;
    }
  else
    {
      context->buffer[context->pos]=0x1b;
      context->buffer[context->pos+1]='\\';
      nwrite=2;
    }
  if (sixel_advance(context,nwrite) == MagickFalse)
    {
      RelinquishNodesAndMap;
      return(MagickFalse);
    }
  /* flush buffer */
  if ((context->pos > 0) &&
      (WriteBlob(context->image,(size_t) context->pos,context->buffer) != (ssize_t) context->pos))
    {
      RelinquishNodesAndMap;
      return(MagickFalse);
    }
  RelinquishNodesAndMap;
  return(MagickTrue);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   I s S I X E L                                                             %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  IsSIXEL() returns MagickTrue if the image format type, identified by the
%  magick string, is SIXEL.
%
%  The format of the IsSIXEL method is:
%
%      MagickBooleanType IsSIXEL(const unsigned char *magick,
%        const size_t length)
%
%  A description of each parameter follows:
%
%    o magick: compare image format pattern against these bytes. or
%      blob.
%
%    o length: Specifies the length of the magick string.
%
*/
static MagickBooleanType IsSIXEL(const unsigned char *magick,
  const size_t length)
{
  const unsigned char
    *end = magick + length;

  if (length < 3)
    return(MagickFalse);

  if (*magick == 0x90 || (*magick == 0x1b && *++magick == 'P')) {
    while (++magick != end) {
      if (*magick == 'q')
        return(MagickTrue);
      if (!(*magick >= '0' && *magick <= '9') && *magick != ';')
        return(MagickFalse);
    }
  }
  return(MagickFalse);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   R e a d S I X E L I m a g e                                               %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  ReadSIXELImage() reads a DEC SIXEL image file and returns it.  It
%  allocates the memory necessary for the new Image structure and returns a
%  pointer to the new image.
%
%  The format of the ReadSIXELImage method is:
%
%      Image *ReadSIXELImage(const ImageInfo *image_info,
%        ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image_info: the image info.
%
%    o exception: return any errors or warnings in this structure.
%
*/
static Image *ReadSIXELImage(const ImageInfo *image_info,
  ExceptionInfo *exception)
{
  Image
    *image;

  MagickBooleanType
    has_alpha = MagickFalse,
    status;

  size_t
    capacity,
    height,
    length,
    ncolors,
    width;

  sixel_pixel_t
    *pixels = (sixel_pixel_t *) NULL;

  ssize_t
    count,
    i,
    x,
    y;

  unsigned char
    *palette = (unsigned char *) NULL,
    *sixel_data = (unsigned char *) NULL;

  /*
    Allocate image structure.
  */
  assert(image_info != (const ImageInfo *) NULL);
  assert(image_info->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",
      image_info->filename);
  image=AcquireImage(image_info,exception);
  if (image == (Image *) NULL)
    return((Image *) NULL);
  status=OpenBlob(image_info,image,ReadBinaryBlobMode,exception);
  if (status == MagickFalse)
    {
      image=DestroyImageList(image);
      return((Image *) NULL);
    }
  /*
    Read the whole SIXEL stream.  Lines are not interpreted: '#' starts a
    color definition in SIXEL and must never be treated as a comment.
  */
  capacity=MagickPathExtent;
  length=0;
  sixel_data=(unsigned char *) AcquireQuantumMemory(capacity+1,
    sizeof(*sixel_data));
  if (sixel_data == (unsigned char *) NULL)
    ThrowReaderException(ResourceLimitError,"MemoryAllocationFailed");
  for ( ; ; )
  {
    count=ReadBlob(image,capacity-length,sixel_data+length);
    if (count <= 0)
      break;
    length+=(size_t) count;
    if (length < capacity)
      continue;
    if (capacity > (((size_t) MAGICK_SSIZE_MAX)/2)-1)
      {
        sixel_data=(unsigned char *) RelinquishMagickMemory(sixel_data);
        ThrowReaderException(ResourceLimitError,"MemoryAllocationFailed");
      }
    capacity<<=1;
    sixel_data=(unsigned char *) ResizeQuantumMemory(sixel_data,capacity+1,
      sizeof(*sixel_data));
    if (sixel_data == (unsigned char *) NULL)
      ThrowReaderException(ResourceLimitError,"MemoryAllocationFailed");
  }
  sixel_data[length]='\0';
  if (length == 0)
    {
      sixel_data=(unsigned char *) RelinquishMagickMemory(sixel_data);
      ThrowReaderException(CorruptImageError,"ImproperImageHeader");
    }
  /*
    Decode SIXEL into:
      - pixels[] (indexed)
      - palette[] (RGBA)
      - width, height
      - ncolors
  */
  status=sixel_decode(image,sixel_data,&pixels,&width,&height,&palette,
    &ncolors,exception);
  sixel_data=(unsigned char *) RelinquishMagickMemory(sixel_data);
  if (status == MagickFalse)
    goto cleanup;
  /*
    Prepare image geometry.
  */
  status=SetImageExtent(image,width,height,exception);
  if (status == MagickFalse)
    goto cleanup;
  /*
    Allocate colormap.
  */
  status=AcquireImageColormap(image,ncolors,exception);
  if (status == MagickFalse)
    goto cleanup;
  /*
    Load palette into image->colormap and detect transparency.
  */
  for (i=0; i < (ssize_t) image->colors; i++)
  {
    image->colormap[i].red=(double) ScaleCharToQuantum(palette[i*4+0]);
    image->colormap[i].green=(double) ScaleCharToQuantum(palette[i*4+1]);
    image->colormap[i].blue=(double) ScaleCharToQuantum(palette[i*4+2]);
    image->colormap[i].alpha=(double) ScaleCharToQuantum(palette[i*4+3]);
    if (palette[i*4+3] != 0xff)
      has_alpha=MagickTrue;
  }
  if (has_alpha != MagickFalse)
    image->alpha_trait=BlendPixelTrait;
  /*
    Transfer indexed pixels into the image.
  */
  for (y=0; y < (ssize_t) image->rows; y++)
  {
    Quantum
      *q;

    q=GetAuthenticPixels(image,0,y,image->columns,1,exception);
    if (q == (Quantum *) NULL)
      {
        status=MagickFalse;
        break;
      }
    for (x=0; x < (ssize_t) image->columns; x++)
    {
      size_t
        index;

      index=(size_t) pixels[y*(ssize_t) image->columns+x];
      if (index >= image->colors)
        index=0;
      SetPixelIndex(image,(Quantum) index,q);
      SetPixelViaPixelInfo(image,image->colormap+(ssize_t) index,q);
      q+=GetPixelChannels(image);
    }
    if (SyncAuthenticPixels(image,exception) == MagickFalse)
      {
        status=MagickFalse;
        break;
      }
  }

cleanup:
  if (pixels != (sixel_pixel_t *) NULL)
    pixels=(sixel_pixel_t *) RelinquishMagickMemory(pixels);
  if (palette != (unsigned char *) NULL)
    palette=(unsigned char *) RelinquishMagickMemory(palette);
  if (status == MagickFalse)
    {
      (void) CloseBlob(image);
      image=DestroyImageList(image);
      return((Image *) NULL);
    }
  if (CloseBlob(image) == MagickFalse)
    status=MagickFalse;
  if (status == MagickFalse)
    {
      image=DestroyImageList(image);
      return((Image *) NULL);
    }
  return(GetFirstImageInList(image));
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   R e g i s t e r S I X E L I m a g e                                       %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  RegisterSIXELImage() adds attributes for the SIXEL image format to
%  the list of supported formats.  The attributes include the image format
%  tag, a method to read and/or write the format, whether the format
%  supports the saving of more than one frame to the same file or blob,
%  whether the format supports native in-memory I/O, and a brief
%  description of the format.
%
%  The format of the RegisterSIXELImage method is:
%
%      size_t RegisterSIXELImage(void)
%
*/
ModuleExport size_t RegisterSIXELImage(void)
{
  MagickInfo
    *entry;

  entry=AcquireMagickInfo("SIXEL","SIXEL","DEC SIXEL Graphics Format");
  entry->decoder=(DecodeImageHandler *) ReadSIXELImage;
  entry->encoder=(EncodeImageHandler *) WriteSIXELImage;
  entry->magick=(IsImageFormatHandler *) IsSIXEL;
  entry->flags&=~CoderAdjoinFlag;
  (void) RegisterMagickInfo(entry);
  entry=AcquireMagickInfo("SIXEL","SIX","DEC SIXEL Graphics Format");
  entry->decoder=(DecodeImageHandler *) ReadSIXELImage;
  entry->encoder=(EncodeImageHandler *) WriteSIXELImage;
  entry->magick=(IsImageFormatHandler *) IsSIXEL;
  entry->flags&=~CoderAdjoinFlag;
  (void) RegisterMagickInfo(entry);
  return(MagickImageCoderSignature);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   U n r e g i s t e r S I X E L I m a g e                                   %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  UnregisterSIXELImage() removes format registrations made by the
%  SIXEL module from the list of supported formats.
%
%  The format of the UnregisterSIXELImage method is:
%
%      UnregisterSIXELImage(void)
%
*/
ModuleExport void UnregisterSIXELImage(void)
{
  (void) UnregisterMagickInfo("SIXEL");
  (void) UnregisterMagickInfo("SIX");
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   W r i t e S I X E L I m a g e                                             %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  WriteSIXELImage() writes an image to a file in the DEC SIXEL format.
%
%  The format of the WriteSIXELImage method is:
%
%      MagickBooleanType WriteSIXELImage(const ImageInfo *image_info,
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
static MagickBooleanType WriteSIXELImage(const ImageInfo *image_info,
  Image *image,ExceptionInfo *exception)
{
  MagickBooleanType
    status;

  const Quantum
    *q;

  sixel_output_t
    *output;

  sixel_pixel_t
    *sixel_pixels;

  ssize_t
    i,
    x,
    opacity,
    y;

  unsigned char
    sixel_palette[SIXEL_PALETTE_MAX*3];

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
  /*
    The encoder works in int coordinates.
  */
  if ((image->columns > (size_t) INT_MAX) || (image->rows > (size_t) INT_MAX))
    ThrowWriterException(ImageError,"WidthOrHeightExceedsLimit");
  /*
    Ensure sRGB colorspace.
  */
  if (IssRGBCompatibleColorspace(image->colorspace) == MagickFalse)
    (void) TransformImageColorspace(image,sRGBColorspace,exception);
  /*
    Prepare palette and identify transparent index (if any).
  */
  opacity=(-1);
  if ((image->alpha_trait & BlendPixelTrait) == 0)
    {
      /*
        No alpha: just ensure we have a palette.
      */
      if ((image->storage_class == DirectClass) ||
          (image->colors > SIXEL_PALETTE_MAX))
        {
          status=SetImageType(image,PaletteType,exception);
          if (status == MagickFalse)
            ThrowWriterException(ResourceLimitError,"MemoryAllocationFailed");
        }
    }
  else
    {
      /*
        We have alpha: convert to palette with bilevel alpha and
        choose the most transparent colormap entry as "keycolor".
      */
      if ((image->storage_class == DirectClass) ||
          (image->colors > SIXEL_PALETTE_MAX))
        {
          status=SetImageType(image,PaletteBilevelAlphaType,exception);
          if (status == MagickFalse)
            ThrowWriterException(ResourceLimitError,"MemoryAllocationFailed");
        }
      for (i=0; i < (ssize_t) image->colors; i++)
        if (image->colormap[i].alpha != (double) OpaqueAlpha)
          {
            if ((opacity < 0) ||
                (image->colormap[i].alpha < image->colormap[opacity].alpha))
              opacity=i;
          }
      /*
        The SIXEL encoder treats 'opacity' as a keycolor and skips drawing
        pixels with that index, leaving them transparent.
      */
    }
  /*
    SIXEL palette size limit.
  */
  if ((image->colors == 0) || (image->colors > SIXEL_PALETTE_MAX))
    ThrowWriterException(CoderError,"ColormapTooLarge");
  /*
    Build SIXEL palette (RGB only, no alpha).
  */
  for (i=0; i < (ssize_t) image->colors; i++)
  {
    sixel_palette[3*i+0]=ScaleQuantumToChar(ClampToQuantum(
      image->colormap[i].red));
    sixel_palette[3*i+1]=ScaleQuantumToChar(ClampToQuantum(
      image->colormap[i].green));
    sixel_palette[3*i+2]=ScaleQuantumToChar(ClampToQuantum(
      image->colormap[i].blue));
  }
  /*
    Define SIXEL pixels.
  */
  output=sixel_output_create(image);
  if (output == (sixel_output_t *) NULL)
    ThrowWriterException(ResourceLimitError,"MemoryAllocationFailed");
  sixel_pixels=(sixel_pixel_t *) AcquireQuantumMemory(image->columns,
    image->rows*sizeof(sixel_pixel_t));
  if (sixel_pixels == (sixel_pixel_t *) NULL)
    {
      output=(sixel_output_t *) RelinquishMagickMemory(output);
      ThrowWriterException(ResourceLimitError,"MemoryAllocationFailed");
    }
  /*
    Map image pixels to palette indices, using 'opacity' as keycolor
    for transparent pixels when alpha is present.
  */
  for (y=0; y < (ssize_t) image->rows; y++)
  {
    q=GetVirtualPixels(image,0,y,image->columns,1,exception);
    if (q == (const Quantum *) NULL)
      {
        sixel_pixels=(sixel_pixel_t *) RelinquishMagickMemory(sixel_pixels);
        output=(sixel_output_t *) RelinquishMagickMemory(output);
        ThrowWriterException(CacheError,"UnableToGetPixelsFromCache");
      }
    for (x=0; x < (ssize_t) image->columns; x++)
    {
      ssize_t
        index;

      index=(ssize_t) GetPixelIndex(image,q);
      if (((image->alpha_trait & BlendPixelTrait) != 0) && (opacity >= 0) &&
          (GetPixelAlpha(image,q) < (Quantum) (QuantumRange/2)))
        index=opacity;
      if ((index < 0) || (index >= (ssize_t) image->colors))
        index=0;
      sixel_pixels[y*(ssize_t) image->columns+x]=(sixel_pixel_t) index;
      q+=(ptrdiff_t) GetPixelChannels(image);
    }
  }
  /*
    Encode SIXEL, passing 'opacity' as keycolor if we have one.
    keycolor == -1 means "no transparency".
  */
  status=sixel_encode_impl(sixel_pixels,image->columns,image->rows,
    sixel_palette,image->colors,(int) opacity,output);
  sixel_pixels=(sixel_pixel_t *) RelinquishMagickMemory(sixel_pixels);
  output=(sixel_output_t *) RelinquishMagickMemory(output);
  if (status == MagickFalse)
    (void) ThrowMagickException(exception,GetMagickModule(),CoderError,
      "UnableToWriteImage","`%s'",image->filename);
  if (CloseBlob(image) == MagickFalse)
    status=MagickFalse;
  return(status);
}
