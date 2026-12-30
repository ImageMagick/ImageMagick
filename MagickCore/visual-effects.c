/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%                   V   V  IIIII  SSSSS  U   U   AAA   L                      %
%                   V   V    I    SS     U   U  A   A  L                      %
%                   V   V    I     SSS   U   U  AAAAA  L                      %
%                    V V     I       SS  U   U  A   A  L                      %
%                     V    IIIII  SSSSS   UUU   A   A  LLLLL                  %
%                                                                             %
%                EEEEE  FFFFF  FFFFF  EEEEE  CCCC  TTTTT  SSSSS               %
%                E      F      F      E     C        T    SS                  %
%                EEE    FFF    FFF    EEE   C        T     SSS                %
%                E      F      F      E     C        T       SS               %
%                EEEEE  F      F      EEEEE  CCCC    T    SSSSS               %
%                                                                             %
%                                                                             %
%                   MagickCore Image Special Effects Methods                  %
%                                                                             %
%                               Software Design                               %
%                                    Cristy                                   %
%                                 October 1996                                %
%                                                                             %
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
%
*/

/*
  Include declarations.
*/
#include "MagickCore/studio.h"
#include "MagickCore/accelerate-private.h"
#include "MagickCore/annotate.h"
#include "MagickCore/artifact.h"
#include "MagickCore/attribute.h"
#include "MagickCore/cache.h"
#include "MagickCore/cache-private.h"
#include "MagickCore/cache-view.h"
#include "MagickCore/channel.h"
#include "MagickCore/color.h"
#include "MagickCore/color-private.h"
#include "MagickCore/colorspace-private.h"
#include "MagickCore/composite.h"
#include "MagickCore/composite-private.h"
#include "MagickCore/decorate.h"
#include "MagickCore/distort.h"
#include "MagickCore/draw.h"
#include "MagickCore/effect.h"
#include "MagickCore/enhance.h"
#include "MagickCore/exception.h"
#include "MagickCore/exception-private.h"
#include "MagickCore/gem.h"
#include "MagickCore/gem-private.h"
#include "MagickCore/geometry.h"
#include "MagickCore/layer.h"
#include "MagickCore/list.h"
#include "MagickCore/log.h"
#include "MagickCore/image.h"
#include "MagickCore/image-private.h"
#include "MagickCore/magick.h"
#include "MagickCore/memory_.h"
#include "MagickCore/memory-private.h"
#include "MagickCore/monitor.h"
#include "MagickCore/monitor-private.h"
#include "MagickCore/option.h"
#include "MagickCore/pixel.h"
#include "MagickCore/pixel-accessor.h"
#include "MagickCore/property.h"
#include "MagickCore/quantum.h"
#include "MagickCore/quantum-private.h"
#include "MagickCore/random_.h"
#include "MagickCore/random-private.h"
#include "MagickCore/resample.h"
#include "MagickCore/resample-private.h"
#include "MagickCore/resize.h"
#include "MagickCore/resource_.h"
#include "MagickCore/splay-tree.h"
#include "MagickCore/statistic.h"
#include "MagickCore/string_.h"
#include "MagickCore/string-private.h"
#include "MagickCore/thread-private.h"
#include "MagickCore/threshold.h"
#include "MagickCore/transform.h"
#include "MagickCore/transform-private.h"
#include "MagickCore/utility.h"
#include "MagickCore/visual-effects.h"

/*
  Define declarations.
*/
#define MaxWarpSamples  8

/*
  Typedef declarations.
*/
typedef struct _WarpInfo
{
  PointInfo
    center,
    scale;

  double
    amount,
    period,
    radius;
} WarpInfo;

/*
  Source offset, and optionally its partial derivatives, of a destination pixel:
  x.y is the change in the source x-offset per unit of destination y.
*/
typedef struct _WarpGradient
{
  PointInfo
    x,
    y;
} WarpGradient;

typedef void
  (*WarpMethod)(const WarpInfo *,const double,const double,PointInfo *,
    WarpGradient *);

/*
  The effects that are defined in terms of red, green, and blue share these
  methods.  A gray image is promoted to the RGB colorspace with the same
  transfer function, so the pixel values keep their meaning.  Any other
  colorspace (e.g. CMYK, Lab) is transformed to sRGB, and back again once the
  effect is complete.
*/
static inline MagickBooleanType PromoteGrayImage(Image *image,
  ExceptionInfo *exception)
{
  if (IsGrayColorspace(image->colorspace) == MagickFalse)
    return(MagickTrue);
  return(SetImageColorspace(image,image->colorspace == LinearGRAYColorspace ?
    RGBColorspace : sRGBColorspace,exception));
}

static inline MagickBooleanType IsRGBEffectImage(const Image *image)
{
  if (image->colorspace == UndefinedColorspace)
    return(MagickTrue);
  return(IssRGBCompatibleColorspace(image->colorspace));
}

static inline MagickBooleanType AcquireRGBEffectImage(Image *effect_image,
  ExceptionInfo *exception)
{
  if (IsRGBEffectImage(effect_image) != MagickFalse)
    return(MagickTrue);
  return(TransformImageColorspace(effect_image,sRGBColorspace,exception));
}

static inline MagickBooleanType RestoreEffectColorspace(const Image *image,
  Image *effect_image,ExceptionInfo *exception)
{
  if (IsRGBEffectImage(image) != MagickFalse)
    return(MagickTrue);
  return(TransformImageColorspace(effect_image,image->colorspace,exception));
}

/*
  WarpPixelChannels() interpolates the source pixel that the warp method maps
  to (x,y).  Where the warp shrinks the image, one interpolated sample skips
  over source pixels and the result is aliased.  There, average a grid of
  samples across the area of the pixel instead.  The grid is aligned with the
  direction the pixel is stretched the most, with a sample per source pixel.
  Colors are weighted by alpha.  Elsewhere, and for methods that select rather
  than blend pixels, a single sample is taken.
*/
static MagickBooleanType WarpPixelChannels(const Image *image,
  const CacheView *image_view,const Image *warp_image,
  const PixelInterpolateMethod method,const WarpMethod warp,
  const WarpInfo *warp_info,const double x,const double y,
  const Quantum *magick_restrict p,Quantum *magick_restrict q,
  ExceptionInfo *exception)
{
#define IsUsableOffset(offset)  ((fabs((offset).x) <= 1.0e9) && \
  (fabs((offset).y) <= 1.0e9))

  double
    count,
    extent,
    gamma,
    sum[MaxPixelChannels];

  PixelInterpolateMethod
    interpolate;

  PointInfo
    axis,
    offset;

  Quantum
    pixel[MaxPixelChannels];

  ssize_t
    columns,
    i,
    rows,
    u,
    v;

  WarpGradient
    gradient;

  warp(warp_info,x,y,&offset,&gradient);
  interpolate=method == UndefinedInterpolatePixel ? image->interpolate : method;
  axis.x=1.0;
  axis.y=0.0;
  columns=1;
  rows=1;
  extent=gradient.x.x*gradient.x.x+gradient.x.y*gradient.x.y+gradient.y.x*
    gradient.y.x+gradient.y.y*gradient.y.y;
  if (!(extent < 2.25) && (interpolate != NearestInterpolatePixel) &&
      (interpolate != IntegerInterpolatePixel) &&
      (interpolate != BackgroundInterpolatePixel))
    {
      double
        cross,
        delta,
        major,
        minor,
        theta;

      /*
        The singular values of the gradient are the most and the least the pixel
        is stretched.  A comparison with NaN selects MaxWarpSamples.
      */
      cross=gradient.x.x*gradient.x.y+gradient.y.x*gradient.y.y;
      delta=0.5*(gradient.x.x*gradient.x.x+gradient.y.x*gradient.y.x-
        gradient.x.y*gradient.x.y-gradient.y.y*gradient.y.y);
      theta=sqrt(delta*delta+cross*cross);
      major=sqrt(0.5*extent+theta);
      minor=sqrt(MagickMax(0.5*extent-theta,0.0));
      columns=major < (double) MaxWarpSamples ? (ssize_t) (major+0.5) :
        MaxWarpSamples;
      rows=minor < (double) MaxWarpSamples ? (ssize_t) (minor+0.5) :
        MaxWarpSamples;
      theta=0.5*atan2(cross,delta);
      if (IsNaN(theta) == 0)
        {
          axis.x=cos(theta);
          axis.y=sin(theta);
        }
    }
  if ((columns <= 1) && (rows <= 1) && IsUsableOffset(offset))
    return(InterpolatePixelChannels(image,image_view,warp_image,method,
      offset.x,offset.y,q,exception));
  columns=MagickMax(columns,1);
  rows=MagickMax(rows,1);
  count=0.0;
  gamma=0.0;
  (void) memset(pixel,0,sizeof(pixel));
  (void) memset(sum,0,sizeof(sum));
  for (v=0; v < rows; v++)
    for (u=0; u < columns; u++)
    {
      double
        alpha;

      PointInfo
        delta;

      delta.x=((double) u+0.5)/(double) columns-0.5;
      delta.y=((double) v+0.5)/(double) rows-0.5;
      warp(warp_info,x+axis.x*delta.x-axis.y*delta.y,y+axis.y*delta.x+axis.x*
        delta.y,&offset,(WarpGradient *) NULL);
      if (!IsUsableOffset(offset))
        continue;
      if (InterpolatePixelChannels(image,image_view,warp_image,method,offset.x,
            offset.y,pixel,exception) == MagickFalse)
        return(MagickFalse);
      alpha=1.0;
      if (warp_image->alpha_trait != UndefinedPixelTrait)
        alpha=QuantumScale*(double) GetPixelAlpha(warp_image,pixel);
      count++;
      gamma+=alpha;
      for (i=0; i < (ssize_t) GetPixelChannels(warp_image); i++)
      {
        PixelChannel channel = GetPixelChannelChannel(warp_image,i);
        PixelTrait traits = GetPixelChannelTraits(warp_image,channel);
        sum[i]+=((traits & BlendPixelTrait) != 0 ? alpha : 1.0)*
          (double) pixel[i];
      }
    }
  for (i=0; i < (ssize_t) GetPixelChannels(warp_image); i++)
  {
    PixelChannel channel = GetPixelChannelChannel(warp_image,i);
    PixelTrait traits = GetPixelChannelTraits(warp_image,channel);
    PixelTrait image_traits = GetPixelChannelTraits(image,channel);
    if ((traits == UndefinedPixelTrait) ||
        (image_traits == UndefinedPixelTrait))
      continue;
    if (count == 0.0)
      {
        /*
          There is no usable offset; copy the source pixel rather than leave
          the queued pixel uninitialized.
        */
        q[i]=GetPixelChannel(image,channel,p);
        continue;
      }
    if ((traits & UpdatePixelTrait) == 0)
      {
        q[i]=pixel[i];
        continue;
      }
    if ((traits & BlendPixelTrait) != 0)
      q[i]=ClampToQuantum(MagickSafeReciprocal(gamma)*sum[i]);
    else
      q[i]=ClampToQuantum(sum[i]/count);
  }
  return(MagickTrue);
}

static inline void SetWarpInfo(const Image *image,WarpInfo *warp_info)
{
  /*
    Pixels are sampled at integer coordinates, so the image spans [-0.5,
    columns-0.5] and its center is (columns-1)/2.
  */
  (void) memset(warp_info,0,sizeof(*warp_info));
  warp_info->center.x=0.5*((double) image->columns-1.0);
  warp_info->center.y=0.5*((double) image->rows-1.0);
  warp_info->radius=0.5*(double) MagickMax(image->columns,image->rows);
  warp_info->scale.x=1.0;
  warp_info->scale.y=1.0;
  if (image->columns > image->rows)
    warp_info->scale.y=(double) image->columns/(double) image->rows;
  else
    if (image->columns < image->rows)
      warp_info->scale.x=(double) image->rows/(double) image->columns;
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%     A d d N o i s e I m a g e                                               %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  AddNoiseImage() adds random noise to the image.
%
%  The format of the AddNoiseImage method is:
%
%      Image *AddNoiseImage(const Image *image,const NoiseType noise_type,
%        const double attenuate,ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image: the image.
%
%    o noise_type:  The type of noise: Uniform, Gaussian, Multiplicative,
%      Impulse, Laplacian, or Poisson.
%
%    o attenuate:  attenuate the random distribution.
%
%    o exception: return any errors or warnings in this structure.
%
*/
MagickExport Image *AddNoiseImage(const Image *image,const NoiseType noise_type,
  const double attenuate,ExceptionInfo *exception)
{
#define AddNoiseImageTag  "AddNoise/Image"

  CacheView
    *image_view,
    *noise_view;

  Image
    *noise_image;

  MagickBooleanType
    status;

  MagickOffsetType
    progress;

  RandomInfo
    **magick_restrict random_info;

  ssize_t
    y;

#if defined(MAGICKCORE_OPENMP_SUPPORT)
  unsigned long
    key;
#endif

  /*
    Initialize noise image attributes.
  */
  assert(image != (const Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
  noise_image=CloneImage(image,0,0,MagickTrue,exception);
  if (noise_image == (Image *) NULL)
    return((Image *) NULL);
  if (SetImageStorageClass(noise_image,DirectClass,exception) == MagickFalse)
    {
      noise_image=DestroyImage(noise_image);
      return((Image *) NULL);
    }
  /*
    Add noise in each row.
  */
  status=MagickTrue;
  progress=0;
  random_info=AcquireRandomInfoTLS();
  image_view=AcquireVirtualCacheView(image,exception);
  noise_view=AcquireAuthenticCacheView(noise_image,exception);
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  key=GetRandomSecretKey(random_info[0]);
  #pragma omp parallel for schedule(static) shared(progress,status) \
    magick_number_threads_capped(image,noise_image,image->rows, \
      key == ~0UL ? 0 : 2,GetRandomInfoTLSCount(random_info))
#endif
  for (y=0; y < (ssize_t) image->rows; y++)
  {
    const int
      id = GetOpenMPThreadId();

    MagickBooleanType
      sync;

    const Quantum
      *magick_restrict p;

    ssize_t
      x;

    Quantum
      *magick_restrict q;

    if (status == MagickFalse)
      continue;
    p=GetCacheViewVirtualPixels(image_view,0,y,image->columns,1,exception);
    q=QueueCacheViewAuthenticPixels(noise_view,0,y,noise_image->columns,1,
      exception);
    if ((p == (const Quantum *) NULL) || (q == (Quantum *) NULL))
      {
        status=MagickFalse;
        continue;
      }
    for (x=0; x < (ssize_t) image->columns; x++)
    {
      ssize_t
        i;

      for (i=0; i < (ssize_t) GetPixelChannels(image); i++)
      {
        PixelChannel channel = GetPixelChannelChannel(image,i);
        PixelTrait traits = GetPixelChannelTraits(image,channel);
        PixelTrait noise_traits=GetPixelChannelTraits(noise_image,channel);
        if ((traits == UndefinedPixelTrait) ||
            (noise_traits == UndefinedPixelTrait))
          continue;
        if ((noise_traits & CopyPixelTrait) != 0)
          {
            SetPixelChannel(noise_image,channel,p[i],q);
            continue;
          }
        SetPixelChannel(noise_image,channel,ClampToQuantum(
          GenerateDifferentialNoise(random_info[id],p[i],noise_type,attenuate)),
          q);
      }
      p+=(ptrdiff_t) GetPixelChannels(image);
      q+=(ptrdiff_t) GetPixelChannels(noise_image);
    }
    sync=SyncCacheViewAuthenticPixels(noise_view,exception);
    if (sync == MagickFalse)
      status=MagickFalse;
    if (image->progress_monitor != (MagickProgressMonitor) NULL)
      {
        MagickBooleanType
          proceed;

#if defined(MAGICKCORE_OPENMP_SUPPORT)
        #pragma omp atomic
#endif
        progress++;
        proceed=SetImageProgress(image,AddNoiseImageTag,progress,image->rows);
        if (proceed == MagickFalse)
          status=MagickFalse;
      }
  }
  noise_view=DestroyCacheView(noise_view);
  image_view=DestroyCacheView(image_view);
  random_info=DestroyRandomInfoTLS(random_info);
  if (status == MagickFalse)
    noise_image=DestroyImage(noise_image);
  return(noise_image);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%     B l u e S h i f t I m a g e                                             %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  BlueShiftImage() mutes the colors of the image to simulate a scene at
%  nighttime in the moonlight.  In dim light vision passes from the cones to the
%  rods, which do not sense color and favor short wavelengths:  the scene is
%  dark, colors fade, reds darken more than blues, and what remains has a bluish
%  cast.  The rod response is estimated with the approximation of Larson, et al.,
%  "A Visibility Matching Tone Reproduction Operator for High Dynamic Range
%  Scenes", as used by Jensen, et al., "Night Rendering".
%
%  The format of the BlueShiftImage method is:
%
%      Image *BlueShiftImage(const Image *image,const double factor,
%        ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image: the image.
%
%    o factor: the shift factor, the amount of light.  Larger values give a
%      brighter, less blue result.  1.5 is a good starting point.
%
%    o exception: return any errors or warnings in this structure.
%
*/
MagickExport Image *BlueShiftImage(const Image *image,const double factor,
  ExceptionInfo *exception)
{
#define BlueShiftImageTag  "BlueShift/Image"
#define BlueShiftFactor  1.5  /* halves the light */
#define BlueShiftWhite  2.5731  /* rod response to the D65 white point */

  CacheView
    *shift_view;

  double
    cones,
    exposure;

  Image
    *shift_image;

  MagickBooleanType
    linear,
    status;

  MagickOffsetType
    progress;

  ssize_t
    y;

  /*
    Allocate blue shift image.
  */
  assert(image != (const Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
  shift_image=CloneImage(image,0,0,MagickTrue,exception);
  if (shift_image == (Image *) NULL)
    return((Image *) NULL);
  if (SetImageStorageClass(shift_image,DirectClass,exception) == MagickFalse)
    {
      shift_image=DestroyImage(shift_image);
      return((Image *) NULL);
    }
  if ((PromoteGrayImage(shift_image,exception) == MagickFalse) ||
      (AcquireRGBEffectImage(shift_image,exception) == MagickFalse))
    {
      shift_image=DestroyImage(shift_image);
      return((Image *) NULL);
    }
  linear=IsRGBColorspace(shift_image->colorspace);
  /*
    The brighter the scene, the more the cones contribute.
  */
  exposure=MagickMax(factor,0.0)/(MagickMax(factor,0.0)+BlueShiftFactor);
  cones=MagickMax(factor,0.0)/(MagickMax(factor,0.0)+3.0*BlueShiftFactor);
  /*
    Blue-shift DirectClass image.
  */
  status=MagickTrue;
  progress=0;
  shift_view=AcquireAuthenticCacheView(shift_image,exception);
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  #pragma omp parallel for schedule(static) shared(progress,status) \
    magick_number_threads(image,shift_image,image->rows,1)
#endif
  for (y=0; y < (ssize_t) image->rows; y++)
  {
    MagickBooleanType
      sync;

    Quantum
      *magick_restrict q;

    ssize_t
      x;

    if (status == MagickFalse)
      continue;
    q=GetCacheViewAuthenticPixels(shift_view,0,y,shift_image->columns,1,
      exception);
    if (q == (Quantum *) NULL)
      {
        status=MagickFalse;
        continue;
      }
    for (x=0; x < (ssize_t) shift_image->columns; x++)
    {
      double
        blue,
        green,
        red,
        rods,
        X,
        Y,
        Z;

      red=(double) GetPixelRed(shift_image,q);
      green=(double) GetPixelGreen(shift_image,q);
      blue=(double) GetPixelBlue(shift_image,q);
      if (linear == MagickFalse)
        {
          red=DecodePixelGamma(red);
          green=DecodePixelGamma(green);
          blue=DecodePixelGamma(blue);
        }
      red=MagickMax(red,0.0);
      green=MagickMax(green,0.0);
      blue=MagickMax(blue,0.0);
      X=0.4124564*red+0.3575761*green+0.1804375*blue;
      Y=0.2126729*red+0.7151522*green+0.0721750*blue;
      Z=0.0193339*red+0.1191920*green+0.9503041*blue;
      rods=0.0;
      if (X > 0.0)
        rods=MagickMax(Y*(1.33*(1.0+(Y+Z)/X)-1.68)/BlueShiftWhite,0.0);
      /*
        Dim the light, and mix the cone response with the bluish rod response.
      */
      red=exposure*(cones*red+(1.0-cones)*0.3*rods);
      green=exposure*(cones*green+(1.0-cones)*0.5*rods);
      blue=exposure*(cones*blue+(1.0-cones)*rods);
      if (linear == MagickFalse)
        {
          red=EncodePixelGamma(red);
          green=EncodePixelGamma(green);
          blue=EncodePixelGamma(blue);
        }
      SetPixelRed(shift_image,ClampToQuantum(red),q);
      SetPixelGreen(shift_image,ClampToQuantum(green),q);
      SetPixelBlue(shift_image,ClampToQuantum(blue),q);
      q+=(ptrdiff_t) GetPixelChannels(shift_image);
    }
    sync=SyncCacheViewAuthenticPixels(shift_view,exception);
    if (sync == MagickFalse)
      status=MagickFalse;
    if (image->progress_monitor != (MagickProgressMonitor) NULL)
      {
        MagickBooleanType
          proceed;

#if defined(MAGICKCORE_OPENMP_SUPPORT)
        #pragma omp atomic
#endif
        progress++;
        proceed=SetImageProgress(image,BlueShiftImageTag,progress,image->rows);
        if (proceed == MagickFalse)
          status=MagickFalse;
      }
  }
  shift_view=DestroyCacheView(shift_view);
  if (status != MagickFalse)
    status=RestoreEffectColorspace(image,shift_image,exception);
  if (status == MagickFalse)
    shift_image=DestroyImage(shift_image);
  return(shift_image);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%     C h a r c o a l I m a g e                                               %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  CharcoalImage() simulates a charcoal drawing.  Three layers are combined:
%
%    o strokes: contours are found with the local standard deviation of the
%      intensity.  It responds equally to either side of an edge, so strokes
%      are centered on the contour and thin dark lines stay solid.
%
%    o tone: shadows are filled in with soft shading.
%
%    o tooth: the grain of the paper breaks up partial coverage.  Bare paper
%      stays white and the heaviest strokes stay solid.  The grain depends only
%      on the pixel location, so results are reproducible.
%
%  Any transparency in the image is preserved.
%
%  The format of the CharcoalImage method is:
%
%      Image *CharcoalImage(const Image *image,const double radius,
%        const double sigma,ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image: the image.
%
%    o radius: the radius of the pixel neighborhood.  Larger values give
%      broader strokes.
%
%    o sigma: the standard deviation of the Gaussian, in pixels, that softens
%      the strokes and shading.
%
%    o exception: return any errors or warnings in this structure.
%
*/

static inline double CharcoalNoise(const ssize_t x,const ssize_t y)
{
  MagickSizeType
    hash;

  /*
    Map a pixel location to a repeatable value in [0,1).
  */
  hash=(MagickSizeType) x*MagickULLConstant(0x9e3779b97f4a7c15)+
    (MagickSizeType) y*MagickULLConstant(0xc2b2ae3d27d4eb4f);
  hash=(hash ^ (hash >> 30))*MagickULLConstant(0xbf58476d1ce4e5b9);
  hash=(hash ^ (hash >> 27))*MagickULLConstant(0x94d049bb133111eb);
  hash^=hash >> 31;
  return((double) (hash >> 32)/4294967296.0);
}

static inline double CharcoalTooth(const ssize_t x,const ssize_t y)
{
  /*
    Paper tooth in [0,1): random grain softened with a 3x3 binomial filter.
  */
  return((CharcoalNoise(x-1,y-1)+CharcoalNoise(x+1,y-1)+
    CharcoalNoise(x-1,y+1)+CharcoalNoise(x+1,y+1)+2.0*(CharcoalNoise(x,y-1)+
    CharcoalNoise(x-1,y)+CharcoalNoise(x+1,y)+CharcoalNoise(x,y+1))+
    4.0*CharcoalNoise(x,y))/16.0);
}

MagickExport Image *CharcoalImage(const Image *image,const double radius,
  const double sigma,ExceptionInfo *exception)
{
#define CharcoalImageTag  "Charcoal/Image"
#define CharcoalMinimumContrast  0.05
#define CharcoalToneStrength  0.5
#define CharcoalToothStrength  2.6

  CacheView
    *charcoal_view,
    *stroke_view,
    *tone_view;

  double
    gain,
    mean,
    standard_deviation;

  Image
    *charcoal_image,
    *edge_image,
    *stroke_image,
    *tone_image;

  MagickBooleanType
    status;

  MagickOffsetType
    progress;

  size_t
    width;

  ssize_t
    y;

  assert(image != (Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
  /*
    Reduce the image to its perceptual intensity as seen on white paper.
  */
  charcoal_image=CloneImage(image,0,0,MagickTrue,exception);
  if (charcoal_image == (Image *) NULL)
    return((Image *) NULL);
  (void) SetPixelChannelMask(charcoal_image,AllChannels);
  status=TransformImageColorspace(charcoal_image,sRGBColorspace,exception);
  if ((status != MagickFalse) &&
      ((charcoal_image->alpha_trait & BlendPixelTrait) != 0))
    {
      (void) QueryColorCompliance("#ffffff",AllCompliance,
        &charcoal_image->background_color,exception);
      status=SetImageAlphaChannel(charcoal_image,RemoveAlphaChannel,exception);
      charcoal_image->background_color=image->background_color;
    }
  if (status != MagickFalse)
    status=GrayscaleImage(charcoal_image,image->intensity,exception);
  if (status != MagickFalse)
    status=TransformImageColorspace(charcoal_image,GRAYColorspace,exception);
  if (status != MagickFalse)
    status=ClampImage(charcoal_image,exception);
  if (status == MagickFalse)
    return(DestroyImage(charcoal_image));
  /*
    Find the contours and soften both the contours and shading.
  */
  width=GetOptimalKernelWidth1D(radius,0.5);
  edge_image=StatisticImage(charcoal_image,StandardDeviationStatistic,width,
    width,exception);
  if (edge_image == (Image *) NULL)
    return(DestroyImage(charcoal_image));
  stroke_image=BlurImage(edge_image,radius,sigma,exception);
  edge_image=DestroyImage(edge_image);
  if (stroke_image == (Image *) NULL)
    return(DestroyImage(charcoal_image));
  tone_image=BlurImage(charcoal_image,radius,sigma,exception);
  if (tone_image == (Image *) NULL)
    {
      stroke_image=DestroyImage(stroke_image);
      return(DestroyImage(charcoal_image));
    }
  status=GetImageMean(stroke_image,&mean,&standard_deviation,exception);
  if (status == MagickFalse)
    {
      tone_image=DestroyImage(tone_image);
      stroke_image=DestroyImage(stroke_image);
      return(DestroyImage(charcoal_image));
    }
  /*
    Scale the strongest contours to full pressure.  The lower bound on the
    contrast prevents noise or a faint contour from turning into a bold stroke.
  */
  gain=MagickSafeReciprocal(MagickMax(mean+2.0*standard_deviation,
    CharcoalMinimumContrast*(double) QuantumRange));
  /*
    Charcoal image.
  */
  progress=0;
  stroke_view=AcquireVirtualCacheView(stroke_image,exception);
  tone_view=AcquireVirtualCacheView(tone_image,exception);
  charcoal_view=AcquireAuthenticCacheView(charcoal_image,exception);
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  #pragma omp parallel for schedule(static) shared(progress,status) \
    magick_number_threads(image,charcoal_image,charcoal_image->rows,1)
#endif
  for (y=0; y < (ssize_t) charcoal_image->rows; y++)
  {
    const Quantum
      *magick_restrict p,
      *magick_restrict r;

    Quantum
      *magick_restrict q;

    ssize_t
      x;

    if (status == MagickFalse)
      continue;
    p=GetCacheViewVirtualPixels(stroke_view,0,y,stroke_image->columns,1,
      exception);
    r=GetCacheViewVirtualPixels(tone_view,0,y,tone_image->columns,1,exception);
    q=GetCacheViewAuthenticPixels(charcoal_view,0,y,charcoal_image->columns,1,
      exception);
    if ((p == (const Quantum *) NULL) || (r == (const Quantum *) NULL) ||
        (q == (Quantum *) NULL))
      {
        status=MagickFalse;
        continue;
      }
    for (x=0; x < (ssize_t) charcoal_image->columns; x++)
    {
      double
        pressure,
        shade,
        stroke;

      /*
        Lay the stroke over the shading, then let the paper show through where
        coverage is partial.
      */
      stroke=MagickMin(gain*(double) GetPixelGray(stroke_image,p),1.0);
      shade=1.0-QuantumScale*(double) GetPixelGray(tone_image,r);
      shade=CharcoalToneStrength*shade*shade;
      pressure=1.0-(1.0-stroke)*(1.0-shade);
      pressure+=CharcoalToothStrength*pressure*(1.0-pressure)*
        (0.5-CharcoalTooth(x,y));
      SetPixelGray(charcoal_image,ClampPixel((double) QuantumRange*(1.0-
        pressure)),q);
      p+=(ptrdiff_t) GetPixelChannels(stroke_image);
      r+=(ptrdiff_t) GetPixelChannels(tone_image);
      q+=(ptrdiff_t) GetPixelChannels(charcoal_image);
    }
    if (SyncCacheViewAuthenticPixels(charcoal_view,exception) == MagickFalse)
      status=MagickFalse;
    if (image->progress_monitor != (MagickProgressMonitor) NULL)
      {
        MagickBooleanType
          proceed;

#if defined(MAGICKCORE_OPENMP_SUPPORT)
        #pragma omp atomic
#endif
        progress++;
        proceed=SetImageProgress(image,CharcoalImageTag,progress,image->rows);
        if (proceed == MagickFalse)
          status=MagickFalse;
      }
  }
  charcoal_view=DestroyCacheView(charcoal_view);
  tone_view=DestroyCacheView(tone_view);
  stroke_view=DestroyCacheView(stroke_view);
  tone_image=DestroyImage(tone_image);
  stroke_image=DestroyImage(stroke_image);
  /*
    Restore the transparency.
  */
  if ((status != MagickFalse) && ((image->alpha_trait & BlendPixelTrait) != 0))
    status=CompositeImage(charcoal_image,image,CopyAlphaCompositeOp,MagickTrue,
      0,0,exception);
  (void) SetPixelChannelMask(charcoal_image,image->channel_mask);
  charcoal_image->type=UndefinedType;
  if (status == MagickFalse)
    charcoal_image=DestroyImage(charcoal_image);
  return(charcoal_image);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%     C o l o r i z e I m a g e                                               %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  ColorizeImage() blends the fill color with each pixel in the image.
%  A percentage blend is specified with opacity.  Control the application
%  of different color components by specifying a different percentage for
%  each component (e.g. 90/100/10 is 90% red, 100% green, and 10% blue).
%
%  The format of the ColorizeImage method is:
%
%      Image *ColorizeImage(const Image *image,const char *blend,
%        const PixelInfo *colorize,ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image: the image.
%
%    o blend:  A character string indicating the level of blending as a
%      percentage.
%
%    o colorize: A color value.
%
%    o exception: return any errors or warnings in this structure.
%
*/
MagickExport Image *ColorizeImage(const Image *image,const char *blend,
  const PixelInfo *colorize,ExceptionInfo *exception)
{
#define ColorizeImageTag  "Colorize/Image"
#define Colorize(pixel,blend_percentage,colorize)  \
  ((((double) pixel)*(100.0-(blend_percentage))+(colorize)*(blend_percentage))/100.0)

  CacheView
    *image_view;

  GeometryInfo
    geometry_info;

  Image
    *colorize_image;

  MagickBooleanType
    status;

  MagickOffsetType
    progress;

  MagickStatusType
    flags;

  PixelInfo
    blend_percentage,
    fill;

  ssize_t
    y;

  /*
    Allocate colorized image.
  */
  assert(image != (const Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
  colorize_image=CloneImage(image,0,0,MagickTrue,exception);
  if (colorize_image == (Image *) NULL)
    return((Image *) NULL);
  if (SetImageStorageClass(colorize_image,DirectClass,exception) == MagickFalse)
    {
      colorize_image=DestroyImage(colorize_image);
      return((Image *) NULL);
    }
  if ((IsGrayColorspace(colorize_image->colorspace) != MagickFalse) &&
      (IsPixelInfoGray(colorize) == MagickFalse))
    (void) PromoteGrayImage(colorize_image,exception);
  if ((colorize_image->alpha_trait == UndefinedPixelTrait) &&
      (colorize->alpha_trait != UndefinedPixelTrait))
    (void) SetImageAlpha(colorize_image,OpaqueAlpha,exception);
  if (blend == (const char *) NULL)
    return(colorize_image);
  /*
    Blend CMYK pixels with the CMYK equivalent of the fill color.  Pixels in
    any other colorspace that is not RGB are blended as sRGB.
  */
  fill=(*colorize);
  if (colorize_image->colorspace == CMYKColorspace)
    {
      if (fill.colorspace != CMYKColorspace)
        ConvertRGBToCMYK(&fill);
    }
  else
    {
      if (AcquireRGBEffectImage(colorize_image,exception) == MagickFalse)
        {
          colorize_image=DestroyImage(colorize_image);
          return((Image *) NULL);
        }
      if (fill.colorspace == CMYKColorspace)
        ConvertCMYKToRGB(&fill);
    }
  GetPixelInfo(colorize_image,&blend_percentage);
  flags=ParseGeometry(blend,&geometry_info);
  blend_percentage.red=geometry_info.rho;
  blend_percentage.green=geometry_info.rho;
  blend_percentage.blue=geometry_info.rho;
  blend_percentage.black=geometry_info.rho;
  blend_percentage.alpha=(MagickRealType) TransparentAlpha;
  if ((flags & SigmaValue) != 0)
    blend_percentage.green=geometry_info.sigma;
  if ((flags & XiValue) != 0)
    blend_percentage.blue=geometry_info.xi;
  if ((flags & PsiValue) != 0)
    blend_percentage.alpha=geometry_info.psi;
  if (blend_percentage.colorspace == CMYKColorspace)
    {
      /*
        The fourth percentage is black rather than alpha.
      */
      blend_percentage.alpha=(MagickRealType) TransparentAlpha;
      if ((flags & PsiValue) != 0)
        blend_percentage.black=geometry_info.psi;
      if ((flags & ChiValue) != 0)
        blend_percentage.alpha=geometry_info.chi;
    }
  /*
    Colorize DirectClass image.
  */
  status=MagickTrue;
  progress=0;
  image_view=AcquireAuthenticCacheView(colorize_image,exception);
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  #pragma omp parallel for schedule(static) shared(progress,status) \
    magick_number_threads(colorize_image,colorize_image,colorize_image->rows,2)
#endif
  for (y=0; y < (ssize_t) colorize_image->rows; y++)
  {
    MagickBooleanType
      sync;

    Quantum
      *magick_restrict q;

    ssize_t
      x;

    if (status == MagickFalse)
      continue;
    q=GetCacheViewAuthenticPixels(image_view,0,y,colorize_image->columns,1,
      exception);
    if (q == (Quantum *) NULL)
      {
        status=MagickFalse;
        continue;
      }
    for (x=0; x < (ssize_t) colorize_image->columns; x++)
    {
      ssize_t
        i;

      for (i=0; i < (ssize_t) GetPixelChannels(colorize_image); i++)
      {
        PixelChannel channel = GetPixelChannelChannel(colorize_image,i);
        PixelTrait traits = GetPixelChannelTraits(colorize_image,channel);
        if (traits == UndefinedPixelTrait)
          continue;
        if ((traits & CopyPixelTrait) != 0)
          continue;
        q[i]=ClampToQuantum(Colorize(q[i],GetPixelInfoChannel(
          &blend_percentage,channel),GetPixelInfoChannel(&fill,channel)));
      }
      q+=(ptrdiff_t) GetPixelChannels(colorize_image);
    }
    sync=SyncCacheViewAuthenticPixels(image_view,exception);
    if (sync == MagickFalse)
      status=MagickFalse;
    if (image->progress_monitor != (MagickProgressMonitor) NULL)
      {
        MagickBooleanType
          proceed;

#if defined(MAGICKCORE_OPENMP_SUPPORT)
        #pragma omp atomic
#endif
        progress++;
        proceed=SetImageProgress(image,ColorizeImageTag,progress,
          colorize_image->rows);
        if (proceed == MagickFalse)
          status=MagickFalse;
      }
  }
  image_view=DestroyCacheView(image_view);
  if ((status != MagickFalse) && (image->colorspace != CMYKColorspace))
    status=RestoreEffectColorspace(image,colorize_image,exception);
  if (status == MagickFalse)
    colorize_image=DestroyImage(colorize_image);
  return(colorize_image);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%     C o l o r M a t r i x I m a g e                                         %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  ColorMatrixImage() applies color transformation to an image. This method
%  permits saturation changes, hue rotation, luminance to alpha, and various
%  other effects.  Although variable-sized transformation matrices can be used,
%  typically one uses a 5x5 matrix for an RGBA image and a 6x6 for CMYKA
%  (or RGBA with offsets).  The matrix is similar to those used by Adobe Flash
%  except offsets are in column 6 rather than 5 (in support of CMYKA images)
%  and offsets are normalized (divide Flash offset by 255).
%
%  The format of the ColorMatrixImage method is:
%
%      Image *ColorMatrixImage(const Image *image,
%        const KernelInfo *color_matrix,ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image: the image.
%
%    o color_matrix:  the color matrix.  It is the callers responsibility to
%      ensure the matrix has at least width * height values.
%
%    o exception: return any errors or warnings in this structure.
%
*/
MagickExport Image *ColorMatrixImage(const Image *image,
  const KernelInfo *color_matrix,ExceptionInfo *exception)
{
#define ColorMatrixImageTag  "ColorMatrix/Image"

  CacheView
    *color_view,
    *image_view;

  double
    ColorMatrix[6][6] =
    {
      { 1.0, 0.0, 0.0, 0.0, 0.0, 0.0 },
      { 0.0, 1.0, 0.0, 0.0, 0.0, 0.0 },
      { 0.0, 0.0, 1.0, 0.0, 0.0, 0.0 },
      { 0.0, 0.0, 0.0, 1.0, 0.0, 0.0 },
      { 0.0, 0.0, 0.0, 0.0, 1.0, 0.0 },
      { 0.0, 0.0, 0.0, 0.0, 0.0, 1.0 }
    };

  Image
    *color_image;

  MagickBooleanType
    status;

  MagickOffsetType
    progress;

  ssize_t
    i;

  ssize_t
    u,
    v,
    y;

  /*
    Map given color_matrix, into a 6x6 matrix   RGBKA and a constant
  */
  assert(image != (Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
  i=0;
  for (v=0; v < (ssize_t) color_matrix->height; v++)
    for (u=0; u < (ssize_t) color_matrix->width; u++)
    {
      if ((v < 6) && (u < 6))
        ColorMatrix[v][u]=color_matrix->values[i];
      i++;
    }
  /*
    Initialize color image.
  */
  color_image=CloneImage(image,0,0,MagickTrue,exception);
  if (color_image == (Image *) NULL)
    return((Image *) NULL);
  if (SetImageStorageClass(color_image,DirectClass,exception) == MagickFalse)
    {
      color_image=DestroyImage(color_image);
      return((Image *) NULL);
    }
  (void) PromoteGrayImage(color_image,exception);
  if (image->debug != MagickFalse)
    {
      char
        format[MagickPathExtent],
        *message;

      (void) LogMagickEvent(TransformEvent,GetMagickModule(),
        "  ColorMatrix image with color matrix:");
      message=AcquireString("");
      for (v=0; v < 6; v++)
      {
        *message='\0';
        (void) FormatLocaleString(format,MagickPathExtent,"%.17g: ",(double) v);
        (void) ConcatenateString(&message,format);
        for (u=0; u < 6; u++)
        {
          (void) FormatLocaleString(format,MagickPathExtent,"%+f ",
            ColorMatrix[v][u]);
          (void) ConcatenateString(&message,format);
        }
        (void) LogMagickEvent(TransformEvent,GetMagickModule(),"%s",message);
      }
      message=DestroyString(message);
    }
  /*
    Apply the ColorMatrix to image.
  */
  status=MagickTrue;
  progress=0;
  image_view=AcquireVirtualCacheView(image,exception);
  color_view=AcquireAuthenticCacheView(color_image,exception);
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  #pragma omp parallel for schedule(static) shared(progress,status) \
    magick_number_threads(image,color_image,image->rows,1)
#endif
  for (y=0; y < (ssize_t) image->rows; y++)
  {
    PixelInfo
      pixel;

    const Quantum
      *magick_restrict p;

    Quantum
      *magick_restrict q;

    ssize_t
      x;

    if (status == MagickFalse)
      continue;
    p=GetCacheViewVirtualPixels(image_view,0,y,image->columns,1,exception);
    q=GetCacheViewAuthenticPixels(color_view,0,y,color_image->columns,1,
      exception);
    if ((p == (const Quantum *) NULL) || (q == (Quantum *) NULL))
      {
        status=MagickFalse;
        continue;
      }
    GetPixelInfo(image,&pixel);
    for (x=0; x < (ssize_t) image->columns; x++)
    {
      ssize_t
        h;

      size_t
        height;

      GetPixelInfoPixel(image,p,&pixel);
      height=color_matrix->height > 6 ? 6UL : color_matrix->height;
      for (h=0; h < (ssize_t) height; h++)
      {
        double
          sum;

        sum=ColorMatrix[h][0]*(double) GetPixelRed(image,p)+ColorMatrix[h][1]*
          (double) GetPixelGreen(image,p)+ColorMatrix[h][2]*(double)
          GetPixelBlue(image,p);
        if (image->colorspace == CMYKColorspace)
          sum+=ColorMatrix[h][3]*(double) GetPixelBlack(image,p);
        if (image->alpha_trait != UndefinedPixelTrait)
          sum+=ColorMatrix[h][4]*(double) GetPixelAlpha(image,p);
        sum+=(double) QuantumRange*ColorMatrix[h][5];
        switch (h)
        {
          case 0: pixel.red=sum; break;
          case 1: pixel.green=sum; break;
          case 2: pixel.blue=sum; break;
          case 3: pixel.black=sum; break;
          case 4: pixel.alpha=sum; break;
          default: break;
        }
      }
      SetPixelViaPixelInfo(color_image,&pixel,q);
      p+=(ptrdiff_t) GetPixelChannels(image);
      q+=(ptrdiff_t) GetPixelChannels(color_image);
    }
    if (SyncCacheViewAuthenticPixels(color_view,exception) == MagickFalse)
      status=MagickFalse;
    if (image->progress_monitor != (MagickProgressMonitor) NULL)
      {
        MagickBooleanType
          proceed;

#if defined(MAGICKCORE_OPENMP_SUPPORT)
        #pragma omp atomic
#endif
        progress++;
        proceed=SetImageProgress(image,ColorMatrixImageTag,progress,
          image->rows);
        if (proceed == MagickFalse)
          status=MagickFalse;
      }
  }
  color_view=DestroyCacheView(color_view);
  image_view=DestroyCacheView(image_view);
  if (status == MagickFalse)
    color_image=DestroyImage(color_image);
  return(color_image);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%     I m p l o d e I m a g e                                                 %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  ImplodeImage() creates a new image that is a copy of an existing
%  one with the image pixels "implode" by the specified percentage.  It
%  allocates the memory necessary for the new Image structure and returns a
%  pointer to the new image.
%
%  The format of the ImplodeImage method is:
%
%      Image *ImplodeImage(const Image *image,const double amount,
%        const PixelInterpolateMethod method,ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o implode_image: Method ImplodeImage returns a pointer to the image
%      after it is implode.  A null image is returned if there is a memory
%      shortage.
%
%    o image: the image.
%
%    o amount:  Define the extent of the implosion.
%
%    o method: the pixel interpolation method.
%
%    o exception: return any errors or warnings in this structure.
%
*/
static void ImplodeWarp(const WarpInfo *warp_info,const double x,
  const double y,PointInfo *offset,WarpGradient *gradient)
{
  double
    distance,
    factor,
    radial,
    theta;

  PointInfo
    delta;

  delta.x=warp_info->scale.x*(x-warp_info->center.x);
  delta.y=warp_info->scale.y*(y-warp_info->center.y);
  distance=sqrt(delta.x*delta.x+delta.y*delta.y);
  factor=1.0;
  theta=0.5*MagickPI*distance*MagickSafeReciprocal(warp_info->radius);
  if ((distance > 0.0) && (distance < warp_info->radius))
    factor=pow(sin(theta),-warp_info->amount);
  offset->x=factor*delta.x/warp_info->scale.x+warp_info->center.x;
  offset->y=factor*delta.y/warp_info->scale.y+warp_info->center.y;
  if (gradient == (WarpGradient *) NULL)
    return;
  /*
    The factor stretches the pixel at right angles to the radius, and the
    derivative of factor*distance along it.  An implosion is unbounded at the
    center.
  */
  if (distance <= 0.0)
    {
      gradient->x.x=warp_info->amount > 0.0 ? (double) MaxWarpSamples : 1.0;
      gradient->x.y=0.0;
      gradient->y.x=0.0;
      gradient->y.y=gradient->x.x;
      return;
    }
  radial=factor*(1.0-warp_info->amount*theta/tan(theta))-factor;
  delta.x/=distance;
  delta.y/=distance;
  gradient->x.x=factor+radial*delta.x*delta.x;
  gradient->x.y=radial*delta.x*delta.y*warp_info->scale.y/warp_info->scale.x;
  gradient->y.x=radial*delta.x*delta.y*warp_info->scale.x/warp_info->scale.y;
  gradient->y.y=factor+radial*delta.y*delta.y;
}

MagickExport Image *ImplodeImage(const Image *image,const double amount,
  const PixelInterpolateMethod method,ExceptionInfo *exception)
{
#define ImplodeImageTag  "Implode/Image"

  CacheView
    *canvas_view,
    *implode_view,
    *interpolate_view;

  Image
    *canvas_image,
    *implode_image;

  MagickBooleanType
    status;

  MagickOffsetType
    progress;

  ssize_t
    y;

  WarpInfo
    warp_info;

  /*
    Initialize implode image attributes.
  */
  assert(image != (Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
  canvas_image=CloneImage(image,0,0,MagickTrue,exception);
  if (canvas_image == (Image *) NULL)
    return((Image *) NULL);
  if ((canvas_image->alpha_trait == UndefinedPixelTrait) &&
      (canvas_image->background_color.alpha != (double) OpaqueAlpha))
    (void) SetImageAlphaChannel(canvas_image,OpaqueAlphaChannel,exception);
  implode_image=CloneImage(canvas_image,0,0,MagickTrue,exception);
  if (implode_image == (Image *) NULL)
    {
      canvas_image=DestroyImage(canvas_image);
      return((Image *) NULL);
    }
  if (SetImageStorageClass(implode_image,DirectClass,exception) == MagickFalse)
    {
      canvas_image=DestroyImage(canvas_image);
      implode_image=DestroyImage(implode_image);
      return((Image *) NULL);
    }
  SetWarpInfo(canvas_image,&warp_info);
  warp_info.amount=amount;
  /*
    Implode image.
  */
  status=MagickTrue;
  progress=0;
  canvas_view=AcquireVirtualCacheView(canvas_image,exception);
  interpolate_view=AcquireVirtualCacheView(canvas_image,exception);
  implode_view=AcquireAuthenticCacheView(implode_image,exception);
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  #pragma omp parallel for schedule(static) shared(progress,status) \
    magick_number_threads(canvas_image,implode_image,canvas_image->rows,1)
#endif
  for (y=0; y < (ssize_t) canvas_image->rows; y++)
  {
    const Quantum
      *magick_restrict p;

    double
      distance;

    PointInfo
      delta;

    ssize_t
      x;

    Quantum
      *magick_restrict q;

    if (status == MagickFalse)
      continue;
    p=GetCacheViewVirtualPixels(canvas_view,0,y,canvas_image->columns,1,
      exception);
    q=QueueCacheViewAuthenticPixels(implode_view,0,y,implode_image->columns,1,
      exception);
    if ((p == (const Quantum *) NULL) || (q == (Quantum *) NULL))
      {
        status=MagickFalse;
        continue;
      }
    delta.y=warp_info.scale.y*((double) y-warp_info.center.y);
    for (x=0; x < (ssize_t) canvas_image->columns; x++)
    {
      ssize_t
        i;

      /*
        Determine if the pixel is within an ellipse.
      */
      delta.x=warp_info.scale.x*((double) x-warp_info.center.x);
      distance=delta.x*delta.x+delta.y*delta.y;
      if (distance >= (warp_info.radius*warp_info.radius))
        for (i=0; i < (ssize_t) GetPixelChannels(canvas_image); i++)
        {
          PixelChannel channel = GetPixelChannelChannel(canvas_image,i);
          PixelTrait traits = GetPixelChannelTraits(canvas_image,channel);
          PixelTrait implode_traits = GetPixelChannelTraits(implode_image,
            channel);
          if ((traits == UndefinedPixelTrait) ||
              (implode_traits == UndefinedPixelTrait))
            continue;
          SetPixelChannel(implode_image,channel,p[i],q);
        }
      else
        {
          /*
            Implode the pixel.
          */
          status=WarpPixelChannels(canvas_image,interpolate_view,implode_image,
            method,ImplodeWarp,&warp_info,(double) x,(double) y,p,q,exception);
          if (status == MagickFalse)
            break;
        }
      p+=(ptrdiff_t) GetPixelChannels(canvas_image);
      q+=(ptrdiff_t) GetPixelChannels(implode_image);
    }
    if (SyncCacheViewAuthenticPixels(implode_view,exception) == MagickFalse)
      status=MagickFalse;
    if (canvas_image->progress_monitor != (MagickProgressMonitor) NULL)
      {
        MagickBooleanType
          proceed;

#if defined(MAGICKCORE_OPENMP_SUPPORT)
        #pragma omp atomic
#endif
        progress++;
        proceed=SetImageProgress(canvas_image,ImplodeImageTag,progress,
          canvas_image->rows);
        if (proceed == MagickFalse)
          status=MagickFalse;
      }
  }
  implode_view=DestroyCacheView(implode_view);
  interpolate_view=DestroyCacheView(interpolate_view);
  canvas_view=DestroyCacheView(canvas_view);
  canvas_image=DestroyImage(canvas_image);
  if (status == MagickFalse)
    implode_image=DestroyImage(implode_image);
  return(implode_image);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%     M o r p h I m a g e s                                                   %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  The MorphImages() method requires a minimum of two images.  The first
%  image is transformed into the second by a number of intervening images
%  as specified by frames.
%
%  The format of the MorphImage method is:
%
%      Image *MorphImages(const Image *image,const size_t number_frames,
%        ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image: the image.
%
%    o number_frames:  Define the number of in-between image to generate.
%      The more in-between frames, the smoother the morph.
%
%    o exception: return any errors or warnings in this structure.
%
*/
MagickExport Image *MorphImages(const Image *image,const size_t number_frames,
  ExceptionInfo *exception)
{
#define MorphImageTag  "Morph/Image"

  const Image
    *next;

  double
    alpha,
    beta;

  Image
    *morph_image,
    *morph_images;

  MagickBooleanType
    status;

  MagickOffsetType
    scene;

  ssize_t
    n,
    y;

  /*
    Clone first frame in sequence.
  */
  assert(image != (Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
  status=MagickTrue;
  morph_images=CloneImage(image,0,0,MagickTrue,exception);
  if (morph_images == (Image *) NULL)
    return((Image *) NULL);
  if (GetNextImageInList(image) == (Image *) NULL)
    {
      /*
        Morph single image.
      */
      for (n=1; n < (ssize_t) number_frames; n++)
      {
        morph_image=CloneImage(image,0,0,MagickTrue,exception);
        if (morph_image == (Image *) NULL)
          {
            morph_images=DestroyImageList(morph_images);
            return((Image *) NULL);
          }
        AppendImageToList(&morph_images,morph_image);
        if (image->progress_monitor != (MagickProgressMonitor) NULL)
          {
            MagickBooleanType
              proceed;

            proceed=SetImageProgress(image,MorphImageTag,(MagickOffsetType) n,
              number_frames);
            if (proceed == MagickFalse)
              status=MagickFalse;
          }
      }
      if (status == MagickFalse)
        {
          morph_images=DestroyImageList(morph_images);
          return((Image *) NULL);
        }
      return(GetFirstImageInList(morph_images));
    }
  /*
    Morph image sequence.
  */
  status=MagickTrue;
  scene=0;
  next=image;
  for ( ; GetNextImageInList(next) != (Image *) NULL; next=GetNextImageInList(next))
  {
    for (n=0; n < (ssize_t) number_frames; n++)
    {
      CacheView
        *image_view,
        *morph_view;

      beta=(double) (n+1.0)/(double) (number_frames+1.0);
      alpha=1.0-beta;
      morph_image=ResizeImage(next,(size_t) (alpha*next->columns+beta*
        GetNextImageInList(next)->columns+0.5),(size_t) (alpha*next->rows+beta*
        GetNextImageInList(next)->rows+0.5),next->filter,exception);
      if (morph_image == (Image *) NULL)
        {
          morph_images=DestroyImageList(morph_images);
          return((Image *) NULL);
        }
      status=SetImageStorageClass(morph_image,DirectClass,exception);
      if (status == MagickFalse)
        {
          morph_image=DestroyImage(morph_image);
          morph_images=DestroyImageList(morph_images);
          return((Image *) NULL);
        }
      AppendImageToList(&morph_images,morph_image);
      morph_images=GetLastImageInList(morph_images);
      morph_image=ResizeImage(GetNextImageInList(next),morph_images->columns,
        morph_images->rows,GetNextImageInList(next)->filter,exception);
      if (morph_image == (Image *) NULL)
        {
          morph_images=DestroyImageList(morph_images);
          return((Image *) NULL);
        }
      /*
        Both images need the same colorspace, and an alpha channel if either
        image has one, to blend their channels.
      */
      status=MagickTrue;
      if (morph_image->colorspace != morph_images->colorspace)
        {
          status=TransformImageColorspace(morph_image,sRGBColorspace,exception);
          if (status != MagickFalse)
            status=TransformImageColorspace(morph_images,sRGBColorspace,
              exception);
        }
      if ((morph_image->alpha_trait == UndefinedPixelTrait) &&
          (morph_images->alpha_trait != UndefinedPixelTrait) &&
          (status != MagickFalse))
        status=SetImageAlphaChannel(morph_image,OpaqueAlphaChannel,exception);
      if ((morph_images->alpha_trait == UndefinedPixelTrait) &&
          (morph_image->alpha_trait != UndefinedPixelTrait) &&
          (status != MagickFalse))
        status=SetImageAlphaChannel(morph_images,OpaqueAlphaChannel,exception);
      image_view=AcquireVirtualCacheView(morph_image,exception);
      morph_view=AcquireAuthenticCacheView(morph_images,exception);
#if defined(MAGICKCORE_OPENMP_SUPPORT)
      #pragma omp parallel for schedule(static) shared(status) \
        magick_number_threads(morph_image,morph_image,morph_image->rows,2)
#endif
      for (y=0; y < (ssize_t) morph_images->rows; y++)
      {
        MagickBooleanType
          sync;

        const Quantum
          *magick_restrict p;

        ssize_t
          x;

        Quantum
          *magick_restrict q;

        if (status == MagickFalse)
          continue;
        p=GetCacheViewVirtualPixels(image_view,0,y,morph_image->columns,1,
          exception);
        q=GetCacheViewAuthenticPixels(morph_view,0,y,morph_images->columns,1,
          exception);
        if ((p == (const Quantum *) NULL) || (q == (Quantum *) NULL))
          {
            status=MagickFalse;
            continue;
          }
        for (x=0; x < (ssize_t) morph_images->columns; x++)
        {
          double
            gamma,
            image_weight,
            morph_weight;

          ssize_t
            i;

          /*
            Weight the colors by alpha so hidden colors do not bleed through.
          */
          morph_weight=alpha;
          image_weight=beta;
          if ((morph_images->alpha_trait != UndefinedPixelTrait) &&
              (morph_image->alpha_trait != UndefinedPixelTrait))
            {
              morph_weight*=QuantumScale*(double) GetPixelAlpha(morph_images,q);
              image_weight*=QuantumScale*(double) GetPixelAlpha(morph_image,p);
            }
          gamma=morph_weight+image_weight;
          if (gamma < MagickEpsilon)
            {
              morph_weight=alpha;
              image_weight=beta;
              gamma=1.0;
            }
          for (i=0; i < (ssize_t) GetPixelChannels(morph_images); i++)
          {
            PixelChannel channel = GetPixelChannelChannel(morph_images,i);
            PixelTrait traits = GetPixelChannelTraits(morph_image,channel);
            PixelTrait morph_traits=GetPixelChannelTraits(morph_images,channel);
            if ((traits == UndefinedPixelTrait) ||
                (morph_traits == UndefinedPixelTrait))
              continue;
            if ((morph_traits & CopyPixelTrait) != 0)
              {
                SetPixelChannel(morph_images,channel,GetPixelChannel(
                  morph_image,channel,p),q);
                continue;
              }
            if ((morph_traits & BlendPixelTrait) != 0)
              {
                SetPixelChannel(morph_images,channel,ClampToQuantum(
                  (morph_weight*(double) GetPixelChannel(morph_images,channel,
                  q)+image_weight*(double) GetPixelChannel(morph_image,channel,
                  p))/gamma),q);
                continue;
              }
            SetPixelChannel(morph_images,channel,ClampToQuantum(alpha*(double)
              GetPixelChannel(morph_images,channel,q)+beta*(double)
              GetPixelChannel(morph_image,channel,p)),q);
          }
          p+=(ptrdiff_t) GetPixelChannels(morph_image);
          q+=(ptrdiff_t) GetPixelChannels(morph_images);
        }
        sync=SyncCacheViewAuthenticPixels(morph_view,exception);
        if (sync == MagickFalse)
          status=MagickFalse;
      }
      morph_view=DestroyCacheView(morph_view);
      image_view=DestroyCacheView(image_view);
      morph_image=DestroyImage(morph_image);
      if (status == MagickFalse)
        break;
    }
    if (n < (ssize_t) number_frames)
      break;
    /*
      Clone last frame in sequence.
    */
    morph_image=CloneImage(GetNextImageInList(next),0,0,MagickTrue,exception);
    if (morph_image == (Image *) NULL)
      {
        morph_images=DestroyImageList(morph_images);
        return((Image *) NULL);
      }
    AppendImageToList(&morph_images,morph_image);
    morph_images=GetLastImageInList(morph_images);
    if (image->progress_monitor != (MagickProgressMonitor) NULL)
      {
        MagickBooleanType
          proceed;

        proceed=SetImageProgress(image,MorphImageTag,scene,
          GetImageListLength(image));
        if (proceed == MagickFalse)
          {
            status=MagickFalse;
            break;
          }
      }
    scene++;
  }
  if ((GetNextImageInList(next) != (Image *) NULL) ||
      (status == MagickFalse))
    {
      morph_images=DestroyImageList(morph_images);
      return((Image *) NULL);
    }
  return(GetFirstImageInList(morph_images));
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%     P l a s m a I m a g e                                                   %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  PlasmaImage() initializes an image with plasma fractal values.  The image
%  must be initialized with a base color and the random number generator
%  seeded before this method is called.
%
%  The format of the PlasmaImage method is:
%
%      MagickBooleanType PlasmaImage(Image *image,const SegmentInfo *segment,
%        size_t attenuate,size_t depth,ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image: the image.
%
%    o segment:   Define the region to apply plasma fractals values.
%
%    o attenuate: Define the plasma attenuation factor.
%
%    o depth: Limit the plasma recursion depth.
%
%    o exception: return any errors or warnings in this structure.
%
*/

static inline Quantum PlasmaPixel(RandomInfo *magick_restrict random_info,
  const double pixel,const double noise)
{
  MagickRealType
    plasma;

  plasma=pixel+noise*GetPseudoRandomValue(random_info)-noise/2.0;
  return(ClampToQuantum(plasma));
}

static MagickBooleanType PlasmaImageProxy(Image *image,CacheView *image_view,
  CacheView *u_view,CacheView *v_view,RandomInfo *magick_restrict random_info,
  const SegmentInfo *magick_restrict segment,size_t attenuate,size_t depth,
  ExceptionInfo *exception)
{
  double
    pixels[MaxPixelChannels],
    plasma;

  MagickStatusType
    status;

  const Quantum
    *magick_restrict u,
    *magick_restrict v;

  Quantum
    *magick_restrict q;

  ssize_t
    i;

  ssize_t
    x,
    x_mid,
    y,
    y_mid;

  if ((fabs(segment->x2-segment->x1) < MagickEpsilon) &&
      (fabs(segment->y2-segment->y1) < MagickEpsilon))
    return(MagickTrue);
  if (depth != 0)
    {
      SegmentInfo
        local_info;

      /*
        Divide the area into quadrants and recurse.
      */
      depth--;
      attenuate++;
      x_mid=CastDoubleToSsizeT(ceil((segment->x1+segment->x2)/2-0.5));
      y_mid=CastDoubleToSsizeT(ceil((segment->y1+segment->y2)/2-0.5));
      local_info=(*segment);
      local_info.x2=(double) x_mid;
      local_info.y2=(double) y_mid;
      status=PlasmaImageProxy(image,image_view,u_view,v_view,random_info,
        &local_info,attenuate,depth,exception);
      local_info=(*segment);
      local_info.y1=(double) y_mid;
      local_info.x2=(double) x_mid;
      status&=(MagickStatusType) PlasmaImageProxy(image,image_view,u_view,
        v_view,random_info,&local_info,attenuate,depth,exception);
      local_info=(*segment);
      local_info.x1=(double) x_mid;
      local_info.y2=(double) y_mid;
      status&=(MagickStatusType) PlasmaImageProxy(image,image_view,u_view,
        v_view,random_info,&local_info,attenuate,depth,exception);
      local_info=(*segment);
      local_info.x1=(double) x_mid;
      local_info.y1=(double) y_mid;
      status&=(MagickStatusType) PlasmaImageProxy(image,image_view,u_view,
        v_view,random_info,&local_info,attenuate,depth,exception);
      return(status == 0 ? MagickFalse : MagickTrue);
    }
  x_mid=CastDoubleToSsizeT(ceil((segment->x1+segment->x2)/2-0.5));
  y_mid=CastDoubleToSsizeT(ceil((segment->y1+segment->y2)/2-0.5));
  if ((fabs(segment->x1-x_mid) < MagickEpsilon) &&
      (fabs(segment->x2-x_mid) < MagickEpsilon) &&
      (fabs(segment->y1-y_mid) < MagickEpsilon) &&
      (fabs(segment->y2-y_mid) < MagickEpsilon))
    return(MagickFalse);
  /*
    Average pixels and apply plasma.
  */
  status=MagickTrue;
  plasma=(double) QuantumRange/(2.0*MagickMax(attenuate,1));
  if ((fabs(segment->x1-x_mid) >= MagickEpsilon) ||
      (fabs(segment->x2-x_mid) >= MagickEpsilon))
    {
      /*
        Left pixel.
      */
      x=CastDoubleToSsizeT(ceil(segment->x1-0.5));
      u=GetCacheViewVirtualPixels(u_view,x,CastDoubleToSsizeT(ceil(
        segment->y1-0.5)),1,1,exception);
      v=GetCacheViewVirtualPixels(v_view,x,CastDoubleToSsizeT(ceil(
        segment->y2-0.5)),1,1,exception);
      q=QueueCacheViewAuthenticPixels(image_view,x,y_mid,1,1,exception);
      if ((u == (const Quantum *) NULL) || (v == (const Quantum *) NULL) ||
          (q == (Quantum *) NULL))
        return(MagickTrue);
      for (i=0; i < (ssize_t) GetPixelChannels(image); i++)
      {
        PixelChannel channel = GetPixelChannelChannel(image,i);
        PixelTrait traits = GetPixelChannelTraits(image,channel);
        if (traits == UndefinedPixelTrait)
          continue;
        q[i]=PlasmaPixel(random_info,((double) u[i]+(double) v[i])/2.0,plasma);
      }
      status=SyncCacheViewAuthenticPixels(image_view,exception);
      if (fabs(segment->x1-segment->x2) >= MagickEpsilon)
        {
          /*
            Right pixel.
          */
          x=CastDoubleToSsizeT(ceil(segment->x2-0.5));
          u=GetCacheViewVirtualPixels(u_view,x,CastDoubleToSsizeT(ceil(
            segment->y1-0.5)),1,1,exception);
          v=GetCacheViewVirtualPixels(v_view,x,CastDoubleToSsizeT(ceil(
            segment->y2-0.5)),1,1,exception);
          q=QueueCacheViewAuthenticPixels(image_view,x,y_mid,1,1,exception);
          if ((u == (const Quantum *) NULL) || (v == (const Quantum *) NULL) ||
              (q == (Quantum *) NULL))
            return(MagickTrue);
          for (i=0; i < (ssize_t) GetPixelChannels(image); i++)
          {
            PixelChannel channel = GetPixelChannelChannel(image,i);
            PixelTrait traits = GetPixelChannelTraits(image,channel);
            if (traits == UndefinedPixelTrait)
              continue;
            q[i]=PlasmaPixel(random_info,((double) u[i]+(double) v[i])/2.0,
              plasma);
          }
          status=SyncCacheViewAuthenticPixels(image_view,exception);
        }
    }
  if ((fabs(segment->y1-y_mid) >= MagickEpsilon) ||
      (fabs(segment->y2-y_mid) >= MagickEpsilon))
    {
      if ((fabs(segment->x1-x_mid) >= MagickEpsilon) ||
          (fabs(segment->y2-y_mid) >= MagickEpsilon))
        {
          /*
            Bottom pixel.
          */
          y=CastDoubleToSsizeT(ceil(segment->y2-0.5));
          u=GetCacheViewVirtualPixels(u_view,CastDoubleToSsizeT(ceil(
            segment->x1-0.5)),y,1,1,exception);
          v=GetCacheViewVirtualPixels(v_view,CastDoubleToSsizeT(ceil(
            segment->x2-0.5)),y,1,1,exception);
          q=QueueCacheViewAuthenticPixels(image_view,x_mid,y,1,1,exception);
          if ((u == (const Quantum *) NULL) || (v == (const Quantum *) NULL) ||
              (q == (Quantum *) NULL))
            return(MagickTrue);
          for (i=0; i < (ssize_t) GetPixelChannels(image); i++)
          {
            PixelChannel channel = GetPixelChannelChannel(image,i);
            PixelTrait traits = GetPixelChannelTraits(image,channel);
            if (traits == UndefinedPixelTrait)
              continue;
            q[i]=PlasmaPixel(random_info,((double) u[i]+(double) v[i])/2.0,
              plasma);
          }
          status=SyncCacheViewAuthenticPixels(image_view,exception);
        }
      if (fabs(segment->y1-segment->y2) >= MagickEpsilon)
        {
          /*
            Top pixel.
          */
          y=CastDoubleToSsizeT(ceil(segment->y1-0.5));
          u=GetCacheViewVirtualPixels(u_view,CastDoubleToSsizeT(ceil(
            segment->x1-0.5)),y,1,1,exception);
          v=GetCacheViewVirtualPixels(v_view,CastDoubleToSsizeT(ceil(
            segment->x2-0.5)),y,1,1,exception);
          q=QueueCacheViewAuthenticPixels(image_view,x_mid,y,1,1,exception);
          if ((u == (const Quantum *) NULL) || (v == (const Quantum *) NULL) ||
              (q == (Quantum *) NULL))
            return(MagickTrue);
          for (i=0; i < (ssize_t) GetPixelChannels(image); i++)
          {
            PixelChannel channel = GetPixelChannelChannel(image,i);
            PixelTrait traits = GetPixelChannelTraits(image,channel);
            if (traits == UndefinedPixelTrait)
              continue;
            q[i]=PlasmaPixel(random_info,((double) u[i]+(double) v[i])/2.0,
              plasma);
          }
          status=SyncCacheViewAuthenticPixels(image_view,exception);
        }
    }
  if ((fabs(segment->x1-segment->x2) >= MagickEpsilon) ||
      (fabs(segment->y1-segment->y2) >= MagickEpsilon))
    {
      /*
        Middle pixel: average all four corners.  With just two of them, the
        plasma is correlated along one diagonal.
      */
      (void) memset(pixels,0,sizeof(pixels));
      for (y=0; y < 2; y++)
      {
        ssize_t
          y_corner;

        y_corner=CastDoubleToSsizeT(ceil((y == 0 ? segment->y1 : segment->y2)-
          0.5));
        u=GetCacheViewVirtualPixels(u_view,CastDoubleToSsizeT(ceil(
          segment->x1-0.5)),y_corner,1,1,exception);
        v=GetCacheViewVirtualPixels(v_view,CastDoubleToSsizeT(ceil(
          segment->x2-0.5)),y_corner,1,1,exception);
        if ((u == (const Quantum *) NULL) || (v == (const Quantum *) NULL))
          return(MagickTrue);
        for (i=0; i < (ssize_t) GetPixelChannels(image); i++)
          pixels[i]+=((double) u[i]+(double) v[i])/4.0;
      }
      q=QueueCacheViewAuthenticPixels(image_view,x_mid,y_mid,1,1,exception);
      if (q == (Quantum *) NULL)
        return(MagickTrue);
      for (i=0; i < (ssize_t) GetPixelChannels(image); i++)
      {
        PixelChannel channel = GetPixelChannelChannel(image,i);
        PixelTrait traits = GetPixelChannelTraits(image,channel);
        if (traits == UndefinedPixelTrait)
          continue;
        q[i]=PlasmaPixel(random_info,pixels[i],plasma);
      }
      status=SyncCacheViewAuthenticPixels(image_view,exception);
    }
  if ((fabs(segment->x2-segment->x1) < 3.0) &&
      (fabs(segment->y2-segment->y1) < 3.0))
    return(status == 0 ? MagickFalse : MagickTrue);
  return(MagickFalse);
}

MagickExport MagickBooleanType PlasmaImage(Image *image,
  const SegmentInfo *segment,size_t attenuate,size_t depth,
  ExceptionInfo *exception)
{
  CacheView
    *image_view,
    *u_view,
    *v_view;

  MagickBooleanType
    status;

  RandomInfo
    *random_info;

  assert(image != (Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"...");
  if (SetImageStorageClass(image,DirectClass,exception) == MagickFalse)
    return(MagickFalse);
  image_view=AcquireAuthenticCacheView(image,exception);
  u_view=AcquireVirtualCacheView(image,exception);
  v_view=AcquireVirtualCacheView(image,exception);
  random_info=AcquireRandomInfo();
  status=PlasmaImageProxy(image,image_view,u_view,v_view,random_info,segment,
    attenuate,depth,exception);
  random_info=DestroyRandomInfo(random_info);
  v_view=DestroyCacheView(v_view);
  u_view=DestroyCacheView(u_view);
  image_view=DestroyCacheView(image_view);
  return(status);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   P o l a r o i d I m a g e                                                 %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  PolaroidImage() simulates a Polaroid picture.
%
%  The format of the PolaroidImage method is:
%
%      Image *PolaroidImage(const Image *image,const DrawInfo *draw_info,
%        const char *caption,const double angle,
%        const PixelInterpolateMethod method,ExceptionInfo exception)
%
%  A description of each parameter follows:
%
%    o image: the image.
%
%    o draw_info: the draw info.
%
%    o caption: the Polaroid caption.
%
%    o angle: Apply the effect along this angle.
%
%    o method: the pixel interpolation method.
%
%    o exception: return any errors or warnings in this structure.
%
*/

static Image *PolaroidShadowImage(const Image *image,const double scale,
  ExceptionInfo *exception)
{
#define PolaroidShadowAlpha  80.0
#define PolaroidShadowOffset  3
#define PolaroidShadowSigma  2.0

  Image
    *flop_image,
    *scale_image,
    *shadow_image;

  size_t
    columns,
    rows;

  /*
    Return the mirrored shadow of a picture, blurred by scale*PolaroidShadowSigma pixels.  A
    blurred shadow has no fine detail, so blur a reduced picture and enlarge the result.  This
    keeps the cost of the blur small no matter how large the picture is.
  */
  scale_image=ScaleImage(image,CastDoubleToSizeT(ceil((double) image->columns/scale)),
    CastDoubleToSizeT(ceil((double) image->rows/scale)),exception);
  if (scale_image == (Image *) NULL)
    return((Image *) NULL);
  shadow_image=ShadowImage(scale_image,PolaroidShadowAlpha,PolaroidShadowSigma,
    PolaroidShadowOffset,PolaroidShadowOffset,exception);
  if (shadow_image == (Image *) NULL)
    {
      scale_image=DestroyImage(scale_image);
      return((Image *) NULL);
    }
  columns=CastDoubleToSizeT((double) shadow_image->columns*image->columns/scale_image->columns+
    0.5);
  rows=CastDoubleToSizeT((double) shadow_image->rows*image->rows/scale_image->rows+0.5);
  scale_image=DestroyImage(scale_image);
  flop_image=FlopImage(shadow_image,exception);
  shadow_image=DestroyImage(shadow_image);
  if (flop_image == (Image *) NULL)
    return((Image *) NULL);
  shadow_image=ResizeImage(flop_image,columns,rows,TriangleFilter,exception);
  flop_image=DestroyImage(flop_image);
  return(shadow_image);
}

MagickExport Image *PolaroidImage(const Image *image,const DrawInfo *draw_info,const char *caption,
  const double angle,const PixelInterpolateMethod method,ExceptionInfo *exception)
{
  Image
    *bend_image,
    *caption_image,
    *picture_image,
    *polaroid_image,
    *rotate_image,
    *trim_image;

  OffsetInfo
    offset;

  size_t
    height;

  ssize_t
    quantum;

  /*
    Simulate a Polaroid picture.
  */
  assert(image != (Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
  quantum=(ssize_t) MagickMax(MagickMax((double) image->columns,(double) image->rows)/25.0,10.0);
  height=(size_t) ((ssize_t) image->rows+2*quantum);
  caption_image=(Image *) NULL;
  if (caption != (const char *) NULL)
    {
      char
        *text;

      /*
        Generate caption image.
      */
      caption_image=CloneImage(image,image->columns,1,MagickTrue,exception);
      if (caption_image == (Image *) NULL)
        return((Image *) NULL);
      text=InterpretImageProperties((ImageInfo *) NULL,(Image *) image,caption,
        exception);
      if (text != (char *) NULL)
        {
          char
            geometry[MagickPathExtent];

          DrawInfo
            *annotate_info;

          MagickBooleanType
            status;

          ssize_t
            count;

          TypeMetric
            metrics;

          annotate_info=CloneDrawInfo((const ImageInfo *) NULL,draw_info);
          (void) CloneString(&annotate_info->text,text);
          count=FormatMagickCaption(caption_image,annotate_info,MagickTrue,&metrics,&text,
            exception);
          status=SetImageExtent(caption_image,image->columns,
            CastDoubleToSizeT((count+1)*(metrics.ascent-metrics.descent)+0.5),exception);
          if (status == MagickFalse)
            caption_image=DestroyImage(caption_image);
          else
            {
              caption_image->background_color=image->border_color;
              (void) SetImageBackgroundColor(caption_image,exception);
              (void) CloneString(&annotate_info->text,text);
              (void) FormatLocaleString(geometry,MagickPathExtent,"+0+%.17g",metrics.ascent);
              if (annotate_info->gravity == UndefinedGravity)
                (void) CloneString(&annotate_info->geometry,geometry);
              (void) AnnotateImage(caption_image,annotate_info,exception);
              height+=caption_image->rows;
            }
          annotate_info=DestroyDrawInfo(annotate_info);
          text=DestroyString(text);
        }
    }
  picture_image=CloneImage(image,(size_t) ((ssize_t) image->columns+2*quantum),height,MagickTrue,
    exception);
  if (picture_image == (Image *) NULL)
    {
      if (caption_image != (Image *) NULL)
        caption_image=DestroyImage(caption_image);
      return((Image *) NULL);
    }
  picture_image->background_color=image->border_color;
  (void) SetImageBackgroundColor(picture_image,exception);
  (void) CompositeImage(picture_image,image,OverCompositeOp,MagickTrue,quantum,quantum,exception);
  if (caption_image != (Image *) NULL)
    {
      (void) CompositeImage(picture_image,caption_image,OverCompositeOp,
        MagickTrue,quantum,((ssize_t) image->rows+3*quantum/2),exception);
      caption_image=DestroyImage(caption_image);
    }
  (void) QueryColorCompliance("none",AllCompliance,&picture_image->background_color,exception);
  (void) SetImageAlphaChannel(picture_image,OpaqueAlphaChannel,exception);
  rotate_image=RotateImage(picture_image,90.0,exception);
  picture_image=DestroyImage(picture_image);
  if (rotate_image == (Image *) NULL)
    return((Image *) NULL);
  picture_image=rotate_image;
  bend_image=WaveImage(picture_image,0.01*picture_image->rows,2.0*picture_image->columns,method,
    exception);
  picture_image=DestroyImage(picture_image);
  if (bend_image == (Image *) NULL)
    return((Image *) NULL);
  picture_image=bend_image;
  rotate_image=RotateImage(picture_image,-90.0,exception);
  picture_image=DestroyImage(picture_image);
  if (rotate_image == (Image *) NULL)
    return((Image *) NULL);
  picture_image=rotate_image;
  /*
    Cast a shadow whose softness and offset are both proportional to the frame.
  */
  ConformPixelInfo(picture_image,&image->background_color,&picture_image->background_color,
    exception);
  polaroid_image=PolaroidShadowImage(picture_image,(double) quantum/10.0,exception);
  if (polaroid_image == (Image *) NULL)
    {
      picture_image=DestroyImage(picture_image);
      return((Image *) NULL);
    }
  /*
    The shadow is padded on all sides to make room for the blur.  Position the
    picture so the shadow falls quantum/3 pixels below and to the right of it.
  */
  offset.x=((ssize_t) polaroid_image->columns-(ssize_t) picture_image->columns)/2-quantum/3-
    (ssize_t) (0.01*picture_image->columns/2.0);
  offset.y=((ssize_t) polaroid_image->rows-(ssize_t) picture_image->rows)/2-quantum/3;
  (void) CompositeImage(polaroid_image,picture_image,OverCompositeOp,MagickTrue,offset.x,offset.y,
    exception);
  picture_image=DestroyImage(picture_image);
  (void) QueryColorCompliance("none",AllCompliance,&polaroid_image->background_color,exception);
  rotate_image=RotateImage(polaroid_image,angle,exception);
  polaroid_image=DestroyImage(polaroid_image);
  if (rotate_image == (Image *) NULL)
    return((Image *) NULL);
  polaroid_image=rotate_image;
  trim_image=TrimImage(polaroid_image,exception);
  polaroid_image=DestroyImage(polaroid_image);
  if (trim_image == (Image *) NULL)
    return((Image *) NULL);
  polaroid_image=trim_image;
  return(polaroid_image);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%     S e p i a T o n e I m a g e                                             %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  SepiaToneImage() applies a special effect to the image, similar to the
%  effect achieved in a photo darkroom by sepia toning.  Threshold ranges from
%  0 to QuantumRange and is a measure of the extent of the sepia toning.  A
%  threshold of 80% is a good starting point for a reasonable tone.
%
%  The format of the SepiaToneImage method is:
%
%      Image *SepiaToneImage(const Image *image,const double threshold,
%        ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image: the image.
%
%    o threshold: the tone threshold.
%
%    o exception: return any errors or warnings in this structure.
%
*/
MagickExport Image *SepiaToneImage(const Image *image,const double threshold,
  ExceptionInfo *exception)
{
#define SepiaToneImageTag  "SepiaTone/Image"

  CacheView
    *sepia_view;

  Image
    *sepia_image;

  MagickBooleanType
    status;

  MagickOffsetType
    progress;

  ssize_t
    y;

  /*
    Initialize sepia-toned image attributes.
  */
  assert(image != (const Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
  sepia_image=CloneImage(image,0,0,MagickTrue,exception);
  if (sepia_image == (Image *) NULL)
    return((Image *) NULL);
  if (SetImageStorageClass(sepia_image,DirectClass,exception) == MagickFalse)
    {
      sepia_image=DestroyImage(sepia_image);
      return((Image *) NULL);
    }
  if ((PromoteGrayImage(sepia_image,exception) == MagickFalse) ||
      (AcquireRGBEffectImage(sepia_image,exception) == MagickFalse))
    {
      sepia_image=DestroyImage(sepia_image);
      return((Image *) NULL);
    }
  /*
    Tone each row of the image.
  */
  status=MagickTrue;
  progress=0;
  sepia_view=AcquireAuthenticCacheView(sepia_image,exception);
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  #pragma omp parallel for schedule(static) shared(progress,status) \
    magick_number_threads(image,sepia_image,image->rows,1)
#endif
  for (y=0; y < (ssize_t) image->rows; y++)
  {
    ssize_t
      x;

    Quantum
      *magick_restrict q;

    if (status == MagickFalse)
      continue;
    q=GetCacheViewAuthenticPixels(sepia_view,0,y,sepia_image->columns,1,
      exception);
    if (q == (Quantum *) NULL)
      {
        status=MagickFalse;
        continue;
      }
    for (x=0; x < (ssize_t) image->columns; x++)
    {
      double
        intensity,
        tone;

      intensity=GetPixelIntensity(sepia_image,q);
      tone=intensity > threshold ? (double) QuantumRange : intensity+
        (double) QuantumRange-threshold;
      SetPixelRed(sepia_image,ClampToQuantum(tone),q);
      tone=intensity > (7.0*threshold/6.0) ? (double) QuantumRange :
        intensity+(double) QuantumRange-7.0*threshold/6.0;
      SetPixelGreen(sepia_image,ClampToQuantum(tone),q);
      tone=intensity < (threshold/6.0) ? 0 : intensity-threshold/6.0;
      SetPixelBlue(sepia_image,ClampToQuantum(tone),q);
      tone=threshold/7.0;
      if ((double) GetPixelGreen(sepia_image,q) < tone)
        SetPixelGreen(sepia_image,ClampToQuantum(tone),q);
      if ((double) GetPixelBlue(sepia_image,q) < tone)
        SetPixelBlue(sepia_image,ClampToQuantum(tone),q);
      q+=(ptrdiff_t) GetPixelChannels(sepia_image);
    }
    if (SyncCacheViewAuthenticPixels(sepia_view,exception) == MagickFalse)
      status=MagickFalse;
    if (image->progress_monitor != (MagickProgressMonitor) NULL)
      {
        MagickBooleanType
          proceed;

#if defined(MAGICKCORE_OPENMP_SUPPORT)
        #pragma omp atomic
#endif
        progress++;
        proceed=SetImageProgress(image,SepiaToneImageTag,progress,image->rows);
        if (proceed == MagickFalse)
          status=MagickFalse;
      }
  }
  sepia_view=DestroyCacheView(sepia_view);
  if (status == MagickFalse)
    {
      sepia_image=DestroyImage(sepia_image);
      return((Image *) NULL);
    }
  (void) NormalizeImage(sepia_image,exception);
  (void) ContrastImage(sepia_image,MagickTrue,exception);
  if (RestoreEffectColorspace(image,sepia_image,exception) == MagickFalse)
    sepia_image=DestroyImage(sepia_image);
  return(sepia_image);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%     S h a d o w I m a g e                                                   %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  ShadowImage() simulates a shadow from the specified image and returns it.
%  The shadow is larger than the image by three times sigma, rounded up, on each
%  side, to leave room for the blur.  The page offset accounts for the
%  difference.
%
%  The format of the ShadowImage method is:
%
%      Image *ShadowImage(const Image *image,const double alpha,
%        const double sigma,const ssize_t x_offset,const ssize_t y_offset,
%        ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image: the image.
%
%    o alpha: percentage transparency.
%
%    o sigma: the standard deviation of the Gaussian, in pixels.
%
%    o x_offset: the shadow x-offset.
%
%    o y_offset: the shadow y-offset.
%
%    o exception: return any errors or warnings in this structure.
%
*/
MagickExport Image *ShadowImage(const Image *image,const double alpha,
  const double sigma,const ssize_t x_offset,const ssize_t y_offset,
  ExceptionInfo *exception)
{
#define ShadowImageTag  "Shadow/Image"

  CacheView
    *image_view;

  ChannelType
    channel_mask;

  Image
    *border_image,
    *clone_image,
    *shadow_image;

  MagickBooleanType
    status;

  PixelInfo
    background_color;

  RectangleInfo
    border_info;

  ssize_t
    y;

  assert(image != (Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
  clone_image=CloneImage(image,0,0,MagickTrue,exception);
  if (clone_image == (Image *) NULL)
    return((Image *) NULL);
  /*
    Only the alpha channel of the image is of interest, so there is no need to
    transform the colors.
  */
  (void) PromoteGrayImage(clone_image,exception);
  if (IsRGBEffectImage(clone_image) == MagickFalse)
    (void) SetImageColorspace(clone_image,sRGBColorspace,exception);
  (void) SetImageVirtualPixelMethod(clone_image,EdgeVirtualPixelMethod,
    exception);
  /*
    Leave room for the blur, with the center of the outermost pixel at least
    three standard deviations from the edge of the image.  There, the opacity of
    an opaque shadow is at most 0.13%, which rounds to transparent at a depth of
    8 bits.  At two it is 2.3%, and the shadow ends in a visible edge.
  */
  border_info.width=0;
  if (sigma >= MagickEpsilon)
    border_info.width=CastDoubleToSizeT(ceil(3.0*sigma+0.5));
  border_info.height=border_info.width;
  border_info.x=0;
  border_info.y=0;
  (void) QueryColorCompliance("none",AllCompliance,&clone_image->border_color,
    exception);
  clone_image->alpha_trait=BlendPixelTrait;
  border_image=BorderImage(clone_image,&border_info,OverCompositeOp,exception);
  clone_image=DestroyImage(clone_image);
  if (border_image == (Image *) NULL)
    return((Image *) NULL);
  if (border_image->alpha_trait == UndefinedPixelTrait)
    (void) SetImageAlphaChannel(border_image,OpaqueAlphaChannel,exception);
  /*
    Shadow image.
  */
  status=MagickTrue;
  background_color=border_image->background_color;
  background_color.alpha_trait=BlendPixelTrait;
  image_view=AcquireAuthenticCacheView(border_image,exception);
  for (y=0; y < (ssize_t) border_image->rows; y++)
  {
    Quantum
      *magick_restrict q;

    ssize_t
      x;

    if (status == MagickFalse)
      continue;
    q=GetCacheViewAuthenticPixels(image_view,0,y,border_image->columns,1,
      exception);
    if (q == (Quantum *) NULL)
      {
        status=MagickFalse;
        continue;
      }
    for (x=0; x < (ssize_t) border_image->columns; x++)
    {
      if (border_image->alpha_trait != UndefinedPixelTrait)
        background_color.alpha=(double) GetPixelAlpha(border_image,q)*alpha/
          100.0;
      SetPixelViaPixelInfo(border_image,&background_color,q);
      q+=(ptrdiff_t) GetPixelChannels(border_image);
    }
    if (SyncCacheViewAuthenticPixels(image_view,exception) == MagickFalse)
      status=MagickFalse;
  }
  image_view=DestroyCacheView(image_view);
  if (status == MagickFalse)
    {
      border_image=DestroyImage(border_image);
      return((Image *) NULL);
    }
  channel_mask=SetImageChannelMask(border_image,AlphaChannel);
  shadow_image=BlurImage(border_image,0.0,sigma,exception);
  border_image=DestroyImage(border_image);
  if (shadow_image == (Image *) NULL)
    return((Image *) NULL);
  (void) SetPixelChannelMask(shadow_image,channel_mask);
  if (RestoreEffectColorspace(image,shadow_image,exception) == MagickFalse)
    {
      shadow_image=DestroyImage(shadow_image);
      return((Image *) NULL);
    }
  if (shadow_image->page.width == 0)
    shadow_image->page.width=shadow_image->columns;
  if (shadow_image->page.height == 0)
    shadow_image->page.height=shadow_image->rows;
  shadow_image->page.width=(size_t) ((ssize_t) shadow_image->page.width+
    x_offset-(ssize_t) border_info.width);
  shadow_image->page.height=(size_t) ((ssize_t) shadow_image->page.height+
    y_offset-(ssize_t) border_info.height);
  shadow_image->page.x+=x_offset-(ssize_t) border_info.width;
  shadow_image->page.y+=y_offset-(ssize_t) border_info.height;
  return(shadow_image);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%     S k e t c h I m a g e                                                   %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  SketchImage() simulates a pencil sketch.  The shading is a texture of pencil
%  strokes:  random noise, motion blurred with a Gaussian operator of the given
%  radius and standard deviation (sigma) along the given angle.  The strokes
%  deposit pigment in proportion to the darkness of the image:  white remains
%  blank paper, and darker areas get denser strokes.  Outlines are drawn where
%  the image is darker than its immediate surroundings.  For reasonable results,
%  radius should be larger than sigma.  Use a radius of 0 and SketchImage()
%  selects a suitable radius for you.
%
%  The format of the SketchImage method is:
%
%    Image *SketchImage(const Image *image,const double radius,
%      const double sigma,const double angle,ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image: the image.
%
%    o radius: the radius of the Gaussian, in pixels, not counting the
%      center pixel.
%
%    o sigma: the standard deviation of the Gaussian, in pixels.  It sets the
%      length of the strokes and scales the width of the outlines.
%
%    o angle: apply the effect along this angle.
%
%    o exception: return any errors or warnings in this structure.
%
*/

static Image *SketchTextureImage(const Image *image,const double radius,const double sigma,
  const double angle,ExceptionInfo *exception)
{
  CacheView
    *blur_view,
    *random_view,
    *texture_view;

  double
    mean,
    scale,
    standard_deviation;

  Image
    *blur_image,
    *random_image,
    *texture_image;

  MagickBooleanType
    status;

  RandomInfo
    **magick_restrict random_info;

  ssize_t
    y;

#if defined(MAGICKCORE_OPENMP_SUPPORT)
  unsigned long
    key;
#endif

  /*
    Pencil strokes: motion blurred noise, rendered at twice the image size.
    One channel suffices since the strokes are common to all the channels.
  */
  random_image=AcquireImage((const ImageInfo *) NULL,exception);
  if (random_image == (Image *) NULL)
    return((Image *) NULL);
  random_image->alpha_trait=UndefinedPixelTrait;
  status=SetImageExtent(random_image,image->columns << 1,image->rows << 1,exception);
  if (status != MagickFalse)
    status=SetImageColorspace(random_image,GRAYColorspace,exception);
  if (status == MagickFalse)
    {
      random_image=DestroyImage(random_image);
      return((Image *) NULL);
    }
  random_info=AcquireRandomInfoTLS();
  random_view=AcquireAuthenticCacheView(random_image,exception);
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  key=GetRandomSecretKey(random_info[0]);
  #pragma omp parallel for schedule(static) shared(status) \
    magick_number_threads_capped(random_image,random_image, \
      random_image->rows,key == ~0UL ? 0 : 2, GetRandomInfoTLSCount(random_info))
#endif
  for (y=0; y < (ssize_t) random_image->rows; y++)
  {
    const int
      id = GetOpenMPThreadId();

    Quantum
      *magick_restrict q;

    ssize_t
      x;

    if (status == MagickFalse)
      continue;
    q=QueueCacheViewAuthenticPixels(random_view,0,y,random_image->columns,1,
      exception);
    if (q == (Quantum *) NULL)
      {
        status=MagickFalse;
        continue;
      }
    for (x=0; x < (ssize_t) random_image->columns; x++)
    {
      SetPixelGray(random_image,ClampToQuantum((double) QuantumRange*
        GetPseudoRandomValue(random_info[id])),q);
      q+=(ptrdiff_t) GetPixelChannels(random_image);
    }
    if (SyncCacheViewAuthenticPixels(random_view,exception) == MagickFalse)
      status=MagickFalse;
  }
  random_view=DestroyCacheView(random_view);
  random_info=DestroyRandomInfoTLS(random_info);
  if (status == MagickFalse)
    {
      random_image=DestroyImage(random_image);
      return((Image *) NULL);
    }
  blur_image=MotionBlurImage(random_image,radius,sigma,angle,exception);
  random_image=DestroyImage(random_image);
  if (blur_image == (Image *) NULL)
    return((Image *) NULL);
  texture_image=ResizeImage(blur_image,image->columns,image->rows,BoxFilter,
    exception);
  blur_image=DestroyImage(blur_image);
  if (texture_image == (Image *) NULL)
    return((Image *) NULL);
  /*
    Remove the low frequencies to separate clumps of noise into fine strokes.
    The difference is centered and scaled to fit the quantum range.
  */
  blur_image=BlurImage(texture_image,0.0,1.0,exception);
  if (blur_image == (Image *) NULL)
    {
      texture_image=DestroyImage(texture_image);
      return((Image *) NULL);
    }
  status=GetImageMean(texture_image,&mean,&standard_deviation,exception);
  scale=0.0;
  if (standard_deviation >= MagickEpsilon)
    scale=(double) QuantumRange/(8.0*standard_deviation);
  blur_view=AcquireVirtualCacheView(blur_image,exception);
  texture_view=AcquireAuthenticCacheView(texture_image,exception);
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  #pragma omp parallel for schedule(static) shared(status) \
    magick_number_threads(blur_image,texture_image,texture_image->rows,1)
#endif
  for (y=0; y < (ssize_t) texture_image->rows; y++)
  {
    const Quantum
      *magick_restrict p;

    Quantum
      *magick_restrict q;

    ssize_t
      x;

    if (status == MagickFalse)
      continue;
    p=GetCacheViewVirtualPixels(blur_view,0,y,blur_image->columns,1,exception);
    q=GetCacheViewAuthenticPixels(texture_view,0,y,texture_image->columns,1,
      exception);
    if ((p == (const Quantum *) NULL) || (q == (Quantum *) NULL))
      {
        status=MagickFalse;
        continue;
      }
    for (x=0; x < (ssize_t) texture_image->columns; x++)
    {
      SetPixelGray(texture_image,ClampToQuantum((double) QuantumRange/2.0+scale*
        ((double) GetPixelGray(texture_image,q)-(double) GetPixelGray(blur_image,p))),q);
      p+=(ptrdiff_t) GetPixelChannels(blur_image);
      q+=(ptrdiff_t) GetPixelChannels(texture_image);
    }
    if (SyncCacheViewAuthenticPixels(texture_view,exception) == MagickFalse)
      status=MagickFalse;
  }
  texture_view=DestroyCacheView(texture_view);
  blur_view=DestroyCacheView(blur_view);
  blur_image=DestroyImage(blur_image);
  if (status == MagickFalse)
    texture_image=DestroyImage(texture_image);
  return(texture_image);
}

MagickExport Image *SketchImage(const Image *image,const double radius,const double sigma,
  const double angle,ExceptionInfo *exception)
{
#define SketchImageTag  "Sketch/Image"
#define SketchContrast  0.5  /* variation in pigment between the strokes */
#define SketchDensity  0.5  /* average amount of pigment */
#define SketchOutline  2.5  /* outline strength */
#define SketchReflectance  0.03  /* light reflected by solid pigment */
#define SketchSoftness  0.05  /* suppress outlines of noise in the shadows */

  CacheView
    *blur_view,
    *gray_view,
    *sketch_view,
    *texture_view;

  double
    mean,
    scale,
    standard_deviation;

  Image
    *blur_image,
    *gray_image,
    *sketch_image,
    *texture_image;

  MagickBooleanType
    status,
    subtractive;

  MagickOffsetType
    progress;

  ssize_t
    y;

  /*
    Sketch image.
  */
  assert(image != (Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
  texture_image=SketchTextureImage(image,radius,sigma,angle,exception);
  if (texture_image == (Image *) NULL)
    return((Image *) NULL);
  status=GetImageMean(texture_image,&mean,&standard_deviation,exception);
  if (status == MagickFalse)
    {
      texture_image=DestroyImage(texture_image);
      return((Image *) NULL);
    }
  scale=0.0;
  if (standard_deviation >= MagickEpsilon)
    scale=SketchContrast/standard_deviation;
  /*
    Outlines: compare the image intensity to that of its surroundings.
  */
  gray_image=CloneImage(image,0,0,MagickTrue,exception);
  if (gray_image == (Image *) NULL)
    {
      texture_image=DestroyImage(texture_image);
      return((Image *) NULL);
    }
  (void) SetImageChannelMask(gray_image,DefaultChannels);
  status=TransformImageColorspace(gray_image,GRAYColorspace,exception);
  if (status == MagickFalse)
    {
      gray_image=DestroyImage(gray_image);
      texture_image=DestroyImage(texture_image);
      return((Image *) NULL);
    }
  blur_image=BlurImage(gray_image,0.0,MagickMax(0.1*sigma,1.0),exception);
  if (blur_image == (Image *) NULL)
    {
      gray_image=DestroyImage(gray_image);
      texture_image=DestroyImage(texture_image);
      return((Image *) NULL);
    }
  sketch_image=CloneImage(image,0,0,MagickTrue,exception);
  if (sketch_image == (Image *) NULL)
    {
      blur_image=DestroyImage(blur_image);
      gray_image=DestroyImage(gray_image);
      texture_image=DestroyImage(texture_image);
      return((Image *) NULL);
    }
  status=SetImageStorageClass(sketch_image,DirectClass,exception);
  if ((status != MagickFalse) && (image->colorspace != sRGBColorspace) &&
      (image->colorspace != GRAYColorspace) && (image->colorspace != CMYKColorspace))
    status=TransformImageColorspace(sketch_image,sRGBColorspace,exception);
  subtractive=sketch_image->colorspace == CMYKColorspace ? MagickTrue : MagickFalse;
  progress=0;
  blur_view=AcquireVirtualCacheView(blur_image,exception);
  gray_view=AcquireVirtualCacheView(gray_image,exception);
  texture_view=AcquireVirtualCacheView(texture_image,exception);
  sketch_view=AcquireAuthenticCacheView(sketch_image,exception);
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  #pragma omp parallel for schedule(static) shared(progress,status) \
    magick_number_threads(image,sketch_image,sketch_image->rows,1)
#endif
  for (y=0; y < (ssize_t) sketch_image->rows; y++)
  {
    const Quantum
      *magick_restrict p,
      *magick_restrict r,
      *magick_restrict s;

    Quantum
      *magick_restrict q;

    ssize_t
      x;

    if (status == MagickFalse)
      continue;
    p=GetCacheViewVirtualPixels(gray_view,0,y,gray_image->columns,1,exception);
    r=GetCacheViewVirtualPixels(blur_view,0,y,blur_image->columns,1,exception);
    s=GetCacheViewVirtualPixels(texture_view,0,y,texture_image->columns,1,exception);
    q=GetCacheViewAuthenticPixels(sketch_view,0,y,sketch_image->columns,1,exception);
    if ((p == (const Quantum *) NULL) || (r == (const Quantum *) NULL) ||
        (s == (const Quantum *) NULL) || (q == (Quantum *) NULL))
      {
        status=MagickFalse;
        continue;
      }
    for (x=0; x < (ssize_t) sketch_image->columns; x++)
    {
      double
        density,
        outline;

      ssize_t
        i;

      outline=(MagickMax(QuantumScale*(double) GetPixelGray(gray_image,p),0.0)+SketchSoftness)/
        (MagickMax(QuantumScale*(double) GetPixelGray(blur_image,r),0.0)+SketchSoftness);
      outline=outline < 1.0 ? pow(outline,SketchOutline) : 1.0;
      density=MagickMax(SketchDensity+scale*((double) GetPixelGray(texture_image,s)-mean),0.0);
      for (i=0; i < (ssize_t) GetPixelChannels(sketch_image); i++)
      {
        double
          pixel;

        PixelChannel channel = GetPixelChannelChannel(sketch_image,i);
        PixelTrait traits = GetPixelChannelTraits(sketch_image,channel);
        if (((traits & UpdatePixelTrait) == 0) || (channel == AlphaPixelChannel))
          continue;
        /*
          The light reflected by the paper decreases exponentially with the
          density of the pigment (Beer-Lambert).
        */
        pixel=RoundToUnity(QuantumScale*(double) q[i]);
        if (subtractive != MagickFalse)
          pixel=1.0-pixel;
        pixel=SketchReflectance+(1.0-SketchReflectance)*pixel;
        pixel=outline*pow(pixel,density);
        if (subtractive != MagickFalse)
          pixel=1.0-pixel;
        q[i]=ClampToQuantum((double) QuantumRange*pixel);
      }
      p+=(ptrdiff_t) GetPixelChannels(gray_image);
      r+=(ptrdiff_t) GetPixelChannels(blur_image);
      s+=(ptrdiff_t) GetPixelChannels(texture_image);
      q+=(ptrdiff_t) GetPixelChannels(sketch_image);
    }
    if (SyncCacheViewAuthenticPixels(sketch_view,exception) == MagickFalse)
      status=MagickFalse;
    if (image->progress_monitor != (MagickProgressMonitor) NULL)
      {
        MagickBooleanType
          proceed;

#if defined(MAGICKCORE_OPENMP_SUPPORT)
        #pragma omp atomic
#endif
        progress++;
        proceed=SetImageProgress(image,SketchImageTag,progress,image->rows);
        if (proceed == MagickFalse)
          status=MagickFalse;
      }
  }
  sketch_view=DestroyCacheView(sketch_view);
  texture_view=DestroyCacheView(texture_view);
  gray_view=DestroyCacheView(gray_view);
  blur_view=DestroyCacheView(blur_view);
  texture_image=DestroyImage(texture_image);
  gray_image=DestroyImage(gray_image);
  blur_image=DestroyImage(blur_image);
  if ((status != MagickFalse) && (sketch_image->colorspace != image->colorspace))
    status=TransformImageColorspace(sketch_image,image->colorspace,exception);
  if (status == MagickFalse)
    sketch_image=DestroyImage(sketch_image);
  return(sketch_image);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%     S o l a r i z e I m a g e                                               %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  SolarizeImage() applies a special effect to the image, similar to the effect
%  achieved in a photo darkroom by selectively exposing areas of photo
%  sensitive paper to light.  Threshold ranges from 0 to QuantumRange and is a
%  measure of the extent of the solarization.
%
%  The format of the SolarizeImage method is:
%
%      MagickBooleanType SolarizeImage(Image *image,const double threshold,
%        ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image: the image.
%
%    o threshold:  Define the extent of the solarization.
%
%    o exception: return any errors or warnings in this structure.
%
*/
MagickExport MagickBooleanType SolarizeImage(Image *image,const double threshold,
  ExceptionInfo *exception)
{
#define SolarizeImageTag  "Solarize/Image"

  CacheView
    *image_view;

  MagickBooleanType
    status;

  MagickOffsetType
    progress;

  ssize_t
    i;

  ssize_t
    y;

  assert(image != (Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
  (void) PromoteGrayImage(image,exception);
  if (image->storage_class == PseudoClass)
    for (i=0; i < (ssize_t) image->colors; i++)
    {
      /*
        Solarize colormap.
      */
      if (((GetPixelRedTraits(image) & UpdatePixelTrait) != 0) &&
          ((double) image->colormap[i].red > threshold))
        image->colormap[i].red=(double) QuantumRange-image->colormap[i].red;
      if (((GetPixelGreenTraits(image) & UpdatePixelTrait) != 0) &&
          ((double) image->colormap[i].green > threshold))
        image->colormap[i].green=(double) QuantumRange-image->colormap[i].green;
      if (((GetPixelBlueTraits(image) & UpdatePixelTrait) != 0) &&
          ((double) image->colormap[i].blue > threshold))
        image->colormap[i].blue=(double) QuantumRange-image->colormap[i].blue;
      if (((GetPixelAlphaTraits(image) & UpdatePixelTrait) != 0) &&
          ((double) image->colormap[i].alpha > threshold))
        image->colormap[i].alpha=(double) QuantumRange-image->colormap[i].alpha;
    }
  /*
    Solarize image.
  */
  status=MagickTrue;
  progress=0;
  image_view=AcquireAuthenticCacheView(image,exception);
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  #pragma omp parallel for schedule(static) shared(progress,status) \
    magick_number_threads(image,image,image->rows,2)
#endif
  for (y=0; y < (ssize_t) image->rows; y++)
  {
    ssize_t
      x;

    Quantum
      *magick_restrict q;

    if (status == MagickFalse)
      continue;
    q=GetCacheViewAuthenticPixels(image_view,0,y,image->columns,1,exception);
    if (q == (Quantum *) NULL)
      {
        status=MagickFalse;
        continue;
      }
    for (x=0; x < (ssize_t) image->columns; x++)
    {
      ssize_t
        j;

      for (j=0; j < (ssize_t) GetPixelChannels(image); j++)
      {
        PixelChannel channel = GetPixelChannelChannel(image,j);
        PixelTrait traits = GetPixelChannelTraits(image,channel);
        if ((traits & UpdatePixelTrait) == 0)
          continue;
        if ((double) q[j] > threshold)
          q[j]=QuantumRange-q[j];
      }
      q+=(ptrdiff_t) GetPixelChannels(image);
    }
    if (SyncCacheViewAuthenticPixels(image_view,exception) == MagickFalse)
      status=MagickFalse;
    if (image->progress_monitor != (MagickProgressMonitor) NULL)
      {
        MagickBooleanType
          proceed;

#if defined(MAGICKCORE_OPENMP_SUPPORT)
        #pragma omp atomic
#endif
        progress++;
        proceed=SetImageProgress(image,SolarizeImageTag,progress,image->rows);
        if (proceed == MagickFalse)
          status=MagickFalse;
      }
  }
  image_view=DestroyCacheView(image_view);
  return(status);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   S t e g a n o I m a g e                                                   %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  SteganoImage() hides a digital watermark within the image.  Recover
%  the hidden watermark later to prove that the authenticity of an image.
%  Offset defines the start position within the image to hide the watermark.
%
%  The format of the SteganoImage method is:
%
%      Image *SteganoImage(const Image *image,Image *watermark,
%        ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image: the image.
%
%    o watermark: the watermark image.
%
%    o exception: return any errors or warnings in this structure.
%
*/
MagickExport Image *SteganoImage(const Image *image,const Image *watermark,
  ExceptionInfo *exception)
{
#define GetBit(alpha,i) ((((size_t) (alpha) >> (size_t) (i)) & 0x01) != 0)
#define SetBit(alpha,i,set) (Quantum) ((set) != 0 ? CarrierPixel(alpha) \
  | (one << (size_t) (i)) : CarrierPixel(alpha) & ~(one << (size_t) (i)))
/*
  HDRI pixels may be negative, fractional, or exceed the quantum range.
*/
#define CarrierPixel(alpha)  \
  ((size_t) ((double) ClampPixel((MagickRealType) (alpha))+0.5))
#define SteganoImageTag  "Stegano/Image"

  CacheView
    *stegano_view,
    *watermark_view;

  Image
    *stegano_image;

  int
    c;

  MagickBooleanType
    status;

  MagickSizeType
    area;

  PixelInfo
    pixel;

  Quantum
    *q;

  ssize_t
    x;

  size_t
    depth,
    one;

  ssize_t
    i,
    j,
    k,
    y;

  /*
    Initialize steganographic image attributes.
  */
  assert(image != (const Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(watermark != (const Image *) NULL);
  assert(watermark->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
  area=(MagickSizeType) image->columns*image->rows;
  if ((image->offset < 0) || ((MagickSizeType) image->offset >= area))
    ThrowImageException(OptionError,"InvalidArgument");
  one=1UL;
  stegano_image=CloneImage(image,0,0,MagickTrue,exception);
  if (stegano_image == (Image *) NULL)
    return((Image *) NULL);
  stegano_image->depth=MAGICKCORE_QUANTUM_DEPTH;
  if (SetImageStorageClass(stegano_image,DirectClass,exception) == MagickFalse)
    {
      stegano_image=DestroyImage(stegano_image);
      return((Image *) NULL);
    }
  /*
    Hide watermark in low-order bits of image.
  */
  c=0;
  i=0;
  j=0;
  depth=stegano_image->depth;
  k=stegano_image->offset;
  status=MagickTrue;
  watermark_view=AcquireVirtualCacheView(watermark,exception);
  stegano_view=AcquireAuthenticCacheView(stegano_image,exception);
  for (i=(ssize_t) depth-1; (status != MagickFalse) && (i >= 0) &&
       (j < (ssize_t) depth); i--)
  {
    for (y=0; (status != MagickFalse) && (y < (ssize_t) watermark->rows) &&
         (j < (ssize_t) depth); y++)
    {
      for (x=0; (x < (ssize_t) watermark->columns) && (j < (ssize_t) depth); x++)
      {
        (void) GetOneCacheViewVirtualPixelInfo(watermark_view,x,y,&pixel,
          exception);
        q=GetCacheViewAuthenticPixels(stegano_view,k % (ssize_t)
          stegano_image->columns,k/(ssize_t) stegano_image->columns,1,1,
          exception);
        if (q == (Quantum *) NULL)
          {
            status=MagickFalse;
            break;
          }
        switch (c)
        {
          case 0:
          {
            SetPixelRed(stegano_image,SetBit(GetPixelRed(stegano_image,q),j,
              GetBit(GetPixelInfoIntensity(stegano_image,&pixel),i)),q);
            break;
          }
          case 1:
          {
            SetPixelGreen(stegano_image,SetBit(GetPixelGreen(stegano_image,q),j,
              GetBit(GetPixelInfoIntensity(stegano_image,&pixel),i)),q);
            break;
          }
          case 2:
          {
            SetPixelBlue(stegano_image,SetBit(GetPixelBlue(stegano_image,q),j,
              GetBit(GetPixelInfoIntensity(stegano_image,&pixel),i)),q);
            break;
          }
        }
        if (SyncCacheViewAuthenticPixels(stegano_view,exception) == MagickFalse)
          {
            status=MagickFalse;
            break;
          }
        c++;
        if (c == 3)
          c=0;
        k++;
        if ((MagickSizeType) k == area)
          k=0;
        if (k == stegano_image->offset)
          j++;
      }
    }
    if (image->progress_monitor != (MagickProgressMonitor) NULL)
      {
        MagickBooleanType
          proceed;

        proceed=SetImageProgress(image,SteganoImageTag,(MagickOffsetType)
          depth-i,depth);
        if (proceed == MagickFalse)
          status=MagickFalse;
      }
  }
  stegano_view=DestroyCacheView(stegano_view);
  watermark_view=DestroyCacheView(watermark_view);
  if (status == MagickFalse)
    stegano_image=DestroyImage(stegano_image);
  return(stegano_image);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   S t e r e o A n a g l y p h I m a g e                                     %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  StereoAnaglyphImage() combines two images and produces a single image that
%  is the composite of a left and right image of a stereo pair.  Special
%  red-cyan stereo glasses are required to view this effect.
%
%  The format of the StereoAnaglyphImage method is:
%
%      Image *StereoImage(const Image *left_image,const Image *right_image,
%        ExceptionInfo *exception)
%      Image *StereoAnaglyphImage(const Image *left_image,
%        const Image *right_image,const ssize_t x_offset,const ssize_t y_offset,
%        ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o left_image: the left image.
%
%    o right_image: the right image.
%
%    o exception: return any errors or warnings in this structure.
%
%    o x_offset: amount, in pixels, by which the left image is offset to the
%      right of the right image.
%
%    o y_offset: amount, in pixels, by which the left image is offset to the
%      bottom of the right image.
%
%
*/
MagickExport Image *StereoImage(const Image *left_image,
  const Image *right_image,ExceptionInfo *exception)
{
  return(StereoAnaglyphImage(left_image,right_image,0,0,exception));
}

MagickExport Image *StereoAnaglyphImage(const Image *left_image,
  const Image *right_image,const ssize_t x_offset,const ssize_t y_offset,
  ExceptionInfo *exception)
{
#define StereoImageTag  "Stereo/Image"

  CacheView
    *left_view,
    *right_view,
    *stereo_view;

  Image
    *canvas_image,
    *stereo_image;

  MagickBooleanType
    status;

  MagickOffsetType
    progress;

  ssize_t
    y;

  assert(left_image != (const Image *) NULL);
  assert(left_image->signature == MagickCoreSignature);
  assert(right_image != (const Image *) NULL);
  assert(right_image->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",
      left_image->filename);
  if ((left_image->columns != right_image->columns) ||
      (left_image->rows != right_image->rows))
    {
      (void) ThrowMagickException(exception,GetMagickModule(),ImageError,
        "LeftAndRightImageSizesDiffer","`%s'",left_image->filename);
      return((Image *) NULL);
    }
  /*
    Initialize stereo image attributes.  The canvas image holds the right image,
    and the stereo image, at first, the left image.
  */
  stereo_image=CloneImage(left_image,0,0,MagickTrue,exception);
  if (stereo_image == (Image *) NULL)
    return((Image *) NULL);
  canvas_image=CloneImage(right_image,0,0,MagickTrue,exception);
  if (canvas_image == (Image *) NULL)
    {
      stereo_image=DestroyImage(stereo_image);
      return((Image *) NULL);
    }
  status=SetImageStorageClass(stereo_image,DirectClass,exception);
  if ((status != MagickFalse) && (stereo_image->colorspace != sRGBColorspace))
    status=TransformImageColorspace(stereo_image,sRGBColorspace,exception);
  if ((status != MagickFalse) && (canvas_image->colorspace != sRGBColorspace))
    status=TransformImageColorspace(canvas_image,sRGBColorspace,exception);
  if ((status != MagickFalse) &&
      (stereo_image->alpha_trait == UndefinedPixelTrait) &&
      (canvas_image->alpha_trait != UndefinedPixelTrait))
    status=SetImageAlphaChannel(stereo_image,OpaqueAlphaChannel,exception);
  left_image=(const Image *) NULL;
  if (status != MagickFalse)
    left_image=CloneImage(stereo_image,0,0,MagickTrue,exception);
  if (left_image == (const Image *) NULL)
    {
      canvas_image=DestroyImage(canvas_image);
      stereo_image=DestroyImage(stereo_image);
      return((Image *) NULL);
    }
  /*
    Copy left image to red channel and right image to green and blue channels.
  */
  status=MagickTrue;
  progress=0;
  left_view=AcquireVirtualCacheView(left_image,exception);
  right_view=AcquireVirtualCacheView(canvas_image,exception);
  stereo_view=AcquireAuthenticCacheView(stereo_image,exception);
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  #pragma omp parallel for schedule(static) shared(progress,status) \
    magick_number_threads(left_image,stereo_image,stereo_image->rows,2)
#endif
  for (y=0; y < (ssize_t) stereo_image->rows; y++)
  {
    const Quantum
      *magick_restrict p,
      *magick_restrict q;

    Quantum
      *magick_restrict r;

    ssize_t
      x;

    if (status == MagickFalse)
      continue;
    p=GetCacheViewVirtualPixels(left_view,-x_offset,y-y_offset,
      left_image->columns,1,exception);
    q=GetCacheViewVirtualPixels(right_view,0,y,canvas_image->columns,1,
      exception);
    r=GetCacheViewAuthenticPixels(stereo_view,0,y,stereo_image->columns,1,
      exception);
    if ((p == (const Quantum *) NULL) || (q == (const Quantum *) NULL) ||
        (r == (Quantum *) NULL))
      {
        status=MagickFalse;
        continue;
      }
    for (x=0; x < (ssize_t) stereo_image->columns; x++)
    {
      SetPixelRed(stereo_image,GetPixelRed(left_image,p),r);
      SetPixelGreen(stereo_image,GetPixelGreen(canvas_image,q),r);
      SetPixelBlue(stereo_image,GetPixelBlue(canvas_image,q),r);
      if (stereo_image->alpha_trait != UndefinedPixelTrait)
        SetPixelAlpha(stereo_image,ClampToQuantum(((double) GetPixelAlpha(
          left_image,p)+(double) GetPixelAlpha(canvas_image,q))/2.0),r);
      p+=(ptrdiff_t) GetPixelChannels(left_image);
      q+=(ptrdiff_t) GetPixelChannels(canvas_image);
      r+=(ptrdiff_t) GetPixelChannels(stereo_image);
    }
    if (SyncCacheViewAuthenticPixels(stereo_view,exception) == MagickFalse)
      status=MagickFalse;
    if (stereo_image->progress_monitor != (MagickProgressMonitor) NULL)
      {
        MagickBooleanType
          proceed;

#if defined(MAGICKCORE_OPENMP_SUPPORT)
        #pragma omp atomic
#endif
        progress++;
        proceed=SetImageProgress(stereo_image,StereoImageTag,progress,
          stereo_image->rows);
        if (proceed == MagickFalse)
          status=MagickFalse;
      }
  }
  stereo_view=DestroyCacheView(stereo_view);
  right_view=DestroyCacheView(right_view);
  left_view=DestroyCacheView(left_view);
  left_image=DestroyImage((Image *) left_image);
  canvas_image=DestroyImage(canvas_image);
  if (status == MagickFalse)
    stereo_image=DestroyImage(stereo_image);
  return(stereo_image);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%     S w i r l I m a g e                                                     %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  SwirlImage() swirls the pixels about the center of the image, where
%  degrees indicates the sweep of the arc through which each pixel is moved.
%  You get a more dramatic effect as the degrees move from 1 to 360.
%
%  The format of the SwirlImage method is:
%
%      Image *SwirlImage(const Image *image,double degrees,
%        const PixelInterpolateMethod method,ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image: the image.
%
%    o degrees: Define the tightness of the swirling effect.
%
%    o method: the pixel interpolation method.
%
%    o exception: return any errors or warnings in this structure.
%
*/
static void SwirlWarp(const WarpInfo *warp_info,const double x,const double y,
  PointInfo *offset,WarpGradient *gradient)
{
  double
    cosine,
    distance,
    factor,
    shear,
    sine;

  PointInfo
    delta,
    swirl;

  delta.x=warp_info->scale.x*(x-warp_info->center.x);
  delta.y=warp_info->scale.y*(y-warp_info->center.y);
  distance=sqrt(delta.x*delta.x+delta.y*delta.y);
  factor=MagickMax(1.0-distance/warp_info->radius,0.0);
  sine=sin(warp_info->amount*factor*factor);
  cosine=cos(warp_info->amount*factor*factor);
  swirl.x=cosine*delta.x-sine*delta.y;
  swirl.y=sine*delta.x+cosine*delta.y;
  offset->x=swirl.x/warp_info->scale.x+warp_info->center.x;
  offset->y=swirl.y/warp_info->scale.y+warp_info->center.y;
  if (gradient == (WarpGradient *) NULL)
    return;
  /*
    The angle depends on the distance, which shears the pixel along the arc.
  */
  shear=0.0;
  if (distance > 0.0)
    shear=(-2.0)*warp_info->amount*factor/(warp_info->radius*distance);
  gradient->x.x=cosine-shear*delta.x*swirl.y;
  gradient->x.y=(-sine-shear*delta.y*swirl.y)*warp_info->scale.y/
    warp_info->scale.x;
  gradient->y.x=(sine+shear*delta.x*swirl.x)*warp_info->scale.x/
    warp_info->scale.y;
  gradient->y.y=cosine+shear*delta.y*swirl.x;
}

MagickExport Image *SwirlImage(const Image *image,double degrees,
  const PixelInterpolateMethod method,ExceptionInfo *exception)
{
#define SwirlImageTag  "Swirl/Image"

  CacheView
    *canvas_view,
    *interpolate_view,
    *swirl_view;

  Image
    *canvas_image,
    *swirl_image;

  MagickBooleanType
    status;

  MagickOffsetType
    progress;

  ssize_t
    y;

  WarpInfo
    warp_info;

  /*
    Initialize swirl image attributes.
  */
  assert(image != (const Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
  canvas_image=CloneImage(image,0,0,MagickTrue,exception);
  if (canvas_image == (Image *) NULL)
    return((Image *) NULL);
  if ((canvas_image->alpha_trait == UndefinedPixelTrait) &&
      (canvas_image->background_color.alpha != (double) OpaqueAlpha))
    (void) SetImageAlphaChannel(canvas_image,OpaqueAlphaChannel,exception);
  swirl_image=CloneImage(canvas_image,0,0,MagickTrue,exception);
  if (swirl_image == (Image *) NULL)
    {
      canvas_image=DestroyImage(canvas_image);
      return((Image *) NULL);
    }
  if (SetImageStorageClass(swirl_image,DirectClass,exception) == MagickFalse)
    {
      canvas_image=DestroyImage(canvas_image);
      swirl_image=DestroyImage(swirl_image);
      return((Image *) NULL);
    }
  SetWarpInfo(canvas_image,&warp_info);
  warp_info.amount=(double) DegreesToRadians(degrees);
  /*
    Swirl image.
  */
  status=MagickTrue;
  progress=0;
  canvas_view=AcquireVirtualCacheView(canvas_image,exception);
  interpolate_view=AcquireVirtualCacheView(canvas_image,exception);
  swirl_view=AcquireAuthenticCacheView(swirl_image,exception);
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  #pragma omp parallel for schedule(static) shared(progress,status) \
    magick_number_threads(canvas_image,swirl_image,canvas_image->rows,1)
#endif
  for (y=0; y < (ssize_t) canvas_image->rows; y++)
  {
    double
      distance;

    PointInfo
      delta;

    const Quantum
      *magick_restrict p;

    ssize_t
      x;

    Quantum
      *magick_restrict q;

    if (status == MagickFalse)
      continue;
    p=GetCacheViewVirtualPixels(canvas_view,0,y,canvas_image->columns,1,
      exception);
    q=QueueCacheViewAuthenticPixels(swirl_view,0,y,swirl_image->columns,1,
      exception);
    if ((p == (const Quantum *) NULL) || (q == (Quantum *) NULL))
      {
        status=MagickFalse;
        continue;
      }
    delta.y=warp_info.scale.y*((double) y-warp_info.center.y);
    for (x=0; x < (ssize_t) canvas_image->columns; x++)
    {
      /*
        Determine if the pixel is within an ellipse.
      */
      delta.x=warp_info.scale.x*((double) x-warp_info.center.x);
      distance=delta.x*delta.x+delta.y*delta.y;
      if (distance >= (warp_info.radius*warp_info.radius))
        {
          ssize_t
            i;

          for (i=0; i < (ssize_t) GetPixelChannels(canvas_image); i++)
          {
            PixelChannel channel = GetPixelChannelChannel(canvas_image,i);
            PixelTrait traits = GetPixelChannelTraits(canvas_image,channel);
            PixelTrait swirl_traits = GetPixelChannelTraits(swirl_image,
              channel);
            if ((traits == UndefinedPixelTrait) ||
                (swirl_traits == UndefinedPixelTrait))
              continue;
            SetPixelChannel(swirl_image,channel,p[i],q);
          }
        }
      else
        {
          /*
            Swirl the pixel.
          */
          status=WarpPixelChannels(canvas_image,interpolate_view,swirl_image,
            method,SwirlWarp,&warp_info,(double) x,(double) y,p,q,exception);
          if (status == MagickFalse)
            break;
        }
      p+=(ptrdiff_t) GetPixelChannels(canvas_image);
      q+=(ptrdiff_t) GetPixelChannels(swirl_image);
    }
    if (SyncCacheViewAuthenticPixels(swirl_view,exception) == MagickFalse)
      status=MagickFalse;
    if (canvas_image->progress_monitor != (MagickProgressMonitor) NULL)
      {
        MagickBooleanType
          proceed;

#if defined(MAGICKCORE_OPENMP_SUPPORT)
        #pragma omp atomic
#endif
        progress++;
        proceed=SetImageProgress(canvas_image,SwirlImageTag,progress,
          canvas_image->rows);
        if (proceed == MagickFalse)
          status=MagickFalse;
      }
  }
  swirl_view=DestroyCacheView(swirl_view);
  interpolate_view=DestroyCacheView(interpolate_view);
  canvas_view=DestroyCacheView(canvas_view);
  canvas_image=DestroyImage(canvas_image);
  if (status == MagickFalse)
    swirl_image=DestroyImage(swirl_image);
  return(swirl_image);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%     T i n t I m a g e                                                       %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  TintImage() applies a color vector to each pixel in the image.  The length
%  of the vector is 0 for black and white and at its maximum for the midtones.
%  The vector weighting function is f(x)=(1-(4.0*((x-0.5)*(x-0.5))))
%
%  The format of the TintImage method is:
%
%      Image *TintImage(const Image *image,const char *blend,
%        const PixelInfo *tint,ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image: the image.
%
%    o blend: A character string indicating the level of blending as a
%      percentage, e.g. 50 or 90/100/10.
%
%    o tint: A color value used for tinting.
%
%    o exception: return any errors or warnings in this structure.
%
*/
MagickExport Image *TintImage(const Image *image,const char *blend,
  const PixelInfo *tint,ExceptionInfo *exception)
{
#define TintImageTag  "Tint/Image"
#define TintWeight(x)  \
  MagickMax(1.0-4.0*(QuantumScale*(x)-0.5)*(QuantumScale*(x)-0.5),0.0)

  CacheView
    *tint_view;

  double
    intensity;

  GeometryInfo
    geometry_info;

  Image
    *tint_image;

  MagickBooleanType
    status;

  MagickOffsetType
    progress;

  PixelInfo
    color_vector,
    fill;

  MagickStatusType
    flags;

  ssize_t
    y;

  /*
    Allocate tint image.
  */
  assert(image != (const Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
  tint_image=CloneImage(image,0,0,MagickTrue,exception);
  if (tint_image == (Image *) NULL)
    return((Image *) NULL);
  if (SetImageStorageClass(tint_image,DirectClass,exception) == MagickFalse)
    {
      tint_image=DestroyImage(tint_image);
      return((Image *) NULL);
    }
  if ((IsGrayColorspace(image->colorspace) != MagickFalse) &&
      (IsPixelInfoGray(tint) == MagickFalse))
    (void) PromoteGrayImage(tint_image,exception);
  if (blend == (const char *) NULL)
    return(tint_image);
  if (AcquireRGBEffectImage(tint_image,exception) == MagickFalse)
    {
      tint_image=DestroyImage(tint_image);
      return((Image *) NULL);
    }
  fill=(*tint);
  if (fill.colorspace == CMYKColorspace)
    ConvertCMYKToRGB(&fill);
  /*
    Determine RGB values of the color.
  */
  GetPixelInfo(tint_image,&color_vector);
  flags=ParseGeometry(blend,&geometry_info);
  color_vector.red=geometry_info.rho;
  color_vector.green=geometry_info.rho;
  color_vector.blue=geometry_info.rho;
  if ((flags & SigmaValue) != 0)
    color_vector.green=geometry_info.sigma;
  if ((flags & XiValue) != 0)
    color_vector.blue=geometry_info.xi;
  intensity=(double) GetPixelInfoIntensity((const Image *) NULL,&fill);
  color_vector.red=(double) (color_vector.red*fill.red/100.0-intensity);
  color_vector.green=(double) (color_vector.green*fill.green/100.0-intensity);
  color_vector.blue=(double) (color_vector.blue*fill.blue/100.0-intensity);
  /*
    Tint image.
  */
  status=MagickTrue;
  progress=0;
  tint_view=AcquireAuthenticCacheView(tint_image,exception);
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  #pragma omp parallel for schedule(static) shared(progress,status) \
    magick_number_threads(image,tint_image,image->rows,1)
#endif
  for (y=0; y < (ssize_t) image->rows; y++)
  {
    Quantum
      *magick_restrict q;

    ssize_t
      x;

    if (status == MagickFalse)
      continue;
    q=GetCacheViewAuthenticPixels(tint_view,0,y,tint_image->columns,1,
      exception);
    if (q == (Quantum *) NULL)
      {
        status=MagickFalse;
        continue;
      }
    for (x=0; x < (ssize_t) tint_image->columns; x++)
    {
      double
        blue,
        green,
        red;

      red=(double) GetPixelRed(tint_image,q);
      green=(double) GetPixelGreen(tint_image,q);
      blue=(double) GetPixelBlue(tint_image,q);
      SetPixelRed(tint_image,ClampToQuantum(red+color_vector.red*
        TintWeight(red)),q);
      if (IsGrayColorspace(tint_image->colorspace) == MagickFalse)
        {
          SetPixelGreen(tint_image,ClampToQuantum(green+color_vector.green*
            TintWeight(green)),q);
          SetPixelBlue(tint_image,ClampToQuantum(blue+color_vector.blue*
            TintWeight(blue)),q);
        }
      q+=(ptrdiff_t) GetPixelChannels(tint_image);
    }
    if (SyncCacheViewAuthenticPixels(tint_view,exception) == MagickFalse)
      status=MagickFalse;
    if (image->progress_monitor != (MagickProgressMonitor) NULL)
      {
        MagickBooleanType
          proceed;

#if defined(MAGICKCORE_OPENMP_SUPPORT)
        #pragma omp atomic
#endif
        progress++;
        proceed=SetImageProgress(image,TintImageTag,progress,image->rows);
        if (proceed == MagickFalse)
          status=MagickFalse;
      }
  }
  tint_view=DestroyCacheView(tint_view);
  if (status != MagickFalse)
    status=RestoreEffectColorspace(image,tint_image,exception);
  if (status == MagickFalse)
    tint_image=DestroyImage(tint_image);
  return(tint_image);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%     V i g n e t t e I m a g e                                               %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  VignetteImage() softens the edges of the image in vignette style.  The image
%  fades to the background color outside an ellipse centered on the image.
%
%  The opacity mask is a Gaussian convolved with the ellipse.  Rather than draw
%  the ellipse and blur it, evaluate the convolution directly:
%
%    mask(x,y) = integral G(t-y)*(F(h(t)-x)-F(-h(t)-x)) dt, -b <= t <= b
%
%  where G is the Gaussian, F its cumulative distribution, and h(t) the half
%  width of the ellipse at height t.  The integral is over thin strips of the
%  ellipse, spaced evenly in angle and sized relative to sigma, so the cost per
%  pixel does not increase with sigma.
%
%  The format of the VignetteImage method is:
%
%      Image *VignetteImage(const Image *image,const double radius,
%        const double sigma,const ssize_t x,const ssize_t y,
%        ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image: the image.
%
%    o radius: the radius of the pixel neighborhood, 0 selects one for you.
%
%    o sigma: the standard deviation of the Gaussian, in pixels.
%
%    o x, y:  Define the x and y ellipse offset.  The ellipse radii are half the
%      image width less x and half the image height less y.
%
%    o exception: return any errors or warnings in this structure.
%
*/

#define MaxVignetteExtent  1.0e+9
#define VignetteTableExtent  4096

typedef struct _VignetteInfo
{
  double
    a,       /* horizontal radius of the ellipse */
    b,       /* vertical radius of the ellipse */
    extent,  /* the Gaussian is zero beyond this distance */
    theta,   /* angle subtended by a strip */
    cdf[VignetteTableExtent+2];

  ssize_t
    strips;
} VignetteInfo;

static inline double GetVignetteCDF(const VignetteInfo *vignette_info,const double x)
{
  double
    offset;

  ssize_t
    i;

  /*
    Cumulative distribution of the Gaussian, linearly interpolated.
  */
  if (x <= -vignette_info->extent)
    return(0.0);
  if (x >= vignette_info->extent)
    return(1.0);
  offset=(x+vignette_info->extent)*VignetteTableExtent/(2.0*vignette_info->extent);
  i=(ssize_t) offset;
  return(vignette_info->cdf[i]+(offset-(double) i)*(vignette_info->cdf[i+1]-vignette_info->cdf[i]));
}

static void SetVignetteInfo(const Image *image,const double radius,const double sigma,
  const ssize_t x,const ssize_t y,VignetteInfo *vignette_info)
{
  double
    current,
    deviation,
    next,
    scale;

  ssize_t
    i;

  /*
    Bound the radii and sigma so strips are resolvable in double precision.
  */
  vignette_info->a=MagickMin(MagickMax((double) image->columns/2.0-(double) x,0.0),
    MaxVignetteExtent);
  vignette_info->b=MagickMin(MagickMax((double) image->rows/2.0-(double) y,0.0),
    MaxVignetteExtent);
  deviation=MagickMin(fabs(sigma),MaxVignetteExtent);
  /*
    Include the variance of a unit pixel (1/12) to antialias the ellipse.
  */
  deviation=sqrt(deviation*deviation+1.0/12.0);
  vignette_info->extent=4.5*deviation;
  if ((radius >= 1.0) && (fabs(sigma) >= MagickEpsilon))
    vignette_info->extent=MagickMin(ceil(radius)+0.5,vignette_info->extent);
  /*
    Accumulate the Gaussian and normalize.
  */
  scale=2.0*vignette_info->extent/(VignetteTableExtent*deviation);
  vignette_info->cdf[0]=0.0;
  current=0.0;
  for (i=0; i <= VignetteTableExtent; i++)
  {
    double
      z;

    z=scale*((double) i-VignetteTableExtent/2.0);
    next=exp(-0.5*z*z);
    if (i > 0)
      vignette_info->cdf[i]=vignette_info->cdf[i-1]+0.5*(current+next);
    current=next;
  }
  for (i=0; i < VignetteTableExtent; i++)
    vignette_info->cdf[i]/=vignette_info->cdf[VignetteTableExtent];
  vignette_info->cdf[VignetteTableExtent]=1.0;
  vignette_info->cdf[VignetteTableExtent+1]=1.0;
  vignette_info->strips=CastDoubleToSsizeT(ceil(4.0*MagickPI*
    MagickMax(vignette_info->a,vignette_info->b)/MagickMin(deviation,vignette_info->extent)));
  vignette_info->strips=MagickMax(vignette_info->strips,16);
  vignette_info->theta=MagickPI/(double) vignette_info->strips;
}

static void GetVignetteRow(const VignetteInfo *vignette_info,const double y,const double x_offset,
  const ssize_t columns,double *magick_restrict mask)
{
  double
    cdf,
    opacity;

  ssize_t
    i,
    last,
    x;

  /*
    Compute the mask from the center of the image, x_offset, outwards.
  */
  (void) memset(mask,0,(size_t) columns*sizeof(*mask));
  if ((vignette_info->a <= 0.0) || (vignette_info->b <= 0.0) ||
      ((y-vignette_info->extent) >= vignette_info->b) ||
      ((y+vignette_info->extent) <= -vignette_info->b))
    return;
  i=CastDoubleToSsizeT(floor((asin(MagickMax((y-vignette_info->extent)/vignette_info->b,-1.0))+
    MagickPI/2.0)/vignette_info->theta));
  i=MagickMax(i,0);
  last=CastDoubleToSsizeT(ceil((asin(MagickMin((y+vignette_info->extent)/vignette_info->b,1.0))+
    MagickPI/2.0)/vignette_info->theta));
  last=MagickMin(last,vignette_info->strips);
  cdf=GetVignetteCDF(vignette_info,-vignette_info->b*cos((double) i*vignette_info->theta)-y);
  for ( ; i < last; i++)
  {
    double
      h,
      next_cdf,
      weight;

    ssize_t
      end,
      start;

    next_cdf=GetVignetteCDF(vignette_info,-vignette_info->b*
      cos((double) (i+1)*vignette_info->theta)-y);
    weight=next_cdf-cdf;
    cdf=next_cdf;
    if (weight <= 0.0)
      continue;
    h=vignette_info->a*sin(((double) i+0.5)*vignette_info->theta);
    /*
      The strip is opaque before start and transparent from end.
    */
    start=CastDoubleToSsizeT(ceil(h-vignette_info->extent-x_offset));
    start=MagickMin(MagickMax(start,0),columns);
    end=CastDoubleToSsizeT(ceil(h+vignette_info->extent-x_offset));
    end=MagickMin(MagickMax(end,0),columns);
    if (start > 0)
      mask[start-1]+=weight;
    for (x=start; x < end; x++)
    {
      double
        distance;

      /*
        Difference successive pixels, the running sum below restores the mask.
      */
      distance=(double) x+x_offset;
      opacity=weight*(GetVignetteCDF(vignette_info,h-distance)-
        GetVignetteCDF(vignette_info,-h-distance));
      mask[x]+=opacity;
      if (x > 0)
        mask[x-1]-=opacity;
    }
  }
  opacity=0.0;
  for (x=columns-1; x >= 0; x--)
  {
    opacity+=mask[x];
    mask[x]=MagickMin(MagickMax(opacity,0.0),1.0);
  }
}

MagickExport Image *VignetteImage(const Image *image,const double radius,const double sigma,
  const ssize_t x,const ssize_t y,ExceptionInfo *exception)
{
#define VignetteImageTag  "Vignette/Image"

  CacheView
    *canvas_view;

  double
    *masks,
    x_offset;

  Image
    *canvas,
    *vignette_image;

  MagickBooleanType
    status;

  MagickOffsetType
    progress;

  size_t
    columns,
    number_threads;

  ssize_t
    v;

  VignetteInfo
    *vignette_info;

  assert(image != (Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
  canvas=CloneImage(image,0,0,MagickTrue,exception);
  if (canvas == (Image *) NULL)
    return((Image *) NULL);
  if (SetImageStorageClass(canvas,DirectClass,exception) == MagickFalse)
    {
      canvas=DestroyImage(canvas);
      return((Image *) NULL);
    }
  /*
    Blend with the background in a colorspace where that is meaningful.
  */
  if ((IssRGBCompatibleColorspace(canvas->colorspace) == MagickFalse) &&
      (canvas->colorspace != CMYKColorspace))
    if (TransformImageColorspace(canvas,sRGBColorspace,
          exception) == MagickFalse)
      {
        canvas=DestroyImage(canvas);
        return((Image *) NULL);
      }
  if ((canvas->alpha_trait & BlendPixelTrait) == 0)
    if (SetImageAlpha(canvas,OpaqueAlpha,exception) == MagickFalse)
      {
        canvas=DestroyImage(canvas);
        return((Image *) NULL);
      }
  /*
    The mask is symmetric, only compute half of each row.
  */
  columns=(canvas->columns+1)/2;
  x_offset=(canvas->columns % 2) == 0 ? 0.5 : 0.0;
  number_threads=GetMagickThreadSlotCount(sizeof(*masks));
  vignette_info=(VignetteInfo *) AcquireMagickMemory(sizeof(*vignette_info));
  masks=(double *) NULL;
  if (HeapOverflowSanityCheck(columns,number_threads) == MagickFalse)
    masks=(double *) AcquireQuantumMemory(columns*number_threads,sizeof(*masks));
  if ((vignette_info == (VignetteInfo *) NULL) || (masks == (double *) NULL))
    {
      if (masks != (double *) NULL)
        masks=(double *) RelinquishMagickMemory(masks);
      if (vignette_info != (VignetteInfo *) NULL)
        vignette_info=(VignetteInfo *) RelinquishMagickMemory(vignette_info);
      canvas=DestroyImage(canvas);
      ThrowImageException(ResourceLimitError,"MemoryAllocationFailed");
    }
  SetVignetteInfo(image,radius,sigma,x,y,vignette_info);
  /*
    Attenuate the opacity of each pixel by the vignette mask.
  */
  status=MagickTrue;
  progress=0;
  canvas_view=AcquireAuthenticCacheView(canvas,exception);
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  #pragma omp parallel for schedule(static) shared(progress,status) \
    magick_number_threads_capped(canvas,canvas,canvas->rows,1,number_threads)
#endif
  for (v=0; v < (ssize_t) canvas->rows; v++)
  {
    double
      *magick_restrict mask;

    Quantum
      *magick_restrict q;

    ssize_t
      u;

    if (status == MagickFalse)
      continue;
    q=GetCacheViewAuthenticPixels(canvas_view,0,v,canvas->columns,1,exception);
    if (q == (Quantum *) NULL)
      {
        status=MagickFalse;
        continue;
      }
    mask=masks+(size_t) GetOpenMPThreadId()*columns;
    GetVignetteRow(vignette_info,(double) v+0.5-(double) canvas->rows/2.0,x_offset,
      (ssize_t) columns,mask);
    for (u=0; u < (ssize_t) canvas->columns; u++)
    {
      ssize_t
        i;

      i=(ssize_t) columns-u-1;
      if (i < 0)
        i=u-(ssize_t) (canvas->columns/2);
      SetPixelAlpha(canvas,ClampToQuantum(mask[i]*(double)
        GetPixelAlpha(canvas,q)),q);
      q+=(ptrdiff_t) GetPixelChannels(canvas);
    }
    if (SyncCacheViewAuthenticPixels(canvas_view,exception) == MagickFalse)
      status=MagickFalse;
    if (canvas->progress_monitor != (MagickProgressMonitor) NULL)
      {
        MagickBooleanType
          proceed;

#if defined(MAGICKCORE_OPENMP_SUPPORT)
        #pragma omp atomic
#endif
        progress++;
        proceed=SetImageProgress(canvas,VignetteImageTag,progress,canvas->rows);
        if (proceed == MagickFalse)
          status=MagickFalse;
      }
  }
  canvas_view=DestroyCacheView(canvas_view);
  masks=(double *) RelinquishMagickMemory(masks);
  vignette_info=(VignetteInfo *) RelinquishMagickMemory(vignette_info);
  if (status == MagickFalse)
    {
      canvas=DestroyImage(canvas);
      return((Image *) NULL);
    }
  /*
    Flatten onto the background, but keep the size and page of the image.
  */
  (void) ParseAbsoluteGeometry("0x0+0+0",&canvas->page);
  vignette_image=MergeImageLayers(canvas,FlattenLayer,exception);
  canvas=DestroyImage(canvas);
  if (vignette_image == (Image *) NULL)
    return((Image *) NULL);
  vignette_image->page=image->page;
  if (TransformImageColorspace(vignette_image,image->colorspace,exception) == MagickFalse)
    vignette_image=DestroyImage(vignette_image);
  return(vignette_image);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%     W a v e I m a g e                                                       %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  WaveImage() creates a "ripple" effect in the image by shifting the pixels
%  vertically along a sine wave whose amplitude and wavelength is specified
%  by the given parameters.
%
%  The format of the WaveImage method is:
%
%      Image *WaveImage(const Image *image,const double amplitude,
%        const double wave_length,const PixelInterpolateMethod method,
%        ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image: the image.
%
%    o amplitude, wave_length:  Define the amplitude and wave length of the
%      sine wave.
%
%    o interpolate: the pixel interpolation method.
%
%    o exception: return any errors or warnings in this structure.
%
*/
static void WaveWarp(const WarpInfo *warp_info,const double x,const double y,
  PointInfo *offset,WarpGradient *gradient)
{
  double
    theta;

  theta=2.0*MagickPI*x*warp_info->period;
  offset->x=x;
  offset->y=y-(fabs(warp_info->amount)+warp_info->amount*sin(theta));
  if (gradient == (WarpGradient *) NULL)
    return;
  gradient->x.x=1.0;
  gradient->x.y=0.0;
  gradient->y.x=(-2.0)*MagickPI*warp_info->period*warp_info->amount*cos(theta);
  gradient->y.y=1.0;
}

MagickExport Image *WaveImage(const Image *image,const double amplitude,
  const double wave_length,const PixelInterpolateMethod method,
  ExceptionInfo *exception)
{
#define WaveImageTag  "Wave/Image"

  CacheView
    *canvas_image_view,
    *interpolate_view,
    *wave_view;

  Image
    *canvas_image,
    *wave_image;

  MagickBooleanType
    status;

  MagickOffsetType
    progress;

  ssize_t
    y;

  WarpInfo
    warp_info;

  /*
    Initialize wave image attributes.
  */
  assert(image != (Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
  canvas_image=CloneImage(image,0,0,MagickTrue,exception);
  if (canvas_image == (Image *) NULL)
    return((Image *) NULL);
  if ((canvas_image->alpha_trait == UndefinedPixelTrait) &&
      (canvas_image->background_color.alpha != (double) OpaqueAlpha))
    (void) SetImageAlpha(canvas_image,OpaqueAlpha,exception);
  wave_image=CloneImage(canvas_image,canvas_image->columns,CastDoubleToSizeT(
    ceil((double) canvas_image->rows+2.0*fabs(amplitude)-MagickEpsilon)),
    MagickTrue,exception);
  if (wave_image == (Image *) NULL)
    {
      canvas_image=DestroyImage(canvas_image);
      return((Image *) NULL);
    }
  if (SetImageStorageClass(wave_image,DirectClass,exception) == MagickFalse)
    {
      canvas_image=DestroyImage(canvas_image);
      wave_image=DestroyImage(wave_image);
      return((Image *) NULL);
    }
  SetWarpInfo(canvas_image,&warp_info);
  warp_info.amount=amplitude;
  warp_info.period=(double) MagickSafeReciprocal(wave_length);
  /*
    Wave image.
  */
  status=MagickTrue;
  progress=0;
  canvas_image_view=AcquireVirtualCacheView(canvas_image,exception);
  wave_view=AcquireAuthenticCacheView(wave_image,exception);
  (void) SetCacheViewVirtualPixelMethod(canvas_image_view,
    BackgroundVirtualPixelMethod);
  interpolate_view=AcquireVirtualCacheView(canvas_image,exception);
  (void) SetCacheViewVirtualPixelMethod(interpolate_view,
    BackgroundVirtualPixelMethod);
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  #pragma omp parallel for schedule(static) shared(progress,status) \
    magick_number_threads(canvas_image,wave_image,wave_image->rows,1)
#endif
  for (y=0; y < (ssize_t) wave_image->rows; y++)
  {
    const Quantum
      *magick_restrict p;

    Quantum
      *magick_restrict q;

    ssize_t
      x;

    if (status == MagickFalse)
      continue;
    p=GetCacheViewVirtualPixels(canvas_image_view,0,y,canvas_image->columns,1,
      exception);
    q=QueueCacheViewAuthenticPixels(wave_view,0,y,wave_image->columns,1,
      exception);
    if ((p == (const Quantum *) NULL) || (q == (Quantum *) NULL))
      {
        status=MagickFalse;
        continue;
      }
    for (x=0; x < (ssize_t) wave_image->columns; x++)
    {
      status=WarpPixelChannels(canvas_image,interpolate_view,wave_image,method,
        WaveWarp,&warp_info,(double) x,(double) y,p,q,exception);
      if (status == MagickFalse)
        break;
      p+=(ptrdiff_t) GetPixelChannels(canvas_image);
      q+=(ptrdiff_t) GetPixelChannels(wave_image);
    }
    if (SyncCacheViewAuthenticPixels(wave_view,exception) == MagickFalse)
      status=MagickFalse;
    if (image->progress_monitor != (MagickProgressMonitor) NULL)
      {
        MagickBooleanType
          proceed;

#if defined(MAGICKCORE_OPENMP_SUPPORT)
        #pragma omp atomic
#endif
        progress++;
        proceed=SetImageProgress(canvas_image,WaveImageTag,progress,
          wave_image->rows);
        if (proceed == MagickFalse)
          status=MagickFalse;
      }
  }
  wave_view=DestroyCacheView(wave_view);
  interpolate_view=DestroyCacheView(interpolate_view);
  canvas_image_view=DestroyCacheView(canvas_image_view);
  canvas_image=DestroyImage(canvas_image);
  if (status == MagickFalse)
    wave_image=DestroyImage(wave_image);
  return(wave_image);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%     W a v e l e t D e n o i s e I m a g e                                   %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  WaveletDenoiseImage() removes noise from the image using a wavelet
%  transform.  The wavelet transform is a fast hierarchical scheme for
%  processing an image using a set of consecutive lowpass and high_pass filters,
%  followed by a decimation.  This results in a decomposition into different
%  scales which can be regarded as different “frequency bands”, determined by
%  the mother wavelet.  Adapted from dcraw.c by David Coffin.
%
%  The format of the WaveletDenoiseImage method is:
%
%      Image *WaveletDenoiseImage(const Image *image,const double threshold,
%        const double softness,ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image: the image.
%
%    o threshold: set the threshold for smoothing.
%
%    o softness: attenuate the smoothing threshold.
%
%    o exception: return any errors or warnings in this structure.
%
*/

static inline size_t MirrorOffset(const ssize_t offset,const size_t extent)
{
  /*
    Reflect an offset that is less than extent beyond either end.
  */
  if (offset < 0)
    return((size_t) -offset);
  if (offset >= (ssize_t) extent)
    return((size_t) (2*((ssize_t) extent-1)-offset));
  return((size_t) offset);
}

static inline void HatTransform(const float *magick_restrict pixels,
  const size_t extent,const size_t scale,float *magick_restrict hat)
{
  ssize_t
    i;

  /*
    The scale is less than the extent.
  */
  for (i=0; i < (ssize_t) scale; i++)
    hat[i]=0.25f*(2.0f*pixels[i]+pixels[(ssize_t) scale-i]+
      pixels[MirrorOffset(i+(ssize_t) scale,extent)]);
  for ( ; i < ((ssize_t) extent-(ssize_t) scale); i++)
    hat[i]=0.25f*(2.0f*pixels[i]+pixels[i-(ssize_t) scale]+
      pixels[i+(ssize_t) scale]);
  for ( ; i < (ssize_t) extent; i++)
    hat[i]=0.25f*(2.0f*pixels[i]+pixels[i-(ssize_t) scale]+
      pixels[MirrorOffset(i+(ssize_t) scale,extent)]);
}

MagickExport Image *WaveletDenoiseImage(const Image *image,
  const double threshold,const double softness,ExceptionInfo *exception)
{
#define WaveletDenoiseImageTag  "WaveletDenoise/Image"

  CacheView
    *image_view,
    *noise_view;

  float
    *pixels;

  Image
    *noise_image;

  MagickBooleanType
    status;

  MagickSizeType
    number_pixels;

  MemoryInfo
    *pixels_info;

  size_t
    number_levels = 5;

  ssize_t
    channel;

  static const float
    noise_levels[] = { 0.8002f, 0.2735f, 0.1202f, 0.0585f, 0.0291f, 0.0152f,
      0.0080f, 0.0044f };

  /*
    Initialize noise image attributes.
  */
  assert(image != (const Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
  number_pixels=(MagickSizeType) image->columns*image->rows;
  while ((number_levels > 0) &&
         (((size_t) 1 << (number_levels-1)) >= MagickMin(image->columns,image->rows)))
    number_levels--;
#if defined(MAGICKCORE_OPENCL_SUPPORT)
  if (number_levels >= 5)
    {
       noise_image=AccelerateWaveletDenoiseImage(image,threshold,exception);
       if (noise_image != (Image *) NULL)
         return(noise_image);
    }
#endif
  noise_image=CloneImage(image,0,0,MagickTrue,exception);
  if (noise_image == (Image *) NULL)
    return((Image *) NULL);
  if (SetImageStorageClass(noise_image,DirectClass,exception) == MagickFalse)
    {
      noise_image=DestroyImage(noise_image);
      return((Image *) NULL);
    }
  if (number_levels == 0)
    return(noise_image);  /* image too small to decompose; avoid doubling it */
  if (AcquireMagickResource(WidthResource,4*image->columns) == MagickFalse)
    {
      noise_image=DestroyImage(noise_image);
      ThrowImageException(ResourceLimitError,"MemoryAllocationFailed");
    }
  pixels_info=AcquireVirtualMemory(4*image->columns,image->rows*
    sizeof(*pixels));
  if (pixels_info == (MemoryInfo *) NULL)
    {
      noise_image=DestroyImage(noise_image);
      ThrowImageException(ResourceLimitError,"MemoryAllocationFailed");
    }
  pixels=(float *) GetVirtualMemoryBlob(pixels_info);
  status=MagickTrue;
  image_view=AcquireVirtualCacheView(image,exception);
  noise_view=AcquireAuthenticCacheView(noise_image,exception);
  for (channel=0; channel < (ssize_t) GetPixelChannels(image); channel++)
  {
    size_t
      high_pass = 0,
      low_pass = 0;

    ssize_t
      i,
      level,
      y;

    PixelChannel
      pixel_channel;

    PixelTrait
      traits;

    if (status == MagickFalse)
      continue;
    pixel_channel=GetPixelChannelChannel(image,channel);
    traits=GetPixelChannelTraits(image,pixel_channel);
    if ((traits & UpdatePixelTrait) == 0)
      continue;
    if ((pixel_channel != RedPixelChannel) &&
        (pixel_channel != GreenPixelChannel) &&
        (pixel_channel != BluePixelChannel) &&
        ((pixel_channel != BlackPixelChannel) ||
         (image->colorspace != CMYKColorspace)))
      continue;
    /*
      Copy channel from image to wavelet pixel array.
    */
    i=0;
    for (y=0; y < (ssize_t) image->rows; y++)
    {
      const Quantum
        *magick_restrict p;

      ssize_t
        x;

      p=GetCacheViewVirtualPixels(image_view,0,y,image->columns,1,exception);
      if (p == (const Quantum *) NULL)
        {
          status=MagickFalse;
          break;
        }
      for (x=0; x < (ssize_t) image->columns; x++)
      {
        pixels[i++]=(float) p[channel];
        p+=(ptrdiff_t) GetPixelChannels(image);
      }
    }
    /*
      Low pass filter outputs are called approximation kernel & high pass
      filters are referred to as detail kernel. The detail kernel
      have high values in the noisy parts of the signal.
    */
    high_pass=0;
    for (level=0; level < (ssize_t) number_levels; level++)
    {
      double
        magnitude;

      float
        *magick_restrict hat;

      low_pass=(size_t) (number_pixels*((level & 0x01)+1));
      magnitude=threshold*(double) noise_levels[level];
      /*
        Filter the rows, then the columns.  The columns are filtered a row at a
        time, which visits the pixels in the order they are stored.
      */
      hat=pixels+3*number_pixels;
#if defined(MAGICKCORE_OPENMP_SUPPORT)
      #pragma omp parallel for schedule(static) \
        magick_number_threads(image,image,image->rows,1)
#endif
      for (y=0; y < (ssize_t) image->rows; y++)
        HatTransform(pixels+(ssize_t) high_pass+y*(ssize_t) image->columns,
          image->columns,(size_t) 1UL << level,hat+y*(ssize_t) image->columns);
#if defined(MAGICKCORE_OPENMP_SUPPORT)
      #pragma omp parallel for schedule(static) \
        magick_number_threads(image,image,image->rows,1)
#endif
      for (y=0; y < (ssize_t) image->rows; y++)
      {
        const float
          *magick_restrict c,
          *magick_restrict n,
          *magick_restrict p;

        float
          *magick_restrict detail,
          *magick_restrict smooth;

        ssize_t
          scale,
          x;

        scale=(ssize_t) 1 << level;
        p=hat+MirrorOffset(y-scale,image->rows)*image->columns;
        c=hat+y*(ssize_t) image->columns;
        n=hat+MirrorOffset(y+scale,image->rows)*image->columns;
        smooth=pixels+(ssize_t) low_pass+y*(ssize_t) image->columns;
        for (x=0; x < (ssize_t) image->columns; x++)
          smooth[x]=0.25f*(2.0f*c[x]+p[x]+n[x]);
        /*
          To threshold, each coefficient is compared to a threshold value and
          attenuated / shrunk by some factor.
        */
        detail=pixels+(ssize_t) high_pass+y*(ssize_t) image->columns;
        for (x=0; x < (ssize_t) image->columns; x++)
        {
          detail[x]-=smooth[x];
          if ((double) detail[x] < -magnitude)
            detail[x]+=(float) (magnitude-softness*magnitude);
          else
            if ((double) detail[x] > magnitude)
              detail[x]-=(float) (magnitude-softness*magnitude);
            else
              detail[x]*=(float) softness;
        }
        if (high_pass != 0)
          {
            float
              *magick_restrict sum;

            sum=pixels+y*(ssize_t) image->columns;
            for (x=0; x < (ssize_t) image->columns; x++)
              sum[x]+=detail[x];
          }
      }
      high_pass=low_pass;
    }
    /*
      Reconstruct image from the thresholded wavelet kernel.
    */
    i=0;
    for (y=0; y < (ssize_t) image->rows; y++)
    {
      MagickBooleanType
        sync;

      Quantum
        *magick_restrict q;

      ssize_t
        x;

      ssize_t
        offset;

      q=GetCacheViewAuthenticPixels(noise_view,0,y,noise_image->columns,1,
        exception);
      if (q == (Quantum *) NULL)
        {
          status=MagickFalse;
          break;
        }
      offset=GetPixelChannelOffset(noise_image,pixel_channel);
      for (x=0; x < (ssize_t) image->columns; x++)
      {
        MagickRealType
          pixel;

        pixel=(MagickRealType) pixels[i]+(MagickRealType)
          pixels[(ssize_t) low_pass+i];
        q[offset]=ClampToQuantum(pixel);
        i++;
        q+=(ptrdiff_t) GetPixelChannels(noise_image);
      }
      sync=SyncCacheViewAuthenticPixels(noise_view,exception);
      if (sync == MagickFalse)
        status=MagickFalse;
    }
    if (image->progress_monitor != (MagickProgressMonitor) NULL)
      {
        MagickBooleanType
          proceed;

        proceed=SetImageProgress(image,WaveletDenoiseImageTag,(MagickOffsetType)
          channel,GetPixelChannels(image));
        if (proceed == MagickFalse)
          status=MagickFalse;
      }
  }
  noise_view=DestroyCacheView(noise_view);
  image_view=DestroyCacheView(image_view);
  pixels_info=RelinquishVirtualMemory(pixels_info);
  if (status == MagickFalse)
    noise_image=DestroyImage(noise_image);
  return(noise_image);
}
