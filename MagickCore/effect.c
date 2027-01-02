/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%                   EEEEE  FFFFF  FFFFF  EEEEE  CCCC  TTTTT                   %
%                   E      F      F      E     C        T                     %
%                   EEE    FFF    FFF    EEE   C        T                     %
%                   E      F      F      E     C        T                     %
%                   EEEEE  F      F      EEEEE  CCCC    T                     %
%                                                                             %
%                                                                             %
%                       MagickCore Image Effects Methods                      %
%                                                                             %
%                               Software Design                               %
%                                    Cristy                                   %
%                                 October 1996                                %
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
#include "MagickCore/artifact.h"
#include "MagickCore/attribute.h"
#include "MagickCore/blob.h"
#include "MagickCore/cache-view.h"
#include "MagickCore/channel.h"
#include "MagickCore/color.h"
#include "MagickCore/color-private.h"
#include "MagickCore/colorspace.h"
#include "MagickCore/colorspace-private.h"
#include "MagickCore/constitute.h"
#include "MagickCore/decorate.h"
#include "MagickCore/distort.h"
#include "MagickCore/draw.h"
#include "MagickCore/enhance.h"
#include "MagickCore/exception.h"
#include "MagickCore/exception-private.h"
#include "MagickCore/effect.h"
#include "MagickCore/fx.h"
#include "MagickCore/gem.h"
#include "MagickCore/gem-private.h"
#include "MagickCore/geometry.h"
#include "MagickCore/image-private.h"
#include "MagickCore/list.h"
#include "MagickCore/log.h"
#include "MagickCore/matrix.h"
#include "MagickCore/memory_.h"
#include "MagickCore/memory-private.h"
#include "MagickCore/monitor.h"
#include "MagickCore/monitor-private.h"
#include "MagickCore/montage.h"
#include "MagickCore/morphology.h"
#include "MagickCore/morphology-private.h"
#include "MagickCore/paint.h"
#include "MagickCore/pixel-accessor.h"
#include "MagickCore/property.h"
#include "MagickCore/quantize.h"
#include "MagickCore/quantum.h"
#include "MagickCore/quantum-private.h"
#include "MagickCore/random_.h"
#include "MagickCore/random-private.h"
#include "MagickCore/resample.h"
#include "MagickCore/resample-private.h"
#include "MagickCore/resize.h"
#include "MagickCore/resource_.h"
#include "MagickCore/segment.h"
#include "MagickCore/shear.h"
#include "MagickCore/signature-private.h"
#include "MagickCore/statistic.h"
#include "MagickCore/string_.h"
#include "MagickCore/thread-private.h"
#include "MagickCore/transform.h"
#include "MagickCore/threshold.h"
#include "MagickCore/utility-private.h"
#include "MagickCore/visual-effects.h"

/*
  Typedef declarations.
*/
typedef enum
{
  IgnoreEffectAction,
  CopyEffectAction,
  WeightEffectAction,
  BlendEffectAction
} EffectAction;

/*
  Methods shared by the effects.
*/
static double **DestroyEffectTLS(const size_t number_threads,double **buffers)
{
  ssize_t
    i;

  assert(buffers != (double **) NULL);
  for (i=0; i <= (ssize_t) number_threads; i++)
    if (buffers[i] != (double *) NULL)
      buffers[i]=(double *) RelinquishMagickMemory(buffers[i]);
  buffers=(double **) RelinquishMagickMemory(buffers);
  return(buffers);
}

static double **AcquireEffectTLS(const size_t number_threads,
  const size_t columns,const size_t rows)
{
  double
    **buffers;

  size_t
    count;

  ssize_t
    i;

  /*
    One buffer for each thread, and one more that the threads share.
  */
  if (HeapOverflowSanityCheckGetSize(rows,sizeof(**buffers),&count) != MagickFalse)
    return((double **) NULL);
  buffers=(double **) AcquireQuantumMemory(number_threads+1,sizeof(*buffers));
  if (buffers == (double **) NULL)
    return((double **) NULL);
  (void) memset(buffers,0,(number_threads+1)*sizeof(*buffers));
  for (i=0; i <= (ssize_t) number_threads; i++)
  {
    buffers[i]=(double *) AcquireQuantumMemory(columns,count);
    if (buffers[i] == (double *) NULL)
      return(DestroyEffectTLS(number_threads,buffers));
  }
  return(buffers);
}

static void GetEffectActions(const Image *image,const Image *effect_image,
  EffectAction *actions)
{
  ssize_t
    i;

  /*
    What to do with each channel, so the pixel loops need not ask.
  */
  for (i=0; i < (ssize_t) GetPixelChannels(image); i++)
  {
    PixelChannel
      channel;

    PixelTrait
      effect_traits,
      traits;

    channel=GetPixelChannelChannel(image,i);
    traits=GetPixelChannelTraits(image,channel);
    effect_traits=GetPixelChannelTraits(effect_image,channel);
    if ((traits == UndefinedPixelTrait) ||
        (effect_traits == UndefinedPixelTrait))
      actions[i]=IgnoreEffectAction;
    else
      if ((effect_traits & CopyPixelTrait) != 0)
        actions[i]=CopyEffectAction;
      else
        actions[i]=(effect_traits & BlendPixelTrait) != 0 ?
          BlendEffectAction : WeightEffectAction;
  }
}

static inline void SetEffectPixel(const Image *image,Image *effect_image,
  const EffectAction *actions,const Quantum *magick_restrict p,
  const double *magick_restrict pixel,const double weight,
  const double alpha_weight,Quantum *magick_restrict q)
{
  double
    alpha_gamma,
    gamma;

  ssize_t
    i;

  /*
    Normalize the weighted sums; p is the unaffected pixel.
  */
  gamma=MagickSafeReciprocal(weight);
  alpha_gamma=MagickSafeReciprocal(alpha_weight);
  for (i=0; i < (ssize_t) GetPixelChannels(image); i++)
  {
    PixelChannel
      channel;

    channel=GetPixelChannelChannel(image,i);
    switch (actions[i])
    {
      case CopyEffectAction:
      {
        SetPixelChannel(effect_image,channel,p[i],q);
        break;
      }
      case WeightEffectAction:
      {
        SetPixelChannel(effect_image,channel,ClampToQuantum(gamma*pixel[i]),q);
        break;
      }
      case BlendEffectAction:
      {
        SetPixelChannel(effect_image,channel,ClampToQuantum(alpha_gamma*
          pixel[i]),q);
        break;
      }
      default:
        break;
    }
  }
}

static inline void WeightEffectPixel(const EffectAction *actions,
  const size_t number_channels,const Quantum *magick_restrict r,
  const double weight,const double alpha_weight,double *magick_restrict pixel)
{
  ssize_t
    i;

  for (i=0; i < (ssize_t) number_channels; i++)
    if (actions[i] == WeightEffectAction)
      pixel[i]+=weight*(double) r[i];
    else
      if (actions[i] == BlendEffectAction)
        pixel[i]+=alpha_weight*(double) r[i];
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%     A d a p t i v e B l u r I m a g e                                       %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  AdaptiveBlurImage() adaptively blurs the image by blurring less
%  intensely near image edges and more intensely far from edges.  We blur the
%  image with a Gaussian operator of the given radius and standard deviation
%  (sigma).  For reasonable results, radius should be larger than sigma.  Use a
%  radius of 0 and AdaptiveBlurImage() selects a suitable radius for you.
%
%  The format of the AdaptiveBlurImage method is:
%
%      Image *AdaptiveBlurImage(const Image *image,const double radius,
%        const double sigma,ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image: the image.
%
%    o radius: the radius of the Gaussian, in pixels, not counting the center
%      pixel.
%
%    o sigma: the standard deviation of the Laplacian, in pixels.
%
%    o exception: return any errors or warnings in this structure.
%
*/

static Image *AdaptiveEdgeImage(const Image *image,const double radius,
  const double sigma,ExceptionInfo *exception)
{
  Image
    *clone_image,
    *edge_image,
    *gaussian_image;

  /*
    Edge detect the image, level, blur, and level again.  The map depends on
    all the channels, whichever of them are to be updated.  Flatten any alpha:
    the edge response of an opaque alpha channel is zero, and pixels weighted
    by it vanish.
  */
  clone_image=CloneImage(image,0,0,MagickTrue,exception);
  if (clone_image == (Image *) NULL)
    return((Image *) NULL);
  (void) SetImageChannelMask(clone_image,DefaultChannels);
  if ((clone_image->alpha_trait != UndefinedPixelTrait) &&
      ((SetImageAlphaChannel(clone_image,RemoveAlphaChannel,exception) ==
        MagickFalse) ||
       (SetImageAlphaChannel(clone_image,OffAlphaChannel,exception) ==
        MagickFalse)))
    {
      clone_image=DestroyImage(clone_image);
      return((Image *) NULL);
    }
  edge_image=EdgeImage(clone_image,radius,exception);
  clone_image=DestroyImage(clone_image);
  if (edge_image == (Image *) NULL)
    return((Image *) NULL);
  /*
    The edge response is signed (HDRI): without its magnitude, leveling maps
    flat regions to mid-gray and the dark side of an edge to black.
  */
  (void) EvaluateImage(edge_image,AbsEvaluateOperator,0.0,exception);
  (void) AutoLevelImage(edge_image,exception);
  gaussian_image=BlurImage(edge_image,radius,sigma,exception);
  if (gaussian_image != (Image *) NULL)
    {
      edge_image=DestroyImage(edge_image);
      edge_image=gaussian_image;
    }
  (void) AutoLevelImage(edge_image,exception);
  return(edge_image);
}

MagickExport Image *AdaptiveBlurImage(const Image *image,const double radius,
  const double sigma,ExceptionInfo *exception)
{
#define AdaptiveBlurImageTag  "Convolve/Image"
#define MagickSigma  (fabs(sigma) < MagickEpsilon ? MagickEpsilon : sigma)

  CacheView
    *blur_view,
    *edge_view,
    *image_view;

  double
    normalize,
    **kernel;

  Image
    *blur_image,
    *edge_image;

  MagickBooleanType
    status;

  MagickOffsetType
    progress;

  size_t
    width;

  ssize_t
    w,
    y;

  assert(image != (const Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
  blur_image=CloneImage(image,0,0,MagickTrue,exception);
  if (blur_image == (Image *) NULL)
    return((Image *) NULL);
  if (fabs(sigma) < MagickEpsilon)
    return(blur_image);
  if (SetImageStorageClass(blur_image,DirectClass,exception) == MagickFalse)
    {
      blur_image=DestroyImage(blur_image);
      return((Image *) NULL);
    }
  edge_image=AdaptiveEdgeImage(image,radius,sigma,exception);
  if (edge_image == (Image *) NULL)
    {
      blur_image=DestroyImage(blur_image);
      return((Image *) NULL);
    }
  /*
    Create a set of kernels from maximum (radius,sigma) to minimum.
  */
  width=GetOptimalKernelWidth2D(radius,sigma);
  kernel=(double **) MagickAssumeAligned(AcquireAlignedMemory((size_t) width,
    sizeof(*kernel)));
  if (kernel == (double **) NULL)
    {
      edge_image=DestroyImage(edge_image);
      blur_image=DestroyImage(blur_image);
      ThrowImageException(ResourceLimitError,"MemoryAllocationFailed");
    }
  (void) memset(kernel,0,(size_t) width*sizeof(*kernel));
  for (w=0; w < (ssize_t) width; w+=2)
  {
    ssize_t
      j,
      k,
      u,
      v;

    kernel[w]=(double *) MagickAssumeAligned(AcquireAlignedMemory(
      (width-(size_t) w),(width-(size_t) w)*sizeof(**kernel)));
    if (kernel[w] == (double *) NULL)
      break;
    normalize=0.0;
    j=((ssize_t) width-w-1)/2;
    k=0;
    for (v=(-j); v <= j; v++)
    {
      for (u=(-j); u <= j; u++)
      {
        kernel[w][k]=(double) (exp(-((double) u*u+v*v)/(2.0*MagickSigma*
          MagickSigma))/(2.0*MagickPI*MagickSigma*MagickSigma));
        normalize+=kernel[w][k];
        k++;
      }
    }
    kernel[w][(k-1)/2]+=(double) (1.0-normalize);
    if (sigma < MagickEpsilon)
      kernel[w][(k-1)/2]=1.0;
  }
  if (w < (ssize_t) width)
    {
      for (w-=2; w >= 0; w-=2)
        kernel[w]=(double *) RelinquishAlignedMemory(kernel[w]);
      kernel=(double **) RelinquishAlignedMemory(kernel);
      edge_image=DestroyImage(edge_image);
      blur_image=DestroyImage(blur_image);
      ThrowImageException(ResourceLimitError,"MemoryAllocationFailed");
    }
  /*
    Adaptively blur image.
  */
  status=MagickTrue;
  progress=0;
  image_view=AcquireVirtualCacheView(image,exception);
  edge_view=AcquireVirtualCacheView(edge_image,exception);
  blur_view=AcquireAuthenticCacheView(blur_image,exception);
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  #pragma omp parallel for schedule(static) shared(progress,status) \
    magick_number_threads(image,blur_image,blur_image->rows,1)
#endif
  for (y=0; y < (ssize_t) blur_image->rows; y++)
  {
    const Quantum
      *magick_restrict r;

    Quantum
      *magick_restrict q;

    ssize_t
      x;

    if (status == MagickFalse)
      continue;
    r=GetCacheViewVirtualPixels(edge_view,0,y,edge_image->columns,1,exception);
    q=QueueCacheViewAuthenticPixels(blur_view,0,y,blur_image->columns,1,
      exception);
    if ((r == (const Quantum *) NULL) || (q == (Quantum *) NULL))
      {
        status=MagickFalse;
        continue;
      }
    for (x=0; x < (ssize_t) blur_image->columns; x++)
    {
      const Quantum
        *magick_restrict p;

      ssize_t
        i;

      ssize_t
        center,
        j;

      /*
        The stronger the edge, the smaller the kernel.
      */
      j=CastDoubleToSsizeT(ceil((double) width*QuantumScale*
        GetPixelIntensity(edge_image,r)-0.5));
      if (j < 0)
        j=0;
      else
        if (j > (ssize_t) width)
          j=(ssize_t) width;
      if ((j & 0x01) != 0)
        j--;
      p=GetCacheViewVirtualPixels(image_view,x-((ssize_t) width-j)/2L,y-
        ((ssize_t) width-j)/2L,width-(size_t) j,width-(size_t) j,exception);
      if (p == (const Quantum *) NULL)
        {
          status=MagickFalse;
          break;
        }
      center=(ssize_t) (GetPixelChannels(image)*(width-(size_t) j)*
        ((width-(size_t) j)/2L)+GetPixelChannels(image)*((width-(size_t) j)/2));
      for (i=0; i < (ssize_t) GetPixelChannels(blur_image); i++)
      {
        const double
          *magick_restrict k;

        const Quantum
          *magick_restrict pixels;

        double
          alpha,
          gamma,
          pixel;

        PixelChannel
          channel;

        PixelTrait
          blur_traits,
          traits;

        ssize_t
          u,
          v;

        channel=GetPixelChannelChannel(image,i);
        traits=GetPixelChannelTraits(image,channel);
        blur_traits=GetPixelChannelTraits(blur_image,channel);
        if ((traits == UndefinedPixelTrait) ||
            (blur_traits == UndefinedPixelTrait))
          continue;
        if ((blur_traits & CopyPixelTrait) != 0)
          {
            SetPixelChannel(blur_image,channel,p[center+i],q);
            continue;
          }
        k=kernel[j];
        pixels=p;
        pixel=0.0;
        gamma=0.0;
        if ((blur_traits & BlendPixelTrait) == 0)
          {
            /*
              No alpha blending.
            */
            for (v=0; v < ((ssize_t) width-j); v++)
            {
              for (u=0; u < ((ssize_t) width-j); u++)
              {
                pixel+=(*k)*(double) pixels[i];
                gamma+=(*k);
                k++;
                pixels+=(ptrdiff_t) GetPixelChannels(image);
              }
            }
            gamma=MagickSafeReciprocal(gamma);
            SetPixelChannel(blur_image,channel,ClampToQuantum(gamma*pixel),q);
            continue;
          }
        /*
          Alpha blending.
        */
        for (v=0; v < ((ssize_t) width-j); v++)
        {
          for (u=0; u < ((ssize_t) width-j); u++)
          {
            alpha=(double) (QuantumScale*(double) GetPixelAlpha(image,pixels));
            pixel+=(*k)*alpha*(double) pixels[i];
            gamma+=(*k)*alpha;
            k++;
            pixels+=(ptrdiff_t) GetPixelChannels(image);
          }
        }
        gamma=MagickSafeReciprocal(gamma);
        SetPixelChannel(blur_image,channel,ClampToQuantum(gamma*pixel),q);
      }
      q+=(ptrdiff_t) GetPixelChannels(blur_image);
      r+=(ptrdiff_t) GetPixelChannels(edge_image);
    }
    if (SyncCacheViewAuthenticPixels(blur_view,exception) == MagickFalse)
      status=MagickFalse;
    if (image->progress_monitor != (MagickProgressMonitor) NULL)
      {
        MagickBooleanType
          proceed;

#if defined(MAGICKCORE_OPENMP_SUPPORT)
        #pragma omp atomic
#endif
        progress++;
        proceed=SetImageProgress(image,AdaptiveBlurImageTag,progress,
          image->rows);
        if (proceed == MagickFalse)
          status=MagickFalse;
      }
  }
  blur_image->type=image->type;
  blur_view=DestroyCacheView(blur_view);
  edge_view=DestroyCacheView(edge_view);
  image_view=DestroyCacheView(image_view);
  edge_image=DestroyImage(edge_image);
  for (w=0; w < (ssize_t) width; w+=2)
    kernel[w]=(double *) RelinquishAlignedMemory(kernel[w]);
  kernel=(double **) RelinquishAlignedMemory(kernel);
  if (status == MagickFalse)
    blur_image=DestroyImage(blur_image);
  return(blur_image);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%     A d a p t i v e S h a r p e n I m a g e                                 %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  AdaptiveSharpenImage() adaptively sharpens the image by sharpening more
%  intensely near image edges and less intensely far from edges. We sharpen the
%  image with a Gaussian operator of the given radius and standard deviation
%  (sigma).  For reasonable results, radius should be larger than sigma.  Use a
%  radius of 0 and AdaptiveSharpenImage() selects a suitable radius for you.
%
%  The format of the AdaptiveSharpenImage method is:
%
%      Image *AdaptiveSharpenImage(const Image *image,const double radius,
%        const double sigma,ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image: the image.
%
%    o radius: the radius of the Gaussian, in pixels, not counting the center
%      pixel.
%
%    o sigma: the standard deviation of the Laplacian, in pixels.
%
%    o exception: return any errors or warnings in this structure.
%
*/
MagickExport Image *AdaptiveSharpenImage(const Image *image,const double radius,
  const double sigma,ExceptionInfo *exception)
{
#define AdaptiveSharpenImageTag  "Convolve/Image"
#define MagickSigma  (fabs(sigma) < MagickEpsilon ? MagickEpsilon : sigma)

  CacheView
    *sharp_view,
    *edge_view,
    *image_view;

  double
    normalize,
    **kernel;

  Image
    *sharp_image,
    *edge_image;

  MagickBooleanType
    status;

  MagickOffsetType
    progress;

  size_t
    width;

  ssize_t
    w,
    y;

  assert(image != (const Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
  sharp_image=CloneImage(image,0,0,MagickTrue,exception);
  if (sharp_image == (Image *) NULL)
    return((Image *) NULL);
  if (fabs(sigma) < MagickEpsilon)
    return(sharp_image);
  if (SetImageStorageClass(sharp_image,DirectClass,exception) == MagickFalse)
    {
      sharp_image=DestroyImage(sharp_image);
      return((Image *) NULL);
    }
  edge_image=AdaptiveEdgeImage(image,radius,sigma,exception);
  if (edge_image == (Image *) NULL)
    {
      sharp_image=DestroyImage(sharp_image);
      return((Image *) NULL);
    }
  /*
    Create a set of kernels from maximum (radius,sigma) to minimum.
  */
  width=GetOptimalKernelWidth2D(radius,sigma);
  kernel=(double **) MagickAssumeAligned(AcquireAlignedMemory((size_t)
    width,sizeof(*kernel)));
  if (kernel == (double **) NULL)
    {
      edge_image=DestroyImage(edge_image);
      sharp_image=DestroyImage(sharp_image);
      ThrowImageException(ResourceLimitError,"MemoryAllocationFailed");
    }
  (void) memset(kernel,0,(size_t) width*sizeof(*kernel));
  for (w=0; w < (ssize_t) width; w+=2)
  {
    ssize_t
      j,
      k,
      u,
      v;

    kernel[w]=(double *) MagickAssumeAligned(AcquireAlignedMemory((size_t)
      (width-(size_t) w),(width-(size_t) w)*sizeof(**kernel)));
    if (kernel[w] == (double *) NULL)
      break;
    normalize=0.0;
    j=((ssize_t) width-w-1)/2;
    k=0;
    for (v=(-j); v <= j; v++)
    {
      for (u=(-j); u <= j; u++)
      {
        kernel[w][k]=(double) (-exp(-((double) u*u+v*v)/(2.0*MagickSigma*
          MagickSigma))/(2.0*MagickPI*MagickSigma*MagickSigma));
        normalize+=kernel[w][k];
        k++;
      }
    }
    kernel[w][(k-1)/2]=(double) ((-2.0)*normalize);
    if (sigma < MagickEpsilon)
      kernel[w][(k-1)/2]=1.0;
  }
  if (w < (ssize_t) width)
    {
      for (w-=2; w >= 0; w-=2)
        kernel[w]=(double *) RelinquishAlignedMemory(kernel[w]);
      kernel=(double **) RelinquishAlignedMemory(kernel);
      edge_image=DestroyImage(edge_image);
      sharp_image=DestroyImage(sharp_image);
      ThrowImageException(ResourceLimitError,"MemoryAllocationFailed");
    }
  /*
    Adaptively sharpen image.
  */
  status=MagickTrue;
  progress=0;
  image_view=AcquireVirtualCacheView(image,exception);
  edge_view=AcquireVirtualCacheView(edge_image,exception);
  sharp_view=AcquireAuthenticCacheView(sharp_image,exception);
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  #pragma omp parallel for schedule(static) shared(progress,status) \
    magick_number_threads(image,sharp_image,sharp_image->rows,1)
#endif
  for (y=0; y < (ssize_t) sharp_image->rows; y++)
  {
    const Quantum
      *magick_restrict r;

    Quantum
      *magick_restrict q;

    ssize_t
      x;

    if (status == MagickFalse)
      continue;
    r=GetCacheViewVirtualPixels(edge_view,0,y,edge_image->columns,1,exception);
    q=QueueCacheViewAuthenticPixels(sharp_view,0,y,sharp_image->columns,1,
      exception);
    if ((r == (const Quantum *) NULL) || (q == (Quantum *) NULL))
      {
        status=MagickFalse;
        continue;
      }
    for (x=0; x < (ssize_t) sharp_image->columns; x++)
    {
      const Quantum
        *magick_restrict p;

      ssize_t
        i;

      ssize_t
        center,
        j;

      j=CastDoubleToSsizeT(ceil((double) width*(1.0-QuantumScale*
        GetPixelIntensity(edge_image,r))-0.5));
      if (j < 0)
        j=0;
      else
        if (j > (ssize_t) width)
          j=(ssize_t) width;
      if ((j & 0x01) != 0)
        j--;
      p=GetCacheViewVirtualPixels(image_view,x-(((ssize_t) width-j)/2L),y-
        (((ssize_t) width-j)/2L),width-(size_t) j,width-(size_t) j,exception);
      if (p == (const Quantum *) NULL)
        {
          status=MagickFalse;
          break;
        }
      center=(ssize_t) (GetPixelChannels(image)*(width-(size_t) j)*
       ((width-(size_t) j)/2L)+GetPixelChannels(image)*((width-(size_t) j)/2));
      for (i=0; i < (ssize_t) GetPixelChannels(sharp_image); i++)
      {
        const double
          *magick_restrict k;

        const Quantum
          *magick_restrict pixels;

        double
          alpha,
          gamma,
          pixel;

        PixelChannel
          channel;

        PixelTrait
          sharp_traits,
          traits;

        ssize_t
          u,
          v;

        channel=GetPixelChannelChannel(image,i);
        traits=GetPixelChannelTraits(image,channel);
        sharp_traits=GetPixelChannelTraits(sharp_image,channel);
        if ((traits == UndefinedPixelTrait) ||
            (sharp_traits == UndefinedPixelTrait))
          continue;
        if ((sharp_traits & CopyPixelTrait) != 0)
          {
            SetPixelChannel(sharp_image,channel,p[center+i],q);
            continue;
          }
        k=kernel[j];
        pixels=p;
        pixel=0.0;
        gamma=0.0;
        if ((sharp_traits & BlendPixelTrait) == 0)
          {
            /*
              No alpha blending.
            */
            for (v=0; v < ((ssize_t) width-j); v++)
            {
              for (u=0; u < ((ssize_t) width-j); u++)
              {
                pixel+=(*k)*(double) pixels[i];
                gamma+=(*k);
                k++;
                pixels+=(ptrdiff_t) GetPixelChannels(image);
              }
            }
            gamma=MagickSafeReciprocal(gamma);
            SetPixelChannel(sharp_image,channel,ClampToQuantum(gamma*pixel),q);
            continue;
          }
        /*
          Alpha blending.
        */
        for (v=0; v < ((ssize_t) width-j); v++)
        {
          for (u=0; u < ((ssize_t) width-j); u++)
          {
            alpha=(double) (QuantumScale*(double) GetPixelAlpha(image,pixels));
            pixel+=(*k)*alpha*(double) pixels[i];
            gamma+=(*k)*alpha;
            k++;
            pixels+=(ptrdiff_t) GetPixelChannels(image);
          }
        }
        gamma=MagickSafeReciprocal(gamma);
        SetPixelChannel(sharp_image,channel,ClampToQuantum(gamma*pixel),q);
      }
      q+=(ptrdiff_t) GetPixelChannels(sharp_image);
      r+=(ptrdiff_t) GetPixelChannels(edge_image);
    }
    if (SyncCacheViewAuthenticPixels(sharp_view,exception) == MagickFalse)
      status=MagickFalse;
    if (image->progress_monitor != (MagickProgressMonitor) NULL)
      {
        MagickBooleanType
          proceed;

#if defined(MAGICKCORE_OPENMP_SUPPORT)
        #pragma omp atomic
#endif
        progress++;
        proceed=SetImageProgress(image,AdaptiveSharpenImageTag,progress,
          image->rows);
        if (proceed == MagickFalse)
          status=MagickFalse;
      }
  }
  sharp_image->type=image->type;
  sharp_view=DestroyCacheView(sharp_view);
  edge_view=DestroyCacheView(edge_view);
  image_view=DestroyCacheView(image_view);
  edge_image=DestroyImage(edge_image);
  for (w=0; w < (ssize_t) width; w+=2)
    kernel[w]=(double *) RelinquishAlignedMemory(kernel[w]);
  kernel=(double **) RelinquishAlignedMemory(kernel);
  if (status == MagickFalse)
    sharp_image=DestroyImage(sharp_image);
  return(sharp_image);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%     B l u r I m a g e                                                       %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  BlurImage() blurs an image.  We convolve the image with a Gaussian operator
%  of the given radius and standard deviation (sigma).  For reasonable results,
%  the radius should be larger than sigma.  Use a radius of 0 and BlurImage()
%  selects a suitable radius for you.
%
%  The format of the BlurImage method is:
%
%      Image *BlurImage(const Image *image,const double radius,
%        const double sigma,ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image: the image.
%
%    o radius: the radius of the Gaussian, in pixels, not counting the center
%      pixel.
%
%    o sigma: the standard deviation of the Gaussian, in pixels.
%
%    o exception: return any errors or warnings in this structure.
%
*/
MagickExport Image *BlurImage(const Image *image,const double radius,
  const double sigma,ExceptionInfo *exception)
{
  char
    geometry[MagickPathExtent];

  KernelInfo
    *kernel_info;

  Image
    *blur_image;

  assert(image != (const Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
#if defined(MAGICKCORE_OPENCL_SUPPORT)
  blur_image=AccelerateBlurImage(image,radius,sigma,exception);
  if (blur_image != (Image *) NULL)
    return(blur_image);
#endif
  (void) FormatLocaleString(geometry,MagickPathExtent,
    "blur:%.17gx%.17g;blur:%.17gx%.17g+90",radius,sigma,radius,sigma);
  kernel_info=AcquireKernelInfo(geometry,exception);
  if (kernel_info == (KernelInfo *) NULL)
    ThrowImageException(ResourceLimitError,"MemoryAllocationFailed");
  blur_image=ConvolveImage(image,kernel_info,exception);
  kernel_info=DestroyKernelInfo(kernel_info);
  return(blur_image);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%     B i l a t e r a l B l u r I m a g e                                     %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  BilateralBlurImage() is a non-linear, edge-preserving, and noise-reducing
%  smoothing filter for images.  It replaces the intensity of each pixel with
%  a weighted average of intensity values from nearby pixels.  This weight is
%  based on a Gaussian distribution.  The weights depend not only on Euclidean
%  distance of pixels, but also on the radiometric differences (e.g., range
%  differences, such as color intensity, depth distance, etc.). This preserves
%  sharp edges.
%
%  The format of the BilateralBlurImage method is:
%
%      Image *BilateralBlurImage(const Image *image,const size_t width,
%        const size_t height,const double intensity_sigma,
%        const double spatial_sigma,ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image: the image.
%
%    o width: the width of the neighborhood in pixels.
%
%    o height: the height of the neighborhood in pixels.
%
%    o intensity_sigma: sigma in the intensity space. A larger value means
%      that farther colors within the pixel neighborhood (see spatial_sigma)
%      will be mixed together, resulting in larger areas of semi-equal color.
%
%    o spatial_sigma: sigma in the coordinate space. A larger value means that
%      farther pixels influence each other as long as their colors are close
%      enough (see intensity_sigma ). When the neighborhood diameter is greater
%      than zero, it specifies the neighborhood size regardless of
%      spatial_sigma. Otherwise, the neighborhood diameter is proportional to
%      spatial_sigma.
%
%    o exception: return any errors or warnings in this structure.
%
*/

static inline double BlurDistance(const ssize_t x,const ssize_t y,
  const ssize_t u,const ssize_t v)
{
  return(sqrt(((double) x-u)*((double) x-u)+((double) y-v)*((double) y-v)));
}

static inline double BlurGaussian(const double x,const double sigma)
{
  return(exp(-((double) x*x)*MagickSafeReciprocal(2.0*sigma*sigma))*
    MagickSafeReciprocal(Magick2PI*sigma*sigma));
}

MagickExport Image *BilateralBlurImage(const Image *image,const size_t width,
  const size_t height,const double intensity_sigma,const double spatial_sigma,
  ExceptionInfo *exception)
{
#define BilateralBlurImageTag  "Blur/Image"
#define TonalExtent  9  /* sigmas; the weight beyond is less than 1e-17 */
#define TonalSamples  512  /* per sigma */

  CacheView
    *blur_view,
    *image_view;

  double
    **intensities,
    *spatial_gaussian,
    tonal_gaussian[TonalExtent*TonalSamples+2],
    tonal_scale;

  EffectAction
    actions[MaxPixelChannels];

  Image
    *blur_image;

  MagickBooleanType
    status;

  MagickOffsetType
    progress;

  OffsetInfo
    mid;

  size_t
    columns,
    number_threads,
    rows,
    stride;

  ssize_t
    w,
    y;

  assert(image != (const Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
  columns=MagickMax(width,1);
  rows=MagickMax(height,1);
  if ((HeapOverflowSanityCheck(columns,rows*sizeof(*spatial_gaussian)) !=
       MagickFalse) || (columns > (size_t) (MAGICK_SSIZE_MAX/2)) ||
      (image->columns > (size_t) (MAGICK_SSIZE_MAX/2)))
    ThrowImageException(ResourceLimitError,"MemoryAllocationFailed");
  stride=image->columns+columns-1;
  blur_image=CloneImage(image,0,0,MagickTrue,exception);
  if (blur_image == (Image *) NULL)
    return((Image *) NULL);
  if (SetImageStorageClass(blur_image,DirectClass,exception) == MagickFalse)
    {
      blur_image=DestroyImage(blur_image);
      return((Image *) NULL);
    }
  number_threads=GetMagickThreadSlotCount(sizeof(*intensities));
  intensities=AcquireEffectTLS(number_threads,stride,rows);
  spatial_gaussian=(double *) AcquireQuantumMemory(columns,rows*
    sizeof(*spatial_gaussian));
  if ((intensities == (double **) NULL) ||
      (spatial_gaussian == (double *) NULL))
    {
      if (spatial_gaussian != (double *) NULL)
        spatial_gaussian=(double *) RelinquishMagickMemory(spatial_gaussian);
      if (intensities != (double **) NULL)
        intensities=DestroyEffectTLS(number_threads,intensities);
      blur_image=DestroyImage(blur_image);
      ThrowImageException(ResourceLimitError,"MemoryAllocationFailed");
    }
  /*
    Tabulate the tonal Gaussian in units of sigma, to interpolate it at the
    full precision of the pixels.  The intensity sigma is in 8-bit levels.
  */
  for (w=0; w < (ssize_t) (TonalExtent*TonalSamples+2); w++)
  {
    double
      x;

    x=(double) w/TonalSamples;
    tonal_gaussian[w]=exp(-0.5*x*x);
  }
  tonal_scale=255.0*QuantumScale*TonalSamples*
    MagickSafeReciprocal(fabs(intensity_sigma));
  {
    ssize_t
      n,
      v;

    n=0;
    mid.x=(ssize_t) (columns/2L);
    mid.y=(ssize_t) (rows/2L);
    for (v=0; v < (ssize_t) rows; v++)
    {
      ssize_t
        u;

      for (u=0; u < (ssize_t) columns; u++)
        spatial_gaussian[n++]=BlurGaussian(BlurDistance(0,0,u-mid.x,v-mid.y),
          spatial_sigma);
    }
  }
  GetEffectActions(image,blur_image,actions);
  /*
    Bilateral blur image.
  */
  status=MagickTrue;
  progress=0;
  image_view=AcquireVirtualCacheView(image,exception);
  blur_view=AcquireAuthenticCacheView(blur_image,exception);
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  #pragma omp parallel for schedule(static) shared(progress,status) \
    magick_number_threads_capped(image,blur_image,blur_image->rows,1, \
      number_threads)
#endif
  for (y=0; y < (ssize_t) blur_image->rows; y++)
  {
    const int
      id = GetOpenMPThreadId();

    const Quantum
      *magick_restrict p;

    double
      *magick_restrict intensity;

    Quantum
      *magick_restrict q;

    size_t
      channels;

    ssize_t
      n,
      x;

    if (status == MagickFalse)
      continue;
    p=GetCacheViewVirtualPixels(image_view,-mid.x,y-mid.y,stride,rows,
      exception);
    q=QueueCacheViewAuthenticPixels(blur_view,0,y,blur_image->columns,1,
      exception);
    if ((p == (const Quantum *) NULL) || (q == (Quantum *) NULL))
      {
        status=MagickFalse;
        continue;
      }
    channels=GetPixelChannels(image);
    intensity=intensities[id];
    for (n=0; n < (ssize_t) (stride*rows); n++)
      intensity[n]=(double) GetPixelIntensity(image,p+n*(ssize_t) channels);
    for (x=0; x < (ssize_t) blur_image->columns; x++)
    {
      const double
        *magick_restrict k;

      double
        alpha_gamma,
        center,
        gamma,
        pixel[MaxPixelChannels];

      ssize_t
        i,
        v;

      /*
        Tonal weighting preserves edges while smoothing in the flat regions.
      */
      for (i=0; i < (ssize_t) channels; i++)
        pixel[i]=0.0;
      alpha_gamma=0.0;
      gamma=0.0;
      center=intensity[mid.y*(ssize_t) stride+x+mid.x];
      k=spatial_gaussian;
      for (v=0; v < (ssize_t) rows; v++)
      {
        const double
          *magick_restrict l;

        const Quantum
          *magick_restrict r;

        ssize_t
          u;

        l=intensity+v*(ssize_t) stride+x;
        r=p+(v*(ssize_t) stride+x)*(ssize_t) channels;
        for (u=0; u < (ssize_t) columns; u++)
        {
          double
            alpha,
            tone,
            weight;

          tone=tonal_scale*fabs(l[u]-center);
          if (tone < (double) (TonalExtent*TonalSamples))
            {
              ssize_t
                j;

              j=(ssize_t) tone;
              weight=k[u]*(tonal_gaussian[j]+(tone-(double) j)*
                (tonal_gaussian[j+1]-tonal_gaussian[j]));
              alpha=weight*QuantumScale*(double) GetPixelAlpha(image,r);
              WeightEffectPixel(actions,channels,r,weight,alpha,pixel);
              gamma+=weight;
              alpha_gamma+=alpha;
            }
          r+=(ptrdiff_t) channels;
        }
        k+=(ptrdiff_t) columns;
      }
      SetEffectPixel(image,blur_image,actions,p+(mid.y*(ssize_t) stride+x+
        mid.x)*(ssize_t) channels,pixel,gamma,alpha_gamma,q);
      q+=(ptrdiff_t) GetPixelChannels(blur_image);
    }
    if (SyncCacheViewAuthenticPixels(blur_view,exception) == MagickFalse)
      status=MagickFalse;
    if (image->progress_monitor != (MagickProgressMonitor) NULL)
      {
        MagickBooleanType
          proceed;

#if defined(MAGICKCORE_OPENMP_SUPPORT)
        #pragma omp atomic
#endif
        progress++;
        proceed=SetImageProgress(image,BilateralBlurImageTag,progress,
          image->rows);
        if (proceed == MagickFalse)
          status=MagickFalse;
      }
  }
  blur_image->type=image->type;
  blur_view=DestroyCacheView(blur_view);
  image_view=DestroyCacheView(image_view);
  spatial_gaussian=(double *) RelinquishMagickMemory(spatial_gaussian);
  intensities=DestroyEffectTLS(number_threads,intensities);
  if (status == MagickFalse)
    blur_image=DestroyImage(blur_image);
  return(blur_image);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%     C o n v o l v e I m a g e                                               %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  ConvolveImage() applies a custom convolution kernel to the image.
%
%  The format of the ConvolveImage method is:
%
%      Image *ConvolveImage(const Image *image,const KernelInfo *kernel,
%        ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image: the image.
%
%    o kernel: the filtering kernel.
%
%    o exception: return any errors or warnings in this structure.
%
*/
MagickExport Image *ConvolveImage(const Image *image,
  const KernelInfo *kernel_info,ExceptionInfo *exception)
{
  Image
    *convolve_image;

  convolve_image=MorphologyImage(image,ConvolveMorphology,1,kernel_info,
    exception);
  return(convolve_image);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%     D e s p e c k l e I m a g e                                             %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  DespeckleImage() reduces the speckle noise in an image while preserving the
%  edges of the original image.  A speckle removing filter uses a complementary
%  hulling technique (raising pixels that are darker than their surrounding
%  neighbors, then complementarily lowering pixels that are brighter than their
%  surrounding neighbors) to reduce the speckle index of that image (reference
%  Crimmins speckle removal).
%
%  The format of the DespeckleImage method is:
%
%      Image *DespeckleImage(const Image *image,ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image: the image.
%
%    o exception: return any errors or warnings in this structure.
%
*/

static void HullBorder(const size_t columns,const size_t rows,
  Quantum *magick_restrict pixels)
{
  size_t
    stride;

  ssize_t
    y;

  /*
    Replicate the edge pixels into the one pixel border: a black border is
    itself a speckle that darkens the edges of the image.
  */
  stride=columns+2;
  for (y=1; y <= (ssize_t) rows; y++)
  {
    Quantum
      *q;

    q=pixels+y*(ssize_t) stride;
    q[0]=q[1];
    q[columns+1]=q[columns];
  }
  (void) memcpy(pixels,pixels+stride,stride*sizeof(*pixels));
  (void) memcpy(pixels+(rows+1)*stride,pixels+rows*stride,stride*
    sizeof(*pixels));
}

static void Hull(const Image *image,const ssize_t x_offset,
  const ssize_t y_offset,const size_t columns,const size_t rows,
  const int polarity,Quantum *magick_restrict f,Quantum *magick_restrict g)
{
  Quantum
    *p,
    *q,
    *r,
    *s;

  ssize_t
    y;

  assert(image != (const Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(f != (Quantum *) NULL);
  assert(g != (Quantum *) NULL);
  assert(columns <= (size_t) (MAGICK_SSIZE_MAX-2));
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
  HullBorder(columns,rows,f);
  p=f+(ptrdiff_t) (columns+2);
  q=g+(ptrdiff_t) (columns+2);
  r=p+(ptrdiff_t) (y_offset*((ssize_t) columns+2)+x_offset);
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  #pragma omp parallel for schedule(static) \
    magick_number_threads(image,image,rows,2)
#endif
  for (y=0; y < (ssize_t) rows; y++)
  {
    MagickRealType
      v;

    ssize_t
      i,
      x;

    i=(2*y+1)+y*(ssize_t) columns;
    if (polarity > 0)
      for (x=0; x < (ssize_t) columns; x++)
      {
        v=(MagickRealType) p[i];
        if ((MagickRealType) r[i] >= (v+(double) ScaleCharToQuantum(2)))
          v+=(double) ScaleCharToQuantum(1);
        q[i]=(Quantum) v;
        i++;
      }
    else
      for (x=0; x < (ssize_t) columns; x++)
      {
        v=(MagickRealType) p[i];
        if ((MagickRealType) r[i] <= (v-(double) ScaleCharToQuantum(2)))
          v-=(double) ScaleCharToQuantum(1);
        q[i]=(Quantum) v;
        i++;
      }
  }
  HullBorder(columns,rows,g);
  p=f+(ptrdiff_t) (columns+2);
  q=g+(ptrdiff_t) (columns+2);
  r=q+(ptrdiff_t) (y_offset*((ssize_t) columns+2)+x_offset);
  s=q-(ptrdiff_t) (y_offset*((ssize_t) columns+2)+x_offset);
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  #pragma omp parallel for schedule(static) \
    magick_number_threads(image,image,rows,2)
#endif
  for (y=0; y < (ssize_t) rows; y++)
  {
    ssize_t
      i,
      x;

    MagickRealType
      v;

    i=(2*y+1)+y*(ssize_t) columns;
    if (polarity > 0)
      for (x=0; x < (ssize_t) columns; x++)
      {
        v=(MagickRealType) q[i];
        if (((MagickRealType) s[i] >= (v+(double) ScaleCharToQuantum(2))) &&
            ((MagickRealType) r[i] > v))
          v+=(double) ScaleCharToQuantum(1);
        p[i]=(Quantum) v;
        i++;
      }
    else
      for (x=0; x < (ssize_t) columns; x++)
      {
        v=(MagickRealType) q[i];
        if (((MagickRealType) s[i] <= (v-(double) ScaleCharToQuantum(2))) &&
            ((MagickRealType) r[i] < v))
          v-=(double) ScaleCharToQuantum(1);
        p[i]=(Quantum) v;
        i++;
      }
  }
}

MagickExport Image *DespeckleImage(const Image *image,ExceptionInfo *exception)
{
#define DespeckleImageTag  "Despeckle/Image"

  CacheView
    *despeckle_view,
    *image_view;

  Image
    *despeckle_image;

  MagickBooleanType
    status;

  MemoryInfo
    *buffer_info,
    *pixel_info;

  Quantum
    *magick_restrict buffer,
    *magick_restrict pixels;

  size_t
    length;

  ssize_t
    i;

  static const ssize_t
    X[4] = {0, 1, 1,-1},
    Y[4] = {1, 0, 1, 1};

  /*
    Allocate despeckled image.
  */
  assert(image != (const Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
#if defined(MAGICKCORE_OPENCL_SUPPORT)
  despeckle_image=AccelerateDespeckleImage(image,exception);
  if (despeckle_image != (Image *) NULL)
    return(despeckle_image);
#endif
  despeckle_image=CloneImage(image,0,0,MagickTrue,exception);
  if (despeckle_image == (Image *) NULL)
    return((Image *) NULL);
  status=SetImageStorageClass(despeckle_image,DirectClass,exception);
  if (status == MagickFalse)
    {
      despeckle_image=DestroyImage(despeckle_image);
      return((Image *) NULL);
    }
  /*
    Allocate image buffer.
  */
  if ((image->columns > (MAGICK_SIZE_MAX-2)) ||
      (image->rows > (MAGICK_SIZE_MAX-2)))
    {
      despeckle_image=DestroyImage(despeckle_image);
      ThrowImageException(ResourceLimitError,"MemoryAllocationFailed");
    }
  if (HeapOverflowSanityCheckGetSize(image->columns+2,image->rows+2,&length) != MagickFalse)
    {
      despeckle_image=DestroyImage(despeckle_image);
      ThrowImageException(ResourceLimitError,"MemoryAllocationFailed");
    }
  pixel_info=AcquireVirtualMemory(length,sizeof(*pixels));
  buffer_info=AcquireVirtualMemory(length,sizeof(*buffer));
  if ((pixel_info == (MemoryInfo *) NULL) ||
      (buffer_info == (MemoryInfo *) NULL))
    {
      if (buffer_info != (MemoryInfo *) NULL)
        buffer_info=RelinquishVirtualMemory(buffer_info);
      if (pixel_info != (MemoryInfo *) NULL)
        pixel_info=RelinquishVirtualMemory(pixel_info);
      despeckle_image=DestroyImage(despeckle_image);
      ThrowImageException(ResourceLimitError,"MemoryAllocationFailed");
    }
  pixels=(Quantum *) GetVirtualMemoryBlob(pixel_info);
  buffer=(Quantum *) GetVirtualMemoryBlob(buffer_info);
  /*
    Reduce speckle in the image.
  */
  status=MagickTrue;
  image_view=AcquireVirtualCacheView(image,exception);
  despeckle_view=AcquireAuthenticCacheView(despeckle_image,exception);
  for (i=0; i < (ssize_t) GetPixelChannels(image); i++)
  {
    PixelChannel
       channel;

    PixelTrait
      despeckle_traits,
      traits;

    ssize_t
      k,
      x;

    ssize_t
      j,
      y;

    if (status == MagickFalse)
      continue;
    channel=GetPixelChannelChannel(image,i);
    traits=GetPixelChannelTraits(image,channel);
    despeckle_traits=GetPixelChannelTraits(despeckle_image,channel);
    if ((traits == UndefinedPixelTrait) ||
        (despeckle_traits == UndefinedPixelTrait))
      continue;
    if ((despeckle_traits & CopyPixelTrait) != 0)
      continue;
    (void) memset(pixels,0,length*sizeof(*pixels));
    j=(ssize_t) image->columns+2;
    for (y=0; y < (ssize_t) image->rows; y++)
    {
      const Quantum
        *magick_restrict p;

      p=GetCacheViewVirtualPixels(image_view,0,y,image->columns,1,exception);
      if (p == (const Quantum *) NULL)
        {
          status=MagickFalse;
          continue;
        }
      j++;
      for (x=0; x < (ssize_t) image->columns; x++)
      {
        pixels[j++]=p[i];
        p+=(ptrdiff_t) GetPixelChannels(image);
      }
      j++;
    }
    (void) memset(buffer,0,length*sizeof(*buffer));
    for (k=0; k < 4; k++)
    {
      Hull(image,X[k],Y[k],image->columns,image->rows,1,pixels,buffer);
      Hull(image,-X[k],-Y[k],image->columns,image->rows,1,pixels,buffer);
      Hull(image,-X[k],-Y[k],image->columns,image->rows,-1,pixels,buffer);
      Hull(image,X[k],Y[k],image->columns,image->rows,-1,pixels,buffer);
    }
    j=(ssize_t) image->columns+2;
    for (y=0; y < (ssize_t) image->rows; y++)
    {
      MagickBooleanType
        sync;

      Quantum
        *magick_restrict q;

      q=GetCacheViewAuthenticPixels(despeckle_view,0,y,despeckle_image->columns,
        1,exception);
      if (q == (Quantum *) NULL)
        {
          status=MagickFalse;
          continue;
        }
      j++;
      for (x=0; x < (ssize_t) image->columns; x++)
      {
        SetPixelChannel(despeckle_image,channel,pixels[j++],q);
        q+=(ptrdiff_t) GetPixelChannels(despeckle_image);
      }
      sync=SyncCacheViewAuthenticPixels(despeckle_view,exception);
      if (sync == MagickFalse)
        status=MagickFalse;
      j++;
    }
    if (image->progress_monitor != (MagickProgressMonitor) NULL)
      {
        MagickBooleanType
          proceed;

        proceed=SetImageProgress(image,DespeckleImageTag,(MagickOffsetType) i,
          GetPixelChannels(image));
        if (proceed == MagickFalse)
          status=MagickFalse;
      }
  }
  despeckle_view=DestroyCacheView(despeckle_view);
  image_view=DestroyCacheView(image_view);
  buffer_info=RelinquishVirtualMemory(buffer_info);
  pixel_info=RelinquishVirtualMemory(pixel_info);
  despeckle_image->type=image->type;
  if (status == MagickFalse)
    despeckle_image=DestroyImage(despeckle_image);
  return(despeckle_image);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%     E d g e I m a g e                                                       %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  EdgeImage() finds edges in an image.  Radius defines the radius of the
%  convolution filter.  Use a radius of 0 and EdgeImage() selects a suitable
%  radius for you.
%
%  The format of the EdgeImage method is:
%
%      Image *EdgeImage(const Image *image,const double radius,
%        ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image: the image.
%
%    o radius: the radius of the pixel neighborhood.
%
%    o exception: return any errors or warnings in this structure.
%
*/
MagickExport Image *EdgeImage(const Image *image,const double radius,
  ExceptionInfo *exception)
{
  Image
    *edge_image;

  KernelInfo
    *kernel_info;

  ssize_t
    i;

  size_t
    width;

  assert(image != (const Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
  width=GetOptimalKernelWidth1D(radius,0.5);
  kernel_info=AcquireKernelInfo((const char *) NULL,exception);
  if (kernel_info == (KernelInfo *) NULL)
    ThrowImageException(ResourceLimitError,"MemoryAllocationFailed");
  (void) memset(kernel_info,0,sizeof(*kernel_info));
  kernel_info->width=width;
  kernel_info->height=width;
  kernel_info->x=(ssize_t) (kernel_info->width-1)/2;
  kernel_info->y=(ssize_t) (kernel_info->height-1)/2;
  kernel_info->signature=MagickCoreSignature;
  kernel_info->values=(MagickRealType *) MagickAssumeAligned(
    AcquireAlignedMemory(kernel_info->width,kernel_info->height*
    sizeof(*kernel_info->values)));
  if (kernel_info->values == (MagickRealType *) NULL)
    {
      kernel_info=DestroyKernelInfo(kernel_info);
      ThrowImageException(ResourceLimitError,"MemoryAllocationFailed");
    }
  for (i=0; i < (ssize_t) (kernel_info->width*kernel_info->height); i++)
    kernel_info->values[i]=(-1.0);
  kernel_info->values[i/2]=(double) kernel_info->width*kernel_info->height-1.0;
  edge_image=ConvolveImage(image,kernel_info,exception);
  kernel_info=DestroyKernelInfo(kernel_info);
  return(edge_image);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%     E m b o s s I m a g e                                                   %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  EmbossImage() returns a grayscale image with a three-dimensional effect.
%  We convolve the image with a Gaussian operator of the given radius and
%  standard deviation (sigma).  For reasonable results, radius should be
%  larger than sigma.  Use a radius of 0 and Emboss() selects a suitable
%  radius for you.
%
%  The format of the EmbossImage method is:
%
%      Image *EmbossImage(const Image *image,const double radius,
%        const double sigma,ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image: the image.
%
%    o radius: the radius of the pixel neighborhood.
%
%    o sigma: the standard deviation of the Gaussian, in pixels.
%
%    o exception: return any errors or warnings in this structure.
%
*/
MagickExport Image *EmbossImage(const Image *image,const double radius,
  const double sigma,ExceptionInfo *exception)
{
  Image
    *emboss_image;

  KernelInfo
    *kernel_info;

  ssize_t
    i;

  size_t
    width;

  ssize_t
    j,
    u,
    v;

  assert(image != (const Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
  width=GetOptimalKernelWidth1D(radius,sigma);
  kernel_info=AcquireKernelInfo((const char *) NULL,exception);
  if (kernel_info == (KernelInfo *) NULL)
    ThrowImageException(ResourceLimitError,"MemoryAllocationFailed");
  kernel_info->width=width;
  kernel_info->height=width;
  kernel_info->x=(ssize_t) (width-1)/2;
  kernel_info->y=(ssize_t) (width-1)/2;
  kernel_info->values=(MagickRealType *) MagickAssumeAligned(
    AcquireAlignedMemory(kernel_info->width,kernel_info->width*
    sizeof(*kernel_info->values)));
  if (kernel_info->values == (MagickRealType *) NULL)
    {
      kernel_info=DestroyKernelInfo(kernel_info);
      ThrowImageException(ResourceLimitError,"MemoryAllocationFailed");
    }
  j=(ssize_t) (kernel_info->width-1)/2;
  i=0;
  /*
    Difference the image along the main diagonal, lit from the upper left, and
    add the result to the image.  The weights are antisymmetric about a center
    of one, so they sum to one for any sigma.
  */
  for (v=(-j); v <= j; v++)
  {
    for (u=(-j); u <= j; u++)
    {
      kernel_info->values[i]=0.0;
      if (u == v)
        {
          kernel_info->values[i]=(MagickRealType) ((u < 0 ? 8.0 : -8.0)*
            exp(-((double) u*u+v*v)/(2.0*MagickSigma*MagickSigma))/(2.0*
            MagickPI*MagickSigma*MagickSigma));
          if (u == 0)
            kernel_info->values[i]=1.0;
        }
      i++;
    }
  }
  emboss_image=ConvolveImage(image,kernel_info,exception);
  kernel_info=DestroyKernelInfo(kernel_info);
  if (emboss_image != (Image *) NULL)
    (void) EqualizeImage(emboss_image,exception);
  return(emboss_image);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%     G a u s s i a n B l u r I m a g e                                       %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  GaussianBlurImage() blurs an image.  We convolve the image with a
%  Gaussian operator of the given radius and standard deviation (sigma).
%  For reasonable results, the radius should be larger than sigma.  Use a
%  radius of 0 and GaussianBlurImage() selects a suitable radius for you.
%
%  The format of the GaussianBlurImage method is:
%
%      Image *GaussianBlurImage(const Image *image,const double radius,
%        const double sigma,ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image: the image.
%
%    o radius: the radius of the Gaussian, in pixels, not counting the center
%      pixel.
%
%    o sigma: the standard deviation of the Gaussian, in pixels.
%
%    o exception: return any errors or warnings in this structure.
%
*/

#if defined(MAGICKCORE_HDRI_SUPPORT)
static KernelInfo *AcquireSeparableGaussian(const Image *image,
  const size_t width,const double sigma,ExceptionInfo *exception)
{
  static const char
    *const artifacts[] =
    {
      "convolve:bias", "convolve:scale", "morphology:compose",
      "morphology:showKernel", (const char *) NULL
    };

  char
    geometry[MagickPathExtent];

  double
    radius;

  KernelInfo
    *k,
    *kernel_info;

  ssize_t
    i;

  /*
    A sampled Gaussian is the product of its row and column, so two 1D passes
    equal one 2D pass.  Return NULL where that does not hold: user settings
    that apply to each kernel, virtual pixels that depend on both coordinates,
    masks, or a blend with an alpha channel that is not itself blurred.
  */
  if ((width < 5) || (fabs(sigma) < MagickEpsilon))
    return((KernelInfo *) NULL);
  for (i=0; artifacts[i] != (const char *) NULL; i++)
    if (GetImageArtifact(image,artifacts[i]) != (const char *) NULL)
      return((KernelInfo *) NULL);
  switch (GetImageVirtualPixelMethod(image))
  {
    case CheckerTileVirtualPixelMethod:
    case DitherVirtualPixelMethod:
    case RandomVirtualPixelMethod:
      return((KernelInfo *) NULL);
    default:
      break;
  }
  if ((image->channels & (ReadMaskChannel | WriteMaskChannel |
       CompositeMaskChannel)) != 0)
    return((KernelInfo *) NULL);
  if ((image->alpha_trait != UndefinedPixelTrait) &&
      ((GetPixelAlphaTraits(image) & UpdatePixelTrait) == 0))
    return((KernelInfo *) NULL);
  radius=(double) ((width-1)/2);
  (void) FormatLocaleString(geometry,MagickPathExtent,
    "blur:%.17gx%.17g;blur:%.17gx%.17g+90",radius,sigma,radius,sigma);
  kernel_info=AcquireKernelInfo(geometry,exception);
  for (k=kernel_info; k != (KernelInfo *) NULL; k=k->next)
  {
    double
      normalize;

    if ((k->width*k->height) != width)
      return(DestroyKernelInfo(kernel_info));
    /*
      The blur kernel integrates the Gaussian; sample it instead.
    */
    normalize=0.0;
    for (i=0; i < (ssize_t) width; i++)
    {
      double
        x;

      x=(double) i-radius;
      k->values[i]=(MagickRealType) exp(-(x*x)/(2.0*sigma*sigma));
      normalize+=k->values[i];
    }
    for (i=0; i < (ssize_t) width; i++)
      k->values[i]/=normalize;
  }
  return(kernel_info);
}
#endif

MagickExport Image *GaussianBlurImage(const Image *image,const double radius,
  const double sigma,ExceptionInfo *exception)
{
  char
    geometry[MagickPathExtent];

  KernelInfo
    *kernel_info;

  Image
    *blur_image;

  assert(image != (const Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
  (void) FormatLocaleString(geometry,MagickPathExtent,"gaussian:%.17gx%.17g",
    radius,sigma);
  kernel_info=AcquireKernelInfo(geometry,exception);
  if (kernel_info == (KernelInfo *) NULL)
    ThrowImageException(ResourceLimitError,"MemoryAllocationFailed");
#if defined(MAGICKCORE_HDRI_SUPPORT)
  {
    KernelInfo
      *separable_info;

    /*
      Intermediate pixels are floating point: convolve the rows and columns
      separately, O(width) rather than O(width^2) for each pixel.
    */
    separable_info=AcquireSeparableGaussian(image,kernel_info->width,sigma,
      exception);
    if (separable_info != (KernelInfo *) NULL)
      {
        kernel_info=DestroyKernelInfo(kernel_info);
        kernel_info=separable_info;
      }
  }
#endif
  blur_image=ConvolveImage(image,kernel_info,exception);
  kernel_info=DestroyKernelInfo(kernel_info);
  return(blur_image);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%     G u i d e d F i l t e r I m a g e                                       %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  GuidedFilterImage() applies the guided image filter of He, Sun, and Tang
%  (ECCV 2010, IEEE TPAMI 2013), an edge-preserving smoothing filter.  For
%  every box window of (2*radius+1)x(2*radius+1) pixels, the filter output q
%  is modeled as a linear transform of the guidance image I, q = a*I + b,
%  where a and b minimize the ridge-regularized squared difference to the
%  filtering input p.  Every statistic is a box mean computed with running
%  sums, so the cost is O(N) and independent of the radius.
%
%  When subsampling is greater than one, the fast guided filter of He and
%  Sun (2015) is used: the linear coefficients are computed on I and p
%  area-averaged by the subsampling factor using a radius of radius /
%  subsampling, then bilinearly upsampled and applied to the full resolution
%  guide.
%
%  Statistics are computed in normalized [0,1] units, so epsilon does not
%  depend on the quantum depth (e.g. 0.01 = 0.1^2 is a moderate amount of
%  smoothing).
%
%  The guidance mode is selected with the "guided-filter:mode" artifact:
%
%    channel  each channel is guided by the same channel of the guide image,
%             or by itself when guide_image is NULL.  This is the default
%             when no guide image is given.
%    gray     every channel is guided by the intensity of the guide image.
%             This is the default for a grayscale guide image.
%    color    every channel is guided by the red, green, and blue channels of
%             the guide image using the 3x3 covariance of each window.  This
%             is the default for a color guide image.
%
%  Channels with the copy trait (e.g. excluded with -channel) are copied
%  unchanged.  When the image has an alpha channel, the blended channels are
%  filtered alpha-premultiplied and normalized by the filtered alpha (which is
%  computed even if the alpha channel itself is not updated).
%
%  The format of the GuidedFilterImage method is:
%
%      Image *GuidedFilterImage(const Image *image,const Image *guide_image,
%        const double radius,const double epsilon,const size_t subsampling,
%        ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image: the image, the filtering input.
%
%    o guide_image: the guidance image, or NULL to use the image as its own
%      guide.  Its dimensions must match the image.
%
%    o radius: the box window radius in pixels (at least 1).
%
%    o epsilon: the regularization in normalized intensity units squared.
%      Larger values smooth more; as epsilon approaches zero the self-guided
%      filter approaches the identity.
%
%    o subsampling: the fast guided filter subsampling factor; 1 computes the
%      exact filter.
%
%    o exception: return any errors or warnings in this structure.
%
*/

typedef enum
{
  ChannelGuidedFilterMode,
  GrayGuidedFilterMode,
  ColorGuidedFilterMode
} GuidedFilterMode;

typedef enum
{
  ChannelGuidedPlane,
  IntensityGuidedPlane,
  PremultipliedGuidedPlane
} GuidedPlaneType;

#define GuidedStripWidth  64

static void GuidedBoxMean(const Image *image,const double *source,double *destination,
  double *buffer,const size_t columns,const size_t rows,const ssize_t radius)
{
  ssize_t
    x,
    y;

  /*
    Horizontal running mean, normalized by the window width clipped to the
    image.  The source and destination may be the same plane.
  */
  (void) image;
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  #pragma omp parallel for schedule(static) \
    magick_number_threads(image,image,rows,1)
#endif
  for (y=0; y < (ssize_t) rows; y++)
  {
    const double
      *magick_restrict p;

    double
      count,
      sum,
      *magick_restrict q;

    ssize_t
      i;

    p=source+y*(ssize_t) columns;
    q=buffer+y*(ssize_t) columns;
    sum=0.0;
    count=0.0;
    for (i=0; (i <= radius) && (i < (ssize_t) columns); i++)
    {
      sum+=p[i];
      count++;
    }
    for (i=0; i < (ssize_t) columns; i++)
    {
      q[i]=sum/count;
      if ((i+radius+1) < (ssize_t) columns)
        {
          sum+=p[i+radius+1];
          count++;
        }
      if ((i-radius) >= 0)
        {
          sum-=p[i-radius];
          count--;
        }
    }
  }
  /*
    Vertical running mean over strips of columns to stay cache friendly.
  */
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  #pragma omp parallel for schedule(static) \
    magick_number_threads(image,image,columns/GuidedStripWidth+1,1)
#endif
  for (x=0; x < (ssize_t) columns; x+=GuidedStripWidth)
  {
    const double
      *magick_restrict p;

    double
      count,
      gamma,
      sum[GuidedStripWidth],
      *magick_restrict q;

    ssize_t
      i,
      j,
      width;

    width=MagickMin((ssize_t) GuidedStripWidth,(ssize_t) columns-x);
    for (j=0; j < width; j++)
      sum[j]=0.0;
    count=0.0;
    for (i=0; (i <= radius) && (i < (ssize_t) rows); i++)
    {
      p=buffer+i*(ssize_t) columns+x;
      for (j=0; j < width; j++)
        sum[j]+=p[j];
      count++;
    }
    for (i=0; i < (ssize_t) rows; i++)
    {
      gamma=1.0/count;
      q=destination+i*(ssize_t) columns+x;
      for (j=0; j < width; j++)
        q[j]=gamma*sum[j];
      if ((i+radius+1) < (ssize_t) rows)
        {
          p=buffer+(i+radius+1)*(ssize_t) columns+x;
          for (j=0; j < width; j++)
            sum[j]+=p[j];
          count++;
        }
      if ((i-radius) >= 0)
        {
          p=buffer+(i-radius)*(ssize_t) columns+x;
          for (j=0; j < width; j++)
            sum[j]-=p[j];
          count--;
        }
    }
  }
}

static void GuidedDownsample(const Image *image,const double *source,const size_t columns,
  const size_t rows,const size_t factor,double *destination,const size_t sub_columns,
  const size_t sub_rows)
{
  ssize_t
    y;

  /*
    Area-average blocks of factor x factor pixels (partial at the edges).
  */
  (void) image;
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  #pragma omp parallel for schedule(static) \
    magick_number_threads(image,image,sub_rows,1)
#endif
  for (y=0; y < (ssize_t) sub_rows; y++)
  {
    ssize_t
      x,
      y_end,
      y_start;

    y_start=y*(ssize_t) factor;
    y_end=MagickMin(y_start+(ssize_t) factor,(ssize_t) rows);
    for (x=0; x < (ssize_t) sub_columns; x++)
    {
      double
        sum;

      ssize_t
        u,
        v,
        x_end,
        x_start;

      x_start=x*(ssize_t) factor;
      x_end=MagickMin(x_start+(ssize_t) factor,(ssize_t) columns);
      sum=0.0;
      for (v=y_start; v < y_end; v++)
        for (u=x_start; u < x_end; u++)
          sum+=source[v*(ssize_t) columns+u];
      destination[y*(ssize_t) sub_columns+x]=sum/(double)
        ((y_end-y_start)*(x_end-x_start));
    }
  }
}

static MagickBooleanType GuidedImportPlane(const Image *image,
  const PixelChannel channel,const GuidedPlaneType type,double *plane,
  ExceptionInfo *exception)
{
  CacheView
    *image_view;

  MagickBooleanType
    status;

  ssize_t
    y;

  status=MagickTrue;
  image_view=AcquireVirtualCacheView(image,exception);
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  #pragma omp parallel for schedule(static) shared(status) \
    magick_number_threads(image,image,image->rows,1)
#endif
  for (y=0; y < (ssize_t) image->rows; y++)
  {
    const Quantum
      *magick_restrict p;

    double
      *magick_restrict q;

    ssize_t
      x;

    if (status == MagickFalse)
      continue;
    p=GetCacheViewVirtualPixels(image_view,0,y,image->columns,1,exception);
    if (p == (const Quantum *) NULL)
      {
        status=MagickFalse;
        continue;
      }
    q=plane+y*(ssize_t) image->columns;
    for (x=0; x < (ssize_t) image->columns; x++)
    {
      switch (type)
      {
        case IntensityGuidedPlane:
        {
          q[x]=QuantumScale*(double) GetPixelIntensity(image,p);
          break;
        }
        case PremultipliedGuidedPlane:
        {
          q[x]=QuantumScale*(double) GetPixelAlpha(image,p)*QuantumScale*
            (double) GetPixelChannel(image,channel,p);
          break;
        }
        case ChannelGuidedPlane:
        default:
        {
          q[x]=QuantumScale*(double) GetPixelChannel(image,channel,p);
          break;
        }
      }
      p+=(ptrdiff_t) GetPixelChannels(image);
    }
  }
  image_view=DestroyCacheView(image_view);
  return(status);
}

static void GuidedGuideStatistics(const Image *image,double **guide,
  const size_t number_guides,double **mean_guide,double **statistics,
  double *buffer,const size_t columns,const size_t rows,const ssize_t radius,
  const double epsilon)
{
  static const ssize_t
    pairs[6][2] = { {0,0}, {0,1}, {0,2}, {1,1}, {1,2}, {2,2} };

  size_t
    number_statistics;

  ssize_t
    k,
    y;

  /*
    Box means of the guide, and of its pairwise products (1 or 6 planes).
  */
  number_statistics=number_guides == 1 ? 1 : 6;
  for (k=0; k < (ssize_t) number_guides; k++)
    GuidedBoxMean(image,guide[k],mean_guide[k],buffer,columns,rows,radius);
  for (k=0; k < (ssize_t) number_statistics; k++)
  {
    const double
      *magick_restrict p,
      *magick_restrict r;

    double
      *magick_restrict q;

    ssize_t
      i;

    p=guide[pairs[k][0]];
    r=guide[pairs[k][1]];
    q=statistics[k];
    for (i=0; i < (ssize_t) (columns*rows); i++)
      q[i]=p[i]*r[i];
    GuidedBoxMean(image,q,q,buffer,columns,rows,radius);
  }
  /*
    Gray: store 1/(var+epsilon).  Color: store the inverse of the
    regularized 3x3 covariance (6 unique entries of a symmetric matrix).
  */
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  #pragma omp parallel for schedule(static) \
    magick_number_threads(image,image,rows,1)
#endif
  for (y=0; y < (ssize_t) rows; y++)
  {
    ssize_t
      i,
      x;

    for (x=0; x < (ssize_t) columns; x++)
    {
      i=y*(ssize_t) columns+x;
      if (number_guides == 1)
        {
          double
            variance;

          variance=statistics[0][i]-mean_guide[0][i]*mean_guide[0][i];
          if (variance < 0.0)
            variance=0.0;
          statistics[0][i]=1.0/(variance+epsilon);
        }
      else
        {
          double
            a,
            b,
            c,
            d,
            e,
            f,
            l10,
            l20,
            l21,
            m20;

          a=statistics[0][i]-mean_guide[0][i]*mean_guide[0][i]+epsilon;
          b=statistics[1][i]-mean_guide[0][i]*mean_guide[1][i];
          c=statistics[2][i]-mean_guide[0][i]*mean_guide[2][i];
          d=statistics[3][i]-mean_guide[1][i]*mean_guide[1][i]+epsilon;
          e=statistics[4][i]-mean_guide[1][i]*mean_guide[2][i];
          f=statistics[5][i]-mean_guide[2][i]*mean_guide[2][i]+epsilon;
          /*
            Invert with an LDL' factorization.  The covariance is positive
            semi-definite, so no pivot of the regularized matrix is less than
            epsilon; enforce that bound against roundoff.
          */
          a=MagickMax(a,epsilon);
          l10=b/a;
          l20=c/a;
          d=MagickMax(d-l10*b,epsilon);
          e-=l10*c;
          l21=e/d;
          f=MagickMax(f-l20*c-l21*e,epsilon);
          m20=l10*l21-l20;
          statistics[0][i]=1.0/a+l10*l10/d+m20*m20/f;
          statistics[1][i]=(-l10/d-l21*m20/f);
          statistics[2][i]=m20/f;
          statistics[3][i]=1.0/d+l21*l21/f;
          statistics[4][i]=(-l21/f);
          statistics[5][i]=1.0/f;
        }
    }
  }
}

static void GuidedCoefficients(const Image *image,double **guide,
  const size_t number_guides,double **mean_guide,double **statistics,
  const double *input,double *mean_input,double **product,double *buffer,
  const size_t columns,const size_t rows,const ssize_t radius)
{
  ssize_t
    k,
    y;

  /*
    On return product[k] holds mean(a_k) and mean_input holds mean(b).
  */
  GuidedBoxMean(image,input,mean_input,buffer,columns,rows,radius);
  for (k=0; k < (ssize_t) number_guides; k++)
  {
    const double
      *magick_restrict p;

    double
      *magick_restrict q;

    ssize_t
      i;

    p=guide[k];
    q=product[k];
    for (i=0; i < (ssize_t) (columns*rows); i++)
      q[i]=p[i]*input[i];
    GuidedBoxMean(image,q,q,buffer,columns,rows,radius);
  }
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  #pragma omp parallel for schedule(static) \
    magick_number_threads(image,image,rows,1)
#endif
  for (y=0; y < (ssize_t) rows; y++)
  {
    ssize_t
      i,
      x;

    for (x=0; x < (ssize_t) columns; x++)
    {
      i=y*(ssize_t) columns+x;
      if (number_guides == 1)
        {
          double
            a;

          a=(product[0][i]-mean_guide[0][i]*mean_input[i])*statistics[0][i];
          product[0][i]=a;
          mean_input[i]-=a*mean_guide[0][i];
        }
      else
        {
          double
            a0,
            a1,
            a2,
            c0,
            c1,
            c2;

          c0=product[0][i]-mean_guide[0][i]*mean_input[i];
          c1=product[1][i]-mean_guide[1][i]*mean_input[i];
          c2=product[2][i]-mean_guide[2][i]*mean_input[i];
          a0=statistics[0][i]*c0+statistics[1][i]*c1+statistics[2][i]*c2;
          a1=statistics[1][i]*c0+statistics[3][i]*c1+statistics[4][i]*c2;
          a2=statistics[2][i]*c0+statistics[4][i]*c1+statistics[5][i]*c2;
          product[0][i]=a0;
          product[1][i]=a1;
          product[2][i]=a2;
          mean_input[i]-=a0*mean_guide[0][i]+a1*mean_guide[1][i]+a2*
            mean_guide[2][i];
        }
    }
  }
  for (k=0; k < (ssize_t) number_guides; k++)
    GuidedBoxMean(image,product[k],product[k],buffer,columns,rows,radius);
  GuidedBoxMean(image,mean_input,mean_input,buffer,columns,rows,radius);
}

static inline double GuidedBilinear(const double *magick_restrict plane,
  const ssize_t *offsets,const double weight_x,const double weight_y)
{
  return((1.0-weight_y)*((1.0-weight_x)*plane[offsets[0]]+weight_x*
    plane[offsets[1]])+weight_y*((1.0-weight_x)*plane[offsets[2]]+weight_x*
    plane[offsets[3]]));
}

MagickExport Image *GuidedFilterImage(const Image *image,
  const Image *guide_image,const double radius,const double epsilon,
  const size_t subsampling,ExceptionInfo *exception)
{
#define GuidedFilterImageTag  "GuidedFilter/Image"

  CacheView
    *filter_view;

  const char
    *artifact;

  const Image
    *guide;

  double
    *alpha_plane,
    *buffer,
    *guide_planes[3],
    *guide_sub[3],
    *input_plane,
    *input_sub,
    *mean_guide[3],
    *mean_input,
    *pixels,
    *product[3],
    regularization,
    *statistics[6],
    *weight_x;

  GuidedFilterMode
    mode;

  Image
    *filter_image;

  MagickBooleanType
    blend,
    load_guide,
    normalize,
    status;

  MagickOffsetType
    progress;

  MemoryInfo
    *memory_info;

  size_t
    columns,
    extent,
    factor,
    full_planes,
    number_guides,
    number_passes,
    rows,
    sub_columns,
    sub_extent,
    sub_planes,
    sub_rows;

  ssize_t
    i,
    k,
    *offset_x,
    pass,
    sub_radius,
    window_radius;

  assert(image != (const Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
  guide=image;
  if (guide_image != (const Image *) NULL)
    {
      assert(guide_image->signature == MagickCoreSignature);
      if ((guide_image->columns != image->columns) ||
          (guide_image->rows != image->rows))
        ThrowImageException(ImageError,"ImageSizeDiffers");
      guide=guide_image;
    }
  columns=image->columns;
  rows=image->rows;
  /*
    Select the guidance mode.
  */
  mode=ChannelGuidedFilterMode;
  if (guide_image != (const Image *) NULL)
    mode=((IsGrayColorspace(guide->colorspace) != MagickFalse) ||
      (IsImageGray(guide) != MagickFalse)) ? GrayGuidedFilterMode :
      ColorGuidedFilterMode;
  artifact=GetImageArtifact(image,"guided-filter:mode");
  if (artifact != (const char *) NULL)
    {
      if (LocaleCompare(artifact,"channel") == 0)
        mode=ChannelGuidedFilterMode;
      else
        if ((LocaleCompare(artifact,"gray") == 0) ||
            (LocaleCompare(artifact,"grayscale") == 0))
          mode=GrayGuidedFilterMode;
        else
          if ((LocaleCompare(artifact,"color") == 0) ||
              (LocaleCompare(artifact,"rgb") == 0))
            mode=ColorGuidedFilterMode;
          else
            (void) ThrowMagickException(exception,GetMagickModule(),
              OptionWarning,"InvalidArgument","`guided-filter:mode=%s'",
              artifact);
    }
  if ((mode == ColorGuidedFilterMode) &&
      ((GetPixelRedTraits(guide) == UndefinedPixelTrait) ||
       (GetPixelGreenTraits(guide) == UndefinedPixelTrait) ||
       (GetPixelBlueTraits(guide) == UndefinedPixelTrait)))
    mode=GrayGuidedFilterMode;
  number_guides=mode == ColorGuidedFilterMode ? 3 : 1;
  load_guide=((mode != ChannelGuidedFilterMode) ||
    (guide_image != (const Image *) NULL)) ? MagickTrue : MagickFalse;
  blend=image->alpha_trait != UndefinedPixelTrait ? MagickTrue : MagickFalse;
  /*
    Parameters: integral radius >= 1, positive epsilon, subsampling factor
    no larger than the image.
  */
  window_radius=(ssize_t) (MagickMin(MagickMax(radius,1.0),(double)
    MagickMax(columns,rows))+0.5);
  regularization=epsilon > MagickEpsilon ? epsilon : MagickEpsilon;
  factor=MagickMax(subsampling,1);
  factor=MagickMin(factor,MagickMin(columns,rows));
  sub_columns=(columns+factor-1)/factor;
  sub_rows=(rows+factor-1)/factor;
  sub_radius=(ssize_t) ((double) window_radius/(double) factor+0.5);
  if (sub_radius < 1)
    sub_radius=1;
  /*
    Allocate the working planes.
  */
  extent=columns*rows;
  sub_extent=sub_columns*sub_rows;
  full_planes=1+(load_guide != MagickFalse ? number_guides : 0)+
    (blend != MagickFalse ? 1 : 0);
  sub_planes=2*number_guides+(number_guides == 1 ? 1 : 6)+2;
  if (factor > 1)
    sub_planes+=1+(load_guide != MagickFalse ? number_guides : 0);
  if ((HeapOverflowSanityCheck(full_planes,extent) != MagickFalse) ||
      (HeapOverflowSanityCheck(sub_planes,sub_extent) != MagickFalse))
    ThrowImageException(ResourceLimitError,"MemoryAllocationFailed");
  filter_image=CloneImage(image,0,0,MagickTrue,exception);
  if (filter_image == (Image *) NULL)
    return((Image *) NULL);
  if (SetImageStorageClass(filter_image,DirectClass,exception) == MagickFalse)
    {
      filter_image=DestroyImage(filter_image);
      return((Image *) NULL);
    }
  memory_info=AcquireVirtualMemory(full_planes*extent+sub_planes*sub_extent,
    sizeof(*pixels));
  offset_x=(ssize_t *) AcquireQuantumMemory(columns,sizeof(*offset_x));
  weight_x=(double *) AcquireQuantumMemory(columns,sizeof(*weight_x));
  if ((memory_info == (MemoryInfo *) NULL) ||
      (offset_x == (ssize_t *) NULL) || (weight_x == (double *) NULL))
    {
      if (weight_x != (double *) NULL)
        weight_x=(double *) RelinquishMagickMemory(weight_x);
      if (offset_x != (ssize_t *) NULL)
        offset_x=(ssize_t *) RelinquishMagickMemory(offset_x);
      if (memory_info != (MemoryInfo *) NULL)
        memory_info=RelinquishVirtualMemory(memory_info);
      filter_image=DestroyImage(filter_image);
      ThrowImageException(ResourceLimitError,"MemoryAllocationFailed");
    }
  pixels=(double *) GetVirtualMemoryBlob(memory_info);
  for (k=0; k < 3; k++)
  {
    guide_planes[k]=(double *) NULL;
    guide_sub[k]=(double *) NULL;
    mean_guide[k]=(double *) NULL;
    product[k]=(double *) NULL;
  }
  for (k=0; k < 6; k++)
    statistics[k]=(double *) NULL;
  input_plane=pixels;
  pixels+=extent;
  alpha_plane=(double *) NULL;
  if (blend != MagickFalse)
    {
      alpha_plane=pixels;
      pixels+=extent;
    }
  for (k=0; k < (ssize_t) number_guides; k++)
  {
    guide_planes[k]=input_plane;
    if (load_guide != MagickFalse)
      {
        guide_planes[k]=pixels;
        pixels+=extent;
      }
  }
  input_sub=input_plane;
  for (k=0; k < (ssize_t) number_guides; k++)
    guide_sub[k]=guide_planes[k];
  if (factor > 1)
    {
      input_sub=pixels;
      pixels+=sub_extent;
      for (k=0; k < (ssize_t) number_guides; k++)
      {
        guide_sub[k]=input_sub;
        if (load_guide != MagickFalse)
          {
            guide_sub[k]=pixels;
            pixels+=sub_extent;
          }
      }
    }
  for (k=0; k < (ssize_t) number_guides; k++)
  {
    mean_guide[k]=pixels;
    pixels+=sub_extent;
    product[k]=pixels;
    pixels+=sub_extent;
  }
  for (k=0; k < (ssize_t) (number_guides == 1 ? 1 : 6); k++)
  {
    statistics[k]=pixels;
    pixels+=sub_extent;
  }
  mean_input=pixels;
  pixels+=sub_extent;
  buffer=pixels;
  /*
    Bilinear upsampling positions: block centers of the subsampled grid.
  */
  for (i=0; i < (ssize_t) columns; i++)
  {
    double
      sample;

    offset_x[i]=i;
    weight_x[i]=0.0;
    if (factor == 1)
      continue;
    sample=((double) i-0.5*((double) factor-1.0))/(double) factor;
    sample=MagickMax(MagickMin(sample,(double) sub_columns-1.0),0.0);
    offset_x[i]=(ssize_t) floor(sample);
    weight_x[i]=sample-(double) offset_x[i];
  }
  /*
    Shared guide (gray or color mode): import once, compute its statistics.
  */
  status=MagickTrue;
  if (mode != ChannelGuidedFilterMode)
    {
      if (mode == GrayGuidedFilterMode)
        status=GuidedImportPlane(guide,UndefinedPixelChannel,
          IntensityGuidedPlane,guide_planes[0],exception);
      else
        {
          status=GuidedImportPlane(guide,RedPixelChannel,ChannelGuidedPlane,
            guide_planes[0],exception);
          if (status != MagickFalse)
            status=GuidedImportPlane(guide,GreenPixelChannel,
              ChannelGuidedPlane,guide_planes[1],exception);
          if (status != MagickFalse)
            status=GuidedImportPlane(guide,BluePixelChannel,
              ChannelGuidedPlane,guide_planes[2],exception);
        }
      if ((status != MagickFalse) && (factor > 1))
        for (k=0; k < (ssize_t) number_guides; k++)
          GuidedDownsample(image,guide_planes[k],columns,rows,factor,
            guide_sub[k],sub_columns,sub_rows);
      if (status != MagickFalse)
        GuidedGuideStatistics(image,guide_sub,number_guides,mean_guide,
          statistics,buffer,sub_columns,sub_rows,sub_radius,regularization);
    }
  /*
    Count the channels to filter, for the progress monitor.  Blended
    channels are normalized by the filtered alpha, so alpha is filtered even
    when it is not itself updated.
  */
  normalize=MagickFalse;
  number_passes=0;
  for (i=0; i < (ssize_t) GetPixelChannels(image); i++)
  {
    PixelChannel
      channel;

    PixelTrait
      filter_traits,
      traits;

    channel=GetPixelChannelChannel(image,i);
    traits=GetPixelChannelTraits(image,channel);
    filter_traits=GetPixelChannelTraits(filter_image,channel);
    if ((traits == UndefinedPixelTrait) ||
        (filter_traits == UndefinedPixelTrait) ||
        ((filter_traits & CopyPixelTrait) != 0))
      continue;
    number_passes++;
    if ((blend != MagickFalse) && (channel != AlphaPixelChannel) &&
        ((traits & BlendPixelTrait) != 0))
      normalize=MagickTrue;
  }
  if ((normalize != MagickFalse) &&
      ((GetPixelChannelTraits(filter_image,AlphaPixelChannel) &
        CopyPixelTrait) != 0))
    number_passes++;
  /*
    Guided filter each channel; alpha first so the blended channels can be
    un-premultiplied by the filtered alpha.
  */
  progress=0;
  for (pass=0; pass < 2; pass++)
  {
    for (i=0; i < (ssize_t) GetPixelChannels(image); i++)
    {
      MagickBooleanType
        premultiply,
        update;

      PixelChannel
        channel;

      PixelTrait
        filter_traits,
        traits;

      ssize_t
        y;

      if (status == MagickFalse)
        break;
      channel=GetPixelChannelChannel(image,i);
      if ((pass == 0) != (channel == AlphaPixelChannel))
        continue;
      traits=GetPixelChannelTraits(image,channel);
      filter_traits=GetPixelChannelTraits(filter_image,channel);
      if ((traits == UndefinedPixelTrait) ||
          (filter_traits == UndefinedPixelTrait))
        continue;
      update=(filter_traits & CopyPixelTrait) == 0 ? MagickTrue : MagickFalse;
      if ((update == MagickFalse) && ((channel != AlphaPixelChannel) ||
          (normalize == MagickFalse)))
        continue;
      premultiply=((blend != MagickFalse) && (channel != AlphaPixelChannel) &&
        ((traits & BlendPixelTrait) != 0)) ? MagickTrue : MagickFalse;
      status=GuidedImportPlane(image,channel,premultiply != MagickFalse ?
        PremultipliedGuidedPlane : ChannelGuidedPlane,input_plane,exception);
      if (status == MagickFalse)
        break;
      if (factor > 1)
        GuidedDownsample(image,input_plane,columns,rows,factor,input_sub,
          sub_columns,sub_rows);
      if (mode == ChannelGuidedFilterMode)
        {
          if (load_guide != MagickFalse)
            {
              status=GuidedImportPlane(guide,channel,
                GetPixelChannelTraits(guide,channel) != UndefinedPixelTrait ?
                ChannelGuidedPlane : IntensityGuidedPlane,guide_planes[0],
                exception);
              if (status == MagickFalse)
                break;
              if (factor > 1)
                GuidedDownsample(image,guide_planes[0],columns,rows,factor,
                  guide_sub[0],sub_columns,sub_rows);
            }
          GuidedGuideStatistics(image,guide_sub,1,mean_guide,statistics,
            buffer,sub_columns,sub_rows,sub_radius,regularization);
        }
      GuidedCoefficients(image,guide_sub,number_guides,mean_guide,statistics,
        input_sub,mean_input,product,buffer,sub_columns,sub_rows,sub_radius);
      /*
        q = mean(a) . I + mean(b), upsampled when subsampling.
      */
      filter_view=AcquireAuthenticCacheView(filter_image,exception);
#if defined(MAGICKCORE_OPENMP_SUPPORT)
      #pragma omp parallel for schedule(static) shared(status) \
        magick_number_threads(image,filter_image,rows,1)
#endif
      for (y=0; y < (ssize_t) rows; y++)
      {
        double
          weight_y;

        Quantum
          *magick_restrict q;

        ssize_t
          offset_y[2],
          x;

        if (status == MagickFalse)
          continue;
        q=GetCacheViewAuthenticPixels(filter_view,0,y,columns,1,exception);
        if (q == (Quantum *) NULL)
          {
            status=MagickFalse;
            continue;
          }
        offset_y[0]=y;
        offset_y[1]=y;
        weight_y=0.0;
        if (factor > 1)
          {
            double
              sample;

            sample=((double) y-0.5*((double) factor-1.0))/(double) factor;
            sample=MagickMax(MagickMin(sample,(double) sub_rows-1.0),0.0);
            offset_y[0]=(ssize_t) floor(sample);
            offset_y[1]=MagickMin(offset_y[0]+1,(ssize_t) sub_rows-1);
            weight_y=sample-(double) offset_y[0];
          }
        for (x=0; x < (ssize_t) columns; x++)
        {
          double
            value;

          ssize_t
            j,
            n;

          j=y*(ssize_t) columns+x;
          if (factor == 1)
            {
              value=mean_input[j];
              for (n=0; n < (ssize_t) number_guides; n++)
                value+=product[n][j]*guide_planes[n][j];
            }
          else
            {
              ssize_t
                offsets[4],
                x1;

              x1=MagickMin(offset_x[x]+1,(ssize_t) sub_columns-1);
              offsets[0]=offset_y[0]*(ssize_t) sub_columns+offset_x[x];
              offsets[1]=offset_y[0]*(ssize_t) sub_columns+x1;
              offsets[2]=offset_y[1]*(ssize_t) sub_columns+offset_x[x];
              offsets[3]=offset_y[1]*(ssize_t) sub_columns+x1;
              value=GuidedBilinear(mean_input,offsets,weight_x[x],weight_y);
              for (n=0; n < (ssize_t) number_guides; n++)
                value+=GuidedBilinear(product[n],offsets,weight_x[x],
                  weight_y)*guide_planes[n][j];
            }
          if ((channel == AlphaPixelChannel) &&
              (alpha_plane != (double *) NULL))
            {
              alpha_plane[j]=MagickMax(MagickMin(value,1.0),0.0);
              if (update == MagickFalse)
                {
                  q+=(ptrdiff_t) GetPixelChannels(filter_image);
                  continue;
                }
            }
          else
            if (premultiply != MagickFalse)
              {
                if (alpha_plane[j] > MagickEpsilon)
                  value/=alpha_plane[j];
                else
                  value=QuantumScale*(double) GetPixelChannel(filter_image,
                    channel,q);
              }
          SetPixelChannel(filter_image,channel,ClampToQuantum((double)
            QuantumRange*value),q);
          q+=(ptrdiff_t) GetPixelChannels(filter_image);
        }
        if (SyncCacheViewAuthenticPixels(filter_view,exception) == MagickFalse)
          status=MagickFalse;
      }
      filter_view=DestroyCacheView(filter_view);
      if (image->progress_monitor != (MagickProgressMonitor) NULL)
        {
          MagickBooleanType
            proceed;

          progress++;
          proceed=SetImageProgress(image,GuidedFilterImageTag,progress,
            number_passes);
          if (proceed == MagickFalse)
            status=MagickFalse;
        }
    }
  }
  weight_x=(double *) RelinquishMagickMemory(weight_x);
  offset_x=(ssize_t *) RelinquishMagickMemory(offset_x);
  memory_info=RelinquishVirtualMemory(memory_info);
  if (status == MagickFalse)
    filter_image=DestroyImage(filter_image);
  return(filter_image);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%     K u w a h a r a I m a g e                                               %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  KuwaharaImage() is an edge preserving noise reduction filter.
%
%  The format of the KuwaharaImage method is:
%
%      Image *KuwaharaImage(const Image *image,const double radius,
%        const double sigma,ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image: the image.
%
%    o radius: the square window radius.
%
%    o sigma: the standard deviation of the Gaussian, in pixels.
%
%    o exception: return any errors or warnings in this structure.
%
*/

MagickExport Image *KuwaharaImage(const Image *image,const double radius,
  const double sigma,ExceptionInfo *exception)
{
#define KuwaharaImageTag  "Kuwahara/Image"

  CacheView
    *image_view,
    *kuwahara_view;

  double
    **sums,
    tolerance,
    *variances;

  Image
    *gaussian_image,
    *kuwahara_image;

  MagickBooleanType
    status;

  MagickOffsetType
    progress;

  MagickSizeType
    span;

  MemoryInfo
    *variance_info;

  size_t
    extent,
    number_threads,
    stride,
    width;

  ssize_t
    offset,
    y;

  /*
    Initialize Kuwahara image attributes.
  */
  assert(image != (Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
  width=CastDoubleToSizeT(radius);
  if (width >= (MAGICK_SIZE_MAX/8))
    ThrowImageException(OptionError,"InvalidArgument");
  width++;
  offset=(ssize_t) width-1;
  stride=image->columns+width-1;
  if (HeapOverflowSanityCheckGetSize(stride,image->rows+width-1,&extent) !=
      MagickFalse)
    ThrowImageException(ResourceLimitError,"MemoryAllocationFailed");
  gaussian_image=BlurImage(image,radius,sigma,exception);
  if (gaussian_image == (Image *) NULL)
    return((Image *) NULL);
  kuwahara_image=CloneImage(image,0,0,MagickTrue,exception);
  if (kuwahara_image == (Image *) NULL)
    {
      gaussian_image=DestroyImage(gaussian_image);
      return((Image *) NULL);
    }
  if (SetImageStorageClass(kuwahara_image,DirectClass,exception) == MagickFalse)
    {
      gaussian_image=DestroyImage(gaussian_image);
      kuwahara_image=DestroyImage(kuwahara_image);
      return((Image *) NULL);
    }
  number_threads=GetMagickThreadSlotCount(sizeof(*sums));
  sums=AcquireEffectTLS(number_threads,stride+(size_t) offset,2);
  variance_info=AcquireVirtualMemory(extent,sizeof(*variances));
  if ((sums == (double **) NULL) || (variance_info == (MemoryInfo *) NULL))
    {
      if (variance_info != (MemoryInfo *) NULL)
        variance_info=RelinquishVirtualMemory(variance_info);
      if (sums != (double **) NULL)
        sums=DestroyEffectTLS(number_threads,sums);
      gaussian_image=DestroyImage(gaussian_image);
      kuwahara_image=DestroyImage(kuwahara_image);
      ThrowImageException(ResourceLimitError,"MemoryAllocationFailed");
    }
  variances=(double *) GetVirtualMemoryBlob(variance_info);
  /*
    Every quadrant is a width x width window that four pixels share.  Compute
    the luma variance of each window once, from sums of its columns.
  */
  status=MagickTrue;
  progress=0;
  span=(MagickSizeType) (2*image->rows+width-1);
  image_view=AcquireVirtualCacheView(gaussian_image,exception);
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  #pragma omp parallel for schedule(static) shared(progress,status) \
    magick_number_threads_capped(image,gaussian_image,image->rows+width-1,1, \
      number_threads)
#endif
  for (y=0; y < (ssize_t) (image->rows+width-1); y++)
  {
    const int
      id = GetOpenMPThreadId();

    const Quantum
      *magick_restrict p;

    double
      *magick_restrict q,
      *magick_restrict square,
      *magick_restrict sum;

    ssize_t
      n,
      v,
      x;

    if (status == MagickFalse)
      continue;
    p=GetCacheViewVirtualPixels(image_view,-offset,y-offset,stride+(size_t)
      offset,width,exception);
    if (p == (const Quantum *) NULL)
      {
        status=MagickFalse;
        continue;
      }
    sum=sums[id];
    square=sum+stride+offset;
    (void) memset(sum,0,2*(stride+(size_t) offset)*sizeof(*sum));
    for (v=0; v < (ssize_t) width; v++)
      for (x=0; x < ((ssize_t) stride+offset); x++)
      {
        double
          luma;

        /*
          Center luma about zero to retain precision.
        */
        luma=(double) GetPixelLuma(gaussian_image,p)-(double) QuantumRange/2.0;
        sum[x]+=luma;
        square[x]+=luma*luma;
        p+=(ptrdiff_t) GetPixelChannels(gaussian_image);
      }
    q=variances+y*(ssize_t) stride;
    for (x=0; x < (ssize_t) stride; x++)
    {
      double
        mean,
        variance;

      mean=0.0;
      variance=0.0;
      for (n=x; n < (x+(ssize_t) width); n++)
      {
        mean+=sum[n];
        variance+=square[n];
      }
      q[x]=variance-mean*mean/((double) width*width);
    }
    if (image->progress_monitor != (MagickProgressMonitor) NULL)
      {
        MagickBooleanType
          proceed;

#if defined(MAGICKCORE_OPENMP_SUPPORT)
        #pragma omp atomic
#endif
        progress++;
        proceed=SetImageProgress(image,KuwaharaImageTag,progress,span);
        if (proceed == MagickFalse)
          status=MagickFalse;
      }
  }
  sums=DestroyEffectTLS(number_threads,sums);
  /*
    Edge preserving noise reduction filter.
  */
  tolerance=1.0e-12*(double) QuantumRange*(double) QuantumRange*(double) width*
    (double) width;  /* roundoff must not decide between equal variances */
  kuwahara_view=AcquireAuthenticCacheView(kuwahara_image,exception);
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  #pragma omp parallel for schedule(static) shared(progress,status) \
    magick_number_threads(image,kuwahara_image,gaussian_image->rows,1)
#endif
  for (y=0; y < (ssize_t) gaussian_image->rows; y++)
  {
    const double
      *magick_restrict variance;

    Quantum
      *magick_restrict q;

    ssize_t
      x;

    if (status == MagickFalse)
      continue;
    q=QueueCacheViewAuthenticPixels(kuwahara_view,0,y,kuwahara_image->columns,1,
      exception);
    if (q == (Quantum *) NULL)
      {
        status=MagickFalse;
        continue;
      }
    variance=variances+y*(ssize_t) stride;
    for (x=0; x < (ssize_t) gaussian_image->columns; x++)
    {
      double
        min_variance;

      ssize_t
        i,
        target;

      /*
        Quadrants: upper left, upper right, lower left, and lower right.
      */
      target=0;
      min_variance=variance[x];
      for (i=1; i < 4; i++)
      {
        double
          quadrant_variance;

        quadrant_variance=variance[x+(i & 0x01)*offset+(i >> 1)*offset*
          (ssize_t) stride];
        if (quadrant_variance < (min_variance-tolerance))
          {
            min_variance=quadrant_variance;
            target=i;
          }
      }
      if (InterpolatePixelChannels(gaussian_image,image_view,kuwahara_image,
          UndefinedInterpolatePixel,(double) x+((target & 0x01) != 0 ? 0.5 :
          -0.5)*(double) offset,(double) y+((target >> 1) != 0 ? 0.5 : -0.5)*
          (double) offset,q,exception) == MagickFalse)
        {
          status=MagickFalse;
          break;
        }
      q+=(ptrdiff_t) GetPixelChannels(kuwahara_image);
    }
    if (SyncCacheViewAuthenticPixels(kuwahara_view,exception) == MagickFalse)
      status=MagickFalse;
    if (image->progress_monitor != (MagickProgressMonitor) NULL)
      {
        MagickBooleanType
          proceed;

#if defined(MAGICKCORE_OPENMP_SUPPORT)
        #pragma omp atomic
#endif
        progress++;
        proceed=SetImageProgress(image,KuwaharaImageTag,progress,span);
        if (proceed == MagickFalse)
          status=MagickFalse;
      }
  }
  kuwahara_view=DestroyCacheView(kuwahara_view);
  image_view=DestroyCacheView(image_view);
  variance_info=RelinquishVirtualMemory(variance_info);
  gaussian_image=DestroyImage(gaussian_image);
  if (status == MagickFalse)
    kuwahara_image=DestroyImage(kuwahara_image);
  return(kuwahara_image);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%     L o c a l C o n t r a s t I m a g e                                     %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  LocalContrastImage() attempts to increase the appearance of large-scale
%  light-dark transitions. Local contrast enhancement works similarly to
%  sharpening with an unsharp mask, however the mask is instead created using
%  an image with a greater blur distance.
%
%  The format of the LocalContrastImage method is:
%
%      Image *LocalContrastImage(const Image *image, const double radius,
%        const double strength,ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image: the image.
%
%    o radius: the radius of the Gaussian blur, in percentage with 100%
%      resulting in a blur radius of 20% of largest dimension.
%
%    o strength: the strength of the blur mask in percentage.
%
%    o exception: return any errors or warnings in this structure.
%
*/

static void TriangleBlurScanline(const ssize_t length,const ssize_t width,
  float *magick_restrict pixels)
{
  double
    leading,
    sum,
    total_weight,
    trailing;

  MagickBooleanType
    restart;

  ssize_t
    i,
    x;

  /*
    Blur in place with the weights 1,2,...,width+1,...,2,1: pixels holds
    length+2*width samples, the blurred ones replace the first length.  From
    one pixel to the next the weighted sum gains the leading samples and loses
    the trailing ones, so the cost is independent of the width.
  */
  total_weight=((double) width+1.0)*((double) width+1.0);
  leading=0.0;
  trailing=0.0;
  sum=0.0;
  restart=MagickTrue;
  for (x=0; x < length; x++)
  {
    double
      blur;

    if (restart != MagickFalse)
      {
        leading=0.0;
        trailing=0.0;
        sum=0.0;
        for (i=0; i <= width; i++)
        {
          trailing+=(double) pixels[x+i];
          sum+=((double) i+1.0)*(double) pixels[x+i];
        }
        for ( ; i <= (2*width); i++)
        {
          leading+=(double) pixels[x+i];
          sum+=(2.0*(double) width+1.0-(double) i)*(double) pixels[x+i];
        }
      }
    blur=sum/total_weight;
    if ((x+1) < length)
      {
        leading+=(double) pixels[x+2*width+1];
        sum+=leading-trailing;
        trailing+=(double) pixels[x+width+1]-(double) pixels[x];
        leading-=(double) pixels[x+width+1];
      }
    /*
      An infinite or undefined sample (HDRI) must not outlast its window.
    */
    restart=IsNaN(sum-sum) != 0 ? MagickTrue : MagickFalse;
    pixels[x]=(float) blur;
  }
}

MagickExport Image *LocalContrastImage(const Image *image,const double radius,
  const double strength,ExceptionInfo *exception)
{
  size_t
    number_threads;

#if !defined(LocalContrastBlock)
#define LocalContrastBlock  32
#endif
#define LocalContrastImageTag  "LocalContrast/Image"

  CacheView
    *image_view,
    *contrast_view;

  float
    *interImage,
    *scanline;

  Image
    *contrast_image;

  MagickBooleanType
    status;

  MemoryInfo
    *scanline_info,
    *interImage_info;

  ssize_t
    scanLineSize,
    width;

  /*
    Initialize contrast image attributes.
  */
  assert(image != (const Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
#if defined(MAGICKCORE_OPENCL_SUPPORT)
  contrast_image=AccelerateLocalContrastImage(image,radius,strength,exception);
  if (contrast_image != (Image *) NULL)
    return(contrast_image);
#endif
  contrast_image=CloneImage(image,0,0,MagickTrue,exception);
  if (contrast_image == (Image *) NULL)
    return((Image *) NULL);
  if (SetImageStorageClass(contrast_image,DirectClass,exception) == MagickFalse)
    {
      contrast_image=DestroyImage(contrast_image);
      return((Image *) NULL);
    }
  number_threads=GetMagickThreadSlotCount(sizeof(*scanline));
  scanLineSize=(ssize_t) MagickMax(image->columns,image->rows);
  width=CastDoubleToSsizeT((double) scanLineSize*0.002*fabs(radius));
  if ((width >= ((MAGICK_SSIZE_MAX-scanLineSize)/2)) ||
      (HeapOverflowSanityCheck(number_threads*LocalContrastBlock,(size_t)
       (scanLineSize+2*width)) != MagickFalse) ||
      (HeapOverflowSanityCheck(image->rows,image->columns+(size_t) (2*width)) !=
       MagickFalse))
    {
      contrast_image=DestroyImage(contrast_image);
      ThrowImageException(ImageError,"WidthOrHeightExceedsLimit");
    }
  image_view=AcquireVirtualCacheView(image,exception);
  contrast_view=AcquireAuthenticCacheView(contrast_image,exception);
  scanLineSize+=(2*width);
  scanline_info=AcquireVirtualMemory(number_threads*LocalContrastBlock*
    (size_t) scanLineSize,sizeof(*scanline));
  if (scanline_info == (MemoryInfo *) NULL)
    {
      contrast_view=DestroyCacheView(contrast_view);
      image_view=DestroyCacheView(image_view);
      contrast_image=DestroyImage(contrast_image);
      ThrowImageException(ResourceLimitError,"MemoryAllocationFailed");
    }
  scanline=(float *) GetVirtualMemoryBlob(scanline_info);
  /*
    Create intermediate buffer.
  */
  interImage_info=AcquireVirtualMemory(image->rows*(image->columns+(size_t)
    (2*width)),sizeof(*interImage));
  if (interImage_info == (MemoryInfo *) NULL)
    {
      scanline_info=RelinquishVirtualMemory(scanline_info);
      contrast_view=DestroyCacheView(contrast_view);
      image_view=DestroyCacheView(image_view);
      contrast_image=DestroyImage(contrast_image);
      ThrowImageException(ResourceLimitError,"MemoryAllocationFailed");
    }
  interImage=(float *) GetVirtualMemoryBlob(interImage_info);
  /*
    Vertical pass.  Transfer a block of adjacent columns at a time: a single
    column touches a cache line per pixel.
  */
  status=MagickTrue;
  {
    ssize_t
      x;

#if defined(MAGICKCORE_OPENMP_SUPPORT)
#pragma omp parallel for schedule(static) \
    magick_number_threads_capped(image,image,image->columns,1,number_threads)
#endif
    for (x=0; x < (ssize_t) image->columns; x+=LocalContrastBlock)
    {
      const int
        id = GetOpenMPThreadId();

      const Quantum
        *magick_restrict p;

      const ssize_t
        block = MagickMin(LocalContrastBlock,(ssize_t) image->columns-x);

      float
        *out,
        *pixels;

      ssize_t
        i,
        y;

      if (status == MagickFalse)
        continue;
      pixels=scanline;
      pixels+=id*LocalContrastBlock*scanLineSize;
      p=GetCacheViewVirtualPixels(image_view,x,-(ssize_t) width,(size_t) block,
        image->rows+(size_t) (2*width),exception);
      if (p == (const Quantum *) NULL)
        {
          status=MagickFalse;
          continue;
        }
      for (y=0; y < (ssize_t) image->rows+(2*width); y++)
        for (i=0; i < block; i++)
        {
          pixels[i*scanLineSize+y]=(float) GetPixelLuma(image,p);
          p+=(ptrdiff_t) image->number_channels;
        }
      for (i=0; i < block; i++)
        TriangleBlurScanline((ssize_t) image->rows,width,pixels+i*scanLineSize);
      out=interImage+x+width;
      for (y=0; y < (ssize_t) image->rows; y++)
      {
        for (i=0; i < block; i++)
        {
          const ssize_t
            u = x+i;

          /* write to output */
          out[i]=pixels[i*scanLineSize+y];
          /* mirror into padding */
          if ((u <= width) && (u != 0))
            out[i-(u*2)]=out[i];
          if ((u > (ssize_t) image->columns-width-2) &&
              (u != (ssize_t) image->columns-1))
            out[i+(((ssize_t) image->columns-u-1)*2)]=out[i];
        }
        out+=image->columns+(size_t) (width*2);
      }
    }
  }
  /*
    Horizontal pass.
  */
  {
    ssize_t
      y;

#if defined(MAGICKCORE_OPENMP_SUPPORT)
#pragma omp parallel for schedule(static) \
    magick_number_threads_capped(image,image,image->rows,1,number_threads)
#endif
    for (y=0; y < (ssize_t) image->rows; y++)
    {
      const int
        id = GetOpenMPThreadId();

      const Quantum
        *magick_restrict p;

      float
        *pixels;

      Quantum
        *magick_restrict q;

      ssize_t
        i,
        x;

      if (status == MagickFalse)
        continue;
      pixels=scanline;
      pixels+=id*scanLineSize;
      p=GetCacheViewVirtualPixels(image_view,0,y,image->columns,1,exception);
      q=GetCacheViewAuthenticPixels(contrast_view,0,y,image->columns,1,
        exception);
      if ((p == (const Quantum *) NULL) || (q == (Quantum *) NULL))
        {
          status=MagickFalse;
          continue;
        }
      memcpy(pixels,interImage+((size_t) y*(image->columns+(size_t) (2*width))),
        (image->columns+(size_t) (2*width))*sizeof(float));
      /*
        The vertical pass mirrors at most columns-1 pixels into the padding;
        keep reflecting when the padding is wider than that.
      */
      for (i=(ssize_t) image->columns; i <= width; i++)
      {
        ssize_t
          offset = 0;

        if (image->columns > 1)
          {
            offset=i % (2*((ssize_t) image->columns-1));
            if (offset >= (ssize_t) image->columns)
              offset=2*((ssize_t) image->columns-1)-offset;
          }
        pixels[width-i]=pixels[width+offset];
        pixels[width+(ssize_t) image->columns-1+i]=
          pixels[width+(ssize_t) image->columns-1-offset];
      }
      TriangleBlurScanline((ssize_t) image->columns,width,pixels);
      for (x=0; x < (ssize_t) image->columns; x++)
      {
        double
          mult,
          srcVal;

        PixelTrait
          traits;

        /*
          Apply and write.
        */
        srcVal=(float) GetPixelLuma(image,p);
        mult=(srcVal-(double) pixels[x])*(strength/100.0);
        mult=(srcVal+mult)/srcVal;
        traits=GetPixelChannelTraits(image,RedPixelChannel);
        if ((traits & UpdatePixelTrait) != 0)
          SetPixelRed(contrast_image,ClampToQuantum((MagickRealType)
            GetPixelRed(image,p)*mult),q);
        traits=GetPixelChannelTraits(image,GreenPixelChannel);
        if ((traits & UpdatePixelTrait) != 0)
          SetPixelGreen(contrast_image,ClampToQuantum((MagickRealType)
            GetPixelGreen(image,p)*mult),q);
        traits=GetPixelChannelTraits(image,BluePixelChannel);
        if ((traits & UpdatePixelTrait) != 0)
          SetPixelBlue(contrast_image,ClampToQuantum((MagickRealType)
            GetPixelBlue(image,p)*mult),q);
        p+=(ptrdiff_t) image->number_channels;
        q+=(ptrdiff_t) contrast_image->number_channels;
      }
      if (SyncCacheViewAuthenticPixels(contrast_view,exception) == MagickFalse)
        status=MagickFalse;
    }
  }
  scanline_info=RelinquishVirtualMemory(scanline_info);
  interImage_info=RelinquishVirtualMemory(interImage_info);
  contrast_view=DestroyCacheView(contrast_view);
  image_view=DestroyCacheView(image_view);
  if (status == MagickFalse)
    contrast_image=DestroyImage(contrast_image);
  return(contrast_image);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%     M o t i o n B l u r I m a g e                                           %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  MotionBlurImage() simulates motion blur.  We convolve the image with a
%  Gaussian operator of the given radius and standard deviation (sigma).
%  For reasonable results, radius should be larger than sigma.  Use a
%  radius of 0 and MotionBlurImage() selects a suitable radius for you.
%  Angle gives the angle of the blurring motion.
%
%  Andrew Protano contributed this effect.
%
%  The format of the MotionBlurImage method is:
%
%    Image *MotionBlurImage(const Image *image,const double radius,
%      const double sigma,const double angle,ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image: the image.
%
%    o radius: the radius of the Gaussian, in pixels, not counting
%      the center pixel.
%
%    o sigma: the standard deviation of the Gaussian, in pixels.
%
%    o angle: Apply the effect along this angle.
%
%    o exception: return any errors or warnings in this structure.
%
*/

static MagickRealType *GetMotionBlurKernel(const size_t width,
  const double sigma)
{
  MagickRealType
    *kernel,
    normalize;

  ssize_t
    i;

  /*
   Generate a 1-D convolution kernel.
  */
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"...");
  kernel=(MagickRealType *) MagickAssumeAligned(AcquireAlignedMemory((size_t)
    width,sizeof(*kernel)));
  if (kernel == (MagickRealType *) NULL)
    return(kernel);
  normalize=0.0;
  for (i=0; i < (ssize_t) width; i++)
  {
    kernel[i]=(MagickRealType) (exp((-((double) i*i)/(double) (2.0*MagickSigma*
      MagickSigma)))/(MagickSQ2PI*MagickSigma));
    normalize+=kernel[i];
  }
  for (i=0; i < (ssize_t) width; i++)
    kernel[i]/=normalize;
  return(kernel);
}

MagickExport Image *MotionBlurImage(const Image *image,const double radius,
  const double sigma,const double angle,ExceptionInfo *exception)
{
#define BlurImageTag  "Blur/Image"

  CacheView
    *blur_view,
    *image_view,
    *motion_view;

  double
    **sums;

  EffectAction
    actions[MaxPixelChannels];

  Image
    *blur_image;

  MagickBooleanType
    status;

  MagickOffsetType
    progress;

  MagickRealType
    *kernel;

  OffsetInfo
    *offset;

  PointInfo
    point;

  size_t
    number_threads,
    width;

  ssize_t
    w,
    y;

  assert(image != (Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
  width=GetOptimalKernelWidth1D(radius,sigma);
  kernel=GetMotionBlurKernel(width,sigma);
  if (kernel == (MagickRealType *) NULL)
    ThrowImageException(ResourceLimitError,"MemoryAllocationFailed");
  offset=(OffsetInfo *) AcquireQuantumMemory(width,sizeof(*offset));
  if (offset == (OffsetInfo *) NULL)
    {
      kernel=(MagickRealType *) RelinquishAlignedMemory(kernel);
      ThrowImageException(ResourceLimitError,"MemoryAllocationFailed");
    }
  point.x=(double) width*sin(DegreesToRadians(angle));
  point.y=(double) width*cos(DegreesToRadians(angle));
  for (w=0; w < (ssize_t) width; w++)
  {
    offset[w].x=CastDoubleToSsizeT(ceil((double) (w*point.y)/
      hypot(point.x,point.y)-0.5));
    offset[w].y=CastDoubleToSsizeT(ceil((double) (w*point.x)/
      hypot(point.x,point.y)-0.5));
  }
  /*
    Motion blur image.
  */
#if defined(MAGICKCORE_OPENCL_SUPPORT)
  blur_image=AccelerateMotionBlurImage(image,kernel,width,offset,exception);
  if (blur_image != (Image *) NULL)
    {
      kernel=(MagickRealType *) RelinquishAlignedMemory(kernel);
      offset=(OffsetInfo *) RelinquishMagickMemory(offset);
      return(blur_image);
    }
#endif
  blur_image=CloneImage(image,0,0,MagickTrue,exception);
  if (blur_image == (Image *) NULL)
    {
      kernel=(MagickRealType *) RelinquishAlignedMemory(kernel);
      offset=(OffsetInfo *) RelinquishMagickMemory(offset);
      return((Image *) NULL);
    }
  if (SetImageStorageClass(blur_image,DirectClass,exception) == MagickFalse)
    {
      kernel=(MagickRealType *) RelinquishAlignedMemory(kernel);
      offset=(OffsetInfo *) RelinquishMagickMemory(offset);
      blur_image=DestroyImage(blur_image);
      return((Image *) NULL);
    }
  number_threads=GetMagickThreadSlotCount(sizeof(*sums));
  sums=AcquireEffectTLS(number_threads,image->columns,GetPixelChannels(image)+
    1);
  if (sums == (double **) NULL)
    {
      kernel=(MagickRealType *) RelinquishAlignedMemory(kernel);
      offset=(OffsetInfo *) RelinquishMagickMemory(offset);
      blur_image=DestroyImage(blur_image);
      ThrowImageException(ResourceLimitError,"MemoryAllocationFailed");
    }
  GetEffectActions(image,blur_image,actions);
  status=MagickTrue;
  progress=0;
  image_view=AcquireVirtualCacheView(image,exception);
  motion_view=AcquireVirtualCacheView(image,exception);
  blur_view=AcquireAuthenticCacheView(blur_image,exception);
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  #pragma omp parallel for schedule(static) shared(progress,status) \
    magick_number_threads_capped(image,blur_image,image->rows,1,number_threads)
#endif
  for (y=0; y < (ssize_t) image->rows; y++)
  {
    const int
      id = GetOpenMPThreadId();

    const Quantum
      *magick_restrict p;

    double
      *magick_restrict gamma,
      *magick_restrict pixels;

    Quantum
      *magick_restrict q;

    size_t
      channels;

    ssize_t
      j,
      x;

    if (status == MagickFalse)
      continue;
    q=QueueCacheViewAuthenticPixels(blur_view,0,y,blur_image->columns,1,
      exception);
    if (q == (Quantum *) NULL)
      {
        status=MagickFalse;
        continue;
      }
    /*
      Accumulate the row, displaced along the direction of motion.
    */
    channels=GetPixelChannels(image);
    pixels=sums[id];
    gamma=pixels+image->columns*channels;
    (void) memset(pixels,0,image->columns*(channels+1)*sizeof(*pixels));
    for (j=0; j < (ssize_t) width; j++)
    {
      const Quantum
        *magick_restrict r;

      r=GetCacheViewVirtualPixels(motion_view,offset[j].x,y+offset[j].y,
        image->columns,1,exception);
      if (r == (const Quantum *) NULL)
        {
          status=MagickFalse;
          break;
        }
      for (x=0; x < (ssize_t) image->columns; x++)
      {
        double
          alpha;

        alpha=(double) kernel[j]*QuantumScale*(double) GetPixelAlpha(image,r);
        WeightEffectPixel(actions,channels,r,(double) kernel[j],alpha,pixels+x*
          (ssize_t) channels);
        gamma[x]+=alpha;
        r+=(ptrdiff_t) channels;
      }
    }
    p=GetCacheViewVirtualPixels(image_view,0,y,image->columns,1,exception);
    if ((status == MagickFalse) || (p == (const Quantum *) NULL))
      {
        status=MagickFalse;
        continue;
      }
    for (x=0; x < (ssize_t) image->columns; x++)
    {
      SetEffectPixel(image,blur_image,actions,p,pixels+x*(ssize_t) channels,1.0,
        gamma[x],q);
      p+=(ptrdiff_t) channels;
      q+=(ptrdiff_t) GetPixelChannels(blur_image);
    }
    if (SyncCacheViewAuthenticPixels(blur_view,exception) == MagickFalse)
      status=MagickFalse;
    if (image->progress_monitor != (MagickProgressMonitor) NULL)
      {
        MagickBooleanType
          proceed;

#if defined(MAGICKCORE_OPENMP_SUPPORT)
        #pragma omp atomic
#endif
        progress++;
        proceed=SetImageProgress(image,BlurImageTag,progress,image->rows);
        if (proceed == MagickFalse)
          status=MagickFalse;
      }
  }
  blur_view=DestroyCacheView(blur_view);
  motion_view=DestroyCacheView(motion_view);
  image_view=DestroyCacheView(image_view);
  sums=DestroyEffectTLS(number_threads,sums);
  kernel=(MagickRealType *) RelinquishAlignedMemory(kernel);
  offset=(OffsetInfo *) RelinquishMagickMemory(offset);
  if (status == MagickFalse)
    blur_image=DestroyImage(blur_image);
  return(blur_image);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%     P r e v i e w I m a g e                                                 %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  PreviewImage() tiles 9 thumbnails of the specified image with an image
%  processing operation applied with varying parameters.  This may be helpful
%  pin-pointing an appropriate parameter for a particular image processing
%  operation.
%
%  The format of the PreviewImages method is:
%
%      Image *PreviewImages(const Image *image,const PreviewType preview,
%        ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image: the image.
%
%    o preview: the image processing operation.
%
%    o exception: return any errors or warnings in this structure.
%
*/
MagickExport Image *PreviewImage(const Image *image,const PreviewType preview,
  ExceptionInfo *exception)
{
#define NumberTiles  9
#define PreviewImageTag  "Preview/Image"
#define DefaultPreviewGeometry  "204x204+10+10"

  char
    factor[MagickPathExtent],
    label[MagickPathExtent];

  double
    degrees,
    gamma,
    percentage,
    radius,
    sigma,
    threshold;

  Image
    *images,
    *montage_image,
    *preview_image,
    *thumbnail;

  ImageInfo
    *preview_info;

  MagickBooleanType
    proceed;

  MontageInfo
    *montage_info;

  QuantizeInfo
    quantize_info;

  RectangleInfo
    geometry;

  size_t
    colors;

  ssize_t
    i,
    x = 0,
    y = 0;

  /*
    Open output image file.
  */
  assert(image != (Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
  colors=2;
  degrees=0.0;
  gamma=(-0.2f);
  preview_info=AcquireImageInfo();
  SetGeometry(image,&geometry);
  (void) ParseMetaGeometry(DefaultPreviewGeometry,&geometry.x,&geometry.y,
    &geometry.width,&geometry.height);
  images=NewImageList();
  percentage=12.5;
  GetQuantizeInfo(&quantize_info);
  radius=0.0;
  sigma=1.0;
  threshold=0.0;
  for (i=0; i < NumberTiles; i++)
  {
    thumbnail=ThumbnailImage(image,geometry.width,geometry.height,exception);
    if (thumbnail == (Image *) NULL)
      break;
    (void) SetImageProgressMonitor(thumbnail,(MagickProgressMonitor) NULL,
      (void *) NULL);
    (void) SetImageProperty(thumbnail,"label",DefaultTileLabel,exception);
    if (i == (NumberTiles/2))
      {
        (void) QueryColorCompliance("#dfdfdf",AllCompliance,
          &thumbnail->matte_color,exception);
        AppendImageToList(&images,thumbnail);
        continue;
      }
    switch (preview)
    {
      case RotatePreview:
      {
        degrees+=45.0;
        preview_image=RotateImage(thumbnail,degrees,exception);
        (void) FormatLocaleString(label,MagickPathExtent,"rotate %g",degrees);
        break;
      }
      case ShearPreview:
      {
        degrees+=5.0;
        preview_image=ShearImage(thumbnail,degrees,degrees,exception);
        (void) FormatLocaleString(label,MagickPathExtent,"shear %gx%g",degrees,
          degrees);
        break;
      }
      case RollPreview:
      {
        x=((i+1)*(ssize_t) thumbnail->columns)/NumberTiles;
        y=((i+1)*(ssize_t) thumbnail->rows)/NumberTiles;
        preview_image=RollImage(thumbnail,x,y,exception);
        (void) FormatLocaleString(label,MagickPathExtent,"roll %+.20gx%+.20g",
          (double) x,(double) y);
        break;
      }
      case HuePreview:
      {
        preview_image=CloneImage(thumbnail,0,0,MagickTrue,exception);
        if (preview_image == (Image *) NULL)
          break;
        (void) FormatLocaleString(factor,MagickPathExtent,"100,100,%g",2.0*
          percentage);
        (void) ModulateImage(preview_image,factor,exception);
        (void) FormatLocaleString(label,MagickPathExtent,"modulate %s",factor);
        break;
      }
      case SaturationPreview:
      {
        preview_image=CloneImage(thumbnail,0,0,MagickTrue,exception);
        if (preview_image == (Image *) NULL)
          break;
        (void) FormatLocaleString(factor,MagickPathExtent,"100,%g",2.0*
          percentage);
        (void) ModulateImage(preview_image,factor,exception);
        (void) FormatLocaleString(label,MagickPathExtent,"modulate %s",factor);
        break;
      }
      case BrightnessPreview:
      {
        preview_image=CloneImage(thumbnail,0,0,MagickTrue,exception);
        if (preview_image == (Image *) NULL)
          break;
        (void) FormatLocaleString(factor,MagickPathExtent,"%g",2.0*percentage);
        (void) ModulateImage(preview_image,factor,exception);
        (void) FormatLocaleString(label,MagickPathExtent,"modulate %s",factor);
        break;
      }
      case GammaPreview:
      default:
      {
        preview_image=CloneImage(thumbnail,0,0,MagickTrue,exception);
        if (preview_image == (Image *) NULL)
          break;
        gamma+=0.4;
        (void) GammaImage(preview_image,gamma,exception);
        (void) FormatLocaleString(label,MagickPathExtent,"gamma %g",gamma);
        break;
      }
      case SpiffPreview:
      {
        preview_image=CloneImage(thumbnail,0,0,MagickTrue,exception);
        if (preview_image != (Image *) NULL)
          for (x=0; x <= i; x++)
            (void) ContrastImage(preview_image,MagickTrue,exception);
        (void) FormatLocaleString(label,MagickPathExtent,"contrast (%.17g)",
          (double) i+1);
        break;
      }
      case DullPreview:
      {
        preview_image=CloneImage(thumbnail,0,0,MagickTrue,exception);
        if (preview_image == (Image *) NULL)
          break;
        for (x=0; x <= i; x++)
          (void) ContrastImage(preview_image,MagickFalse,exception);
        (void) FormatLocaleString(label,MagickPathExtent,"+contrast (%.17g)",
          (double) i+1);
        break;
      }
      case GrayscalePreview:
      {
        preview_image=CloneImage(thumbnail,0,0,MagickTrue,exception);
        if (preview_image == (Image *) NULL)
          break;
        colors<<=1;
        quantize_info.number_colors=colors;
        quantize_info.colorspace=GRAYColorspace;
        (void) QuantizeImage(&quantize_info,preview_image,exception);
        (void) FormatLocaleString(label,MagickPathExtent,
          "-colorspace gray -colors %.17g",(double) colors);
        break;
      }
      case QuantizePreview:
      {
        preview_image=CloneImage(thumbnail,0,0,MagickTrue,exception);
        if (preview_image == (Image *) NULL)
          break;
        colors<<=1;
        quantize_info.number_colors=colors;
        (void) QuantizeImage(&quantize_info,preview_image,exception);
        (void) FormatLocaleString(label,MagickPathExtent,"colors %.17g",
          (double) colors);
        break;
      }
      case DespecklePreview:
      {
        for (x=0; x < i; x++)
        {
          preview_image=DespeckleImage(thumbnail,exception);
          if (preview_image == (Image *) NULL)
            break;
          thumbnail=DestroyImage(thumbnail);
          thumbnail=preview_image;
        }
        preview_image=DespeckleImage(thumbnail,exception);
        if (preview_image == (Image *) NULL)
          break;
        (void) FormatLocaleString(label,MagickPathExtent,"despeckle (%.17g)",
          (double) i+1);
        break;
      }
      case ReduceNoisePreview:
      {
        preview_image=StatisticImage(thumbnail,NonpeakStatistic,(size_t)
          radius,(size_t) radius,exception);
        (void) FormatLocaleString(label,MagickPathExtent,"noise %g",radius);
        break;
      }
      case AddNoisePreview:
      {
        NoiseType
          noise_type;

        switch ((int) i)
        {
          case 0:
          {
            noise_type=UniformNoise;
            (void) CopyMagickString(factor,"uniform",MagickPathExtent);
            break;
          }
          case 1:
          {
            noise_type=GaussianNoise;
            (void) CopyMagickString(factor,"gaussian",MagickPathExtent);
            break;
          }
          case 2:
          {
            noise_type=MultiplicativeGaussianNoise;
            (void) CopyMagickString(factor,"multiplicative",MagickPathExtent);
            break;
          }
          case 3:
          {
            noise_type=ImpulseNoise;
            (void) CopyMagickString(factor,"impulse",MagickPathExtent);
            break;
          }
          case 5:
          {
            noise_type=LaplacianNoise;
            (void) CopyMagickString(factor,"laplacian",MagickPathExtent);
            break;
          }
          case 6:
          {
            noise_type=PoissonNoise;
            (void) CopyMagickString(factor,"Poisson",MagickPathExtent);
            break;
          }
          default:
          {
            noise_type=RandomNoise;
            (void) CopyMagickString(factor,"random",MagickPathExtent);
            break;
          }
        }
        preview_image=AddNoiseImage(thumbnail,noise_type,1.0,exception);
        (void) FormatLocaleString(label,MagickPathExtent,"+noise %s",factor);
        break;
      }
      case SharpenPreview:
      {
        preview_image=SharpenImage(thumbnail,radius,sigma,exception);
        (void) FormatLocaleString(label,MagickPathExtent,"sharpen %gx%g",
          radius,sigma);
        break;
      }
      case BlurPreview:
      {
        preview_image=BlurImage(thumbnail,radius,sigma,exception);
        (void) FormatLocaleString(label,MagickPathExtent,"blur %gx%g",radius,
          sigma);
        break;
      }
      case ThresholdPreview:
      {
        preview_image=CloneImage(thumbnail,0,0,MagickTrue,exception);
        if (preview_image == (Image *) NULL)
          break;
        (void) BilevelImage(preview_image,(double) (percentage*((double)
          QuantumRange+1.0))/100.0,exception);
        (void) FormatLocaleString(label,MagickPathExtent,"threshold %g",
          (double) (percentage*((double) QuantumRange+1.0))/100.0);
        break;
      }
      case EdgeDetectPreview:
      {
        preview_image=EdgeImage(thumbnail,radius,exception);
        (void) FormatLocaleString(label,MagickPathExtent,"edge %g",radius);
        break;
      }
      case SpreadPreview:
      {
        preview_image=SpreadImage(thumbnail,image->interpolate,radius,
          exception);
        (void) FormatLocaleString(label,MagickPathExtent,"spread %g",
          radius);
        break;
      }
      case SolarizePreview:
      {
        preview_image=CloneImage(thumbnail,0,0,MagickTrue,exception);
        if (preview_image == (Image *) NULL)
          break;
        (void) SolarizeImage(preview_image,(double) QuantumRange*percentage/
          100.0,exception);
        (void) FormatLocaleString(label,MagickPathExtent,"solarize %g",
          ((double) QuantumRange*percentage)/100.0);
        break;
      }
      case ShadePreview:
      {
        degrees+=10.0;
        preview_image=ShadeImage(thumbnail,MagickTrue,degrees,degrees,
          exception);
        (void) FormatLocaleString(label,MagickPathExtent,"shade %gx%g",degrees,
          degrees);
        break;
      }
      case RaisePreview:
      {
        RectangleInfo
          raise;

        preview_image=CloneImage(thumbnail,0,0,MagickTrue,exception);
        if (preview_image == (Image *) NULL)
          break;
        raise.width=(size_t) (2*i+2);
        raise.height=(size_t) (2*i+2);
        raise.x=(i-1)/2;
        raise.y=(i-1)/2;
        (void) RaiseImage(preview_image,&raise,MagickTrue,exception);
        (void) FormatLocaleString(label,MagickPathExtent,
          "raise %.17gx%.17g%+.20g%+.20g",(double) raise.width,(double)
          raise.height,(double) raise.x,(double) raise.y);
        break;
      }
      case SegmentPreview:
      {
        preview_image=CloneImage(thumbnail,0,0,MagickTrue,exception);
        if (preview_image == (Image *) NULL)
          break;
        threshold+=0.4;
        (void) SegmentImage(preview_image,sRGBColorspace,MagickFalse,threshold,
          threshold,exception);
        (void) FormatLocaleString(label,MagickPathExtent,"segment %gx%g",
          threshold,threshold);
        break;
      }
      case SwirlPreview:
      {
        preview_image=SwirlImage(thumbnail,degrees,image->interpolate,
          exception);
        (void) FormatLocaleString(label,MagickPathExtent,"swirl %g",degrees);
        degrees+=45.0;
        break;
      }
      case ImplodePreview:
      {
        degrees+=0.1;
        preview_image=ImplodeImage(thumbnail,degrees,image->interpolate,
          exception);
        (void) FormatLocaleString(label,MagickPathExtent,"implode %g",degrees);
        break;
      }
      case WavePreview:
      {
        degrees+=5.0;
        preview_image=WaveImage(thumbnail,0.5*degrees,2.0*degrees,
          image->interpolate,exception);
        (void) FormatLocaleString(label,MagickPathExtent,"wave %gx%g",0.5*
          degrees,2.0*degrees);
        break;
      }
      case OilPaintPreview:
      {
        preview_image=OilPaintImage(thumbnail,(double) radius,(double) sigma,
          exception);
        (void) FormatLocaleString(label,MagickPathExtent,"paint %gx%g",
          radius,sigma);
        break;
      }
      case CharcoalDrawingPreview:
      {
        preview_image=CharcoalImage(thumbnail,(double) radius,(double) sigma,
          exception);
        (void) FormatLocaleString(label,MagickPathExtent,"charcoal %gx%g",
          radius,sigma);
        break;
      }
      case JPEGPreview:
      {
        char
          filename[MagickPathExtent];

        int
          file;

        MagickBooleanType
          status;

        preview_image=CloneImage(thumbnail,0,0,MagickTrue,exception);
        if (preview_image == (Image *) NULL)
          break;
        preview_info->quality=(size_t) percentage;
        (void) FormatLocaleString(factor,MagickPathExtent,"%.17g",(double)
          preview_info->quality);
        file=AcquireUniqueFileResource(filename);
        if (file == -1)
          {
            preview_image=DestroyImage(preview_image);
            break;
          }
        file=close_utf8(file)-1;
        (void) FormatLocaleString(preview_image->filename,MagickPathExtent,
          "jpeg:%s",filename);
        status=WriteImage(preview_info,preview_image,exception);
        if (status != MagickFalse)
          {
            Image
              *quality_image;

            (void) CopyMagickString(preview_info->filename,
              preview_image->filename,MagickPathExtent);
            quality_image=ReadImage(preview_info,exception);
            if (quality_image != (Image *) NULL)
              {
                preview_image=DestroyImage(preview_image);
                preview_image=quality_image;
              }
          }
        (void) RelinquishUniqueFileResource(filename);
        if ((GetBlobSize(preview_image)/1024) >= 1024)
          (void) FormatLocaleString(label,MagickPathExtent,"quality %s\n%gmb ",
            factor,(double) ((MagickOffsetType) GetBlobSize(preview_image))/
            1024.0/1024.0);
        else
          if (GetBlobSize(preview_image) >= 1024)
            (void) FormatLocaleString(label,MagickPathExtent,
              "quality %s\n%gkb ",factor,(double) ((MagickOffsetType)
              GetBlobSize(preview_image))/1024.0);
          else
            (void) FormatLocaleString(label,MagickPathExtent,
              "quality %s\n%.17gb ",factor,(double) ((MagickOffsetType)
              GetBlobSize(preview_image)));
        break;
      }
    }
    thumbnail=DestroyImage(thumbnail);
    percentage+=12.5;
    radius+=0.5;
    sigma+=0.25;
    if (preview_image == (Image *) NULL)
      break;
    preview_image->alpha_trait=UndefinedPixelTrait;
    (void) DeleteImageProperty(preview_image,"label");
    (void) SetImageProperty(preview_image,"label",label,exception);
    AppendImageToList(&images,preview_image);
    proceed=SetImageProgress(image,PreviewImageTag,(MagickOffsetType) i,
      NumberTiles);
    if (proceed == MagickFalse)
      break;
  }
  if (images == (Image *) NULL)
    {
      preview_info=DestroyImageInfo(preview_info);
      return((Image *) NULL);
    }
  /*
    Create the montage.
  */
  montage_info=CloneMontageInfo(preview_info,(MontageInfo *) NULL);
  (void) CopyMagickString(montage_info->filename,image->filename,
    MagickPathExtent);
  montage_info->shadow=MagickTrue;
  (void) CloneString(&montage_info->tile,"3x3");
  (void) CloneString(&montage_info->geometry,DefaultPreviewGeometry);
  (void) CloneString(&montage_info->frame,DefaultTileFrame);
  montage_image=MontageImages(images,montage_info,exception);
  montage_info=DestroyMontageInfo(montage_info);
  images=DestroyImageList(images);
  if (montage_image == (Image *) NULL)
    {
      preview_info=DestroyImageInfo(preview_info);
      ThrowImageException(ResourceLimitError,"MemoryAllocationFailed");
    }
  if (montage_image->montage != (char *) NULL)
    {
      /*
        Free image directory.
      */
      montage_image->montage=(char *) RelinquishMagickMemory(
        montage_image->montage);
      if (montage_image->directory != (char *) NULL)
        montage_image->directory=(char *) RelinquishMagickMemory(
          montage_image->directory);
    }
  preview_info=DestroyImageInfo(preview_info);
  return(montage_image);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%     R o t a t i o n a l B l u r I m a g e                                   %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  RotationalBlurImage() applies a radial blur to the image.
%
%  Andrew Protano contributed this effect.
%
%  The format of the RotationalBlurImage method is:
%
%    Image *RotationalBlurImage(const Image *image,const double angle,
%      ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image: the image.
%
%    o angle: the angle of the radial blur.
%
%    o blur: the blur.
%
%    o exception: return any errors or warnings in this structure.
%
*/
MagickExport Image *RotationalBlurImage(const Image *image,const double angle,
  ExceptionInfo *exception)
{
  CacheView
    *blur_view,
    *image_view,
    *radial_view;

  double
    blur_radius,
    *cos_theta,
    offset,
    *sin_theta,
    theta;

  EffectAction
    actions[MaxPixelChannels];

  Image
    *blur_image;

  MagickBooleanType
    status;

  MagickOffsetType
    progress;

  PointInfo
    blur_center;

  size_t
    n;

  ssize_t
    i,
    w,
    y;

  /*
    Allocate blur image.
  */
  assert(image != (Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
#if defined(MAGICKCORE_OPENCL_SUPPORT)
  blur_image=AccelerateRotationalBlurImage(image,angle,exception);
  if (blur_image != (Image *) NULL)
    return(blur_image);
#endif
  blur_image=CloneImage(image,0,0,MagickTrue,exception);
  if (blur_image == (Image *) NULL)
    return((Image *) NULL);
  if (SetImageStorageClass(blur_image,DirectClass,exception) == MagickFalse)
    {
      blur_image=DestroyImage(blur_image);
      return((Image *) NULL);
    }
  blur_center.x=(double) (image->columns-1)/2.0;
  blur_center.y=(double) (image->rows-1)/2.0;
  blur_radius=hypot(blur_center.x,blur_center.y);
  n=CastDoubleToSizeT(fabs(4.0*DegreesToRadians(angle)*sqrt((double)
    blur_radius)));
  if (n >= (MAGICK_SIZE_MAX/sizeof(double)-2UL))
    {
      blur_image=DestroyImage(blur_image);
      ThrowImageException(ResourceLimitError,"MemoryAllocationFailed");
    }
  n+=2UL;
  theta=DegreesToRadians(angle)/(double) (n-1);
  cos_theta=(double *) AcquireQuantumMemory((size_t) n,sizeof(*cos_theta));
  sin_theta=(double *) AcquireQuantumMemory((size_t) n,sizeof(*sin_theta));
  if ((cos_theta == (double *) NULL) || (sin_theta == (double *) NULL))
    {
      if (cos_theta != (double *) NULL)
        cos_theta=(double *) RelinquishMagickMemory(cos_theta);
      if (sin_theta != (double *) NULL)
        sin_theta=(double *) RelinquishMagickMemory(sin_theta);
      blur_image=DestroyImage(blur_image);
      ThrowImageException(ResourceLimitError,"MemoryAllocationFailed");
    }
  offset=theta*(double) (n-1)/2.0;
  for (w=0; w < (ssize_t) n; w++)
  {
    cos_theta[w]=cos((double) (theta*w-offset));
    sin_theta[w]=sin((double) (theta*w-offset));
  }
  GetEffectActions(image,blur_image,actions);
  if (GetPixelChannelTraits(image,AlphaPixelChannel) != UndefinedPixelTrait)
    for (i=0; i < (ssize_t) GetPixelChannels(image); i++)
      if ((actions[i] == WeightEffectAction) &&
          (GetPixelChannelChannel(image,i) != AlphaPixelChannel))
        actions[i]=BlendEffectAction;
  /*
    Radial blur image.
  */
  status=MagickTrue;
  progress=0;
  image_view=AcquireVirtualCacheView(image,exception);
  radial_view=AcquireVirtualCacheView(image,exception);
  blur_view=AcquireAuthenticCacheView(blur_image,exception);
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  #pragma omp parallel for schedule(static) shared(progress,status) \
    magick_number_threads(image,blur_image,image->rows,1)
#endif
  for (y=0; y < (ssize_t) image->rows; y++)
  {
    const Quantum
      *magick_restrict p;

    Quantum
      *magick_restrict q;

    ssize_t
      x;

    if (status == MagickFalse)
      continue;
    p=GetCacheViewVirtualPixels(image_view,0,y,image->columns,1,exception);
    q=QueueCacheViewAuthenticPixels(blur_view,0,y,blur_image->columns,1,
      exception);
    if ((p == (const Quantum *) NULL) || (q == (Quantum *) NULL))
      {
        status=MagickFalse;
        continue;
      }
    for (x=0; x < (ssize_t) image->columns; x++)
    {
      double
        alpha_gamma,
        gamma,
        pixel[MaxPixelChannels],
        radius;

      PointInfo
        center;

      size_t
        step;

      ssize_t
        j;

      center.x=(double) x-blur_center.x;
      center.y=(double) y-blur_center.y;
      radius=hypot((double) center.x,center.y);
      if (radius == 0)
        step=1;
      else
        {
          step=(size_t) (blur_radius/radius);
          if (step >= n)
            step=n-1;
          if (step == 0)
            step=1;
          /*
            Sample symmetrically about the pixel, otherwise the image rotates.
          */
          while ((((n-1) % step) & 0x01) != 0)
            step--;
        }
      alpha_gamma=0.0;
      gamma=0.0;
      (void) memset(pixel,0,GetPixelChannels(image)*sizeof(*pixel));
      for (j=(ssize_t) (((n-1) % step)/2); j < (ssize_t) n; j+=(ssize_t) step)
      {
        const Quantum
          *magick_restrict r;

        double
          alpha;

        r=GetCacheViewVirtualPixels(radial_view,CastDoubleToSsizeT(floor(
          blur_center.x+center.x*cos_theta[j]-center.y*sin_theta[j]+0.5)),
          CastDoubleToSsizeT(floor(blur_center.y+center.x*sin_theta[j]+
          center.y*cos_theta[j]+0.5)),1,1,exception);
        if (r == (const Quantum *) NULL)
          {
            status=MagickFalse;
            break;
          }
        alpha=QuantumScale*(double) GetPixelAlpha(image,r);
        WeightEffectPixel(actions,GetPixelChannels(image),r,1.0,alpha,pixel);
        gamma++;
        alpha_gamma+=alpha;
      }
      SetEffectPixel(image,blur_image,actions,p,pixel,gamma,alpha_gamma,q);
      p+=(ptrdiff_t) GetPixelChannels(image);
      q+=(ptrdiff_t) GetPixelChannels(blur_image);
    }
    if (SyncCacheViewAuthenticPixels(blur_view,exception) == MagickFalse)
      status=MagickFalse;
    if (image->progress_monitor != (MagickProgressMonitor) NULL)
      {
        MagickBooleanType
          proceed;

#if defined(MAGICKCORE_OPENMP_SUPPORT)
        #pragma omp atomic
#endif
        progress++;
        proceed=SetImageProgress(image,BlurImageTag,progress,image->rows);
        if (proceed == MagickFalse)
          status=MagickFalse;
      }
  }
  blur_view=DestroyCacheView(blur_view);
  radial_view=DestroyCacheView(radial_view);
  image_view=DestroyCacheView(image_view);
  cos_theta=(double *) RelinquishMagickMemory(cos_theta);
  sin_theta=(double *) RelinquishMagickMemory(sin_theta);
  if (status == MagickFalse)
    blur_image=DestroyImage(blur_image);
  return(blur_image);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%     S e l e c t i v e B l u r I m a g e                                     %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  SelectiveBlurImage() selectively blur pixels within a contrast threshold.
%  It is similar to the unsharpen mask that sharpens everything with contrast
%  above a certain threshold.
%
%  The format of the SelectiveBlurImage method is:
%
%      Image *SelectiveBlurImage(const Image *image,const double radius,
%        const double sigma,const double threshold,ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image: the image.
%
%    o radius: the radius of the Gaussian, in pixels, not counting the center
%      pixel.
%
%    o sigma: the standard deviation of the Gaussian, in pixels.
%
%    o threshold: only pixels within this contrast threshold are included
%      in the blur operation.
%
%    o exception: return any errors or warnings in this structure.
%
*/
MagickExport Image *SelectiveBlurImage(const Image *image,const double radius,
  const double sigma,const double threshold,ExceptionInfo *exception)
{
#define SelectiveBlurImageTag  "SelectiveBlur/Image"

  CacheView
    *blur_view,
    *image_view,
    *luminance_view;

  double
    **luminances;

  EffectAction
    actions[MaxPixelChannels];

  Image
    *blur_image,
    *luminance_image;

  MagickBooleanType
    status;

  MagickOffsetType
    progress;

  MagickRealType
    *kernel;

  size_t
    number_threads,
    stride,
    width;

  ssize_t
    center,
    y;

  /*
    Initialize blur image attributes.
  */
  assert(image != (Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
  width=GetOptimalKernelWidth1D(radius,sigma);
  kernel=(MagickRealType *) MagickAssumeAligned(AcquireAlignedMemory((size_t)
    width,width*sizeof(*kernel)));
  if (kernel == (MagickRealType *) NULL)
    ThrowImageException(ResourceLimitError,"MemoryAllocationFailed");
  {
    ssize_t
      i,
      j,
      v;

    j=(ssize_t) (width-1)/2;
    i=0;
    for (v=(-j); v <= j; v++)
    {
      ssize_t
        u;

      for (u=(-j); u <= j; u++)
        kernel[i++]=(MagickRealType) (exp(-((double) u*u+v*v)/(2.0*MagickSigma*
          MagickSigma))/(2.0*MagickPI*MagickSigma*MagickSigma));
    }
  }
  if (image->debug != MagickFalse)
    {
      char
        format[MagickPathExtent],
        *message;

      const MagickRealType
        *k;

      ssize_t
        u,
        v;

      (void) LogMagickEvent(TransformEvent,GetMagickModule(),
        "  SelectiveBlurImage with %.17gx%.17g kernel:",(double) width,(double)
        width);
      message=AcquireString("");
      k=kernel;
      for (v=0; v < (ssize_t) width; v++)
      {
        *message='\0';
        (void) FormatLocaleString(format,MagickPathExtent,"%.17g: ",(double) v);
        (void) ConcatenateString(&message,format);
        for (u=0; u < (ssize_t) width; u++)
        {
          (void) FormatLocaleString(format,MagickPathExtent,"%+f ",(double)
            *k++);
          (void) ConcatenateString(&message,format);
        }
        (void) LogMagickEvent(TransformEvent,GetMagickModule(),"%s",message);
      }
      message=DestroyString(message);
    }
  blur_image=CloneImage(image,0,0,MagickTrue,exception);
  if (blur_image == (Image *) NULL)
    {
      kernel=(MagickRealType *) RelinquishAlignedMemory(kernel);
      return((Image *) NULL);
    }
  if (SetImageStorageClass(blur_image,DirectClass,exception) == MagickFalse)
    {
      blur_image=DestroyImage(blur_image);
      kernel=(MagickRealType *) RelinquishAlignedMemory(kernel);
      return((Image *) NULL);
    }
  luminance_image=CloneImage(image,0,0,MagickTrue,exception);
  if (luminance_image == (Image *) NULL)
    {
      blur_image=DestroyImage(blur_image);
      kernel=(MagickRealType *) RelinquishAlignedMemory(kernel);
      return((Image *) NULL);
    }
  status=TransformImageColorspace(luminance_image,GRAYColorspace,exception);
  if (status == MagickFalse)
    {
      luminance_image=DestroyImage(luminance_image);
      blur_image=DestroyImage(blur_image);
      kernel=(MagickRealType *) RelinquishAlignedMemory(kernel);
      return((Image *) NULL);
    }
  stride=image->columns+width;
  number_threads=GetMagickThreadSlotCount(sizeof(*luminances));
  luminances=AcquireEffectTLS(number_threads,stride,width);
  if (luminances == (double **) NULL)
    {
      luminance_image=DestroyImage(luminance_image);
      blur_image=DestroyImage(blur_image);
      kernel=(MagickRealType *) RelinquishAlignedMemory(kernel);
      ThrowImageException(ResourceLimitError,"MemoryAllocationFailed");
    }
  GetEffectActions(image,blur_image,actions);
  /*
    Threshold blur image.
  */
  status=MagickTrue;
  progress=0;
  center=(ssize_t) (stride*((width-1)/2L)+(width-1)/2L);
  image_view=AcquireVirtualCacheView(image,exception);
  luminance_view=AcquireVirtualCacheView(luminance_image,exception);
  blur_view=AcquireAuthenticCacheView(blur_image,exception);
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  #pragma omp parallel for schedule(static) shared(progress,status) \
    magick_number_threads_capped(image,blur_image,image->rows,1,number_threads)
#endif
  for (y=0; y < (ssize_t) image->rows; y++)
  {
    const int
      id = GetOpenMPThreadId();

    const Quantum
      *magick_restrict l,
      *magick_restrict p;

    double
      *magick_restrict luminance;

    MagickBooleanType
      sync;

    Quantum
      *magick_restrict q;

    size_t
      channels;

    ssize_t
      n,
      x;

    if (status == MagickFalse)
      continue;
    p=GetCacheViewVirtualPixels(image_view,-((ssize_t) (width-1)/2L),y-(ssize_t)
      ((width-1)/2L),stride,width,exception);
    l=GetCacheViewVirtualPixels(luminance_view,-((ssize_t) (width-1)/2L),y-
      (ssize_t) ((width-1)/2L),stride,width,exception);
    q=QueueCacheViewAuthenticPixels(blur_view,0,y,blur_image->columns,1,
      exception);
    if ((p == (const Quantum *) NULL) || (l == (const Quantum *) NULL) ||
        (q == (Quantum *) NULL))
      {
        status=MagickFalse;
        continue;
      }
    /*
      Compare like with like: the pixel and its neighbors in grayscale.
    */
    channels=GetPixelChannels(image);
    luminance=luminances[id];
    for (n=0; n < (ssize_t) (stride*width); n++)
    {
      luminance[n]=(double) GetPixelGray(luminance_image,l);
      l+=(ptrdiff_t) GetPixelChannels(luminance_image);
    }
    for (x=0; x < (ssize_t) image->columns; x++)
    {
      const MagickRealType
        *magick_restrict k;

      double
        alpha_gamma,
        gamma,
        intensity,
        pixel[MaxPixelChannels];

      EffectAction
        pixel_actions[MaxPixelChannels];

      ssize_t
        i,
        v;

      alpha_gamma=0.0;
      gamma=0.0;
      (void) memset(pixel,0,channels*sizeof(*pixel));
      intensity=luminance[center+x];
      k=kernel;
      for (v=0; v < (ssize_t) width; v++)
      {
        const double
          *magick_restrict luminance_pixels;

        const Quantum
          *magick_restrict pixels;

        ssize_t
          u;

        luminance_pixels=luminance+v*(ssize_t) stride+x;
        pixels=p+(v*(ssize_t) stride+x)*(ssize_t) channels;
        for (u=0; u < (ssize_t) width; u++)
        {
          if (fabs(luminance_pixels[u]-intensity) < threshold)
            {
              double
                alpha;

              alpha=(double) k[u]*QuantumScale*(double) GetPixelAlpha(image,
                pixels);
              WeightEffectPixel(actions,channels,pixels,(double) k[u],alpha,
                pixel);
              gamma+=(double) k[u];
              alpha_gamma+=alpha;
            }
          pixels+=(ptrdiff_t) channels;
        }
        k+=(ptrdiff_t) width;
      }
      /*
        Copy the pixel if nothing is within the contrast threshold.
      */
      for (i=0; i < (ssize_t) channels; i++)
      {
        pixel_actions[i]=actions[i];
        if (((actions[i] == WeightEffectAction) &&
             (fabs(gamma) < MagickEpsilon)) ||
            ((actions[i] == BlendEffectAction) &&
             (fabs(alpha_gamma) < MagickEpsilon)))
          pixel_actions[i]=CopyEffectAction;
      }
      SetEffectPixel(image,blur_image,pixel_actions,p+(center+x)*(ssize_t)
        channels,pixel,gamma,alpha_gamma,q);
      q+=(ptrdiff_t) GetPixelChannels(blur_image);
    }
    sync=SyncCacheViewAuthenticPixels(blur_view,exception);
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
        proceed=SetImageProgress(image,SelectiveBlurImageTag,progress,
          image->rows);
        if (proceed == MagickFalse)
          status=MagickFalse;
      }
  }
  blur_image->type=image->type;
  blur_view=DestroyCacheView(blur_view);
  luminance_view=DestroyCacheView(luminance_view);
  image_view=DestroyCacheView(image_view);
  luminances=DestroyEffectTLS(number_threads,luminances);
  luminance_image=DestroyImage(luminance_image);
  kernel=(MagickRealType *) RelinquishAlignedMemory(kernel);
  if (status == MagickFalse)
    blur_image=DestroyImage(blur_image);
  return(blur_image);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%     S h a d e I m a g e                                                     %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  ShadeImage() shines a distant light on an image to create a
%  three-dimensional effect. You control the positioning of the light with
%  azimuth and elevation; azimuth is measured in degrees off the x axis
%  and elevation is measured in pixels above the Z axis.
%
%  The format of the ShadeImage method is:
%
%      Image *ShadeImage(const Image *image,const MagickBooleanType gray,
%        const double azimuth,const double elevation,ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image: the image.
%
%    o gray: A value other than zero shades the intensity of each pixel.
%
%    o azimuth, elevation:  Define the light source direction.
%
%    o exception: return any errors or warnings in this structure.
%
*/
MagickExport Image *ShadeImage(const Image *image,const MagickBooleanType gray,
  const double azimuth,const double elevation,ExceptionInfo *exception)
{
#define GetShadeIntensity(image,pixel) \
  ClampPixel(GetPixelIntensity((image),(pixel)))
#define ShadeImageTag  "Shade/Image"

  CacheView
    *image_view,
    *shade_view;

  Image
    *linear_image,
    *shade_image;

  MagickBooleanType
    status;

  MagickOffsetType
    progress;

  PrimaryInfo
    light;

  ssize_t
    y;

  /*
    Initialize shaded image attributes.
  */
  assert(image != (const Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
  linear_image=CloneImage(image,0,0,MagickTrue,exception);
  shade_image=CloneImage(image,0,0,MagickTrue,exception);
  if ((linear_image == (Image *) NULL) || (shade_image == (Image *) NULL))
    {
      if (linear_image != (Image *) NULL)
        linear_image=DestroyImage(linear_image);
      if (shade_image != (Image *) NULL)
        shade_image=DestroyImage(shade_image);
      return((Image *) NULL);
    }
  if (SetImageStorageClass(shade_image,DirectClass,exception) == MagickFalse)
    {
      linear_image=DestroyImage(linear_image);
      shade_image=DestroyImage(shade_image);
      return((Image *) NULL);
    }
  /*
    Compute the light vector.
  */
  light.x=(double) QuantumRange*cos(DegreesToRadians(azimuth))*
    cos(DegreesToRadians(elevation));
  light.y=(double) QuantumRange*sin(DegreesToRadians(azimuth))*
    cos(DegreesToRadians(elevation));
  light.z=(double) QuantumRange*sin(DegreesToRadians(elevation));
  /*
    Shade image.
  */
  status=MagickTrue;
  progress=0;
  image_view=AcquireVirtualCacheView(linear_image,exception);
  shade_view=AcquireAuthenticCacheView(shade_image,exception);
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  #pragma omp parallel for schedule(static) shared(progress,status) \
    magick_number_threads(linear_image,shade_image,linear_image->rows,1)
#endif
  for (y=0; y < (ssize_t) linear_image->rows; y++)
  {
    double
      distance,
      normal_distance,
      shade;

    PrimaryInfo
      normal;

    const Quantum
      *magick_restrict center,
      *magick_restrict p,
      *magick_restrict post,
      *magick_restrict pre;

    Quantum
      *magick_restrict q;

    ssize_t
      x;

    if (status == MagickFalse)
      continue;
    p=GetCacheViewVirtualPixels(image_view,-1,y-1,linear_image->columns+2,3,
      exception);
    q=QueueCacheViewAuthenticPixels(shade_view,0,y,shade_image->columns,1,
      exception);
    if ((p == (const Quantum *) NULL) || (q == (Quantum *) NULL))
      {
        status=MagickFalse;
        continue;
      }
    /*
      Shade this row of pixels.
    */
    normal.z=2.0*(double) QuantumRange;  /* constant Z of surface normal */
    for (x=0; x < (ssize_t) linear_image->columns; x++)
    {
      ssize_t
        i;

      /*
        Determine the surface normal and compute shading.
      */
      pre=p+GetPixelChannels(linear_image);
      center=pre+(linear_image->columns+2)*GetPixelChannels(linear_image);
      post=center+(linear_image->columns+2)*GetPixelChannels(linear_image);
      normal.x=(double) (
        GetShadeIntensity(linear_image,pre-GetPixelChannels(linear_image))+
        GetShadeIntensity(linear_image,center-GetPixelChannels(linear_image))+
        GetShadeIntensity(linear_image,post-GetPixelChannels(linear_image))-
        GetShadeIntensity(linear_image,pre+GetPixelChannels(linear_image))-
        GetShadeIntensity(linear_image,center+GetPixelChannels(linear_image))-
        GetShadeIntensity(linear_image,post+GetPixelChannels(linear_image)));
      normal.y=(double) (
        GetShadeIntensity(linear_image,post-GetPixelChannels(linear_image))+
        GetShadeIntensity(linear_image,post)+
        GetShadeIntensity(linear_image,post+GetPixelChannels(linear_image))-
        GetShadeIntensity(linear_image,pre-GetPixelChannels(linear_image))-
        GetShadeIntensity(linear_image,pre)-
        GetShadeIntensity(linear_image,pre+GetPixelChannels(linear_image)));
      if ((fabs(normal.x) <= MagickEpsilon) &&
          (fabs(normal.y) <= MagickEpsilon))
        shade=MagickMax(light.z,0.0);
      else
        {
          shade=0.0;
          distance=normal.x*light.x+normal.y*light.y+normal.z*light.z;
          if (distance > MagickEpsilon)
            {
              normal_distance=normal.x*normal.x+normal.y*normal.y+
                normal.z*normal.z;
              if (normal_distance > (MagickEpsilon*MagickEpsilon))
                shade=distance/sqrt((double) normal_distance);
            }
        }
      for (i=0; i < (ssize_t) GetPixelChannels(linear_image); i++)
      {
        PixelChannel
          channel;

        PixelTrait
          shade_traits,
          traits;

        channel=GetPixelChannelChannel(linear_image,i);
        traits=GetPixelChannelTraits(linear_image,channel);
        shade_traits=GetPixelChannelTraits(shade_image,channel);
        if ((traits == UndefinedPixelTrait) ||
            (shade_traits == UndefinedPixelTrait))
          continue;
        if (((shade_traits & CopyPixelTrait) != 0) ||
            (channel == AlphaPixelChannel))
          {
            SetPixelChannel(shade_image,channel,center[i],q);
            continue;
          }
        if ((traits & UpdatePixelTrait) == 0)
          {
            SetPixelChannel(shade_image,channel,center[i],q);
            continue;
          }
        if (gray != MagickFalse)
          {
            SetPixelChannel(shade_image,channel,ClampToQuantum(shade),q);
            continue;
          }
        SetPixelChannel(shade_image,channel,ClampToQuantum(QuantumScale*
          shade*(double) center[i]),q);
      }
      p+=(ptrdiff_t) GetPixelChannels(linear_image);
      q+=(ptrdiff_t) GetPixelChannels(shade_image);
    }
    if (SyncCacheViewAuthenticPixels(shade_view,exception) == MagickFalse)
      status=MagickFalse;
    if (image->progress_monitor != (MagickProgressMonitor) NULL)
      {
        MagickBooleanType
          proceed;

#if defined(MAGICKCORE_OPENMP_SUPPORT)
        #pragma omp atomic
#endif
        progress++;
        proceed=SetImageProgress(image,ShadeImageTag,progress,image->rows);
        if (proceed == MagickFalse)
          status=MagickFalse;
      }
  }
  shade_view=DestroyCacheView(shade_view);
  image_view=DestroyCacheView(image_view);
  linear_image=DestroyImage(linear_image);
  if (status == MagickFalse)
    shade_image=DestroyImage(shade_image);
  return(shade_image);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%     S h a r p e n I m a g e                                                 %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  SharpenImage() sharpens the image.  We convolve the image with a Gaussian
%  operator of the given radius and standard deviation (sigma).  For
%  reasonable results, radius should be larger than sigma.  Use a radius of 0
%  and SharpenImage() selects a suitable radius for you.
%
%  Using a separable kernel would be faster, but the negative weights cancel
%  out on the corners of the kernel producing often undesirable ringing in the
%  filtered result; this can be avoided by using a 2D gaussian shaped image
%  sharpening kernel instead.
%
%  The format of the SharpenImage method is:
%
%    Image *SharpenImage(const Image *image,const double radius,
%      const double sigma,ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image: the image.
%
%    o radius: the radius of the Gaussian, in pixels, not counting the center
%      pixel.
%
%    o sigma: the standard deviation of the Laplacian, in pixels.
%
%    o exception: return any errors or warnings in this structure.
%
*/
MagickExport Image *SharpenImage(const Image *image,const double radius,
  const double sigma,ExceptionInfo *exception)
{
  double
    gamma,
    normalize;

  Image
    *sharp_image;

  KernelInfo
    *kernel_info;

  ssize_t
    i;

  size_t
    width;

  ssize_t
    j,
    u,
    v;

  assert(image != (const Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
  width=GetOptimalKernelWidth2D(radius,sigma);
  kernel_info=AcquireKernelInfo((const char *) NULL,exception);
  if (kernel_info == (KernelInfo *) NULL)
    ThrowImageException(ResourceLimitError,"MemoryAllocationFailed");
  (void) memset(kernel_info,0,sizeof(*kernel_info));
  kernel_info->width=width;
  kernel_info->height=width;
  kernel_info->x=(ssize_t) (width-1)/2;
  kernel_info->y=(ssize_t) (width-1)/2;
  kernel_info->signature=MagickCoreSignature;
  kernel_info->values=(MagickRealType *) MagickAssumeAligned(
    AcquireAlignedMemory(kernel_info->width,kernel_info->height*
    sizeof(*kernel_info->values)));
  if (kernel_info->values == (MagickRealType *) NULL)
    {
      kernel_info=DestroyKernelInfo(kernel_info);
      ThrowImageException(ResourceLimitError,"MemoryAllocationFailed");
    }
  normalize=0.0;
  j=(ssize_t) (kernel_info->width-1)/2;
  i=0;
  for (v=(-j); v <= j; v++)
  {
    for (u=(-j); u <= j; u++)
    {
      kernel_info->values[i]=(MagickRealType) (-exp(-((double) u*u+v*v)/(2.0*
        MagickSigma*MagickSigma))/(2.0*MagickPI*MagickSigma*MagickSigma));
      normalize+=kernel_info->values[i];
      i++;
    }
  }
  kernel_info->values[i/2]=(double) ((-2.0)*normalize);
  normalize=0.0;
  for (i=0; i < (ssize_t) (kernel_info->width*kernel_info->height); i++)
    normalize+=kernel_info->values[i];
  gamma=MagickSafeReciprocal(normalize);
  for (i=0; i < (ssize_t) (kernel_info->width*kernel_info->height); i++)
    kernel_info->values[i]*=gamma;
  sharp_image=ConvolveImage(image,kernel_info,exception);
  kernel_info=DestroyKernelInfo(kernel_info);
  return(sharp_image);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%     S p r e a d I m a g e                                                   %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  SpreadImage() is a special effects method that randomly displaces each
%  pixel in a square area defined by the radius parameter.
%
%  The format of the SpreadImage method is:
%
%      Image *SpreadImage(const Image *image,
%        const PixelInterpolateMethod method,const double radius,
%        ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image: the image.
%
%    o method:  interpolation method.
%
%    o radius:  choose a random pixel in a neighborhood of this extent.
%
%    o exception: return any errors or warnings in this structure.
%
*/
MagickExport Image *SpreadImage(const Image *image,
  const PixelInterpolateMethod method,const double radius,
  ExceptionInfo *exception)
{
#define SpreadImageTag  "Spread/Image"

  CacheView
    *image_view,
    *spread_view;

  Image
    *spread_image;

  MagickBooleanType
    status;

  MagickOffsetType
    progress;

  RandomInfo
    **magick_restrict random_info;

  size_t
    width;

  ssize_t
    y;

#if defined(MAGICKCORE_OPENMP_SUPPORT)
  unsigned long
    key;
#endif

  /*
    Initialize spread image attributes.
  */
  assert(image != (Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
  spread_image=CloneImage(image,0,0,MagickTrue,exception);
  if (spread_image == (Image *) NULL)
    return((Image *) NULL);
  if (SetImageStorageClass(spread_image,DirectClass,exception) == MagickFalse)
    {
      spread_image=DestroyImage(spread_image);
      return((Image *) NULL);
    }
  /*
    Spread image.
  */
  status=MagickTrue;
  progress=0;
  width=GetOptimalKernelWidth1D(radius,0.5);
  random_info=AcquireRandomInfoTLS();
  image_view=AcquireVirtualCacheView(image,exception);
  spread_view=AcquireAuthenticCacheView(spread_image,exception);
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  key=GetRandomSecretKey(random_info[0]);
  #pragma omp parallel for schedule(static) shared(progress,status) \
    magick_number_threads_capped(image,spread_image,image->rows,key == ~0UL, \
      GetRandomInfoTLSCount(random_info))
#endif
  for (y=0; y < (ssize_t) image->rows; y++)
  {
    const int
      id = GetOpenMPThreadId();

    Quantum
      *magick_restrict q;

    ssize_t
      x;

    if (status == MagickFalse)
      continue;
    q=QueueCacheViewAuthenticPixels(spread_view,0,y,spread_image->columns,1,
      exception);
    if (q == (Quantum *) NULL)
      {
        status=MagickFalse;
        continue;
      }
    for (x=0; x < (ssize_t) image->columns; x++)
    {
      PointInfo
        point;

      point.x=GetPseudoRandomValue(random_info[id]);
      point.y=GetPseudoRandomValue(random_info[id]);
      if (InterpolatePixelChannels(image,image_view,spread_image,method,
        (double) x+width*(point.x-0.5),(double) y+width*(point.y-0.5),q,
        exception) == MagickFalse)
        {
          status=MagickFalse;
          break;
        }
      q+=(ptrdiff_t) GetPixelChannels(spread_image);
    }
    if (SyncCacheViewAuthenticPixels(spread_view,exception) == MagickFalse)
      status=MagickFalse;
    if (image->progress_monitor != (MagickProgressMonitor) NULL)
      {
        MagickBooleanType
          proceed;

#if defined(MAGICKCORE_OPENMP_SUPPORT)
        #pragma omp atomic
#endif
        progress++;
        proceed=SetImageProgress(image,SpreadImageTag,progress,image->rows);
        if (proceed == MagickFalse)
          status=MagickFalse;
      }
  }
  spread_view=DestroyCacheView(spread_view);
  image_view=DestroyCacheView(image_view);
  random_info=DestroyRandomInfoTLS(random_info);
  if (status == MagickFalse)
    spread_image=DestroyImage(spread_image);
  return(spread_image);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%     U n s h a r p M a s k I m a g e                                         %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  UnsharpMaskImage() sharpens one or more image channels.  We convolve the
%  image with a Gaussian operator of the given radius and standard deviation
%  (sigma).  For reasonable results, radius should be larger than sigma.  Use a
%  radius of 0 and UnsharpMaskImage() selects a suitable radius for you.
%
%  The format of the UnsharpMaskImage method is:
%
%    Image *UnsharpMaskImage(const Image *image,const double radius,
%      const double sigma,const double amount,const double threshold,
%      ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image: the image.
%
%    o radius: the radius of the Gaussian, in pixels, not counting the center
%      pixel.
%
%    o sigma: the standard deviation of the Gaussian, in pixels.
%
%    o gain: the percentage of the difference between the original and the
%      blur image that is added back into the original.
%
%    o threshold: the threshold in pixels needed to apply the difference gain.
%
%    o exception: return any errors or warnings in this structure.
%
*/
MagickExport Image *UnsharpMaskImage(const Image *image,const double radius,
  const double sigma,const double gain,const double threshold,
  ExceptionInfo *exception)
{
#define SharpenImageTag  "Sharpen/Image"

  CacheView
    *image_view,
    *unsharp_view;

  Image
    *unsharp_image;

  MagickBooleanType
    status;

  MagickOffsetType
    progress;

  double
    quantum_threshold;

  ssize_t
    y;

  assert(image != (const Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
/* This kernel appears to be broken.
#if defined(MAGICKCORE_OPENCL_SUPPORT)
  unsharp_image=AccelerateUnsharpMaskImage(image,radius,sigma,gain,threshold,
    exception);
  if (unsharp_image != (Image *) NULL)
    return(unsharp_image);
#endif
*/
  unsharp_image=BlurImage(image,radius,sigma,exception);
  if (unsharp_image == (Image *) NULL)
    return((Image *) NULL);
  quantum_threshold=(double) QuantumRange*threshold;
  /*
    Unsharp-mask image.
  */
  status=MagickTrue;
  progress=0;
  image_view=AcquireVirtualCacheView(image,exception);
  unsharp_view=AcquireAuthenticCacheView(unsharp_image,exception);
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  #pragma omp parallel for schedule(static) shared(progress,status) \
    magick_number_threads(image,unsharp_image,image->rows,1)
#endif
  for (y=0; y < (ssize_t) image->rows; y++)
  {
    const Quantum
      *magick_restrict p;

    Quantum
      *magick_restrict q;

    ssize_t
      x;

    if (status == MagickFalse)
      continue;
    p=GetCacheViewVirtualPixels(image_view,0,y,image->columns,1,exception);
    q=GetCacheViewAuthenticPixels(unsharp_view,0,y,unsharp_image->columns,1,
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
        double
          pixel;

        PixelChannel
          channel;

        PixelTrait
          traits,
          unsharp_traits;

        channel=GetPixelChannelChannel(image,i);
        traits=GetPixelChannelTraits(image,channel);
        unsharp_traits=GetPixelChannelTraits(unsharp_image,channel);
        if ((traits == UndefinedPixelTrait) ||
            (unsharp_traits == UndefinedPixelTrait))
          continue;
        if ((unsharp_traits & CopyPixelTrait) != 0)
          {
            SetPixelChannel(unsharp_image,channel,p[i],q);
            continue;
          }
        pixel=(double) p[i]-(double) GetPixelChannel(unsharp_image,channel,q);
        if (fabs(2.0*pixel) < quantum_threshold)
          pixel=(double) p[i];
        else
          pixel=(double) p[i]+gain*pixel;
        SetPixelChannel(unsharp_image,channel,ClampToQuantum(pixel),q);
      }
      p+=(ptrdiff_t) GetPixelChannels(image);
      q+=(ptrdiff_t) GetPixelChannels(unsharp_image);
    }
    if (SyncCacheViewAuthenticPixels(unsharp_view,exception) == MagickFalse)
      status=MagickFalse;
    if (image->progress_monitor != (MagickProgressMonitor) NULL)
      {
        MagickBooleanType
          proceed;

#if defined(MAGICKCORE_OPENMP_SUPPORT)
        #pragma omp atomic
#endif
        progress++;
        proceed=SetImageProgress(image,SharpenImageTag,progress,image->rows);
        if (proceed == MagickFalse)
          status=MagickFalse;
      }
  }
  unsharp_image->type=image->type;
  unsharp_view=DestroyCacheView(unsharp_view);
  image_view=DestroyCacheView(image_view);
  if (status == MagickFalse)
    unsharp_image=DestroyImage(unsharp_image);
  return(unsharp_image);
}
