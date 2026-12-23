/*
  Copyright @ 1999 ImageMagick Studio LLC, a non-profit organization
  dedicated to making software imaging solutions freely available.

  You may not use this file except in compliance with the License.  You may
  obtain a copy of the License at

    https://imagemagick.org/license/

  Unless required by applicable law or agreed to in writing, software
  distributed under the License is distributed on an "AS IS" BASIS,
  WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
  See the License for the specific language governing permissions and
  limitations under the License.

  MagickCore private image drawing methods.
*/
#ifndef MAGICKCORE_DRAW_PRIVATE_H
#define MAGICKCORE_DRAW_PRIVATE_H

#include <assert.h>
#include <math.h>
#include "MagickCore/cache.h"
#include "MagickCore/draw.h"
#include "MagickCore/image.h"
#include "MagickCore/memory_.h"
#include "MagickCore/pixel.h"

#if defined(__cplusplus) || defined(c_plusplus)
extern "C" {
#endif

/*
  Pattern, gradient, and clip-path definitions are kept as image artifacts
  under a name that comes from the MVG / SVG being rendered.  They live in a
  reserved namespace so drawing content cannot set (or shadow) the per-image
  defines that other parts of ImageMagick read, e.g. identify:features.
*/
#define MVGDefinitionArtifactPrefix  "mvg:definition:"

static inline void GetFillColor(const DrawInfo *draw_info,const ssize_t x,
  const ssize_t y,PixelInfo *fill,ExceptionInfo *exception)
{
  Image
    *pattern;

  assert(draw_info != (const DrawInfo *) NULL);
  assert(fill != (PixelInfo *) NULL);
  pattern=draw_info->fill_pattern;
  if (pattern == (Image *) NULL)
    {
      *fill=draw_info->fill;
      return;
    }
  if (GetOneVirtualPixelInfo(pattern,TileVirtualPixelMethod,x+
        pattern->tile_offset.x,y+pattern->tile_offset.y,fill,
        exception) == MagickFalse)
    {
      /*
        Pattern lookup failed: fall back to the solid fill color rather
        than painting whatever GetOneVirtualPixelInfo() left behind.
      */
      *fill=draw_info->fill;
      return;
    }
  if (fabs(draw_info->fill_alpha-(double) TransparentAlpha) >= MagickEpsilon)
    fill->alpha*=QuantumScale*draw_info->fill_alpha;
}

static inline void GetStrokeColor(const DrawInfo *draw_info,const ssize_t x,
  const ssize_t y,PixelInfo *stroke,ExceptionInfo *exception)
{
  Image
    *pattern;

  assert(draw_info != (const DrawInfo *) NULL);
  assert(stroke != (PixelInfo *) NULL);
  pattern=draw_info->stroke_pattern;
  if (pattern == (Image *) NULL)
    {
      *stroke=draw_info->stroke;
      return;
    }
  if (GetOneVirtualPixelInfo(pattern,TileVirtualPixelMethod,x+
        pattern->tile_offset.x,y+pattern->tile_offset.y,stroke,
        exception) == MagickFalse)
    {
      /*
        Pattern lookup failed: fall back to the solid stroke color rather
        than painting whatever GetOneVirtualPixelInfo() left behind.
      */
      *stroke=draw_info->stroke;
      return;
    }
  if (fabs(draw_info->stroke_alpha-(double) TransparentAlpha) >= MagickEpsilon)
    stroke->alpha*=QuantumScale*draw_info->stroke_alpha;
}

#if defined(__cplusplus) || defined(c_plusplus)
}
#endif

#endif
