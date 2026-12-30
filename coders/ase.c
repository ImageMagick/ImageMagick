/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%            AAA    SSSSS  EEEEE  PPPP   RRRR  IIIII  TTTTT  EEEEE            %
%           A   A   S      E      P   P  R   R   I      T    E                %
%           AAAAA   SSSSS  EEEEE  PPPP   RRRR    I      T    EEEEE            %
%           A   A       S  E      P      R R     I      T    E                %
%           A   A   SSSSS  EEEEE  P      R  R  IIIII    T    EEEEE            %
%                                                                             %
%                                                                             %
%                      Read/Write Aseprite Sprite Format                      %
%                                                                             %
%                              Software Design                                %
%                                Dirk Lemstra                                 %
%                                 August 2026                                 %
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
#include "MagickCore/colormap.h"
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
#include "MagickCore/pixel-accessor.h"
#include "MagickCore/quantum-private.h"
#include "MagickCore/resource_.h"
#include "MagickCore/static.h"
#include "MagickCore/string_.h"
#include "MagickCore/module.h"
#if defined(MAGICKCORE_ZLIB_DELEGATE)
#include <zlib.h>
#endif

/*
  Define declarations.
*/
#define ASE_MAGIC 0xE0A5
#define ASE_FRAME_MAGIC 0xF1FA

/*
  Typedef declarations.
*/
typedef struct _AsepriteHeader
{
  uint32_t file_size;
  uint16_t frames;
  uint16_t width;
  uint16_t height;
  uint16_t color_depth;
  uint32_t flags;
  uint16_t speed;
  uint32_t padding1;
  uint32_t padding2;
  uint8_t palette_index;
  uint8_t ignore1;
  uint8_t ignore2;
  uint8_t ignore3;
  uint16_t pixel_width;
  uint16_t pixel_height;
} AsepriteHeader;

typedef struct _AsepriteFrame
{
  uint32_t frame_size;
  uint16_t frame_magic;
  uint16_t chunk_count;
  uint16_t duration;
  uint8_t padding1;
  uint8_t padding2;
  uint32_t next_frame;
} AsepriteFrame;

typedef struct _AsepriteChunk
{
  uint32_t chunk_size;
  uint16_t chunk_type;
} AsepriteChunk;

typedef struct _AsepriteLayer
{
  MagickBooleanType visible;
  MagickBooleanType background;
  uint16_t blend_mode;
  uint8_t opacity;
} AsepriteLayer;

/*
  AsepriteLayerList is a growable array of AsepriteLayer entries indexed by
  layer index, used to resolve a cel's referencing layer's visibility,
  blend mode and opacity.
*/
typedef struct _AsepriteLayerList
{
  AsepriteLayer *layers;
  size_t count;
  size_t capacity;
} AsepriteLayerList;

/*
  AsepriteCelCache caches the decompressed pixels (and placement/opacity) of
  every Raw/Compressed cel keyed by (frame_index,layer_index), so a later
  Linked Cel (cel_type==1) referencing an earlier frame's cel for the same
  layer can be resolved and composited identically to a direct cel.
*/
typedef struct _AsepriteCelCacheEntry
{
  size_t frame_index;
  uint16_t layer_index;
  int16_t cel_x;
  int16_t cel_y;
  uint16_t cel_width;
  uint16_t cel_height;
  uint8_t cel_opacity;
  uint8_t *pixels;
  size_t pixels_size;
} AsepriteCelCacheEntry;

typedef struct _AsepriteCelCache
{
  AsepriteCelCacheEntry *entries;
  size_t *index;
  size_t count;
  size_t capacity;
  size_t index_capacity;
} AsepriteCelCache;

/*
  AsepriteCanvas bundles the frame's decoded pixel buffer with its
  dimensions, color depth and transparent-index, so compositing helpers
  only need a single parameter instead of five.
*/
typedef struct _AsepriteCanvas
{
  uint8_t *pixels;
  size_t width;
  size_t height;
  size_t color_depth;
  uint8_t transparent_index;
} AsepriteCanvas;

/*
  Forward declarations.
*/
static MagickBooleanType
  WriteASEImage(const ImageInfo *,Image *,ExceptionInfo *);

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   R e a d A S E I m a g e                                                   %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  ReadASEImage() reads an Aseprite sprite file and returns it.
%
%  The format of the ReadASEImage method is:
%
%      Image *ReadASEImage(const ImageInfo *image_info,
%        ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image_info: the image info.
%
%    o exception: return any errors or warnings in this structure.
%
*/
static void DestroyASELayerList(AsepriteLayerList *layers)
{
  layers->layers=(AsepriteLayer *) RelinquishMagickMemory(layers->layers);
  layers->count=0;
  layers->capacity=0;
}

static void DestroyASECelCache(AsepriteCelCache *cel_cache)
{
  size_t
    i;

  if (cel_cache->entries == (AsepriteCelCacheEntry *) NULL)
    return;
  for (i=0; i < cel_cache->count; i++)
    {
      RelinquishMagickResource(MemoryResource,(MagickSizeType) cel_cache->entries[i].pixels_size);
      cel_cache->entries[i].pixels=(uint8_t *) RelinquishMagickMemory(
        cel_cache->entries[i].pixels);
    }
  cel_cache->entries=(AsepriteCelCacheEntry *) RelinquishMagickMemory(
    cel_cache->entries);
  cel_cache->index=(size_t *) RelinquishMagickMemory(cel_cache->index);
  cel_cache->count=0;
  cel_cache->capacity=0;
  cel_cache->index_capacity=0;
}

static size_t GetASECelCacheIndex(size_t frame_index,uint16_t layer_index,
  size_t index_capacity)
{
  size_t
    hash;

  hash=frame_index;
  hash^=hash >> 17;
  hash^=(size_t) layer_index*0x9e3779b9U;
  hash^=hash >> 11;
  return(hash & (index_capacity-1));
}

static AsepriteCelCacheEntry *LookupASECel(const AsepriteCelCache *cel_cache,
  size_t frame_index,uint16_t layer_index)
{
  size_t
    slot;

  if (cel_cache->index_capacity == 0)
    return((AsepriteCelCacheEntry *) NULL);
  slot=GetASECelCacheIndex(frame_index,layer_index,
    cel_cache->index_capacity);
  for (;;)
  {
    size_t
      entry_index;

    entry_index=cel_cache->index[slot];
    if (entry_index == 0)
      return((AsepriteCelCacheEntry *) NULL);
    entry_index--;
    if ((cel_cache->entries[entry_index].frame_index == frame_index) &&
        (cel_cache->entries[entry_index].layer_index == layer_index))
      return(cel_cache->entries+entry_index);
    slot=(slot+1) & (cel_cache->index_capacity-1);
  }
}

static MagickBooleanType IndexASECel(const Image *image,
  AsepriteCelCache *cel_cache,size_t entry_index,ExceptionInfo *exception)
{
  size_t
    index_capacity,
    slot;

  if ((cel_cache->index_capacity != 0) &&
      (cel_cache->count*2 < cel_cache->index_capacity))
    index_capacity=cel_cache->index_capacity;
  else
    {
      size_t
        *new_index;

      index_capacity=(cel_cache->index_capacity == 0) ? 16 :
        cel_cache->index_capacity*2;
      new_index=(size_t *) AcquireQuantumMemory(index_capacity,
        sizeof(*new_index));
      if (new_index == (size_t *) NULL)
        {
          (void) ThrowMagickException(exception,GetMagickModule(),
            ResourceLimitError,"MemoryAllocationFailed","`%s'",
            image->filename);
          return(MagickFalse);
        }
      (void) memset(new_index,0,index_capacity*sizeof(*new_index));
      if (cel_cache->index != (size_t *) NULL)
        {
          size_t
            i;

          for (i=0; i < cel_cache->index_capacity; i++)
            if (cel_cache->index[i] != 0)
              {
                size_t
                  old_entry,
                  old_slot;

                old_entry=cel_cache->index[i]-1;
                old_slot=GetASECelCacheIndex(
                  cel_cache->entries[old_entry].frame_index,
                  cel_cache->entries[old_entry].layer_index,index_capacity);
                while (new_index[old_slot] != 0)
                  old_slot=(old_slot+1) & (index_capacity-1);
                new_index[old_slot]=cel_cache->index[i];
              }
          cel_cache->index=(size_t *) RelinquishMagickMemory(cel_cache->index);
        }
      cel_cache->index=new_index;
      cel_cache->index_capacity=index_capacity;
    }
  slot=GetASECelCacheIndex(cel_cache->entries[entry_index].frame_index,
    cel_cache->entries[entry_index].layer_index,index_capacity);
  while (cel_cache->index[slot] != 0)
    {
      size_t
        existing;

      existing=cel_cache->index[slot]-1;
      if ((cel_cache->entries[existing].frame_index ==
          cel_cache->entries[entry_index].frame_index) &&
          (cel_cache->entries[existing].layer_index ==
          cel_cache->entries[entry_index].layer_index))
        return(MagickTrue);
      slot=(slot+1) & (index_capacity-1);
    }
  cel_cache->index[slot]=entry_index+1;
  return(MagickTrue);
}

static void ReadASEPaletteChunk(Image *image,const uint8_t *chunk_data,
  size_t payload_size)
{
  size_t
    first_index,
    i,
    last_index,
    new_size,
    offset;

  if (payload_size < 20)
    return;
  new_size=(size_t) chunk_data[0] | ((size_t) chunk_data[1] << 8) |
    ((size_t) chunk_data[2] << 16) | ((size_t) chunk_data[3] << 24);
  first_index=(size_t) chunk_data[4] | ((size_t) chunk_data[5] << 8) |
    ((size_t) chunk_data[6] << 16) | ((size_t) chunk_data[7] << 24);
  last_index=(size_t) chunk_data[8] | ((size_t) chunk_data[9] << 8) |
    ((size_t) chunk_data[10] << 16) | ((size_t) chunk_data[11] << 24);
  if ((last_index < 256) && (last_index+1 > new_size))
    new_size=last_index+1;
  if ((new_size > 0) && (new_size <= 256))
    image->colors=new_size;
  offset=20;
  for (i=first_index; (i <= last_index) && (i < 256); i++)
  {
    uint16_t
      flags;

    if ((offset+6) > payload_size)
      break;
    flags=(uint16_t) (chunk_data[offset] | (chunk_data[offset+1] << 8));
    image->colormap[i].red=(MagickRealType) ScaleCharToQuantum(
      chunk_data[offset+2]);
    image->colormap[i].green=(MagickRealType) ScaleCharToQuantum(
      chunk_data[offset+3]);
    image->colormap[i].blue=(MagickRealType) ScaleCharToQuantum(
      chunk_data[offset+4]);
    image->colormap[i].alpha=(MagickRealType) ScaleCharToQuantum(
      chunk_data[offset+5]);
    offset+=6;
    if ((flags & 0x01) != 0)
      {
        uint16_t
          name_length;

        if ((offset+2) > payload_size)
          break;
        name_length=(uint16_t) (chunk_data[offset] |
          (chunk_data[offset+1] << 8));
        offset+=2+name_length;
      }
  }
}

/*
  ReadASELayerChunk() reads a layer chunk (0x2004) and appends its
  visibility, blend mode and opacity to the growable layers array, so cels
  can later be composited according to their referencing layer's index.
  Per the header's flags field, the opacity value is only meaningful if
  bit 0 ("Layer opacity has valid value") is set; otherwise the layer is
  treated as fully opaque.
*/
static MagickBooleanType ReadASELayerChunk(const Image *image,
  const uint8_t *chunk_data,size_t payload_size,
  MagickBooleanType opacity_is_valid,AsepriteLayerList *layers,
  ExceptionInfo *exception)
{
  AsepriteLayer
    *layer;

  if (layers->count >= 65536)
    return(MagickTrue);  /* cels address layers with a 16-bit index */
  if (layers->count == layers->capacity)
    {
      size_t
        new_capacity;

      AsepriteLayer
        *new_layers;

      new_capacity=(layers->capacity == 0) ? 16 : (layers->capacity*2);
      new_layers=(AsepriteLayer *) AcquireQuantumMemory(new_capacity,
        sizeof(*new_layers));
      if (new_layers == (AsepriteLayer *) NULL)
        {
          (void) ThrowMagickException(exception,GetMagickModule(),
            ResourceLimitError,"MemoryAllocationFailed","`%s'",
            image->filename);
          return(MagickFalse);
        }
      if (layers->layers != (AsepriteLayer *) NULL)
        {
          (void) memcpy(new_layers,layers->layers,
            layers->count*sizeof(*new_layers));
          layers->layers=(AsepriteLayer *) RelinquishMagickMemory(
            layers->layers);
        }
      layers->layers=new_layers;
      layers->capacity=new_capacity;
    }
  layer=layers->layers+layers->count;
  layer->visible=MagickTrue;
  layer->background=MagickFalse;
  layer->blend_mode=0;
  layer->opacity=255;
  if (payload_size >= 18)
    {
      layer->visible=((chunk_data[0] & 0x01) != 0) ? MagickTrue : MagickFalse;
      layer->background=((chunk_data[0] & 0x08) != 0) ? MagickTrue :
        MagickFalse;
      layer->blend_mode=(uint16_t) (chunk_data[10] | (chunk_data[11] << 8));
      layer->opacity=(opacity_is_valid != MagickFalse) ? chunk_data[12] : 255;
    }
  /*
    A short layer chunk still occupies a layer index; appending a default
    entry keeps later layers aligned with the indices cels refer to.
  */
  layers->count++;
  return(MagickTrue);
}

/*
  CompositeASECel() alpha-blends a single decompressed cel's pixel buffer
  onto the frame canvas at the given position/opacity ("over" compositing).
  Used for both direct cels (Raw/Compressed) and cels resolved via a Linked
  Cel reference, so both paths render identically.
*/
static void CompositeASECel(const uint8_t *cel_pixels,uint16_t cel_width,
  uint16_t cel_height,int16_t cel_x,int16_t cel_y,double combined_opacity,
  AsepriteCanvas *canvas)
{
  size_t
    bytes_per_pixel,
    x,
    y;

  bytes_per_pixel=canvas->color_depth/8;
  for (y=0; y < (size_t) cel_height; y++)
  {
    ssize_t
      canvas_y;

    canvas_y=(ssize_t) cel_y+(ssize_t) y;
    if ((canvas_y < 0) || (canvas_y >= (ssize_t) canvas->height))
      continue;
    for (x=0; x < (size_t) cel_width; x++)
    {
      ssize_t
        canvas_x;

      const uint8_t
        *src;

      uint8_t
        *dst;

      canvas_x=(ssize_t) cel_x+(ssize_t) x;
      if ((canvas_x < 0) || (canvas_x >= (ssize_t) canvas->width))
        continue;
      src=cel_pixels+(y*cel_width+x)*bytes_per_pixel;
      dst=canvas->pixels+((size_t) canvas_y*canvas->width+(size_t) canvas_x)*
        bytes_per_pixel;
      switch (canvas->color_depth)
      {
        /* RGBA: alpha blend the cel over the canvas ("over" compositing). */
        case 32:
        {
          double
            dst_alpha,
            out_alpha,
            src_alpha;

          size_t
            channel;

          src_alpha=((double) src[3]/255.0)*combined_opacity;
          dst_alpha=(double) dst[3]/255.0;
          out_alpha=src_alpha+dst_alpha*(1.0-src_alpha);
          for (channel=0; channel < 3; channel++)
          {
            double
              value;

            value=out_alpha > 0.0 ? (src[channel]*src_alpha+dst[channel]*
              dst_alpha*(1.0-src_alpha))/out_alpha : 0.0;
            dst[channel]=(uint8_t) (value+0.5);
          }
          dst[3]=(uint8_t) (out_alpha*255.0+0.5);
          break;
        }
        /* Grayscale+alpha: same "over" compositing on a single channel. */
        case 16:
        {
          double
            dst_alpha,
            out_alpha,
            src_alpha;

          src_alpha=((double) src[1]/255.0)*combined_opacity;
          dst_alpha=(double) dst[1]/255.0;
          out_alpha=src_alpha+dst_alpha*(1.0-src_alpha);
          if (out_alpha > 0.0)
            dst[0]=(uint8_t) ((src[0]*src_alpha+dst[0]*dst_alpha*
              (1.0-src_alpha))/out_alpha+0.5);
          dst[1]=(uint8_t) (out_alpha*255.0+0.5);
          break;
        }
        /* Indexed: no partial blending is possible; visible, non-transparent pixels 
           replace the destination. */
        default:
        {
          if ((src[0] != canvas->transparent_index) &&
              (combined_opacity >= 0.5))
            dst[0]=src[0];
          break;
        }
      }
    }
  }
}

/*
  CacheASECel() stores a copy of a decoded direct cel's pixels/placement so
  a later frame's Linked Cel (cel_type==1) referencing this (frame,layer)
  can be resolved. Returns MagickFalse on allocation failure.
*/
static MagickBooleanType CacheASECel(const Image *image,
  const uint8_t *cel_pixels,size_t cel_pixels_size,uint16_t cel_width,
  uint16_t cel_height,int16_t cel_x,int16_t cel_y,uint8_t cel_opacity,
  size_t frame_index,uint16_t layer_index,AsepriteCelCache *cel_cache,
  ExceptionInfo *exception)
{
  AsepriteCelCacheEntry
    *entry;

  if (cel_cache->count == cel_cache->capacity)
    {
      AsepriteCelCacheEntry
        *new_entries;

      size_t
        new_capacity;

      new_capacity=(cel_cache->capacity == 0) ? 16 : (cel_cache->capacity*2);
      new_entries=(AsepriteCelCacheEntry *) AcquireQuantumMemory(
        new_capacity,sizeof(*new_entries));
      if (new_entries == (AsepriteCelCacheEntry *) NULL)
        {
          (void) ThrowMagickException(exception,GetMagickModule(),
            ResourceLimitError,"MemoryAllocationFailed","`%s'",
            image->filename);
          return(MagickFalse);
        }
      if (cel_cache->entries != (AsepriteCelCacheEntry *) NULL)
        {
          (void) memcpy(new_entries,cel_cache->entries,
            cel_cache->count*sizeof(*new_entries));
          cel_cache->entries=(AsepriteCelCacheEntry *) RelinquishMagickMemory(
            cel_cache->entries);
        }
      cel_cache->entries=new_entries;
      cel_cache->capacity=new_capacity;
    }
  entry=cel_cache->entries+cel_cache->count;
  if (AcquireMagickResource(MemoryResource,(MagickSizeType) cel_pixels_size) == MagickFalse)
    {
      (void) ThrowMagickException(exception,GetMagickModule(),
        ResourceLimitError,"MemoryAllocationFailed","`%s'",image->filename);
      return(MagickFalse);
    }
  entry->pixels=(uint8_t *) AcquireQuantumMemory(cel_pixels_size,
    sizeof(uint8_t));
  if (entry->pixels == (uint8_t *) NULL)
    {
      RelinquishMagickResource(MemoryResource,(MagickSizeType) cel_pixels_size);
      (void) ThrowMagickException(exception,GetMagickModule(),
        ResourceLimitError,"MemoryAllocationFailed","`%s'",image->filename);
      return(MagickFalse);
    }
  (void) memcpy(entry->pixels,cel_pixels,cel_pixels_size);
  entry->frame_index=frame_index;
  entry->layer_index=layer_index;
  entry->cel_x=cel_x;
  entry->cel_y=cel_y;
  entry->cel_width=cel_width;
  entry->cel_height=cel_height;
  entry->cel_opacity=cel_opacity;
  entry->pixels_size=cel_pixels_size;
  cel_cache->count++;
  return(IndexASECel(image,cel_cache,cel_cache->count-1,exception));
}

static MagickBooleanType ReadASECelChunk(const Image *image,
  const uint8_t *chunk_data,size_t payload_size,AsepriteCanvas *canvas,
  const AsepriteLayerList *layers,size_t frame_index,
  AsepriteCelCache *cel_cache,ExceptionInfo *exception)
{
  AsepriteCelCacheEntry
    *cache_entry;

  double
    combined_opacity;

  int16_t
    cel_x,
    cel_y;

  MagickBooleanType
    visible;

  size_t
    bytes_per_pixel,
    cel_pixels_size;

  uint16_t
    cel_height,
    cel_type,
    cel_width,
    layer_index;

  uint8_t
    cel_opacity,
    *cel_pixels,
    layer_opacity;

  if (payload_size < 16)
    {
      (void) ThrowMagickException(exception,GetMagickModule(),
        CorruptImageError,"InvalidChunkSize","`%s'",image->filename);
      return(MagickFalse);
    }
  layer_index=(uint16_t) (chunk_data[0] | (chunk_data[1] << 8));
  cel_x=(int16_t) (chunk_data[2] | (chunk_data[3] << 8));
  cel_y=(int16_t) (chunk_data[4] | (chunk_data[5] << 8));
  cel_opacity=chunk_data[6];
  cel_type=(uint16_t) (chunk_data[7] | (chunk_data[8] << 8));
  visible=MagickTrue;
  layer_opacity=255;
  if (layer_index < layers->count)
    {
      visible=layers->layers[layer_index].visible;
      layer_opacity=layers->layers[layer_index].opacity;
    }
  if ((visible != MagickFalse) && (layer_index < layers->count) &&
      (layers->layers[layer_index].blend_mode != 0))
    {
      /*
        Only "normal" blending is implemented; degrade gracefully instead of
        rejecting the whole sprite because one layer uses another mode.
      */
      (void) ThrowMagickException(exception,GetMagickModule(),
        CoderWarning,"UnsupportedBlendMode","`%s'",image->filename);
    }
  if (cel_type == 1)
    {
      /* Linked Cel: resolve the referenced frame's cel for this layer from
         the cache and composite it exactly like a direct cel. */
      size_t
        link_frame;

      if (payload_size < 18)
        {
          (void) ThrowMagickException(exception,GetMagickModule(),
            CorruptImageError,"InvalidChunkSize","`%s'",image->filename);
          return(MagickFalse);
        }
      if (visible == MagickFalse)
        return(MagickTrue);
      link_frame=(size_t) (chunk_data[16] | (chunk_data[17] << 8));
      cache_entry=LookupASECel(cel_cache,link_frame,layer_index);
      if (cache_entry != (AsepriteCelCacheEntry *) NULL)
        {
          combined_opacity=((double) layer_opacity/255.0)*
            ((double) cache_entry->cel_opacity/255.0);
          CompositeASECel(cache_entry->pixels,cache_entry->cel_width,
            cache_entry->cel_height,cache_entry->cel_x,cache_entry->cel_y,
            combined_opacity,canvas);
        }
      return(MagickTrue);
    }
  if (cel_type != 0 && cel_type != 2)
    return(MagickTrue);  /* Tilemap cels are not supported. */
  if (payload_size < 20)
    {
      (void) ThrowMagickException(exception,GetMagickModule(),
        CorruptImageError,"InvalidChunkSize","`%s'",image->filename);
      return(MagickFalse);
    }
  cel_width=(uint16_t) (chunk_data[16] | (chunk_data[17] << 8));
  cel_height=(uint16_t) (chunk_data[18] | (chunk_data[19] << 8));
  if (((size_t) cel_width > canvas->width) ||
      ((size_t) cel_height > canvas->height))
    {
      (void) ThrowMagickException(exception,GetMagickModule(),
        CorruptImageError,"ImageWidthsOrHeightsDiffer","`%s'",
        image->filename);
      return(MagickFalse);
    }
  bytes_per_pixel=canvas->color_depth/8;
  cel_pixels_size=(size_t) cel_width*cel_height*bytes_per_pixel;
  if (cel_pixels_size == 0)
    {
      (void) ThrowMagickException(exception,GetMagickModule(),
        CorruptImageError,"InvalidChunkSize","`%s'",image->filename);
      return(MagickFalse);
    }
  cel_pixels=(uint8_t *) AcquireQuantumMemory(cel_pixels_size,
    sizeof(uint8_t));
  if (cel_pixels == (uint8_t *) NULL)
    {
      (void) ThrowMagickException(exception,GetMagickModule(),
        ResourceLimitError,"MemoryAllocationFailed","`%s'",image->filename);
      return(MagickFalse);
    }
  if (cel_type == 0)
    {
      if ((size_t) (payload_size-20) < cel_pixels_size)
        {
          cel_pixels=(uint8_t *) RelinquishMagickMemory(cel_pixels);
          (void) ThrowMagickException(exception,GetMagickModule(),
            CorruptImageError,"InvalidChunkSize","`%s'",image->filename);
          return(MagickFalse);
        }
      (void) memcpy(cel_pixels,chunk_data+20,cel_pixels_size);
    }
  else
    {
#if defined(MAGICKCORE_ZLIB_DELEGATE)
      int
        zlib_status;

      uLongf
        uncompressed_size;

      uncompressed_size=(uLongf) cel_pixels_size;
      zlib_status=uncompress(cel_pixels,&uncompressed_size,chunk_data+20,
        (uLongf) (payload_size-20));
      if ((zlib_status != Z_OK) || 
          (uncompressed_size != (uLongf) cel_pixels_size))
        {
          cel_pixels=(uint8_t *) RelinquishMagickMemory(cel_pixels);
          (void) ThrowMagickException(exception,GetMagickModule(),
            CorruptImageError,"UnableToDecompressImage","`%s'",
            image->filename);
          return(MagickFalse);
        }
#else
      cel_pixels=(uint8_t *) RelinquishMagickMemory(cel_pixels);
      (void) ThrowMagickException(exception,GetMagickModule(),
        MissingDelegateError,"DelegateLibrarySupportNotBuiltIn","`%s' (ZLIB)",
        image->filename);
      return(MagickFalse);
#endif
    }
  /* Cache this direct cel's pixels so a later frame can link to it, even
     if the current layer is invisible or fully transparent. */
  if (CacheASECel(image,cel_pixels,cel_pixels_size,cel_width,cel_height,
      cel_x,cel_y,cel_opacity,frame_index,layer_index,cel_cache,
      exception) == MagickFalse)
    {
      cel_pixels=(uint8_t *) RelinquishMagickMemory(cel_pixels);
      return(MagickFalse);
    }
  if (visible == MagickFalse)
    {
      cel_pixels=(uint8_t *) RelinquishMagickMemory(cel_pixels);
      return(MagickTrue);
    }
  combined_opacity=((double) layer_opacity/255.0)*((double) cel_opacity/
    255.0);
  CompositeASECel(cel_pixels,cel_width,cel_height,cel_x,cel_y,
    combined_opacity,canvas);
  cel_pixels=(uint8_t *) RelinquishMagickMemory(cel_pixels);
  return(MagickTrue);
}

static Image *ReadASEImage(const ImageInfo *image_info,ExceptionInfo *exception)
{
/*
  Release every resource this reader may own, so that no error path leaks
  heap memory or MemoryResource accounting (which would otherwise make a
  long-running process progressively refuse to read images).
*/
#define CleanupASEReader() \
{ \
  if (chunk_data != (uint8_t *) NULL) \
    chunk_data=(uint8_t *) RelinquishMagickMemory(chunk_data); \
  if (pixel_data != (uint8_t *) NULL) \
    { \
      pixel_data=(uint8_t *) RelinquishMagickMemory(pixel_data); \
      RelinquishMagickResource(MemoryResource,(MagickSizeType) pixels_size); \
    } \
  DestroyASELayerList(&layers); \
  DestroyASECelCache(&cel_cache); \
}
#define ThrowASEReaderException(severity,tag) \
{ \
  CleanupASEReader(); \
  ThrowReaderException(severity,tag); \
}

  AsepriteCanvas
    canvas;

  AsepriteCelCache
    cel_cache;

  AsepriteChunk
    ase_chunk;

  AsepriteFrame
    ase_frame;

  AsepriteHeader
    ase_header;

  AsepriteLayerList
    layers;

  Image
    *image,
    *frame_image;

  MagickBooleanType
    status;

  Quantum
    *q;

  size_t
    chunk_count,
    chunk_idx,
    count,
    frame_idx,
    pixels_size;

  ssize_t
    x;

  ssize_t
    y;

  uint16_t
    magic;

  uint8_t
    *chunk_data,
    *pixel_data,
    *pixels;

  assert(image_info != (const ImageInfo *) NULL);
  assert(image_info->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",
      image_info->filename);
  layers.layers=(AsepriteLayer *) NULL;
  layers.count=0;
  layers.capacity=0;
  cel_cache.entries=(AsepriteCelCacheEntry *) NULL;
  cel_cache.index=(size_t *) NULL;
  cel_cache.count=0;
  cel_cache.capacity=0;
  cel_cache.index_capacity=0;
  chunk_data=(uint8_t *) NULL;
  pixel_data=(uint8_t *) NULL;
  pixels_size=0;
  image=AcquireImage(image_info,exception);
  status=OpenBlob(image_info,image,ReadBinaryBlobMode,exception);
  if (status == MagickFalse)
    return(DestroyImageList(image));
  ase_header.file_size=ReadBlobLSBLong(image);
  magic=ReadBlobLSBShort(image);
  if (magic != ASE_MAGIC)
    ThrowReaderException(CorruptImageError,"ImproperImageHeader");
  ase_header.frames=ReadBlobLSBShort(image);
  ase_header.width=ReadBlobLSBShort(image);
  ase_header.height=ReadBlobLSBShort(image);
  ase_header.color_depth=ReadBlobLSBShort(image);
  ase_header.flags=ReadBlobLSBLong(image);
  ase_header.speed=ReadBlobLSBShort(image);
  ase_header.padding1=ReadBlobLSBLong(image);
  ase_header.padding2=ReadBlobLSBLong(image);
  ase_header.palette_index=(uint8_t) ReadBlobByte(image);
  ase_header.ignore1=(uint8_t) ReadBlobByte(image);
  ase_header.ignore2=(uint8_t) ReadBlobByte(image);
  ase_header.ignore3=(uint8_t) ReadBlobByte(image);
  /*
    Bytes 32..35: number of colors (WORD), pixel width and height (BYTEs).
  */
  ase_header.pixel_width=ReadBlobLSBShort(image);
  ase_header.pixel_height=ReadBlobLSBShort(image);
  (void) SeekBlob(image,92,SEEK_CUR);  /* grid x/y/width/height + reserved */
  if (EOFBlob(image) != MagickFalse)
    ThrowReaderException(CorruptImageError,"ImproperImageHeader");
  if ((GetBlobSize(image) != 0) &&
      ((MagickSizeType) ase_header.file_size > GetBlobSize(image)))
    ThrowReaderException(CorruptImageError,"FileSizeTooLarge");
  if ((ase_header.width == 0) || (ase_header.height == 0))
    ThrowReaderException(CorruptImageError,"InvalidImageDimensions");
  if ((ase_header.width > 16384) || (ase_header.height > 16384))
    ThrowReaderException(CorruptImageError,"InvalidImageDimensions");
  if ((ase_header.color_depth != 32) && (ase_header.color_depth != 8) &&
      (ase_header.color_depth != 16))
    ThrowReaderException(CorruptImageError,"UnsupportedColorDepth");
  if ((ase_header.frames == 0) || (ase_header.frames > 4096))
    ThrowReaderException(CorruptImageError,"InvalidNumberOfFrames");
  if (ase_header.file_size > 512*1024*1024)
    ThrowReaderException(CorruptImageError,"FileSizeTooLarge");
  image->columns=ase_header.width;
  image->rows=ase_header.height;
  image->alpha_trait=BlendPixelTrait;
  image->ticks_per_second=1000;
  image->dispose=BackgroundDispose;
  status=SetImageExtent(image,image->columns,image->rows,exception);
  if (status == MagickFalse)
    return(DestroyImageList(image));
  if (ase_header.color_depth == 8)
    {
      if (AcquireImageColormap(image,256,exception) == MagickFalse)
        ThrowReaderException(ResourceLimitError,"MemoryAllocationFailed");
    }
  if (AcquireMagickResource(ListLengthResource,ase_header.frames) == MagickFalse)
    ThrowReaderException(ResourceLimitError,"ListLengthExceedsLimit");
  switch (ase_header.color_depth)
  {
    case 32: pixels_size=(size_t) ase_header.width*ase_header.height*4; break;
    case 16: pixels_size=(size_t) ase_header.width*ase_header.height*2; break;
    default: pixels_size=(size_t) ase_header.width*ase_header.height; break;
  }
  frame_image=image;
  for (frame_idx=0; frame_idx < (size_t) ase_header.frames; frame_idx++)
  {
    if (frame_idx > 0)
      {
        AcquireNextImage(image_info,frame_image,exception);
        if (GetNextImageInList(frame_image) == (Image *) NULL)
          {
            CleanupASEReader();
            return(DestroyImageList(image));
          }
        frame_image=SyncNextImageInList(frame_image);
        frame_image->columns=ase_header.width;
        frame_image->rows=ase_header.height;
        frame_image->alpha_trait=BlendPixelTrait;
        frame_image->ticks_per_second=1000;
        frame_image->dispose=BackgroundDispose;
        if (ase_header.color_depth == 8)
          {
            if (AcquireImageColormap(frame_image,256,exception) ==
                MagickFalse)
              ThrowASEReaderException(ResourceLimitError,
                "MemoryAllocationFailed");
            (void) memcpy(frame_image->colormap,
              frame_image->previous->colormap,256*
              sizeof(*frame_image->colormap));
            frame_image->colors=frame_image->previous->colors;
          }
      }
    ase_frame.frame_size=ReadBlobLSBLong(image);
    ase_frame.frame_magic=ReadBlobLSBShort(image);
    if (ase_frame.frame_magic != ASE_FRAME_MAGIC)
      ThrowASEReaderException(CorruptImageError,"InvalidFrameHeader");
    ase_frame.chunk_count=ReadBlobLSBShort(image);
    ase_frame.duration=ReadBlobLSBShort(image);
    ase_frame.padding1=(uint8_t) ReadBlobByte(image);
    ase_frame.padding2=(uint8_t) ReadBlobByte(image);
    ase_frame.next_frame=ReadBlobLSBLong(image);  /* new chunk count */
    /*
      The 16-bit chunk count saturates at 0xFFFF; when the 32-bit field is
      non-zero it is authoritative.
    */
    chunk_count=ase_frame.chunk_count;
    if (ase_frame.next_frame != 0)
      chunk_count=ase_frame.next_frame;
    if (ase_frame.duration > 0)
      frame_image->delay=ase_frame.duration;
    if (image_info->ping != MagickFalse)
      {
        /*
          Only the ping path trusts frame_size (to skip the frame); a full
          decode walks the chunks, so writers that leave it 0 still work.
        */
        if (ase_frame.frame_size < 16)
          ThrowASEReaderException(CorruptImageError,"InvalidFrameHeader");
        if (SeekBlob(image,(MagickOffsetType) ase_frame.frame_size-16,
            SEEK_CUR) < 0)
          ThrowASEReaderException(CorruptImageError,"InvalidFrameHeader");
        continue;
      }
    status=SetImageExtent(frame_image,frame_image->columns,
      frame_image->rows,exception);
    if (status == MagickFalse)
      {
        CleanupASEReader();
        return(DestroyImageList(image));
      }
    if (AcquireMagickResource(MemoryResource,(MagickSizeType) pixels_size) == MagickFalse)
      ThrowASEReaderException(ResourceLimitError,"MemoryAllocationFailed");
    pixel_data=(uint8_t *) AcquireQuantumMemory(pixels_size,sizeof(uint8_t));
    if (pixel_data == (uint8_t *) NULL)
      {
        RelinquishMagickResource(MemoryResource,(MagickSizeType) pixels_size);
        ThrowASEReaderException(ResourceLimitError,"MemoryAllocationFailed");
      }
    if (ase_header.color_depth == 8)
      (void) memset(pixel_data,ase_header.palette_index,pixels_size);
    else
      (void) memset(pixel_data,0,pixels_size);
    canvas.pixels=pixel_data;
    canvas.width=ase_header.width;
    canvas.height=ase_header.height;
    canvas.color_depth=ase_header.color_depth;
    canvas.transparent_index=ase_header.palette_index;
    for (chunk_idx=0; chunk_idx < chunk_count; chunk_idx++)
    {
      size_t
        payload_size;

      ase_chunk.chunk_size=ReadBlobLSBLong(image);
      ase_chunk.chunk_type=ReadBlobLSBShort(image);
      if ((EOFBlob(image) != MagickFalse) || (ase_chunk.chunk_size < 6) ||
          (ase_chunk.chunk_size > 100*1024*1024))
        ThrowASEReaderException(CorruptImageError,"InvalidChunkSize");
      payload_size=ase_chunk.chunk_size-6;
      if (payload_size == 0)
        continue;
      if ((GetBlobSize(image) != 0) && ((MagickSizeType) payload_size >
          (GetBlobSize(image)-(MagickSizeType) TellBlob(image))))
        ThrowASEReaderException(CorruptImageError,"InvalidChunkSize");
      chunk_data=(uint8_t *) AcquireQuantumMemory(payload_size,
        sizeof(uint8_t));
      if (chunk_data == (uint8_t *) NULL)
        ThrowASEReaderException(ResourceLimitError,"MemoryAllocationFailed");
      count=(size_t) ReadBlob(image,payload_size,chunk_data);
      if (count != payload_size)
        ThrowASEReaderException(CorruptImageError,"UnableToReadImageData");
      switch (ase_chunk.chunk_type)
      {
        /* CEL chunk (0x2005): composite the raw or compressed cel image
           payload onto the frame canvas. */
        case 0x2005:
        {
          if (ReadASECelChunk(image,chunk_data,payload_size,&canvas,
              &layers,frame_idx,&cel_cache,exception) == MagickFalse)
            {
              CleanupASEReader();
              return(DestroyImageList(image));
            }
          break;
        }
        /* New palette chunk: populate the RGBA color table. */
        case 0x2019:
        {
          if (frame_image->storage_class == PseudoClass)
            ReadASEPaletteChunk(frame_image,chunk_data,payload_size);
          break;
        }
        /* Layer chunk: track visibility/blend mode/opacity for later cel
           compositing. */
        case 0x2004:
        {
          if (ReadASELayerChunk(image,chunk_data,payload_size,
              (ase_header.flags & 0x01) != 0 ? MagickTrue : MagickFalse,
              &layers,exception) == MagickFalse)
            {
              CleanupASEReader();
              return(DestroyImageList(image));
            }
          break;
        }
        default:
          break;
      }
      chunk_data=(uint8_t *) RelinquishMagickMemory(chunk_data);
    }
    pixels=pixel_data;
    switch (ase_header.color_depth)
    {
      case 32:
      {
        unsigned char
          *p;

        p=pixels;
        for (y=0; y < (ssize_t) frame_image->rows; y++)
        {
          q=QueueAuthenticPixels(frame_image,0,y,frame_image->columns,1,exception);
          if (q == (Quantum *) NULL)
            break;
          for (x=0; x < (ssize_t) frame_image->columns; x++)
          {
            SetPixelRed(frame_image,ScaleCharToQuantum(*p++),q);
            SetPixelGreen(frame_image,ScaleCharToQuantum(*p++),q);
            SetPixelBlue(frame_image,ScaleCharToQuantum(*p++),q);
            SetPixelAlpha(frame_image,ScaleCharToQuantum(*p++),q);
            q+=GetPixelChannels(frame_image);
          }
          if (SyncAuthenticPixels(frame_image,exception) == MagickFalse)
            break;
          if (SetImageProgress(frame_image,LoadImageTag,y,frame_image->rows) == MagickFalse)
            break;
        }
        break;
      }
      case 16:
      {
        unsigned char
          *p;

        p=pixels;
        for (y=0; y < (ssize_t) frame_image->rows; y++)
        {
          q=QueueAuthenticPixels(frame_image,0,y,frame_image->columns,1,exception);
          if (q == (Quantum *) NULL)
            break;
          for (x=0; x < (ssize_t) frame_image->columns; x++)
          {
            Quantum
              gray;

            gray=ScaleCharToQuantum(*p++);
            SetPixelRed(frame_image,gray,q);
            SetPixelGreen(frame_image,gray,q);
            SetPixelBlue(frame_image,gray,q);
            SetPixelAlpha(frame_image,ScaleCharToQuantum(*p++),q);
            q+=GetPixelChannels(frame_image);
          }
          if (SyncAuthenticPixels(frame_image,exception) == MagickFalse)
            break;
          if (SetImageProgress(frame_image,LoadImageTag,y,frame_image->rows) == MagickFalse)
            break;
        }
        break;
      }
      default:
      {
        MagickBooleanType
          opaque;

        size_t
          layer_index;

        unsigned char
          *p;

        /*
          The header names the palette entry that is transparent, whatever its
          alpha, unless a visible background layer covers the canvas.
        */
        opaque=MagickFalse;
        for (layer_index=0; layer_index < layers.count; layer_index++)
          if ((layers.layers[layer_index].visible != MagickFalse) &&
              (layers.layers[layer_index].background != MagickFalse))
            opaque=MagickTrue;
        if (opaque == MagickFalse)
          frame_image->colormap[ase_header.palette_index].alpha=
            (MagickRealType) TransparentAlpha;
        p=pixels;
        for (y=0; y < (ssize_t) frame_image->rows; y++)
        {
          q=QueueAuthenticPixels(frame_image,0,y,frame_image->columns,1,exception);
          if (q == (Quantum *) NULL)
            break;
          for (x=0; x < (ssize_t) frame_image->columns; x++)
          {
            ssize_t
              index;

            index=(ssize_t) *p++;
            if (index >= (ssize_t) frame_image->colors)
              index=0;
            SetPixelIndex(frame_image,(Quantum) index,q);
            SetPixelViaPixelInfo(frame_image,frame_image->colormap+index,q);
            q+=GetPixelChannels(frame_image);
          }
          if (SyncAuthenticPixels(frame_image,exception) == MagickFalse)
            break;
          if (SetImageProgress(frame_image,LoadImageTag,y,frame_image->rows) == MagickFalse)
            break;
        }
        break;
      }
    }
    RelinquishMagickResource(MemoryResource,(MagickSizeType) pixels_size);
    pixel_data=(uint8_t *) RelinquishMagickMemory(pixel_data);
    if (y < (ssize_t) frame_image->rows)
      ThrowASEReaderException(CorruptImageError,"UnableToReadImageData");
  }
  CleanupASEReader();
  if (EOFBlob(image) != MagickFalse)
    ThrowFileException(exception,CorruptImageError,"UnexpectedEndOfFile",
      image->filename);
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
%   R e g i s t e r A S E I m a g e                                           %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  RegisterASEImage() adds properties for the ASE image format to
%  the list of supported formats.  The properties include the image format
%  tag, a method to read and/or write the format, whether the format
%  supports the saving of more than one frame to the same file or blob,
%  whether the format supports native in-memory I/O, and a brief
%  description of the format.
%
%  The format of the RegisterASEImage method is:
%
%      size_t RegisterASEImage(void)
%
*/
ModuleExport size_t RegisterASEImage(void)
{
  MagickInfo
    *entry;

  entry=AcquireMagickInfo("ASE","ASE","Aseprite Sprite Format");
  entry->decoder=(DecodeImageHandler *) ReadASEImage;
  entry->encoder=(EncodeImageHandler *) WriteASEImage;
  entry->flags|=CoderDecoderSeekableStreamFlag;
  entry->flags|=CoderEncoderSeekableStreamFlag;
  entry->mime_type=ConstantString("image/x-aseprite");
  (void) RegisterMagickInfo(entry);
  entry=AcquireMagickInfo("ASE","ASEPRITE","Aseprite Sprite Format");
  entry->decoder=(DecodeImageHandler *) ReadASEImage;
  entry->encoder=(EncodeImageHandler *) WriteASEImage;
  entry->flags|=CoderDecoderSeekableStreamFlag;
  entry->flags|=CoderEncoderSeekableStreamFlag;
  entry->mime_type=ConstantString("image/x-aseprite");
  (void) RegisterMagickInfo(entry);
  return(MagickImageCoderSignature);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   U n r e g i s t e r A S E I m a g e                                       %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  UnregisterASEImage() removes format registrations made by the
%  ASE module from the list of supported formats.
%
%  The format of the UnregisterASEImage method is:
%
%      UnregisterASEImage(void)
%
*/
ModuleExport void UnregisterASEImage(void)
{
  (void) UnregisterMagickInfo("ASE");
  (void) UnregisterMagickInfo("ASEPRITE");
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   W r i t e A S E I m a g e                                                 %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  WriteASEImage() writes an image to an Aseprite sprite file.
%
%  The format of the WriteASEImage method is:
%
%      MagickBooleanType WriteASEImage(const ImageInfo *image_info,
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
static MagickBooleanType IsASEColormapShared(const Image *image)
{
  const Image
    *next;

  /*
    Indexed output carries a single palette, so every frame must be
    PseudoClass with the same colormap as the first frame.
  */
  if ((image->storage_class != PseudoClass) || (image->colors == 0) ||
      (image->colors > 256) || (image->colormap == (PixelInfo *) NULL))
    return(MagickFalse);
  for (next=image->next; next != (Image *) NULL; next=next->next)
  {
    size_t
      i;

    if ((next->storage_class != PseudoClass) ||
        (next->colors != image->colors) ||
        (next->colormap == (PixelInfo *) NULL))
      return(MagickFalse);
    for (i=0; i < image->colors; i++)
      if ((next->colormap[i].red != image->colormap[i].red) ||
          (next->colormap[i].green != image->colormap[i].green) ||
          (next->colormap[i].blue != image->colormap[i].blue) ||
          (next->colormap[i].alpha != image->colormap[i].alpha))
        return(MagickFalse);
  }
  return(MagickTrue);
}

static unsigned short ASEDelay(const Image *image)
{
  double
    delay_ms;

  size_t
    ticks_per_second;

  ticks_per_second=(image->ticks_per_second > 0) ?
    (size_t) image->ticks_per_second : 100;
  delay_ms=((double) image->delay*1000.0)/(double) ticks_per_second+0.5;
  if (delay_ms > 65535.0)
    delay_ms=65535.0;
  return((unsigned short) delay_ms);
}

static void WriteASECelHeader(Image *image,const size_t chunk_size,
  const unsigned short cel_type,const size_t cel_width,
  const size_t cel_height)
{
  (void) WriteBlobLSBLong(image,(unsigned int) chunk_size);
  (void) WriteBlobLSBShort(image,0x2005);
  (void) WriteBlobLSBShort(image,0);         /* layer index */
  (void) WriteBlobLSBShort(image,0);         /* x */
  (void) WriteBlobLSBShort(image,0);         /* y */
  (void) WriteBlobByte(image,255);           /* opacity */
  (void) WriteBlobLSBShort(image,cel_type);  /* 0 = raw, 2 = compressed */
  (void) WriteBlobLSBShort(image,0);         /* z-index */
  (void) WriteBlobPadding(image,5,'\0');     /* reserved */
  (void) WriteBlobLSBShort(image,(unsigned short) cel_width);
  (void) WriteBlobLSBShort(image,(unsigned short) cel_height);
}

static MagickBooleanType WriteASEImage(const ImageInfo *image_info,
  Image *image,ExceptionInfo *exception)
{
  const Quantum
    *q;

  Image
    *p;

  MagickBooleanType
    has_transparent,
    is_indexed,
    status;

  MagickOffsetType
    end_offset,
    file_size_offset,
    frame_size_offset,
    scene;

  size_t
    bytes_per_pixel,
    cel_height,
    cel_size,
    cel_width,
    chunk_count,
    color_depth,
    count,
    frame_count,
    frame_x,
    frame_y,
    pixel_count;

  ssize_t
    i;

  uint8_t
    *pixels,
    transparent_index;

  assert(image_info != (const ImageInfo *) NULL);
  assert(image_info->signature == MagickCoreSignature);
  assert(image != (Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",
      image_info->filename);
  status=OpenBlob(image_info,image,WriteBinaryBlobMode,exception);
  if (status == MagickFalse)
    return(status);
  /*
    The sprite format stores canvas size, frame count and per-cel sizes in
    16-bit fields; refuse anything that would silently truncate.
  */
  if ((image->columns == 0) || (image->rows == 0) ||
      (image->columns > 65535UL) || (image->rows > 65535UL))
    ThrowWriterException(ImageError,"WidthOrHeightExceedsLimit");
  frame_count=GetImageListLength(image);
  if (frame_count > 65535UL)
    ThrowWriterException(ImageError,"ListLengthExceedsLimit");
  /*
    Indexed (PseudoClass) image lists that share one colormap of 256 colors
    or fewer are written as 8bpp Indexed sprites with a real Palette Chunk;
    everything else is written as 32bpp RGBA.
  */
  is_indexed=IsASEColormapShared(image);
  has_transparent=MagickFalse;
  color_depth=(is_indexed != MagickFalse) ? 8 : 32;
  bytes_per_pixel=color_depth/8;
  pixel_count=image->columns*image->rows;
  if ((pixel_count*bytes_per_pixel+26) > 0xFFFFFFFFUL)
    ThrowWriterException(ImageError,"WidthOrHeightExceedsLimit");
  if (is_indexed == MagickFalse)
    for (p=image; p != (Image *) NULL; p=p->next)
      if (IssRGBCompatibleColorspace(p->colorspace) == MagickFalse)
        (void) TransformImageColorspace(p,sRGBColorspace,exception);
  transparent_index=0;
  if (is_indexed != MagickFalse)
    for (i=0; i < (ssize_t) image->colors; i++)
      if (image->colormap[i].alpha == (MagickRealType) TransparentAlpha)
        {
          transparent_index=(uint8_t) i;
          has_transparent=MagickTrue;
          break;
        }
  file_size_offset=TellBlob(image);
  (void) WriteBlobLSBLong(image,0);
  (void) WriteBlobLSBShort(image,ASE_MAGIC);
  (void) WriteBlobLSBShort(image,(unsigned short) frame_count);
  (void) WriteBlobLSBShort(image,(unsigned short) image->columns);
  (void) WriteBlobLSBShort(image,(unsigned short) image->rows);
  (void) WriteBlobLSBShort(image,(unsigned short) color_depth);
  (void) WriteBlobLSBLong(image,1);  /* flags: bit 0 = layer opacity has valid value */
  (void) WriteBlobLSBShort(image,ASEDelay(image));  /* deprecated speed */
  (void) WriteBlobLSBLong(image,0);
  (void) WriteBlobLSBLong(image,0);
  (void) WriteBlobByte(image,transparent_index);
  (void) WriteBlobByte(image,0);
  (void) WriteBlobByte(image,0);
  (void) WriteBlobByte(image,0);
  (void) WriteBlobLSBShort(image,(unsigned short) (is_indexed != MagickFalse ?
    image->colors : 0));  /* number of colors */
  (void) WriteBlobByte(image,1);  /* pixel width */
  (void) WriteBlobByte(image,1);  /* pixel height */
  (void) WriteBlobPadding(image,92,'\0');  /* grid x/y/width/height + reserved[84] */
  pixels=(uint8_t *) AcquireQuantumMemory(pixel_count,bytes_per_pixel);
  if (pixels == (uint8_t *) NULL)
    ThrowWriterException(ResourceLimitError,"MemoryAllocationFailed");
  scene=0;
  for (p=image; p != (Image *) NULL; p=p->next)
  {
    chunk_count=0;
    frame_size_offset=TellBlob(image);
    (void) WriteBlobLSBLong(image,0);
    (void) WriteBlobLSBShort(image,ASE_FRAME_MAGIC);
    (void) WriteBlobLSBShort(image,0);  /* old chunk count, patched below */
    (void) WriteBlobLSBShort(image,ASEDelay(p));
    (void) WriteBlobByte(image,0);
    (void) WriteBlobByte(image,0);
    (void) WriteBlobLSBLong(image,0);  /* new chunk count, patched below */
    if (p == image)
      {
        /*
          Write a single Layer Chunk (0x2004) describing the one layer all
          cels reference, so the file is well-formed for any Aseprite-
          compatible reader (not just our own).
        */
        (void) WriteBlobLSBLong(image,24);
        (void) WriteBlobLSBShort(image,0x2004);
        /*
          Every palette entry of a background layer is opaque; use one if the
          palette has no transparent entry, or index 0 would be transparent.
        */
        (void) WriteBlobLSBShort(image,(unsigned short) ((is_indexed !=
          MagickFalse) && (has_transparent == MagickFalse) ? 0x09 : 0x01));
        (void) WriteBlobLSBShort(image,0);  /* layer type: normal */
        (void) WriteBlobLSBShort(image,0);  /* child level */
        (void) WriteBlobLSBShort(image,0);  /* default width (ignored) */
        (void) WriteBlobLSBShort(image,0);  /* default height (ignored) */
        (void) WriteBlobLSBShort(image,0);  /* blend mode: normal */
        (void) WriteBlobByte(image,255);    /* opacity */
        (void) WriteBlobByte(image,0);
        (void) WriteBlobByte(image,0);
        (void) WriteBlobByte(image,0);
        (void) WriteBlobLSBShort(image,0);  /* layer name length */
        chunk_count++;
        if (is_indexed != MagickFalse)
          {
            /*
              Write the New Palette Chunk (0x2019) with the real colormap
              (including per-entry alpha), so the sprite's colors and
              transparency survive the round trip.
            */
            (void) WriteBlobLSBLong(image,(unsigned int) (20+image->colors*6+6));
            (void) WriteBlobLSBShort(image,0x2019);
            (void) WriteBlobLSBLong(image,(unsigned int) image->colors);
            (void) WriteBlobLSBLong(image,0);
            (void) WriteBlobLSBLong(image,(unsigned int) (image->colors-1));
            (void) WriteBlobLSBLong(image,0);
            (void) WriteBlobLSBLong(image,0);
            for (i=0; i < (ssize_t) image->colors; i++)
            {
              (void) WriteBlobLSBShort(image,0);
              (void) WriteBlobByte(image,ScaleQuantumToChar(
                ClampToQuantum(image->colormap[i].red)));
              (void) WriteBlobByte(image,ScaleQuantumToChar(
                ClampToQuantum(image->colormap[i].green)));
              (void) WriteBlobByte(image,ScaleQuantumToChar(
                ClampToQuantum(image->colormap[i].blue)));
              (void) WriteBlobByte(image,ScaleQuantumToChar(
                ClampToQuantum(image->colormap[i].alpha)));
            }
            chunk_count++;
          }
      }
    /*
      Each frame becomes one cel anchored at (0,0); a frame larger than the
      canvas is clipped so the cel never exceeds the declared sprite size,
      and the cel header always matches the bytes that follow it.
    */
    cel_width=MagickMin(p->columns,image->columns);
    cel_height=MagickMin(p->rows,image->rows);
    cel_size=cel_width*cel_height*bytes_per_pixel;
    if (cel_size == 0)
      {
        pixels=(uint8_t *) RelinquishMagickMemory(pixels);
        ThrowWriterException(ImageError,"WidthOrHeightExceedsLimit");
      }
    for (frame_y=0; frame_y < cel_height; frame_y++)
    {
      q=GetVirtualPixels(p,0,(ssize_t) frame_y,cel_width,1,exception);
      if (q == (const Quantum *) NULL)
        break;
      for (frame_x=0; frame_x < cel_width; frame_x++)
      {
        size_t
          offset;

        offset=(frame_y*cel_width+frame_x)*bytes_per_pixel;
        if (is_indexed != MagickFalse)
          pixels[offset]=(uint8_t) GetPixelIndex(p,q);
        else
          {
            pixels[offset]=ScaleQuantumToChar(GetPixelRed(p,q));
            pixels[offset+1]=ScaleQuantumToChar(GetPixelGreen(p,q));
            pixels[offset+2]=ScaleQuantumToChar(GetPixelBlue(p,q));
            pixels[offset+3]=ScaleQuantumToChar(GetPixelAlpha(p,q));
          }
        q+=GetPixelChannels(p);
      }
    }
    if (frame_y < cel_height)
      {
        pixels=(uint8_t *) RelinquishMagickMemory(pixels);
        ThrowWriterException(CorruptImageError,"UnableToWriteBlob");
      }
    if (image_info->compression == NoCompression)
      {
        WriteASECelHeader(image,cel_size+26,0,cel_width,cel_height);
        count=(size_t) WriteBlob(image,cel_size,pixels);
        chunk_count++;
        if (count != cel_size)
          {
            pixels=(uint8_t *) RelinquishMagickMemory(pixels);
            ThrowWriterException(FileOpenError,"UnableToWriteBlob");
          }
      }
    else
#if defined(MAGICKCORE_ZLIB_DELEGATE)
    {
      uLongf
        compressed_size;

      uint8_t
        *compressed;

      compressed_size=compressBound((uLong) cel_size);
      compressed=(uint8_t *) AcquireQuantumMemory((size_t) compressed_size,
        sizeof(uint8_t));
      if (compressed == (uint8_t *) NULL)
        {
          pixels=(uint8_t *) RelinquishMagickMemory(pixels);
          ThrowWriterException(ResourceLimitError,"MemoryAllocationFailed");
        }
      if (compress2(compressed,&compressed_size,pixels,(uLong) cel_size,
          Z_BEST_COMPRESSION) != Z_OK)
        {
          compressed=(uint8_t *) RelinquishMagickMemory(compressed);
          pixels=(uint8_t *) RelinquishMagickMemory(pixels);
          ThrowWriterException(CorruptImageError,"UnableToCompressImage");
        }
      WriteASECelHeader(image,(size_t) compressed_size+26,2,cel_width,
        cel_height);
      count=(size_t) WriteBlob(image,(size_t) compressed_size,compressed);
      compressed=(uint8_t *) RelinquishMagickMemory(compressed);
      chunk_count++;
      if (count != (size_t) compressed_size)
        {
          pixels=(uint8_t *) RelinquishMagickMemory(pixels);
          ThrowWriterException(FileOpenError,"UnableToWriteBlob");
        }
    }
#else
    {
      pixels=(uint8_t *) RelinquishMagickMemory(pixels);
      (void) ThrowMagickException(exception,GetMagickModule(),
        MissingDelegateError,"DelegateLibrarySupportNotBuiltIn","`%s' (ZLIB)",
        image->filename);
      (void) CloseBlob(image);
      return(MagickFalse);
    }
#endif
    end_offset=TellBlob(image);
    (void) SeekBlob(image,frame_size_offset,SEEK_SET);
    (void) WriteBlobLSBLong(image,(unsigned int) (end_offset-frame_size_offset));
    (void) SeekBlob(image,frame_size_offset+6,SEEK_SET);
    (void) WriteBlobLSBShort(image,(unsigned short) MagickMin(chunk_count,
      0xFFFF));
    (void) SeekBlob(image,frame_size_offset+12,SEEK_SET);
    (void) WriteBlobLSBLong(image,(unsigned int) chunk_count);
    (void) SeekBlob(image,0,SEEK_END);
    status=SetImageProgress(image,SaveImagesTag,scene++,frame_count);
    if (status == MagickFalse)
      break;
  }
  pixels=(uint8_t *) RelinquishMagickMemory(pixels);
  end_offset=TellBlob(image);
  (void) SeekBlob(image,file_size_offset,SEEK_SET);
  (void) WriteBlobLSBLong(image,(unsigned int) end_offset);
  (void) SeekBlob(image,0,SEEK_END);
  if (CloseBlob(image) == MagickFalse)
    status=MagickFalse;
  return(status);
}
