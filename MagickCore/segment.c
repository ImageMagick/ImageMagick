/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%               SSSSS  EEEEE   GGGG  M   M  EEEEE  N   N  TTTTT               %
%               SS     E      G      MM MM  E      NN  N    T                 %
%                SSS   EEE    G GGG  M M M  EEE    N N N    T                 %
%                  SS  E      G   G  M   M  E      N  NN    T                 %
%               SSSSS  EEEEE   GGGG  M   M  EEEEE  N   N    T                 %
%                                                                             %
%                                                                             %
%    MagickCore Methods to Segment an Image with Thresholding Fuzzy c-Means   %
%                                                                             %
%                              Software Design                                %
%                                   Cristy                                    %
%                                April 1993                                   %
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
%  Segment segments an image by analyzing the histograms of the color
%  components and identifying units that are homogeneous with the fuzzy
%  c-means technique.  The scale-space filter analyzes the histograms of
%  the three color components of the image and identifies a set of
%  classes.  The mean color of all pixels within the extents of a particular
%  class is the initial color associated with the class.  The class colors are
%  refined with the fuzzy c-means technique and overlapping classes are merged.
%  Finally, each pixel is assigned to the closest class.
%
%  The fuzzy c-Means algorithm can be summarized as follows:
%
%    o Build a histogram, one for each color component of the image.
%
%    o For each histogram, successively apply the scale-space filter and
%      build an interval tree of zero crossings in the second derivative
%      at each scale.  Analyze this scale-space ''fingerprint'' to
%      determine which peaks and valleys in the histogram are most
%      predominant.
%
%    o The fingerprint defines intervals on the axis of the histogram.
%      Each interval contains either a minima or a maxima in the original
%      signal.  Split the axis midway between adjacent maxima intervals into
%      one region per maxima.  Each combination of a red, green, and blue
%      region that contains enough pixels is a class.
%
%    o Starting with the mean color of each class, iterate the fuzzy c-Means
%      technique to refine the class centers.  Merge any classes that overlap
%      because the regions split a single group of colors.  Finally, assign
%      each pixel to the class of which its fuzzy membership is greatest.
%
%  The fuzzy c-Means technique attempts to cluster a pixel by finding
%  the local minima of the generalized within group sum of squared error
%  objective function.  A pixel is assigned to the closest class of
%  which the fuzzy membership has a maximum value.
%
%  Segment is strongly based on software written by Andy Gallo,
%  University of Delaware.
%
%  The following reference was used in creating this program:
%
%    Young Won Lim, Sang Uk Lee, "On The Color Image Segmentation
%    Algorithm Based on the Thresholding and the Fuzzy c-Means
%    Techniques", Pattern Recognition, Volume 23, Number 9, pages
%    935-952, 1990.
%
%
*/

#include "MagickCore/studio.h"
#include "MagickCore/cache.h"
#include "MagickCore/color.h"
#include "MagickCore/colormap.h"
#include "MagickCore/colorspace.h"
#include "MagickCore/colorspace-private.h"
#include "MagickCore/exception.h"
#include "MagickCore/exception-private.h"
#include "MagickCore/image.h"
#include "MagickCore/image-private.h"
#include "MagickCore/memory_.h"
#include "MagickCore/memory-private.h"
#include "MagickCore/monitor.h"
#include "MagickCore/monitor-private.h"
#include "MagickCore/pixel-accessor.h"
#include "MagickCore/quantize.h"
#include "MagickCore/quantum.h"
#include "MagickCore/quantum-private.h"
#include "MagickCore/resource_.h"
#include "MagickCore/segment.h"
#include "MagickCore/string_.h"
#include "MagickCore/thread-private.h"
#include "MagickCore/timer-private.h"

/*
  Define declarations.
*/
#define ColorCells  32768
#define MaxClusters  256
#define MaxDimension  3
#define DeltaTau  0.5f
#define MinimumTau  5.0
#define ReferenceExtent  1048576.0
#define Tau  15.0f
#define WeightingExponent  2.0

/*
  Typedef declarations.
*/
typedef struct _ExtentPacket
{
  double
    center;

  ssize_t
    index,
    left,
    right;
} ExtentPacket;

typedef struct _Cluster
{
  struct _Cluster
    *next;

  ExtentPacket
    red,
    green,
    blue;

  ssize_t
    count,
    id;
} Cluster;

typedef struct _ClusterCell
{
  double
    red,
    green,
    blue;

  ssize_t
    count,
    id;
} ClusterCell;

typedef struct _IntervalTree
{
  double
    tau;

  ssize_t
    left,
    right;

  double
    mean_stability,
    stability;

  struct _IntervalTree
    *sibling,
    *child;
} IntervalTree;

typedef struct _ZeroCrossing
{
  double
    tau,
    histogram[256];

  short
    crossings[256];
} ZeroCrossing;

/*
  Constant declarations.
*/
static const int
  Blue = 2,
  Green = 1,
  Red = 0,
  SafeMargin = 3,
  TreeLength = 600;

/*
  Method prototypes.
*/
static double
  OptimalTau(const ssize_t *,const double,const double,const double,
    const double,short *);

static size_t
  DefineRegions(const short *,ExtentPacket *,short *),
  MergeClusters(const ClusterCell *,const size_t,const size_t,
    double (*)[MaxDimension],size_t *,ssize_t *);

static ssize_t
  DefineRegion(const short *,ExtentPacket *);

static void
  FreeNodes(IntervalTree *),
  InitializeHistogram(const Image *,ssize_t **,ExceptionInfo *),
  RefineCenters(const Image *,const ClusterCell *,const size_t,const size_t,
    double (*)[MaxDimension]),
  ScaleSpace(const ssize_t *,const double,double *),
  ZeroCrossHistogram(double *,const double,short *);

static inline void AccumulateColor(ClusterCell *cell,const ssize_t red,
  const ssize_t green,const ssize_t blue)
{
  cell->red+=(double) red;
  cell->green+=(double) green;
  cell->blue+=(double) blue;
  cell->count++;
}

static inline double CenterDistance(const double *center,const double red,
  const double green,const double blue)
{
  double
    delta,
    distance;

  delta=red-center[Red];
  distance=delta*delta;
  delta=green-center[Green];
  distance+=delta*delta;
  delta=blue-center[Blue];
  distance+=delta*delta;
  return(distance);
}

static inline size_t ColorCellIndex(const ssize_t red,const ssize_t green,
  const ssize_t blue)
{
  /*
    Index the coarse color histogram: 5 bits per color component.
  */
  return((size_t) (((red >> 3) << 10) | ((green >> 3) << 5) | (blue >> 3)));
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
+   C l a s s i f y                                                           %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  Classify() defines one or more classes.  Each combination of a red, green,
%  and blue histogram region that holds enough pixels seeds a class.  The fuzzy
%  c-Means technique refines the class centers, classes that overlap are merged,
%  and each pixel is then assigned to the class of which it has the greatest
%  membership.
%
%  The format of the Classify method is:
%
%      MagickBooleanType Classify(Image *image,short **extrema,
%        const double cluster_threshold,const MagickBooleanType verbose,
%        ExceptionInfo *exception)
%
%  A description of each parameter follows.
%
%    o image: the image.
%
%    o extrema:  Specifies a pointer to an array of integers.  They
%      represent the peaks and valleys of the histogram for each color
%      component.
%
%    o cluster_threshold:  This double represents the minimum number of
%      pixels contained in a hexahedra before it can be considered valid
%      (expressed as a percentage).
%
%    o verbose:  A value greater than zero prints detailed information about
%      the identified classes.
%
%    o exception: return any errors or warnings in this structure.
%
*/
static MagickBooleanType Classify(Image *image,short **extrema,
  const double cluster_threshold,const MagickBooleanType verbose,
  ExceptionInfo *exception)
{
#define SegmentImageTag  "Segment/Image"
#define ThrowClassifyException(severity,tag,label) \
{\
  if (colors != (ClusterCell *) NULL) \
    colors=(ClusterCell *) RelinquishMagickMemory(colors); \
  if (cells != (ClusterCell *) NULL) \
    cells=(ClusterCell *) RelinquishMagickMemory(cells); \
  ThrowBinaryException(severity,tag,label); \
}

  CacheView
    *image_view;

  ClusterCell
    *cells,
    *colors,
    total;

  double
    centers[MaxClusters][MaxDimension],
    threshold_count;

  ExtentPacket
    regions[MaxDimension][256];

  MagickBooleanType
    status,
    time_limit_exceeded;

  MagickOffsetType
    progress;

  short
    map[MaxDimension][256];

  size_t
    counts[MaxClusters],
    number_cells,
    number_clusters,
    number_colors,
    number_regions[MaxDimension],
    number_seeds;

  ssize_t
    i,
    labels[MaxClusters],
    y;

  /*
    Form clusters: each cell is the intersection of a red, green, and blue
    region.
  */
  cells=(ClusterCell *) NULL;
  colors=(ClusterCell *) NULL;
  number_cells=1;
  for (i=0; i < MaxDimension; i++)
  {
    number_regions[i]=DefineRegions(extrema[i],regions[i],map[i]);
    number_cells*=number_regions[i];
  }
  cells=(ClusterCell *) AcquireQuantumMemory(number_cells,sizeof(*cells));
  colors=(ClusterCell *) AcquireQuantumMemory(ColorCells,sizeof(*colors));
  if ((cells == (ClusterCell *) NULL) || (colors == (ClusterCell *) NULL))
    ThrowClassifyException(ResourceLimitError,"MemoryAllocationFailed",
      image->filename);
  (void) memset(cells,0,number_cells*sizeof(*cells));
  (void) memset(colors,0,ColorCells*sizeof(*colors));
  (void) memset(&total,0,sizeof(total));
  /*
    Count the pixels for each cluster and accumulate a coarse color histogram.
  */
  status=MagickTrue;
  time_limit_exceeded=MagickFalse;
  progress=0;
  image_view=AcquireVirtualCacheView(image,exception);
  if (image_view == (CacheView *) NULL)
    ThrowClassifyException(ResourceLimitError,"MemoryAllocationFailed",
      image->filename);
  for (y=0; y < (ssize_t) image->rows; y++)
  {
    const Quantum
      *p;

    ssize_t
      x;

    /*
      Virtual pixel reads do not enforce the time resource limit, so check the
      deadline here, independently of whether a progress monitor is installed.
    */
    if (IsImageTTLExpired(image) != MagickFalse)
      {
        time_limit_exceeded=MagickTrue;
        break;
      }
    p=GetCacheViewVirtualPixels(image_view,0,y,image->columns,1,exception);
    if (p == (const Quantum *) NULL)
      {
        status=MagickFalse;
        break;
      }
    for (x=0; x < (ssize_t) image->columns; x++)
    {
      ssize_t
        blue,
        cell,
        green,
        red;

      red=(ssize_t) ScaleQuantumToChar(GetPixelRed(image,p));
      green=(ssize_t) ScaleQuantumToChar(GetPixelGreen(image,p));
      blue=(ssize_t) ScaleQuantumToChar(GetPixelBlue(image,p));
      cell=((ssize_t) map[Red][red]*(ssize_t) number_regions[Green]+
        (ssize_t) map[Green][green])*(ssize_t) number_regions[Blue]+
        (ssize_t) map[Blue][blue];
      AccumulateColor(cells+cell,red,green,blue);
      AccumulateColor(colors+ColorCellIndex(red,green,blue),red,green,blue);
      AccumulateColor(&total,red,green,blue);
      p+=(ptrdiff_t) GetPixelChannels(image);
    }
    if (image->progress_monitor != (MagickProgressMonitor) NULL)
      {
        progress++;
        status=SetImageProgress(image,SegmentImageTag,progress,2*image->rows);
        if (status == MagickFalse)
          break;
      }
  }
  image_view=DestroyCacheView(image_view);
  if (time_limit_exceeded != MagickFalse)
    ThrowClassifyException(ResourceLimitError,"TimeLimitExceeded",
      image->filename);
  if (status == MagickFalse)
    {
      colors=(ClusterCell *) RelinquishMagickMemory(colors);
      cells=(ClusterCell *) RelinquishMagickMemory(cells);
      return(MagickFalse);
    }
  /*
    Remove clusters that do not meet minimum cluster threshold.
  */
  threshold_count=(double) total.count*cluster_threshold/100.0;
  number_clusters=0;
  for (i=0; i < (ssize_t) number_cells; i++)
  {
    if ((cells[i].count == 0) || ((double) cells[i].count < threshold_count))
      {
        cells[i].id=(-1);
        continue;
      }
    cells[i].red/=(double) cells[i].count;
    cells[i].green/=(double) cells[i].count;
    cells[i].blue/=(double) cells[i].count;
    cells[i].id=(ssize_t) number_clusters++;
  }
  if (number_clusters == 0)
    {
      /*
        No cluster qualifies: the image is a single class whose color is the
        mean of the image.
      */
      for (i=0; i < MaxDimension; i++)
      {
        number_regions[i]=1;
        regions[i][0].left=0;
        regions[i][0].right=255;
      }
      number_cells=1;
      number_clusters=1;
      cells[0]=total;
      cells[0].red/=(double) total.count;
      cells[0].green/=(double) total.count;
      cells[0].blue/=(double) total.count;
    }
  if (number_clusters > MaxClusters)
    ThrowClassifyException(ImageError,"TooManyClusters",image->filename);
  /*
    Refine the cluster centers, merge the clusters that overlap, and refine the
    centers of those that remain.
  */
  for (i=0; i < (ssize_t) number_cells; i++)
    if (cells[i].id >= 0)
      {
        centers[cells[i].id][Red]=cells[i].red;
        centers[cells[i].id][Green]=cells[i].green;
        centers[cells[i].id][Blue]=cells[i].blue;
      }
  number_colors=0;
  for (i=0; i < ColorCells; i++)
  {
    if (colors[i].count == 0)
      continue;
    colors[number_colors].red=colors[i].red/(double) colors[i].count;
    colors[number_colors].green=colors[i].green/(double) colors[i].count;
    colors[number_colors].blue=colors[i].blue/(double) colors[i].count;
    colors[number_colors].count=colors[i].count;
    number_colors++;
  }
  RefineCenters(image,colors,number_colors,number_clusters,centers);
  number_seeds=number_clusters;
  number_clusters=MergeClusters(colors,number_colors,number_seeds,centers,
    counts,labels);
  if (number_clusters != number_seeds)
    RefineCenters(image,colors,number_colors,number_clusters,centers);
  for (i=0; i < (ssize_t) number_cells; i++)
    if (cells[i].id >= 0)
      cells[i].id=labels[cells[i].id];
  if (verbose != MagickFalse)
    {
      /*
        Print cluster statistics.
      */
      (void) FormatLocaleFile(stdout,"Fuzzy C-means Statistics\n");
      (void) FormatLocaleFile(stdout,"===================\n\n");
      (void) FormatLocaleFile(stdout,"\tCluster Threshold = %g\n",(double)
        cluster_threshold);
      (void) FormatLocaleFile(stdout,"\tWeighting Exponent = %g\n",(double)
        WeightingExponent);
      (void) FormatLocaleFile(stdout,"\tTotal Number of Clusters = %.17g\n\n",
        (double) number_clusters);
      /*
        Print the total number of points per cluster.
      */
      (void) FormatLocaleFile(stdout,"\n\nNumber of Vectors Per Cluster\n");
      (void) FormatLocaleFile(stdout,"=============================\n\n");
      for (i=0; i < (ssize_t) number_clusters; i++)
        (void) FormatLocaleFile(stdout,"Cluster #%.17g = %.17g\n",(double) i,
          (double) counts[i]);
      /*
        Print the cluster extents.
      */
      (void) FormatLocaleFile(stdout,
        "\n\n\nCluster Extents:        (Vector Size: %d)\n",MaxDimension);
      (void) FormatLocaleFile(stdout,"================");
      for (i=0; i < (ssize_t) number_clusters; i++)
      {
        ssize_t
          j;

        /*
          A cluster may be the union of several regions.
        */
        (void) FormatLocaleFile(stdout,"\n\nCluster #%.17g\n\n",(double) i);
        for (j=0; j < (ssize_t) number_cells; j++)
        {
          const ExtentPacket
            *blue,
            *green,
            *red;

          if (cells[j].id != i)
            continue;
          blue=regions[Blue]+(size_t) j % number_regions[Blue];
          green=regions[Green]+((size_t) j/number_regions[Blue]) %
            number_regions[Green];
          red=regions[Red]+(size_t) j/number_regions[Blue]/
            number_regions[Green];
          (void) FormatLocaleFile(stdout,
            "%.17g-%.17g  %.17g-%.17g  %.17g-%.17g\n",(double) red->left,
            (double) red->right,(double) green->left,(double) green->right,
            (double) blue->left,(double) blue->right);
        }
      }
      /*
        Print the cluster center values.
      */
      (void) FormatLocaleFile(stdout,
        "\n\n\nCluster Center Values:        (Vector Size: %d)\n",MaxDimension);
      (void) FormatLocaleFile(stdout,"=====================");
      for (i=0; i < (ssize_t) number_clusters; i++)
      {
        (void) FormatLocaleFile(stdout,"\n\nCluster #%.17g\n\n",(double) i);
        (void) FormatLocaleFile(stdout,"%g  %g  %g\n",centers[i][Red],
          centers[i][Green],centers[i][Blue]);
      }
      (void) FormatLocaleFile(stdout,"\n");
    }
  /*
    Allocate image colormap.
  */
  if (AcquireImageColormap(image,number_clusters,exception) == MagickFalse)
    ThrowClassifyException(ResourceLimitError,"MemoryAllocationFailed",
      image->filename);
  for (i=0; i < (ssize_t) number_clusters; i++)
  {
    image->colormap[i].red=(double) ScaleCharToQuantum((unsigned char)
      (centers[i][Red]+0.5));
    image->colormap[i].green=(double) ScaleCharToQuantum((unsigned char)
      (centers[i][Green]+0.5));
    image->colormap[i].blue=(double) ScaleCharToQuantum((unsigned char)
      (centers[i][Blue]+0.5));
  }
  /*
    Assign each pixel to the class with the greatest fuzzy membership.  For
    fixed centers that is always the class with the nearest center.
  */
  image_view=AcquireAuthenticCacheView(image,exception);
  if (image_view == (CacheView *) NULL)
    ThrowClassifyException(ResourceLimitError,"MemoryAllocationFailed",
      image->filename);
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  #pragma omp parallel for schedule(static) shared(progress,status) \
    magick_number_threads(image,image,image->rows,1)
#endif
  for (y=0; y < (ssize_t) image->rows; y++)
  {
    Quantum
      *magick_restrict q;

    ssize_t
      x;

    if (status == MagickFalse)
      continue;
    if (IsImageTTLExpired(image) != MagickFalse)
      {
        time_limit_exceeded=MagickTrue;
        status=MagickFalse;
        continue;
      }
    q=GetCacheViewAuthenticPixels(image_view,0,y,image->columns,1,exception);
    if (q == (Quantum *) NULL)
      {
        status=MagickFalse;
        continue;
      }
    for (x=0; x < (ssize_t) image->columns; x++)
    {
      double
        blue,
        green,
        minimum_distance,
        red;

      ssize_t
        id,
        j;

      red=(double) ScaleQuantumToChar(GetPixelRed(image,q));
      green=(double) ScaleQuantumToChar(GetPixelGreen(image,q));
      blue=(double) ScaleQuantumToChar(GetPixelBlue(image,q));
      id=0;
      minimum_distance=CenterDistance(centers[0],red,green,blue);
      for (j=1; j < (ssize_t) number_clusters; j++)
      {
        double
          distance;

        distance=CenterDistance(centers[j],red,green,blue);
        if (distance < minimum_distance)
          {
            minimum_distance=distance;
            id=j;
          }
      }
      /*
        Classify this pixel.
      */
      SetPixelIndex(image,(Quantum) id,q);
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
        proceed=SetImageProgress(image,SegmentImageTag,progress,2*image->rows);
        if (proceed == MagickFalse)
          status=MagickFalse;
      }
  }
  image_view=DestroyCacheView(image_view);
  if (time_limit_exceeded != MagickFalse)
    (void) ThrowMagickException(exception,GetMagickModule(),ResourceLimitError,
      "TimeLimitExceeded","`%s'",image->filename);
  else
    if (SyncImage(image,exception) == MagickFalse)
      status=MagickFalse;
  /*
    Relinquish resources.
  */
  colors=(ClusterCell *) RelinquishMagickMemory(colors);
  cells=(ClusterCell *) RelinquishMagickMemory(cells);
  return(status);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
+   C o n s o l i d a t e C r o s s i n g s                                   %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  ConsolidateCrossings() traces each zero crossing to the next finer scale.  A
%  crossing only matches one with the same direction, and matches never pass one
%  another, so that peaks and valleys keep their identity across scales.
%
%  The format of the ConsolidateCrossings method is:
%
%      ConsolidateCrossings(ZeroCrossing *zero_crossing,
%        const size_t number_crossings)
%
%  A description of each parameter follows.
%
%    o zero_crossing: Specifies an array of structures of type ZeroCrossing.
%
%    o number_crossings: This size_t specifies the number of elements
%      in the zero_crossing array.
%
*/
static void ConsolidateCrossings(ZeroCrossing *zero_crossing,
  const size_t number_crossings)
{
  short
    crossings[256];

  ssize_t
    i,
    j,
    k;

  /*
    Consolidate zero crossings.
  */
  for (i=(ssize_t) number_crossings-1; i >= 0; i--)
  {
    ssize_t
      previous;

    previous=(-1);
    (void) memset(crossings,0,sizeof(crossings));
    for (j=0; j <= 255; j++)
    {
      ssize_t
        nearest;

      if (zero_crossing[i].crossings[j] == 0)
        continue;
      /*
        Find the entry that is closest to j, crosses zero in the same direction,
        and is to the right of the previous match.
      */
      nearest=(-1);
      for (k=previous+1; k <= 255; k++)
        if ((zero_crossing[i+1].crossings[k] ==
             zero_crossing[i].crossings[j]) &&
            ((nearest < 0) || (MagickAbsoluteValue(k-j) <
             MagickAbsoluteValue(nearest-j))))
          nearest=k;
      if (nearest < 0)
        continue;
      crossings[nearest]=zero_crossing[i].crossings[j];
      previous=nearest;
    }
    (void) memcpy(zero_crossing[i].crossings,crossings,sizeof(crossings));
  }
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
+   D e f i n e R e g i o n                                                   %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  DefineRegion() defines the left and right boundaries of a peak region.
%
%  The format of the DefineRegion method is:
%
%      ssize_t DefineRegion(const short *extrema,ExtentPacket *extents)
%
%  A description of each parameter follows.
%
%    o extrema:  Specifies a pointer to an array of integers.  They
%      represent the peaks and valleys of the histogram for each color
%      component.
%
%    o extents:  This pointer to an ExtentPacket represent the extends
%      of a particular peak or valley of a color component.
%
*/
static ssize_t DefineRegion(const short *extrema,ExtentPacket *extents)
{
  /*
    Initialize to default values.
  */
  extents->left=0;
  extents->center=0.0;
  extents->right=255;
  /*
    Find the left side (maxima).
  */
  for ( ; extents->index <= 255; extents->index++)
    if (extrema[extents->index] > 0)
      break;
  if (extents->index > 255)
    return(MagickFalse);  /* no left side - no region exists */
  extents->left=extents->index;
  /*
    Find the right side (minima).
  */
  for ( ; extents->index <= 255; extents->index++)
    if (extrema[extents->index] < 0)
      break;
  extents->right=extents->index-1;
  return(MagickTrue);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
+   D e f i n e R e g i o n s                                                 %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  DefineRegions() partitions the intensity range of a color component into one
%  region for each peak.  Neighboring regions meet halfway across the valley
%  between their peaks so that every intensity belongs to exactly one region.
%  The number of regions is returned.
%
%  The format of the DefineRegions method is:
%
%      size_t DefineRegions(const short *extrema,ExtentPacket *regions,
%        short *map)
%
%  A description of each parameter follows.
%
%    o extrema:  Specifies a pointer to an array of integers.  They
%      represent the peaks and valleys of the histogram for each color
%      component.  At least one peak is required.
%
%    o regions:  return the extents of each region here.  The array must have
%      at least 256 elements.
%
%    o map:  return the region index of each of the 256 intensities here.
%
*/
static size_t DefineRegions(const short *extrema,ExtentPacket *regions,
  short *map)
{
  ExtentPacket
    region;

  size_t
    number_regions;

  ssize_t
    i,
    j;

  number_regions=0;
  (void) memset(&region,0,sizeof(region));
  while (DefineRegion(extrema,&region) != 0)
    regions[number_regions++]=region;
  regions[0].left=0;
  for (i=1; i < (ssize_t) number_regions; i++)
  {
    regions[i-1].right=(regions[i-1].right+regions[i].left)/2;
    regions[i].left=regions[i-1].right+1;
  }
  regions[number_regions-1].right=255;
  for (i=0; i < (ssize_t) number_regions; i++)
    for (j=regions[i].left; j <= regions[i].right; j++)
      map[j]=(short) i;
  return(number_regions);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
+   D e r i v a t i v e H i s t o g r a m                                     %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  DerivativeHistogram() determines the derivative of the histogram using
%  central differencing.
%
%  The format of the DerivativeHistogram method is:
%
%      DerivativeHistogram(const double *histogram,
%        double *derivative)
%
%  A description of each parameter follows.
%
%    o histogram: Specifies an array of doubles representing the number
%      of pixels for each intensity of a particular color component.
%
%    o derivative: This array of doubles is initialized by
%      DerivativeHistogram to the derivative of the histogram using central
%      differencing.
%
*/
static void DerivativeHistogram(const double *histogram,
  double *derivative)
{
  ssize_t
    i,
    n;

  /*
    Compute endpoints using second order polynomial interpolation.
  */
  n=255;
  derivative[0]=(-1.5*histogram[0]+2.0*histogram[1]-0.5*histogram[2]);
  derivative[n]=(0.5*histogram[n-2]-2.0*histogram[n-1]+1.5*histogram[n]);
  /*
    Compute derivative using central differencing.
  */
  for (i=1; i < n; i++)
    derivative[i]=(histogram[i+1]-histogram[i-1])/2.0;
  return;
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
+  G e t I m a g e D y n a m i c T h r e s h o l d                            %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  GetImageDynamicThreshold() returns the dynamic threshold for an image.
%
%  The format of the GetImageDynamicThreshold method is:
%
%      MagickBooleanType GetImageDynamicThreshold(const Image *image,
%        const double cluster_threshold,const double smooth_threshold,
%        PixelInfo *pixel,ExceptionInfo *exception)
%
%  A description of each parameter follows.
%
%    o image: the image.
%
%    o cluster_threshold:  This double represents the minimum number of
%      pixels contained in a hexahedra before it can be considered valid
%      (expressed as a percentage).
%
%    o smooth_threshold: the smoothing threshold eliminates noise in the second
%      derivative of the histogram.  As the value is increased, you can expect a
%      smoother second derivative.  The threshold is relative to an image of
%      one megapixel (1024x1024) and scales with the number of pixels.
%
%    o pixel: return the dynamic threshold here.
%
%    o exception: return any errors or warnings in this structure.
%
*/
MagickExport MagickBooleanType GetImageDynamicThreshold(const Image *image,
  const double cluster_threshold,const double smooth_threshold,
  PixelInfo *pixel,ExceptionInfo *exception)
{
  Cluster
    *background,
    *cluster,
    *object,
    *head,
    *last_cluster,
    *next_cluster;

  ExtentPacket
    blue,
    green,
    red;

  MagickBooleanType
    proceed,
    time_limit_exceeded;

  double
    threshold;

  const Quantum
    *p;

  ssize_t
    i,
    x;

  short
    *extrema[MaxDimension];

  ssize_t
    count,
    *histogram[MaxDimension],
    y;

  /*
    Allocate histogram and extrema.
  */
  assert(image != (Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
  GetPixelInfo(image,pixel);
  for (i=0; i < MaxDimension; i++)
  {
    histogram[i]=(ssize_t *) AcquireQuantumMemory(256UL,sizeof(**histogram));
    extrema[i]=(short *) AcquireQuantumMemory(256UL,sizeof(**histogram));
    if ((histogram[i] == (ssize_t *) NULL) || (extrema[i] == (short *) NULL))
      {
        for ( ; i >= 0; i--)
        {
          extrema[i]=(short *) RelinquishMagickMemory(extrema[i]);
          histogram[i]=(ssize_t *) RelinquishMagickMemory(histogram[i]);
        }
        (void) ThrowMagickException(exception,GetMagickModule(),
          ResourceLimitError,"MemoryAllocationFailed","`%s'",image->filename);
        return(MagickFalse);
      }
  }
  /*
    Initialize histogram.
  */
  InitializeHistogram(image,histogram,exception);
  (void) OptimalTau(histogram[Red],Tau,0.2f,DeltaTau,
    (smooth_threshold == 0.0 ? 1.0 : smooth_threshold),extrema[Red]);
  (void) OptimalTau(histogram[Green],Tau,0.2f,DeltaTau,
    (smooth_threshold == 0.0 ? 1.0 : smooth_threshold),extrema[Green]);
  (void) OptimalTau(histogram[Blue],Tau,0.2f,DeltaTau,
    (smooth_threshold == 0.0 ? 1.0 : smooth_threshold),extrema[Blue]);
  /*
    Form clusters.
  */
  cluster=(Cluster *) NULL;
  head=(Cluster *) NULL;
  (void) memset(&red,0,sizeof(red));
  (void) memset(&green,0,sizeof(green));
  (void) memset(&blue,0,sizeof(blue));
  while (DefineRegion(extrema[Red],&red) != 0)
  {
    green.index=0;
    while (DefineRegion(extrema[Green],&green) != 0)
    {
      blue.index=0;
      while (DefineRegion(extrema[Blue],&blue) != 0)
      {
        /*
          Allocate a new class.
        */
        if (head != (Cluster *) NULL)
          {
            cluster->next=(Cluster *) AcquireQuantumMemory(1,
              sizeof(*cluster->next));
            cluster=cluster->next;
          }
        else
          {
            cluster=(Cluster *) AcquireQuantumMemory(1,sizeof(*cluster));
            head=cluster;
          }
        if (cluster == (Cluster *) NULL)
          {
            for (cluster=head; cluster != (Cluster *) NULL; cluster=next_cluster)
            {
              next_cluster=cluster->next;
              cluster=(Cluster *) RelinquishMagickMemory(cluster);
            }
            for (i=0; i < MaxDimension; i++)
            {
              extrema[i]=(short *) RelinquishMagickMemory(extrema[i]);
              histogram[i]=(ssize_t *) RelinquishMagickMemory(histogram[i]);
            }
            (void) ThrowMagickException(exception,GetMagickModule(),
              ResourceLimitError,"MemoryAllocationFailed","`%s'",
              image->filename);
            return(MagickFalse);
          }
        /*
          Initialize a new class.
        */
        cluster->count=0;
        cluster->red=red;
        cluster->green=green;
        cluster->blue=blue;
        cluster->next=(Cluster *) NULL;
      }
    }
  }
  if (head == (Cluster *) NULL)
    {
      /*
        No classes were identified-- create one.
      */
      cluster=(Cluster *) AcquireQuantumMemory(1,sizeof(*cluster));
      if (cluster == (Cluster *) NULL)
        {
          for (i=0; i < MaxDimension; i++)
          {
            extrema[i]=(short *) RelinquishMagickMemory(extrema[i]);
            histogram[i]=(ssize_t *) RelinquishMagickMemory(histogram[i]);
          }
          (void) ThrowMagickException(exception,GetMagickModule(),
            ResourceLimitError,"MemoryAllocationFailed","`%s'",image->filename);
          return(MagickFalse);
        }
      /*
        Initialize a new class.
      */
      cluster->count=0;
      cluster->red=red;
      cluster->green=green;
      cluster->blue=blue;
      cluster->next=(Cluster *) NULL;
      head=cluster;
    }
  /*
    Count the pixels for each cluster.
  */
  count=0;
  time_limit_exceeded=MagickFalse;
  for (y=0; y < (ssize_t) image->rows; y++)
  {
    /*
      Virtual pixel reads do not enforce the time resource limit.
    */
    if (IsImageTTLExpired(image) != MagickFalse)
      {
        time_limit_exceeded=MagickTrue;
        break;
      }
    p=GetVirtualPixels(image,0,y,image->columns,1,exception);
    if (p == (const Quantum *) NULL)
      break;
    for (x=0; x < (ssize_t) image->columns; x++)
    {
      double
        b,
        g,
        r;

      r=(double) ScaleQuantumToChar(GetPixelRed(image,p));
      g=(double) ScaleQuantumToChar(GetPixelGreen(image,p));
      b=(double) ScaleQuantumToChar(GetPixelBlue(image,p));
      for (cluster=head; cluster != (Cluster *) NULL; cluster=cluster->next)
        if ((r >= (double) (cluster->red.left-SafeMargin)) &&
            (r <= (double) (cluster->red.right+SafeMargin)) &&
            (g >= (double) (cluster->green.left-SafeMargin)) &&
            (g <= (double) (cluster->green.right+SafeMargin)) &&
            (b >= (double) (cluster->blue.left-SafeMargin)) &&
            (b <= (double) (cluster->blue.right+SafeMargin)))
          {
            /*
              Count this pixel.
            */
            count++;
            cluster->red.center+=r;
            cluster->green.center+=g;
            cluster->blue.center+=b;
            cluster->count++;
            break;
          }
      p+=(ptrdiff_t) GetPixelChannels(image);
    }
    proceed=SetImageProgress(image,SegmentImageTag,(MagickOffsetType) y,
      2*image->rows);
    if (proceed == MagickFalse)
      break;
  }
  if (time_limit_exceeded != MagickFalse)
    {
      for (cluster=head; cluster != (Cluster *) NULL; cluster=next_cluster)
      {
        next_cluster=cluster->next;
        cluster=(Cluster *) RelinquishMagickMemory(cluster);
      }
      for (i=0; i < MaxDimension; i++)
      {
        extrema[i]=(short *) RelinquishMagickMemory(extrema[i]);
        histogram[i]=(ssize_t *) RelinquishMagickMemory(histogram[i]);
      }
      (void) ThrowMagickException(exception,GetMagickModule(),
        ResourceLimitError,"TimeLimitExceeded","`%s'",image->filename);
      return(MagickFalse);
    }
  /*
    Remove clusters that do not meet minimum cluster threshold.
  */
  {
    double
      threshold_count;

    threshold_count=(double) count*cluster_threshold/100.0;
    count=0;
    last_cluster=head;
    next_cluster=head;
    for (cluster=head; cluster != (Cluster *) NULL; cluster=next_cluster)
    {
      next_cluster=cluster->next;
      if ((cluster->count > 0) &&
          ((double) cluster->count >= threshold_count))
        {
          /*
            Initialize cluster.
          */
          cluster->id=count;
          cluster->red.center/=cluster->count;
          cluster->green.center/=cluster->count;
          cluster->blue.center/=cluster->count;
          count++;
          last_cluster=cluster;
          continue;
        }
      /*
        Delete cluster.
      */
      if (cluster == head)
        head=next_cluster;
      else
        last_cluster->next=next_cluster;
      cluster=(Cluster *) RelinquishMagickMemory(cluster);
    }
  }
  object=head;
  background=head;
  if ((count > 1) && (head != (Cluster *) NULL))
    {
      for (cluster=head->next; cluster != (Cluster *) NULL; cluster=cluster->next)
      {
        if (cluster->count < object->count)
          object=cluster;
        if (cluster->count > background->count)
          background=cluster;
      }
    }
  if (background != (Cluster *) NULL)
    {
      threshold=(background->red.center+object->red.center)/2.0;
      pixel->red=(double) ScaleCharToQuantum((unsigned char)
        (threshold+0.5));
      threshold=(background->green.center+object->green.center)/2.0;
      pixel->green=(double) ScaleCharToQuantum((unsigned char)
        (threshold+0.5));
      threshold=(background->blue.center+object->blue.center)/2.0;
      pixel->blue=(double) ScaleCharToQuantum((unsigned char)
        (threshold+0.5));
    }
  /*
    Relinquish resources.
  */
  for (cluster=head; cluster != (Cluster *) NULL; cluster=next_cluster)
  {
    next_cluster=cluster->next;
    cluster=(Cluster *) RelinquishMagickMemory(cluster);
  }
  for (i=0; i < MaxDimension; i++)
  {
    extrema[i]=(short *) RelinquishMagickMemory(extrema[i]);
    histogram[i]=(ssize_t *) RelinquishMagickMemory(histogram[i]);
  }
  return(MagickTrue);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
+  I n i t i a l i z e H i s t o g r a m                                      %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  InitializeHistogram() computes the histogram for an image.
%
%  The format of the InitializeHistogram method is:
%
%      InitializeHistogram(const Image *image,ssize_t **histogram)
%
%  A description of each parameter follows.
%
%    o image: Specifies a pointer to an Image structure;  returned from
%      ReadImage.
%
%    o histogram: Specifies an array of integers representing the number
%      of pixels for each intensity of a particular color component.
%
*/
static void InitializeHistogram(const Image *image,ssize_t **histogram,
  ExceptionInfo *exception)
{
  const Quantum
    *p;

  ssize_t
    i,
    x;

  ssize_t
    y;

  /*
    Initialize histogram.
  */
  for (i=0; i <= 255; i++)
  {
    histogram[Red][i]=0;
    histogram[Green][i]=0;
    histogram[Blue][i]=0;
  }
  for (y=0; y < (ssize_t) image->rows; y++)
  {
    p=GetVirtualPixels(image,0,y,image->columns,1,exception);
    if (p == (const Quantum *) NULL)
      break;
    for (x=0; x < (ssize_t) image->columns; x++)
    {
      histogram[Red][(ssize_t) ScaleQuantumToChar(GetPixelRed(image,p))]++;
      histogram[Green][(ssize_t) ScaleQuantumToChar(GetPixelGreen(image,p))]++;
      histogram[Blue][(ssize_t) ScaleQuantumToChar(GetPixelBlue(image,p))]++;
      p+=(ptrdiff_t) GetPixelChannels(image);
    }
  }
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
+   I n i t i a l i z e I n t e r v a l T r e e                               %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  InitializeIntervalTree() initializes an interval tree from the lists of
%  zero crossings.
%
%  The format of the InitializeIntervalTree method is:
%
%      InitializeIntervalTree(IntervalTree **list,ssize_t *number_nodes,
%        IntervalTree *node)
%
%  A description of each parameter follows.
%
%    o zero_crossing: Specifies an array of structures of type ZeroCrossing.
%
%    o number_crossings: This size_t specifies the number of elements
%      in the zero_crossing array.
%
*/

static void InitializeList(IntervalTree **list,ssize_t *number_nodes,
  IntervalTree *node)
{
  if (node == (IntervalTree *) NULL)
    return;
  if ((node->child == (IntervalTree *) NULL) &&
      (*number_nodes < (ssize_t) TreeLength))
    list[(*number_nodes)++]=node;
  InitializeList(list,number_nodes,node->sibling);
  InitializeList(list,number_nodes,node->child);
}

static void MeanStability(IntervalTree *node)
{
  IntervalTree
    *child;

  if (node == (IntervalTree *) NULL)
    return;
  node->mean_stability=0.0;
  child=node->child;
  if (child != (IntervalTree *) NULL)
    {
      ssize_t
        count;

      double
        sum;

      sum=0.0;
      count=0;
      for ( ; child != (IntervalTree *) NULL; child=child->sibling)
      {
        sum+=child->stability;
        count++;
      }
      node->mean_stability=sum/(double) count;
    }
  MeanStability(node->sibling);
  MeanStability(node->child);
}

static void Stability(IntervalTree *node)
{
  if (node == (IntervalTree *) NULL)
    return;
  if (node->child == (IntervalTree *) NULL)
    node->stability=0.0;
  else
    node->stability=node->tau-(node->child)->tau;
  Stability(node->sibling);
  Stability(node->child);
}

static IntervalTree *InitializeIntervalTree(const ZeroCrossing *zero_crossing,
  const size_t number_crossings)
{
  IntervalTree
    *head,
    **list,
    *node,
    *root;

  ssize_t
    i;

  ssize_t
    j,
    k,
    left,
    number_nodes;

  /*
    Allocate interval tree.
  */
  list=(IntervalTree **) AcquireQuantumMemory((size_t) TreeLength,
    sizeof(*list));
  if (list == (IntervalTree **) NULL)
    return((IntervalTree *) NULL);
  /*
    The root is the entire histogram.
  */
  root=(IntervalTree *) AcquireQuantumMemory(1,sizeof(*root));
  if (root == (IntervalTree *) NULL)
    {
      list=(IntervalTree **) RelinquishMagickMemory(list);
      return((IntervalTree *) NULL);
    }
  root->child=(IntervalTree *) NULL;
  root->sibling=(IntervalTree *) NULL;
  root->tau=0.0;
  root->left=0;
  root->right=255;
  root->mean_stability=0.0;
  root->stability=0.0;
  (void) memset(list,0,(size_t) TreeLength*sizeof(*list));
  for (i=(-1); i < (ssize_t) number_crossings; i++)
  {
    /*
      Initialize list with all nodes with no children.
    */
    number_nodes=0;
    InitializeList(list,&number_nodes,root);
    /*
      Split list.
    */
    for (j=0; j < number_nodes; j++)
    {
      head=list[j];
      left=head->left;
      node=head;
      for (k=head->left+1; k < head->right; k++)
      {
        if (zero_crossing[i+1].crossings[k] != 0)
          {
            if (node == head)
              {
                node->child=(IntervalTree *) AcquireQuantumMemory(1,
                  sizeof(*node->child));
                node=node->child;
              }
            else
              {
                node->sibling=(IntervalTree *) AcquireQuantumMemory(1,
                  sizeof(*node->sibling));
                node=node->sibling;
              }
            if (node == (IntervalTree *) NULL)
              {
                list=(IntervalTree **) RelinquishMagickMemory(list);
                FreeNodes(root);
                return((IntervalTree *) NULL);
              }
            node->tau=zero_crossing[i+1].tau;
            node->child=(IntervalTree *) NULL;
            node->sibling=(IntervalTree *) NULL;
            node->left=left;
            node->right=k;
            left=k;
          }
        }
      if (left != head->left)
        {
          node->sibling=(IntervalTree *) AcquireQuantumMemory(1,
            sizeof(*node->sibling));
          node=node->sibling;
          if (node == (IntervalTree *) NULL)
            {
              list=(IntervalTree **) RelinquishMagickMemory(list);
              FreeNodes(root);
              return((IntervalTree *) NULL);
            }
          node->tau=zero_crossing[i+1].tau;
          node->child=(IntervalTree *) NULL;
          node->sibling=(IntervalTree *) NULL;
          node->left=left;
          node->right=head->right;
        }
    }
  }
  /*
    Determine the stability: difference between a nodes tau and its child.
  */
  Stability(root->child);
  MeanStability(root->child);
  list=(IntervalTree **) RelinquishMagickMemory(list);
  return(root);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
+   M e r g e C l u s t e r s                                                 %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  MergeClusters() merges clusters that overlap.  The regions of the individual
%  color components can split one group of colors into several clusters.  Two
%  clusters overlap if their centers are closer than the sum of their radii (the
%  root mean square distance of the colors of a cluster to its center), that is,
%  if their Davies-Bouldin similarity exceeds 1.  Merge the most similar pair
%  first and repeat until no clusters overlap.  Clusters without any colors are
%  dropped.  The number of remaining clusters is returned.
%
%  The format of the MergeClusters method is:
%
%      size_t MergeClusters(const ClusterCell *colors,
%        const size_t number_colors,const size_t number_clusters,
%        double (*centers)[MaxDimension],size_t *counts,ssize_t *labels)
%
%  A description of each parameter follows.
%
%    o colors: the mean color and pixel count of each occupied cell of the
%      color histogram.
%
%    o number_colors: the number of occupied cells.
%
%    o number_clusters: the number of clusters.
%
%    o centers: the cluster centers, the merged centers are returned here.
%
%    o counts: return the number of pixels in each remaining cluster here.
%
%    o labels: return the index of the remaining cluster that each original
%      cluster is now part of here, or -1 if it was dropped.
%
*/
static size_t MergeClusters(const ClusterCell *colors,
  const size_t number_colors,const size_t number_clusters,
  double (*centers)[MaxDimension],size_t *counts,ssize_t *labels)
{
  double
    radii[MaxClusters],
    sums[MaxClusters][MaxDimension],
    variances[MaxClusters];

  size_t
    number_merged;

  ssize_t
    i,
    j,
    k;

  /*
    Assign each color to the nearest center and compute cluster statistics.
  */
  (void) memset(sums,0,sizeof(sums));
  (void) memset(variances,0,sizeof(variances));
  (void) memset(counts,0,number_clusters*sizeof(*counts));
  for (i=0; i < (ssize_t) number_colors; i++)
  {
    double
      count,
      minimum_distance;

    k=0;
    minimum_distance=CenterDistance(centers[0],colors[i].red,colors[i].green,
      colors[i].blue);
    for (j=1; j < (ssize_t) number_clusters; j++)
    {
      double
        distance;

      distance=CenterDistance(centers[j],colors[i].red,colors[i].green,
        colors[i].blue);
      if (distance < minimum_distance)
        {
          minimum_distance=distance;
          k=j;
        }
    }
    count=(double) colors[i].count;
    sums[k][Red]+=count*colors[i].red;
    sums[k][Green]+=count*colors[i].green;
    sums[k][Blue]+=count*colors[i].blue;
    variances[k]+=count*minimum_distance;
    counts[k]+=(size_t) colors[i].count;
  }
  number_merged=0;
  for (i=0; i < (ssize_t) number_clusters; i++)
  {
    double
      count,
      mean[MaxDimension];

    labels[i]=(-1);
    if (counts[i] == 0)
      continue;
    /*
      The variance is about the old center, shift it to the mean.
    */
    count=(double) counts[i];
    for (k=0; k < MaxDimension; k++)
      mean[k]=sums[i][k]/count;
    j=(ssize_t) number_merged++;
    variances[j]=MagickMax(variances[i]/count-CenterDistance(centers[i],
      mean[Red],mean[Green],mean[Blue]),0.0);
    radii[j]=sqrt(variances[j]);
    counts[j]=counts[i];
    (void) memcpy(centers[j],mean,sizeof(mean));
    labels[i]=j;
  }
  /*
    Merge the most similar pair of clusters until none overlap.
  */
  while (number_merged > 1)
  {
    double
      distance,
      similarity,
      total;

    ssize_t
      last,
      left,
      right;

    left=(-1);
    right=(-1);
    similarity=1.0;
    for (i=0; i < (ssize_t) number_merged; i++)
      for (j=i+1; j < (ssize_t) number_merged; j++)
      {
        distance=sqrt(CenterDistance(centers[i],centers[j][Red],
          centers[j][Green],centers[j][Blue]));
        if ((radii[i]+radii[j]) > (similarity*distance))
          {
            left=i;
            right=j;
            if (distance <= 0.0)
              break;
            similarity=(radii[i]+radii[j])/distance;
          }
      }
    if (left < 0)
      break;
    distance=CenterDistance(centers[left],centers[right][Red],
      centers[right][Green],centers[right][Blue]);
    total=(double) counts[left]+(double) counts[right];
    variances[left]=((double) counts[left]*variances[left]+(double)
      counts[right]*variances[right])/total+((double) counts[left]/total)*
      ((double) counts[right]/total)*distance;
    radii[left]=sqrt(variances[left]);
    for (k=0; k < MaxDimension; k++)
      centers[left][k]=((double) counts[left]*centers[left][k]+(double)
        counts[right]*centers[right][k])/total;
    counts[left]+=counts[right];
    /*
      Move the last cluster to the slot that is now free.
    */
    last=(ssize_t) --number_merged;
    if (right != last)
      {
        variances[right]=variances[last];
        radii[right]=radii[last];
        counts[right]=counts[last];
        (void) memcpy(centers[right],centers[last],sizeof(centers[right]));
      }
    for (i=0; i < (ssize_t) number_clusters; i++)
    {
      if (labels[i] == right)
        labels[i]=left;
      else
        if (labels[i] == last)
          labels[i]=right;
    }
  }
  return(number_merged);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
+   O p t i m a l T a u                                                       %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  OptimalTau() finds the optimal tau for each band of the histogram.
%
%  The format of the OptimalTau method is:
%
%    double OptimalTau(const ssize_t *histogram,const double max_tau,
%      const double min_tau,const double delta_tau,
%      const double smooth_threshold,short *extrema)
%
%  A description of each parameter follows.
%
%    o histogram: Specifies an array of integers representing the number
%      of pixels for each intensity of a particular color component.
%
%    o extrema:  Specifies a pointer to an array of integers.  They
%      represent the peaks and valleys of the histogram for each color
%      component.
%
*/

static void ActiveNodes(IntervalTree **list,ssize_t *number_nodes,
  IntervalTree *node)
{
  if (node == (IntervalTree *) NULL)
    return;
  if (node->stability >= node->mean_stability)
    {
      if (*number_nodes < (ssize_t) TreeLength)
        list[(*number_nodes)++]=node;
      ActiveNodes(list,number_nodes,node->sibling);
    }
  else
    {
      ActiveNodes(list,number_nodes,node->sibling);
      ActiveNodes(list,number_nodes,node->child);
    }
}

static void FreeNodes(IntervalTree *node)
{
  if (node == (IntervalTree *) NULL)
    return;
  FreeNodes(node->sibling);
  FreeNodes(node->child);
  node=(IntervalTree *) RelinquishMagickMemory(node);
}

static double OptimalTau(const ssize_t *histogram,const double max_tau,
  const double min_tau,const double delta_tau,const double smooth_threshold,
  short *extrema)
{
  double
    average_tau,
    *derivative,
    *second_derivative,
    tau,
    threshold,
    value;

  IntervalTree
    **list,
    *node,
    *root;

  MagickBooleanType
    peak;

  ssize_t
    i,
    x;

  size_t
    count,
    number_crossings;

  ssize_t
    index,
    j,
    k,
    number_nodes;

  ZeroCrossing
    *zero_crossing;

  /*
    Until a peak is found, treat the entire intensity range as one region.
    Scale the smoothing threshold by the number of pixels so that it does not
    depend on the size of the image.
  */
  threshold=0.0;
  for (i=0; i <= 255; i++)
  {
    extrema[i]=1;
    threshold+=(double) histogram[i];
  }
  threshold*=smooth_threshold/ReferenceExtent;
  /*
    Allocate interval tree.
  */
  list=(IntervalTree **) AcquireQuantumMemory((size_t) TreeLength,
    sizeof(*list));
  if (list == (IntervalTree **) NULL)
    return(0.0);
  /*
    Allocate zero crossing list.
  */
  count=(size_t) ((max_tau-min_tau)/delta_tau)+2;
  zero_crossing=(ZeroCrossing *) AcquireQuantumMemory((size_t) count,
    sizeof(*zero_crossing));
  if (zero_crossing == (ZeroCrossing *) NULL)
    {
      list=(IntervalTree **) RelinquishMagickMemory(list);
      return(0.0);
    }
  for (i=0; i < (ssize_t) count; i++)
    zero_crossing[i].tau=(-1.0);
  /*
    Initialize zero crossing list.
  */
  derivative=(double *) AcquireQuantumMemory(256UL,sizeof(*derivative));
  second_derivative=(double *) AcquireQuantumMemory(256UL,
    sizeof(*second_derivative));
  if ((derivative == (double *) NULL) ||
      (second_derivative == (double *) NULL))
    {
      if (second_derivative != (double *) NULL)
        second_derivative=(double *) RelinquishMagickMemory(second_derivative);
      if (derivative != (double *) NULL)
        derivative=(double *) RelinquishMagickMemory(derivative);
      zero_crossing=(ZeroCrossing *) RelinquishMagickMemory(zero_crossing);
      list=(IntervalTree **) RelinquishMagickMemory(list);
      return(0.0);
    }
  i=0;
  for (tau=max_tau; tau >= min_tau; tau-=delta_tau)
  {
    zero_crossing[i].tau=tau;
    ScaleSpace(histogram,tau,zero_crossing[i].histogram);
    DerivativeHistogram(zero_crossing[i].histogram,derivative);
    DerivativeHistogram(derivative,second_derivative);
    ZeroCrossHistogram(second_derivative,threshold,
      zero_crossing[i].crossings);
    i++;
  }
  /*
    Add an entry for the original histogram.
  */
  zero_crossing[i].tau=0.0;
  for (j=0; j <= 255; j++)
    zero_crossing[i].histogram[j]=(double) histogram[j];
  DerivativeHistogram(zero_crossing[i].histogram,derivative);
  DerivativeHistogram(derivative,second_derivative);
  ZeroCrossHistogram(second_derivative,threshold,
    zero_crossing[i].crossings);
  number_crossings=(size_t) i;
  derivative=(double *) RelinquishMagickMemory(derivative);
  second_derivative=(double *) RelinquishMagickMemory(second_derivative);
  /*
    Ensure the scale-space fingerprints form lines in scale-space, not loops.
  */
  ConsolidateCrossings(zero_crossing,number_crossings);
  /*
    Force endpoints to be included in the interval.
  */
  for (i=0; i <= (ssize_t) number_crossings; i++)
  {
    for (j=0; j < 255; j++)
      if (zero_crossing[i].crossings[j] != 0)
        break;
    zero_crossing[i].crossings[0]=(-zero_crossing[i].crossings[j]);
    for (j=255; j > 0; j--)
      if (zero_crossing[i].crossings[j] != 0)
        break;
    zero_crossing[i].crossings[255]=(-zero_crossing[i].crossings[j]);
  }
  /*
    Initialize interval tree.
  */
  root=InitializeIntervalTree(zero_crossing,number_crossings);
  if (root == (IntervalTree *) NULL)
    {
      zero_crossing=(ZeroCrossing *) RelinquishMagickMemory(zero_crossing);
      list=(IntervalTree **) RelinquishMagickMemory(list);
      return(0.0);
    }
  /*
    Find active nodes: Stability is greater (or equal) to the mean stability of
    its children.
  */
  number_nodes=0;
  ActiveNodes(list,&number_nodes,root->child);
  /*
    Initialize extrema.
  */
  for (i=0; i <= 255; i++)
    extrema[i]=0;
  for (i=0; i < number_nodes; i++)
  {
    /*
      Find this tau in zero crossings list.
    */
    k=0;
    node=list[i];
    for (j=0; j <= (ssize_t) number_crossings; j++)
      if (zero_crossing[j].tau == node->tau)
        k=j;
    /*
      Find the value of the peak.  The histogram is concave, a peak, over the
      interval if its second derivative turns positive at the right boundary.
    */
    peak=zero_crossing[k].crossings[node->right] == 1 ? MagickTrue :
      MagickFalse;
    index=node->left;
    value=zero_crossing[k].histogram[index];
    for (x=node->left; x <= node->right; x++)
    {
      if (peak != MagickFalse)
        {
          if (zero_crossing[k].histogram[x] > value)
            {
              value=zero_crossing[k].histogram[x];
              index=x;
            }
        }
      else
        if (zero_crossing[k].histogram[x] < value)
          {
            value=zero_crossing[k].histogram[x];
            index=x;
          }
    }
    for (x=node->left; x <= node->right; x++)
    {
      if (index == 0)
        index=256;
      if (peak != MagickFalse)
        extrema[x]=(short) index;
      else
        extrema[x]=(short) (-index);
    }
  }
  for (i=0; i <= 255; i++)
    if (extrema[i] > 0)
      break;
  if (i > 255)
    {
      /*
        This component does not have a peak (e.g. its histogram is flat), so it
        cannot tell one class from another: use the entire range.
      */
      for (i=0; i <= 255; i++)
        extrema[i]=1;
    }
  /*
    Determine the average tau.
  */
  average_tau=0.0;
  for (i=0; i < number_nodes; i++)
    average_tau+=list[i]->tau;
  average_tau*=MagickSafeReciprocal((double) number_nodes);
  /*
    Relinquish resources.
  */
  FreeNodes(root);
  zero_crossing=(ZeroCrossing *) RelinquishMagickMemory(zero_crossing);
  list=(IntervalTree **) RelinquishMagickMemory(list);
  return(average_tau);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
+   R e f i n e C e n t e r s                                                 %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  RefineCenters() refines the cluster centers with the fuzzy c-Means technique.
%  Each iteration computes the membership of every color in every cluster and
%  moves each center to the membership weighted mean of the colors.  To make the
%  cost independent of the image size, iterate over a coarse color histogram
%  rather than the pixels.
%
%  The format of the RefineCenters method is:
%
%      RefineCenters(const Image *image,const ClusterCell *colors,
%        const size_t number_colors,const size_t number_clusters,
%        double (*centers)[MaxDimension])
%
%  A description of each parameter follows.
%
%    o image: the image.
%
%    o colors: the mean color and pixel count of each occupied cell of the
%      color histogram.
%
%    o number_colors: the number of occupied cells.
%
%    o number_clusters: the number of clusters.
%
%    o centers: the initial cluster centers, the refined centers are returned
%      here.
%
*/
static void RefineCenters(const Image *image,const ClusterCell *colors,
  const size_t number_colors,const size_t number_clusters,
  double (*centers)[MaxDimension])
{
#define MaxRefineIterations  20
#define RefineTolerance  0.05

  double
    membership[MaxClusters],
    sums[MaxClusters][MaxDimension],
    weights[MaxClusters];

  ssize_t
    i,
    iteration,
    j;

  for (iteration=0; iteration < MaxRefineIterations; iteration++)
  {
    double
      shift;

    if (IsImageTTLExpired(image) != MagickFalse)
      break;
    (void) memset(sums,0,sizeof(sums));
    (void) memset(weights,0,sizeof(weights));
    for (i=0; i < (ssize_t) number_colors; i++)
    {
      double
        sum;

      /*
        With a weighting exponent of 2, the membership of a color in a cluster
        is inversely proportional to the squared distance to its center.
      */
      sum=0.0;
      for (j=0; j < (ssize_t) number_clusters; j++)
      {
        membership[j]=1.0/(CenterDistance(centers[j],colors[i].red,
          colors[i].green,colors[i].blue)+1.0e-6);
        sum+=membership[j];
      }
      for (j=0; j < (ssize_t) number_clusters; j++)
      {
        double
          weight;

        weight=membership[j]/sum;
        weight*=weight*(double) colors[i].count;
        sums[j][Red]+=weight*colors[i].red;
        sums[j][Green]+=weight*colors[i].green;
        sums[j][Blue]+=weight*colors[i].blue;
        weights[j]+=weight;
      }
    }
    shift=0.0;
    for (j=0; j < (ssize_t) number_clusters; j++)
    {
      double
        blue,
        green,
        red;

      if (weights[j] <= 0.0)
        continue;
      red=sums[j][Red]/weights[j];
      green=sums[j][Green]/weights[j];
      blue=sums[j][Blue]/weights[j];
      shift=MagickMax(shift,CenterDistance(centers[j],red,green,blue));
      centers[j][Red]=red;
      centers[j][Green]=green;
      centers[j][Blue]=blue;
    }
    if (shift < (RefineTolerance*RefineTolerance))
      break;
  }
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
+   S c a l e S p a c e                                                       %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  ScaleSpace() performs a scale-space filter on the 1D histogram.
%
%  The format of the ScaleSpace method is:
%
%      ScaleSpace(const ssize_t *histogram,const double tau,
%        double *scale_histogram)
%
%  A description of each parameter follows.
%
%    o histogram: Specifies an array of doubles representing the number
%      of pixels for each intensity of a particular color component.
%
*/
static void ScaleSpace(const ssize_t *histogram,const double tau,
  double *scale_histogram)
{
  double
    alpha,
    beta,
    *gamma,
    sum;

  ssize_t
    u,
    x;

  if (tau <= 0.0)
    {
      for (x=0; x <= 255; x++)
        scale_histogram[x]=(double) histogram[x];
      return;
    }
  gamma=(double *) AcquireQuantumMemory(256UL,sizeof(*gamma));
  if (gamma == (double *) NULL)
    ThrowFatalException(ResourceLimitFatalError,"UnableToAllocateGammaMap");
  alpha=MagickSafeReciprocal(tau*sqrt(2.0*MagickPI));
  beta=(-1.0*MagickSafeReciprocal(2.0*tau*tau));
  for (x=0; x <= 255; x++)
    gamma[x]=0.0;
  for (x=0; x <= 255; x++)
  {
    gamma[x]=exp((double) beta*x*x);
    if (gamma[x] < MagickEpsilon)
      break;
  }
  for (x=0; x <= 255; x++)
  {
    sum=0.0;
    for (u=0; u <= 255; u++)
      sum+=(double) histogram[u]*gamma[MagickAbsoluteValue(x-u)];
    scale_histogram[x]=alpha*sum;
  }
  gamma=(double *) RelinquishMagickMemory(gamma);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%  S e g m e n t I m a g e                                                    %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  SegmentImage() segment an image by analyzing the histograms of the color
%  components and identifying units that are homogeneous with the fuzzy
%  C-means technique.
%
%  The format of the SegmentImage method is:
%
%      MagickBooleanType SegmentImage(Image *image,
%        const ColorspaceType colorspace,const MagickBooleanType verbose,
%        const double cluster_threshold,const double smooth_threshold,
%        ExceptionInfo *exception)
%
%  A description of each parameter follows.
%
%    o image: the image.
%
%    o colorspace: Indicate the colorspace.
%
%    o verbose:  Set to MagickTrue to print detailed information about the
%      identified classes.
%
%    o cluster_threshold:  This represents the minimum number of pixels
%      contained in a hexahedra before it can be considered valid (expressed
%      as a percentage).
%
%    o smooth_threshold: the smoothing threshold eliminates noise in the second
%      derivative of the histogram.  As the value is increased, you can expect a
%      smoother second derivative.  The threshold is relative to an image of
%      one megapixel (1024x1024) and scales with the number of pixels.
%
%    o exception: return any errors or warnings in this structure.
%
*/
MagickExport MagickBooleanType SegmentImage(Image *image,
  const ColorspaceType colorspace,const MagickBooleanType verbose,
  const double cluster_threshold,const double smooth_threshold,
  ExceptionInfo *exception)
{
  ColorspaceType
    previous_colorspace;

  double
    tau;

  MagickBooleanType
    status;

  ssize_t
    i;

  short
    *extrema[MaxDimension];

  ssize_t
    *histogram[MaxDimension];

  /*
    Allocate histogram and extrema.
  */
  assert(image != (Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
  for (i=0; i < MaxDimension; i++)
  {
    histogram[i]=(ssize_t *) AcquireQuantumMemory(256,sizeof(**histogram));
    extrema[i]=(short *) AcquireQuantumMemory(256,sizeof(**extrema));
    if ((histogram[i] == (ssize_t *) NULL) || (extrema[i] == (short *) NULL))
      {
        for ( ; i >= 0; i--)
        {
          extrema[i]=(short *) RelinquishMagickMemory(extrema[i]);
          histogram[i]=(ssize_t *) RelinquishMagickMemory(histogram[i]);
        }
        ThrowBinaryException(ResourceLimitError,"MemoryAllocationFailed",
          image->filename)
      }
  }
  /*
    Initialize histogram.
  */
  previous_colorspace=image->colorspace;
  status=TransformImageColorspace(image,colorspace,exception);
  if (status != MagickFalse)
    {
      InitializeHistogram(image,histogram,exception);
      /*
        Find the peaks of each color component.  If not even one component has
        more than a single peak, look again starting from a finer scale.
      */
      for (tau=Tau; ; tau*=0.5)
      {
        ExtentPacket
          regions[256];

        short
          map[256];

        size_t
          number_cells;

        number_cells=1;
        for (i=0; i < MaxDimension; i++)
        {
          (void) OptimalTau(histogram[i],tau,0.2,DeltaTau,
            smooth_threshold == 0.0 ? 1.0 : smooth_threshold,extrema[i]);
          number_cells*=DefineRegions(extrema[i],regions,map);
        }
        if ((number_cells > 1) || ((0.5*tau) < MinimumTau))
          break;
      }
      /*
        Classify using the fuzzy c-Means technique.
      */
      status=Classify(image,extrema,cluster_threshold,verbose,exception);
    }
  if (TransformImageColorspace(image,previous_colorspace,exception) == MagickFalse)
    status=MagickFalse;
  /*
    Relinquish resources.
  */
  for (i=0; i < MaxDimension; i++)
  {
    extrema[i]=(short *) RelinquishMagickMemory(extrema[i]);
    histogram[i]=(ssize_t *) RelinquishMagickMemory(histogram[i]);
  }
  return(status);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
+   Z e r o C r o s s H i s t o g r a m                                       %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  ZeroCrossHistogram() find the zero crossings in a histogram and marks
%  directions as:  1 is negative to positive; 0 is zero crossing; and -1
%  is positive to negative.
%
%  The format of the ZeroCrossHistogram method is:
%
%      ZeroCrossHistogram(double *second_derivative,
%        const double smooth_threshold,short *crossings)
%
%  A description of each parameter follows.
%
%    o second_derivative: Specifies an array of doubles representing the
%      second derivative of the histogram of a particular color component.
%
%    o crossings:  This array of integers is initialized with
%      -1, 0, or 1 representing the slope of the first derivative of the
%      of a particular color component.
%
*/
static void ZeroCrossHistogram(double *second_derivative,
  const double smooth_threshold,short *crossings)
{
  ssize_t
    i;

  ssize_t
    parity;

  /*
    Merge low numbers to zero to help prevent noise.
  */
  for (i=0; i <= 255; i++)
    if ((second_derivative[i] < smooth_threshold) &&
        (second_derivative[i] >= -smooth_threshold))
      second_derivative[i]=0.0;
  /*
    Mark zero crossings.
  */
  parity=0;
  for (i=0; i <= 255; i++)
  {
    crossings[i]=0;
    if (second_derivative[i] < 0.0)
      {
        if (parity > 0)
          crossings[i]=(-1);
        parity=(-1);
      }
    else
      if (second_derivative[i] > 0.0)
        {
          if (parity < 0)
            crossings[i]=1;
          parity=1;
        }
  }
}
