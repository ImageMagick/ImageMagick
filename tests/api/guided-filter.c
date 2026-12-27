/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%                          Guided Image Filter Tests                          %
%                                                                             %
%                                                                             %
%  Copyright 1999 ImageMagick Studio LLC, a non-profit organization           %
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
  Regression tests for GuidedFilterImage() and MagickGuidedFilterImage().

  Test images are synthesized in memory with a fixed linear congruential
  generator, so the results do not depend on coders, configuration files,
  or random seeds.  Thresholds are expressed in normalized [0,1] units and
  hold for every quantum depth, with or without HDRI.  The program writes
  14 TAP result lines to standard output; tests/api/guided-filter.tap prints
  the plan and adds command line checks.
*/
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <MagickWand/MagickWand.h>

static int
  test_number = 0,
  failures = 0;

static unsigned int
  seed = 1U;

static double Noise(void)
{
  /*
    Uniform noise in [-0.5,0.5).
  */
  seed=1103515245U*seed+12345U;
  return((double) ((seed >> 8) & 0xffffff)/16777216.0-0.5);
}

static void Report(const int passed,const char *description)
{
  test_number++;
  if (passed == 0)
    failures++;
  (void) fprintf(stdout,"%s %d - %s\n",passed != 0 ? "ok" : "not ok",
    test_number,description);
}

typedef double
  (*PixelFunction)(const ssize_t,const ssize_t,const ssize_t);

static Image *SynthesizeImage(const size_t columns,const size_t rows,
  const MagickBooleanType alpha,PixelFunction function,
  ExceptionInfo *exception)
{
  Image
    *image;

  ImageInfo
    *image_info;

  ssize_t
    y;

  image_info=AcquireImageInfo();
  image=AcquireImage(image_info,exception);
  image_info=DestroyImageInfo(image_info);
  if (image == (Image *) NULL)
    return((Image *) NULL);
  if (SetImageExtent(image,columns,rows,exception) == MagickFalse)
    return(DestroyImage(image));
  (void) SetImageColorspace(image,sRGBColorspace,exception);
  if (alpha != MagickFalse)
    (void) SetImageAlphaChannel(image,OpaqueAlphaChannel,exception);
  for (y=0; y < (ssize_t) rows; y++)
  {
    Quantum
      *q;

    ssize_t
      x;

    q=QueueAuthenticPixels(image,0,y,columns,1,exception);
    if (q == (Quantum *) NULL)
      return(DestroyImage(image));
    for (x=0; x < (ssize_t) columns; x++)
    {
      SetPixelRed(image,ClampToQuantum(QuantumRange*function(x,y,0)),q);
      SetPixelGreen(image,ClampToQuantum(QuantumRange*function(x,y,1)),q);
      SetPixelBlue(image,ClampToQuantum(QuantumRange*function(x,y,2)),q);
      if (alpha != MagickFalse)
        SetPixelAlpha(image,ClampToQuantum(QuantumRange*function(x,y,3)),q);
      q+=GetPixelChannels(image);
    }
    if (SyncAuthenticPixels(image,exception) == MagickFalse)
      return(DestroyImage(image));
  }
  return(image);
}

static double GetChannelValue(const Image *image,const ssize_t x,
  const ssize_t y,const PixelChannel channel,ExceptionInfo *exception)
{
  const Quantum
    *p;

  p=GetVirtualPixels(image,x,y,1,1,exception);
  if (p == (const Quantum *) NULL)
    return(-1.0);
  return(QuantumScale*(double) GetPixelChannel(image,channel,p));
}

static MagickBooleanType ChannelsEqual(const Image *a,const Image *b,
  const PixelChannel channel,ExceptionInfo *exception)
{
  ssize_t
    x,
    y;

  if ((a->columns != b->columns) || (a->rows != b->rows))
    return(MagickFalse);
  for (y=0; y < (ssize_t) a->rows; y++)
    for (x=0; x < (ssize_t) a->columns; x++)
    {
      const Quantum
        *p;

      Quantum
        value;

      p=GetVirtualPixels(a,x,y,1,1,exception);
      if (p == (const Quantum *) NULL)
        return(MagickFalse);
      value=GetPixelChannel(a,channel,p);
      p=GetVirtualPixels(b,x,y,1,1,exception);
      if ((p == (const Quantum *) NULL) ||
          (value != GetPixelChannel(b,channel,p)))
        return(MagickFalse);
    }
  return(MagickTrue);
}

static double MaxAbsoluteDifference(const Image *a,const Image *b,
  const PixelChannel channel,ExceptionInfo *exception)
{
  double
    maximum;

  ssize_t
    x,
    y;

  maximum=0.0;
  for (y=0; y < (ssize_t) a->rows; y++)
    for (x=0; x < (ssize_t) a->columns; x++)
    {
      double
        delta;

      delta=fabs(GetChannelValue(a,x,y,channel,exception)-
        GetChannelValue(b,x,y,channel,exception));
      if (delta > maximum)
        maximum=delta;
    }
  return(maximum);
}

static double StandardDeviation(const Image *image,const PixelChannel channel,
  const ssize_t x0,const ssize_t x1,ExceptionInfo *exception)
{
  double
    count,
    sum,
    sum_squares;

  ssize_t
    x,
    y;

  count=0.0;
  sum=0.0;
  sum_squares=0.0;
  for (y=0; y < (ssize_t) image->rows; y++)
    for (x=x0; x < x1; x++)
    {
      double
        value;

      value=GetChannelValue(image,x,y,channel,exception);
      sum+=value;
      sum_squares+=value*value;
      count++;
    }
  sum/=count;
  return(sqrt(fabs(sum_squares/count-sum*sum)));
}

static double TexturedPixel(const ssize_t x,const ssize_t y,const ssize_t c)
{
  return(0.5+0.3*sin(0.21*(double) x+0.7*(double) c)*cos(0.13*(double) y)+
    0.15*Noise());
}

static double NoisyFlatPixel(const ssize_t x,const ssize_t y,const ssize_t c)
{
  (void) x;
  (void) y;
  (void) c;
  return(0.5+0.2*Noise());
}

static double NoisyStepPixel(const ssize_t x,const ssize_t y,const ssize_t c)
{
  (void) y;
  (void) c;
  return((x < 32 ? 0.2 : 0.8)+0.04*Noise());
}

static double StepPixel(const ssize_t x,const ssize_t y,const ssize_t c)
{
  (void) y;
  (void) c;
  return(x < 32 ? 0.2 : 0.8);
}

static double ConstantPixel(const ssize_t x,const ssize_t y,const ssize_t c)
{
  (void) x;
  (void) y;
  (void) c;
  return(0.375);
}

static double HiddenColorPixel(const ssize_t x,const ssize_t y,
  const ssize_t c)
{
  /*
    Opaque red on the left; fully transparent green on the right.
  */
  (void) y;
  if (c == 3)
    return(x < 32 ? 1.0 : 0.0);
  if (x < 32)
    return(c == 0 ? 1.0 : 0.0);
  return(c == 1 ? 1.0 : 0.0);
}

int main(int argc,char **argv)
{
  double
    after,
    before,
    delta,
    maximum;

  ExceptionInfo
    *exception;

  Image
    *blur,
    *filtered,
    *guide,
    *image,
    *reference;

  MagickWand
    *guide_wand,
    *wand;

  ssize_t
    x,
    y;

  (void) argc;
  (void) argv;
  MagickWandGenesis();
  exception=AcquireExceptionInfo();
  /*
    1. Near identity with small, nonzero epsilon (self-guided).
  */
  seed=1U;
  image=SynthesizeImage(64,48,MagickFalse,TexturedPixel,exception);
  filtered=GuidedFilterImage(image,(const Image *) NULL,4.0,1.0e-12,1,
    exception);
  maximum=0.0;
  if (filtered != (Image *) NULL)
    {
      maximum=MaxAbsoluteDifference(image,filtered,RedPixelChannel,exception);
      delta=MaxAbsoluteDifference(image,filtered,BluePixelChannel,exception);
      if (delta > maximum)
        maximum=delta;
    }
  Report((filtered != (Image *) NULL) && (maximum <= 1.0e-10+2.0*QuantumScale),
    "identity as epsilon -> 0");
  if (filtered != (Image *) NULL)
    filtered=DestroyImage(filtered);
  /*
    2. A color guide equal to the input is also near identity.
  */
  filtered=GuidedFilterImage(image,image,4.0,1.0e-12,1,exception);
  Report((filtered != (Image *) NULL) && (MaxAbsoluteDifference(image,
    filtered,GreenPixelChannel,exception) <= 0.02),
    "explicit color guide equal to input is near identity");
  if (filtered != (Image *) NULL)
    filtered=DestroyImage(filtered);
  image=DestroyImage(image);
  /*
    3. Smoothing: noise in a flat region is strongly reduced.
  */
  seed=7U;
  image=SynthesizeImage(64,64,MagickFalse,NoisyFlatPixel,exception);
  filtered=GuidedFilterImage(image,(const Image *) NULL,4.0,0.1,1,exception);
  before=StandardDeviation(image,RedPixelChannel,0,64,exception);
  after=filtered != (Image *) NULL ? StandardDeviation(filtered,
    RedPixelChannel,0,64,exception) : before;
  Report(after < 0.25*before,"flat region noise is reduced 4x or more");
  if (filtered != (Image *) NULL)
    filtered=DestroyImage(filtered);
  image=DestroyImage(image);
  /*
    4-5. Edge preservation on a noisy step: flats smooth, the step stays
    sharp, unlike a box/Gaussian blur of the same radius.
  */
  seed=11U;
  image=SynthesizeImage(64,32,MagickFalse,NoisyStepPixel,exception);
  filtered=GuidedFilterImage(image,(const Image *) NULL,6.0,0.01,1,exception);
  blur=BlurImage(image,6.0,3.0,exception);
  maximum=0.0;
  if ((filtered != (Image *) NULL) && (blur != (Image *) NULL))
    {
      double
        blur_step,
        filter_step;

      before=StandardDeviation(image,RedPixelChannel,4,24,exception);
      after=StandardDeviation(filtered,RedPixelChannel,4,24,exception);
      filter_step=GetChannelValue(filtered,33,16,RedPixelChannel,exception)-
        GetChannelValue(filtered,30,16,RedPixelChannel,exception);
      blur_step=GetChannelValue(blur,33,16,RedPixelChannel,exception)-
        GetChannelValue(blur,30,16,RedPixelChannel,exception);
      Report(after < 0.5*before,"noise in the flats of a step is reduced");
      Report((filter_step > 0.55) && (filter_step > blur_step+0.1),
        "step edge is preserved (better than a blur)");
    }
  else
    {
      Report(0,"noise in the flats of a step is reduced");
      Report(0,"step edge is preserved (better than a blur)");
    }
  if (blur != (Image *) NULL)
    blur=DestroyImage(blur);
  if (filtered != (Image *) NULL)
    filtered=DestroyImage(filtered);
  image=DestroyImage(image);
  /*
    6. Constant image is unchanged.
  */
  image=SynthesizeImage(17,13,MagickFalse,ConstantPixel,exception);
  filtered=GuidedFilterImage(image,(const Image *) NULL,3.0,0.01,2,exception);
  Report((filtered != (Image *) NULL) && (MaxAbsoluteDifference(image,
    filtered,RedPixelChannel,exception) <= QuantumScale),
    "constant image is unchanged (with subsampling)");
  if (filtered != (Image *) NULL)
    filtered=DestroyImage(filtered);
  image=DestroyImage(image);
  /*
    7. Subsampling approximates the exact filter.
  */
  seed=3U;
  image=SynthesizeImage(96,64,MagickFalse,TexturedPixel,exception);
  reference=GuidedFilterImage(image,(const Image *) NULL,8.0,0.02,1,exception);
  filtered=GuidedFilterImage(image,(const Image *) NULL,8.0,0.02,2,exception);
  delta=1.0;
  if ((reference != (Image *) NULL) && (filtered != (Image *) NULL))
    {
      double
        sum;

      sum=0.0;
      for (y=0; y < (ssize_t) image->rows; y++)
        for (x=0; x < (ssize_t) image->columns; x++)
        {
          double
            d;

          d=GetChannelValue(reference,x,y,RedPixelChannel,exception)-
            GetChannelValue(filtered,x,y,RedPixelChannel,exception);
          sum+=d*d;
        }
      delta=sqrt(sum/(double) (image->columns*image->rows));
    }
  Report(delta < 0.03,"fast guided filter (s=2) approximates the exact filter");
  if (filtered != (Image *) NULL)
    filtered=DestroyImage(filtered);
  if (reference != (Image *) NULL)
    reference=DestroyImage(reference);
  /*
    8. Channel mask: channels with the copy trait are untouched.
  */
  {
    ChannelType
      channel_mask;

    channel_mask=SetImageChannelMask(image,RedChannel);
    filtered=GuidedFilterImage(image,(const Image *) NULL,4.0,0.05,1,
      exception);
    (void) SetImageChannelMask(image,channel_mask);
    if (filtered != (Image *) NULL)
      (void) SetImageChannelMask(filtered,channel_mask);
    Report((filtered != (Image *) NULL) &&
      (ChannelsEqual(image,filtered,GreenPixelChannel,exception) != MagickFalse)
      && (ChannelsEqual(image,filtered,BluePixelChannel,exception) !=
      MagickFalse) && (MaxAbsoluteDifference(image,filtered,RedPixelChannel,
      exception) > 0.01),"-channel R filters red only");
    if (filtered != (Image *) NULL)
      filtered=DestroyImage(filtered);
  }
  /*
    9. Guide dimensions must match.
  */
  guide=SynthesizeImage(10,10,MagickFalse,ConstantPixel,exception);
  ClearMagickException(exception);
  filtered=GuidedFilterImage(image,guide,4.0,0.01,1,exception);
  Report((filtered == (Image *) NULL) && (exception->severity == ImageError),
    "mismatched guide size is rejected");
  ClearMagickException(exception);
  if (filtered != (Image *) NULL)
    filtered=DestroyImage(filtered);
  guide=DestroyImage(guide);
  image=DestroyImage(image);
  /*
    10. A separate (gray) guide transfers its edge to the filtered input.
  */
  seed=5U;
  image=SynthesizeImage(64,32,MagickFalse,NoisyFlatPixel,exception);
  guide=SynthesizeImage(64,32,MagickFalse,StepPixel,exception);
  (void) SetImageArtifact(image,"guided-filter:mode","gray");
  filtered=GuidedFilterImage(image,guide,6.0,0.01,1,exception);
  Report((filtered != (Image *) NULL) && (StandardDeviation(filtered,
    RedPixelChannel,4,26,exception) < 0.5*StandardDeviation(image,
    RedPixelChannel,4,26,exception)),"gray guide image smooths the input");
  if (filtered != (Image *) NULL)
    filtered=DestroyImage(filtered);
  /*
    11. Color guide mode via artifact.
  */
  (void) SetImageArtifact(image,"guided-filter:mode","color");
  filtered=GuidedFilterImage(image,guide,6.0,0.01,3,exception);
  Report(filtered != (Image *) NULL,"color guidance mode with subsampling");
  if (filtered != (Image *) NULL)
    filtered=DestroyImage(filtered);
  guide=DestroyImage(guide);
  image=DestroyImage(image);
  /*
    12. Alpha: hidden colors under full transparency do not bleed.
  */
  image=SynthesizeImage(64,16,MagickTrue,HiddenColorPixel,exception);
  filtered=GuidedFilterImage(image,(const Image *) NULL,6.0,0.5,1,exception);
  Report((filtered != (Image *) NULL) &&
    (GetChannelValue(filtered,31,8,GreenPixelChannel,exception) < 0.01) &&
    (GetChannelValue(filtered,31,8,RedPixelChannel,exception) > 0.99) &&
    (GetChannelValue(filtered,31,8,AlphaPixelChannel,exception) < 0.99),
    "alpha is filtered and hidden colors do not bleed");
  if (filtered != (Image *) NULL)
    filtered=DestroyImage(filtered);
  image=DestroyImage(image);
  /*
    13-14. MagickWand API, self-guided and with a guide wand.
  */
  seed=9U;
  image=SynthesizeImage(40,30,MagickFalse,TexturedPixel,exception);
  wand=NewMagickWandFromImage(image);
  guide_wand=NewMagickWandFromImage(image);
  image=DestroyImage(image);
  Report(MagickGuidedFilterImage(wand,(const MagickWand *) NULL,3.0,0.01,1) !=
    MagickFalse,"MagickGuidedFilterImage self-guided");
  Report(MagickGuidedFilterImage(wand,guide_wand,3.0,0.01,2) != MagickFalse,
    "MagickGuidedFilterImage with a guide wand");
  guide_wand=DestroyMagickWand(guide_wand);
  wand=DestroyMagickWand(wand);
  exception=DestroyExceptionInfo(exception);
  MagickWandTerminus();
  return(failures == 0 ? 0 : 1);
}
