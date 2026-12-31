/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                AAA   N   N   AAA   L      Y   Y  ZZZZZ  EEEEE               %
%               A   A  NN  N  A   A  L       Y Y      ZZ  E                   %
%               AAAAA  N N N  AAAAA  L        Y     ZZZ   EEE                 %
%               A   A  N  NN  A   A  L        Y    ZZ     E                   %
%               A   A  N   N  A   A  LLLLL    Y    ZZZZZ  EEEEE               %
%                                                                             %
%                             Analyze An Image                                %
%                                                                             %
%                             Software Design                                 %
%                               Bill Corbis                                   %
%                              December 1998                                  %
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
*/

/*
  Include declarations.
*/
#include "MagickCore/studio.h"
#include "MagickCore/MagickCore.h"
#include "MagickCore/thread-private.h"

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%   a n a l y z e I m a g e                                                   %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  analyzeImage() computes the brightness and saturation mean,  standard
%  deviation, kurtosis and skewness and stores these values as attributes 
%  of the image.
%
%  The format of the analyzeImage method is:
%
%      size_t analyzeImage(Image *images,const int argc,char **argv,
%        ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image: the address of a structure of type Image.
%
%    o argc: Specifies a pointer to an integer describing the number of
%      elements in the argument vector.
%
%    o argv: Specifies a pointer to a text array containing the command line
%      arguments.
%
%    o exception: return any errors or warnings in this structure.
%
*/

typedef struct _StatisticsInfo
{
  double
    area,
    mean,
    moment[5],  /* sums of powers of deviations from the mean, 2 through 4 */
    standard_deviation,
    kurtosis,
    skewness;
} StatisticsInfo;

/*
  Accumulate central moments directly.  Deriving them from raw power sums
  subtracts nearly equal numbers, which loses all precision (or takes the square
  root of a negative number) when the variance is small relative to the mean.
*/
static inline void AddStatisticsSample(StatisticsInfo *statistics,
  const double value)
{
  double
    area,
    delta,
    ratio,
    term;

  area=statistics->area+1.0;
  delta=value-statistics->mean;
  ratio=delta/area;
  term=delta*ratio*statistics->area;
  statistics->moment[4]+=term*ratio*ratio*(area*area-3.0*area+3.0)+6.0*ratio*
    ratio*statistics->moment[2]-4.0*ratio*statistics->moment[3];
  statistics->moment[3]+=term*ratio*(area-2.0)-3.0*ratio*statistics->moment[2];
  statistics->moment[2]+=term;
  statistics->mean+=ratio;
  statistics->area=area;
}

static inline void MergeStatistics(StatisticsInfo *statistics,
  const StatisticsInfo *source)
{
  double
    area,
    delta,
    p,
    q,
    ratio,
    term;

  if (source->area <= 0.0)
    return;
  if (statistics->area <= 0.0)
    {
      *statistics=(*source);
      return;
    }
  area=statistics->area+source->area;
  p=statistics->area;
  q=source->area;
  delta=source->mean-statistics->mean;
  ratio=delta/area;
  term=delta*ratio*p*q;
  statistics->moment[4]+=source->moment[4]+term*ratio*ratio*(p*p-p*q+q*q)+6.0*
    ratio*ratio*(p*p*source->moment[2]+q*q*statistics->moment[2])+4.0*ratio*
    (p*source->moment[3]-q*statistics->moment[3]);
  statistics->moment[3]+=source->moment[3]+term*ratio*(p-q)+3.0*ratio*
    (p*source->moment[2]-q*statistics->moment[2]);
  statistics->moment[2]+=source->moment[2]+term;
  statistics->mean+=ratio*q;
  statistics->area=area;
}

static inline void FinalizeStatistics(StatisticsInfo *statistics)
{
  double
    variance;

  if (statistics->area <= 0.0)
    return;
  variance=statistics->moment[2]/statistics->area;
  statistics->standard_deviation=sqrt(variance);
  if (statistics->standard_deviation < (MagickEpsilon*(double) QuantumRange))
    {
      /*
        Only rounding error of the colorspace conversion remains.
      */
      statistics->standard_deviation=0.0;
      return;
    }
  statistics->kurtosis=statistics->moment[4]/statistics->area/(variance*
    variance)-3.0;
  statistics->skewness=statistics->moment[3]/statistics->area/(variance*
    statistics->standard_deviation);
}

ModuleExport size_t analyzeImage(Image **images,const int argc,
  const char **argv,ExceptionInfo *exception)
{
#define AnalyzeImageFilterTag  "Filter/Analyze"

  char
    text[MagickPathExtent];

  Image
    *image;

  MagickBooleanType
    status;

  MagickOffsetType
    progress;

  assert(images != (Image **) NULL);
  assert(*images != (Image *) NULL);
  assert((*images)->signature == MagickCoreSignature);
  (void) argc;
  (void) argv;
  image=(*images);
  status=MagickTrue;
  progress=0;
  for ( ; image != (Image *) NULL; image=GetNextImageInList(image))
  {
    CacheView
      *image_view;

    ssize_t
      y;

    StatisticsInfo
      brightness,
      saturation;

    if (status == MagickFalse)
      continue;
    (void) memset(&brightness,0,sizeof(brightness));
    (void) memset(&saturation,0,sizeof(saturation));
    status=MagickTrue;
    image_view=AcquireVirtualCacheView(image,exception);
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  #pragma omp parallel for schedule(static) \
    shared(status,brightness,saturation) \
    magick_number_threads(image,image,image->rows,1)
#endif
    for (y=0; y < (ssize_t) image->rows; y++)
    {
      const Quantum
        *p;

      ssize_t
        x;

      StatisticsInfo
        local_brightness,
        local_saturation;

      if (status == MagickFalse)
        continue;
      p=GetCacheViewVirtualPixels(image_view,0,y,image->columns,1,exception);
      if (p == (const Quantum *) NULL)
        {
          status=MagickFalse;
          continue;
        }
      (void) memset(&local_brightness,0,sizeof(local_brightness));
      (void) memset(&local_saturation,0,sizeof(local_saturation));
      for (x=0; x < (ssize_t) image->columns; x++)
      {
        double
          b,
          h,
          s;

        ConvertRGBToHSL(GetPixelRed(image,p),GetPixelGreen(image,p),
          GetPixelBlue(image,p),&h,&s,&b);
        AddStatisticsSample(&local_brightness,(double) QuantumRange*b);
        AddStatisticsSample(&local_saturation,(double) QuantumRange*s);
        p+=(ptrdiff_t) GetPixelChannels(image);
      }
#if defined(MAGICKCORE_OPENMP_SUPPORT)
      #pragma omp critical (analyzeImage)
#endif
      {
        MergeStatistics(&brightness,&local_brightness);
        MergeStatistics(&saturation,&local_saturation);
      }
    }
    image_view=DestroyCacheView(image_view);
    if (status == MagickFalse)
      continue;
    FinalizeStatistics(&brightness);
    FinalizeStatistics(&saturation);
    (void) FormatLocaleString(text,MagickPathExtent,"%g",brightness.mean);
    (void) SetImageProperty(image,"filter:brightness.mean",text,exception);
    (void) FormatLocaleString(text,MagickPathExtent,"%g",
      brightness.standard_deviation);
    (void) SetImageProperty(image,"filter:brightness.standard-deviation",text,
      exception);
    (void) FormatLocaleString(text,MagickPathExtent,"%g",brightness.kurtosis);
    (void) SetImageProperty(image,"filter:brightness.kurtosis",text,exception);
    (void) FormatLocaleString(text,MagickPathExtent,"%g",brightness.skewness);
    (void) SetImageProperty(image,"filter:brightness.skewness",text,exception);
    (void) FormatLocaleString(text,MagickPathExtent,"%g",saturation.mean);
    (void) SetImageProperty(image,"filter:saturation.mean",text,exception);
    (void) FormatLocaleString(text,MagickPathExtent,"%g",
      saturation.standard_deviation);
    (void) SetImageProperty(image,"filter:saturation.standard-deviation",text,
      exception);
    (void) FormatLocaleString(text,MagickPathExtent,"%g",saturation.kurtosis);
    (void) SetImageProperty(image,"filter:saturation.kurtosis",text,exception);
    (void) FormatLocaleString(text,MagickPathExtent,"%g",saturation.skewness);
    (void) SetImageProperty(image,"filter:saturation.skewness",text,exception);
    if (image->progress_monitor != (MagickProgressMonitor) NULL)
      {
        MagickBooleanType
          proceed;

#if defined(MAGICKCORE_OPENMP_SUPPORT)
        #pragma omp atomic
#endif
        progress++;
        proceed=SetImageProgress(image,AnalyzeImageFilterTag,progress,
          GetImageListLength(image));
        if (proceed == MagickFalse)
          status=MagickFalse;
      }
  }
  return(MagickImageFilterSignature);
}
