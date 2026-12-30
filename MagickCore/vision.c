/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%                   V   V  IIIII  SSSSS  IIIII   OOO   N   N                  %
%                   V   V    I    SS       I    O   O  NN  N                  %
%                   V   V    I     SSS     I    O   O  N N N                  %
%                    V V     I       SS    I    O   O  N  NN                  %
%                     V    IIIII  SSSSS  IIIII   OOO   N   N                  %
%                                                                             %
%                                                                             %
%                      MagickCore Computer Vision Methods                     %
%                                                                             %
%                              Software Design                                %
%                                   Cristy                                    %
%                               September 2014                                %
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

#include "MagickCore/studio.h"
#include "MagickCore/artifact.h"
#include "MagickCore/blob.h"
#include "MagickCore/cache-view.h"
#include "MagickCore/color.h"
#include "MagickCore/color-private.h"
#include "MagickCore/colormap.h"
#include "MagickCore/colorspace.h"
#include "MagickCore/constitute.h"
#include "MagickCore/decorate.h"
#include "MagickCore/distort.h"
#include "MagickCore/draw.h"
#include "MagickCore/enhance.h"
#include "MagickCore/exception.h"
#include "MagickCore/exception-private.h"
#include "MagickCore/effect.h"
#include "MagickCore/gem.h"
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
#include "MagickCore/opencl-private.h"
#include "MagickCore/paint.h"
#include "MagickCore/pixel-accessor.h"
#include "MagickCore/property.h"
#include "MagickCore/quantum.h"
#include "MagickCore/resource_.h"
#include "MagickCore/signature-private.h"
#include "MagickCore/string_.h"
#include "MagickCore/string-private.h"
#include "MagickCore/thread-private.h"
#include "MagickCore/token.h"
#include "MagickCore/vision.h"

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%     C o n n e c t e d C o m p o n e n t s I m a g e                         %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  ConnectedComponentsImage() returns the connected-components of the image
%  uniquely labeled.  The returned connected components image colors member
%  defines the number of unique objects.  Choose from 4 or 8-way connectivity.
%
%  You are responsible for freeing the connected components objects resources
%  with this statement;
%
%    objects = (CCObjectInfo *) RelinquishMagickMemory(objects);
%
%  The format of the ConnectedComponentsImage method is:
%
%      Image *ConnectedComponentsImage(const Image *image,
%        const size_t connectivity,CCObjectInfo **objects,
%        ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image: the image.
%
%    o connectivity: how many neighbors to visit, choose from 4 or 8.
%
%    o objects: return the attributes of each unique object.
%
%    o exception: return any errors or warnings in this structure.
%
*/

static int CCObjectInfoCompare(const void *x,const void *y)
{
  const CCObjectInfo
    *p,
    *q;

  ssize_t
    diff;

  p=(const CCObjectInfo *) x;
  q=(const CCObjectInfo *) y;
  diff=0;
  switch (p->key)
  {
    case -5:
      diff=q->bounding_box.y-p->bounding_box.y;
      break;
    case -4:
      diff=q->bounding_box.x-p->bounding_box.x;
      break;
    case -3:
      diff=(ssize_t) q->bounding_box.height-(ssize_t) p->bounding_box.height;
      break;
    case -2:
      diff=(ssize_t) q->bounding_box.width-(ssize_t) p->bounding_box.width;
      break;
    case 1:
      diff=(ssize_t) p->area-(ssize_t) q->area;
      break;
    case 2:
      diff=(ssize_t) p->bounding_box.width-(ssize_t) q->bounding_box.width;
      break;
    case 3:
      diff=(ssize_t) p->bounding_box.height-(ssize_t) q->bounding_box.height;
      break;
    case 4:
      diff=p->bounding_box.x-q->bounding_box.x;
      break;
    case 5:
      diff=p->bounding_box.y-q->bounding_box.y;
      break;
    case -1:
    default:
      diff=(ssize_t) q->area-(ssize_t) p->area;
      break;
  }
  if (diff == 0)
    diff=p->id-q->id;  /* qsort() is not stable, break ties by id */
  return((diff > 0) ? 1 : ((diff < 0) ? -1 : 0));
}

static double ComputeObjectPerimeter(const Image *component_image,const CacheView *component_view,
  const CCObjectInfo *object,const ssize_t label,MagickBooleanType *status,
  ExceptionInfo *exception)
{
  RectangleInfo
    bounding_box;

  size_t
    pattern[4] = { 0, 0, 0, 0 };

  ssize_t
    y;

  /*
    An Algorithm for Calculating Objects' Shape Features in Binary Images,
    Lifeng He, Yuyan Chao.
  */
  bounding_box=object->bounding_box;
  for (y=(-1); y < (ssize_t) bounding_box.height; y++)
  {
    const Quantum
      *magick_restrict p;

    ssize_t
      x;

    p=GetCacheViewVirtualPixels(component_view,bounding_box.x-1,
      bounding_box.y+y,bounding_box.width+2,2,exception);
    if (p == (const Quantum *) NULL)
      {
        *status=MagickFalse;
        break;
      }
    for (x=(-1); x < (ssize_t) bounding_box.width; x++)
    {
      MagickBooleanType
        inside[4];

      size_t
        foreground;

      ssize_t
        v;

      foreground=0;
      for (v=0; v < 2; v++)
      {
        ssize_t
          u;

        for (u=0; u < 2; u++)
        {
          ssize_t
            offset,
            x_offset,
            y_offset;

          /*
            Anything beyond the edge of the image is outside the object.
          */
          inside[2*v+u]=MagickFalse;
          x_offset=bounding_box.x+x+u;
          y_offset=bounding_box.y+y+v;
          if ((x_offset < 0) || (y_offset < 0) ||
              (x_offset >= (ssize_t) component_image->columns) ||
              (y_offset >= (ssize_t) component_image->rows))
            continue;
          offset=v*((ssize_t) bounding_box.width+2)*(ssize_t) GetPixelChannels(component_image)+u*
            (ssize_t) GetPixelChannels(component_image);
          if ((ssize_t) GetPixelIndex(component_image,p+offset) == label)
            {
              inside[2*v+u]=MagickTrue;
              foreground++;
            }
        }
      }
      if (foreground == 1)
        pattern[1]++;
      else
        if (foreground == 2)
          {
            if (inside[0] == inside[3])
              pattern[0]++;  /* diagonal */
            else
              pattern[2]++;
          }
        else
          if (foreground == 3)
            pattern[3]++;
      p+=(ptrdiff_t) GetPixelChannels(component_image);
    }
  }
  return(ceil(MagickSQ1_2*pattern[1]+1.0*pattern[2]+
    MagickSQ1_2*pattern[3]+MagickSQ2*pattern[0]-0.5));
}

static void ComputeObjectMoments(const Image *component_image,const CacheView *component_view,
  const CCObjectInfo *object,const ssize_t label,double *M00,double *M11,double *M20,double *M02,
  MagickBooleanType *status,ExceptionInfo *exception)
{
  double
    m00 = 0.0,
    m01 = 0.0,
    m02 = 0.0,
    m10 = 0.0,
    m11 = 0.0,
    m20 = 0.0;

  RectangleInfo
    bounding_box;

  ssize_t
    y;

  /*
    Accumulate the raw moments, relative to the bounding box origin.
  */
  bounding_box=object->bounding_box;
  for (y=0; y < (ssize_t) bounding_box.height; y++)
  {
    const Quantum
      *magick_restrict p;

    ssize_t
      x;

    p=GetCacheViewVirtualPixels(component_view,bounding_box.x,bounding_box.y+y,bounding_box.width,
      1,exception);
    if (p == (const Quantum *) NULL)
      {
        *status=MagickFalse;
        break;
      }
    for (x=0; x < (ssize_t) bounding_box.width; x++)
    {
      if ((ssize_t) GetPixelIndex(component_image,p) == label)
        {
          m00++;
          m10+=(double) x;
          m01+=(double) y;
          m11+=(double) x*(double) y;
          m20+=(double) x*(double) x;
          m02+=(double) y*(double) y;
        }
      p+=(ptrdiff_t) GetPixelChannels(component_image);
    }
  }
  /*
    Translate the raw moments to central moments.
  */
  *M00=m00;
  *M11=0.0;
  *M20=0.0;
  *M02=0.0;
  if (m00 > 0.0)
    {
      *M11=m11-m10*m01/m00;
      *M20=MagickMax(m20-m10*m10/m00,0.0);
      *M02=MagickMax(m02-m01*m01/m00,0.0);
    }
}

static MagickBooleanType PerimeterThreshold(const Image *component_image,CCObjectInfo *object,
  const ssize_t metric_index,ExceptionInfo *exception)
{
  CacheView
    *component_view;

  MagickBooleanType
    status;

  ssize_t
    i;

  status=MagickTrue;
  component_view=AcquireVirtualCacheView(component_image,exception);
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  #pragma omp parallel for schedule(dynamic) shared(status) \
    magick_number_threads(component_image,component_image,component_image->colors,1)
#endif
  for (i=0; i < (ssize_t) component_image->colors; i++)
  {
    if (status == MagickFalse)
      continue;
    if (object[i].merge != MagickFalse)
      continue;
    object[i].metric[metric_index]=ComputeObjectPerimeter(component_image,
      component_view,&object[i],i,&status,exception);
  }
  component_view=DestroyCacheView(component_view);
  return(status);
}

static MagickBooleanType CircularityThreshold(const Image *component_image,CCObjectInfo *object,
  const ssize_t metric_index,ExceptionInfo *exception)
{
  CacheView
    *component_view;

  MagickBooleanType
    status;

  ssize_t
    i;

  status=MagickTrue;
  component_view=AcquireVirtualCacheView(component_image,exception);
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  #pragma omp parallel for schedule(dynamic) shared(status) \
    magick_number_threads(component_image,component_image,component_image->colors,1)
#endif
  for (i=0; i < (ssize_t) component_image->colors; i++)
  {
    double
      perimeter;

    if (status == MagickFalse)
      continue;
    if (object[i].merge != MagickFalse)
      continue;
    perimeter=ComputeObjectPerimeter(component_image,component_view,
      &object[i],i,&status,exception);
    object[i].metric[metric_index]=4.0*MagickPI*object[i].area*
      MagickSafeReciprocal(perimeter*perimeter);
  }
  component_view=DestroyCacheView(component_view);
  return(status);
}

static MagickBooleanType MajorAxisThreshold(const Image *component_image,CCObjectInfo *object,
  const ssize_t metric_index,ExceptionInfo *exception)
{
  CacheView
    *component_view;

  MagickBooleanType
    status;

  ssize_t
    i;

  status=MagickTrue;
  component_view=AcquireVirtualCacheView(component_image,exception);
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  #pragma omp parallel for schedule(dynamic) shared(status) \
    magick_number_threads(component_image,component_image,component_image->colors,1)
#endif
  for (i=0; i < (ssize_t) component_image->colors; i++)
  {
    double
      M00 = 0.0,
      M02 = 0.0,
      M11 = 0.0,
      M20 = 0.0;

    if (status == MagickFalse)
      continue;
    if (object[i].merge != MagickFalse)
      continue;
    ComputeObjectMoments(component_image,component_view,&object[i],i,&M00,&M11,&M20,&M02,&status,
      exception);
    object[i].metric[metric_index]=sqrt((2.0*MagickSafeReciprocal(M00))*((M20+M02)+
      sqrt(4.0*M11*M11+(M20-M02)*(M20-M02))));
  }
  component_view=DestroyCacheView(component_view);
  return(status);
}

static MagickBooleanType MinorAxisThreshold(const Image *component_image,CCObjectInfo *object,
  const ssize_t metric_index,ExceptionInfo *exception)
{
  CacheView
    *component_view;

  MagickBooleanType
    status;

  ssize_t
    i;

  status=MagickTrue;
  component_view=AcquireVirtualCacheView(component_image,exception);
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  #pragma omp parallel for schedule(dynamic) shared(status) \
    magick_number_threads(component_image,component_image,component_image->colors,1)
#endif
  for (i=0; i < (ssize_t) component_image->colors; i++)
  {
    double
      M00 = 0.0,
      M02 = 0.0,
      M11 = 0.0,
      M20 = 0.0;

    if (status == MagickFalse)
      continue;
    if (object[i].merge != MagickFalse)
      continue;
    ComputeObjectMoments(component_image,component_view,&object[i],i,&M00,&M11,&M20,&M02,&status,
      exception);
    object[i].metric[metric_index]=sqrt((2.0*MagickSafeReciprocal(M00))*(MagickMax(0.0,(M20+M02)-
      sqrt(4.0*M11*M11+(M20-M02)*(M20-M02)))));
  }
  component_view=DestroyCacheView(component_view);
  return(status);
}

static MagickBooleanType EccentricityThreshold(const Image *component_image,CCObjectInfo *object,
  const ssize_t metric_index,ExceptionInfo *exception)
{
  CacheView
    *component_view;

  MagickBooleanType
    status;

  ssize_t
    i;

  status=MagickTrue;
  component_view=AcquireVirtualCacheView(component_image,exception);
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  #pragma omp parallel for schedule(dynamic) shared(status) \
    magick_number_threads(component_image,component_image,component_image->colors,1)
#endif
  for (i=0; i < (ssize_t) component_image->colors; i++)
  {
    double
      M00 = 0.0,
      M02 = 0.0,
      M11 = 0.0,
      M20 = 0.0;

    PointInfo
      ellipse_axis = { 0.0, 0.0 };

    if (status == MagickFalse)
      continue;
    if (object[i].merge != MagickFalse)
      continue;
    ComputeObjectMoments(component_image,component_view,&object[i],i,&M00,&M11,
      &M20,&M02,&status,exception);
    ellipse_axis.x=sqrt((2.0*MagickSafeReciprocal(M00))*((M20+M02)+
      sqrt(4.0*M11*M11+(M20-M02)*(M20-M02))));
    ellipse_axis.y=sqrt((2.0*MagickSafeReciprocal(M00))*(MagickMax(0.0,(M20+M02)-
      sqrt(4.0*M11*M11+(M20-M02)*(M20-M02)))));
    object[i].metric[metric_index]=sqrt(MagickMax(0.0,1.0-(ellipse_axis.y*ellipse_axis.y*
      MagickSafeReciprocal(ellipse_axis.x*ellipse_axis.x))));
  }
  component_view=DestroyCacheView(component_view);
  return(status);
}

static MagickBooleanType AngleThreshold(const Image *component_image,CCObjectInfo *object,
  const ssize_t metric_index,ExceptionInfo *exception)
{
  CacheView
    *component_view;

  MagickBooleanType
    status;

  ssize_t
    i;

  status=MagickTrue;
  component_view=AcquireVirtualCacheView(component_image,exception);
#if defined(MAGICKCORE_OPENMP_SUPPORT)
  #pragma omp parallel for schedule(dynamic) shared(status) \
    magick_number_threads(component_image,component_image,component_image->colors,1)
#endif
  for (i=0; i < (ssize_t) component_image->colors; i++)
  {
    double
      angle,
      M00 = 0.0,
      M02 = 0.0,
      M11 = 0.0,
      M20 = 0.0;

    if (status == MagickFalse)
      continue;
    if (object[i].merge != MagickFalse)
      continue;
    ComputeObjectMoments(component_image,component_view,&object[i],i,&M00,&M11,&M20,&M02,&status,
      exception);
    angle=RadiansToDegrees(0.5*atan2(2.0*M11,M20-M02));
    if (angle < 0.0)
      angle+=180.0;
    object[i].metric[metric_index]=angle;
  }
  component_view=DestroyCacheView(component_view);
  return(status);
}

static MagickBooleanType GetEquivalenceRoot(const MatrixInfo *equivalences,
  const ssize_t offset,ssize_t *root)
{
  ssize_t
    id;

  /*
    Find the root of the equivalence tree this pixel belongs to.
  */
  *root=offset;
  for ( ; ; )
  {
    if (GetMatrixElement(equivalences,*root,0,&id) == MagickFalse)
      return(MagickFalse);
    if (id == *root)
      break;
    *root=id;
  }
  return(MagickTrue);
}

static MagickBooleanType SetEquivalenceRoot(const MatrixInfo *equivalences,ssize_t offset,
  const ssize_t root)
{
  /*
    Point this pixel, and each of its ancestors, directly at the root.
  */
  while (offset != root)
  {
    ssize_t
      id;

    if (GetMatrixElement(equivalences,offset,0,&id) == MagickFalse)
      return(MagickFalse);
    if (id == root)
      break;
    if (SetMatrixElement(equivalences,offset,0,&root) == MagickFalse)
      return(MagickFalse);
    offset=id;
  }
  return(MagickTrue);
}

static void GetThresholdRange(const char *artifact,double *min_threshold,double *max_threshold)
{
  /*
    The maximum is optional, the default is no upper limit.
  */
  *min_threshold=0.0;
  *max_threshold=MagickMaximumValue;
  (void) MagickSscanf(artifact,"%lf%*[ -]%lf",min_threshold,max_threshold);
}

static void MergeObjectsByColor(const char *colors,const size_t number_objects,
  const MagickBooleanType merge,CCObjectInfo *object,ExceptionInfo *exception)
{
  const char
    *p,
    *q;

  /*
    Set the merge status of any object that matches a color in the list.
  */
  for (p=colors; ; p=q+1)
  {
    char
      color[MagickPathExtent];

    MagickBooleanType
      status;

    PixelInfo
      pixel;

    ssize_t
      i;

    for (q=p; (*q != '\0') && (*q != ';'); q++) ;
    (void) CopyMagickString(color,p,(size_t) MagickMin(q-p+1,MagickPathExtent));
    (void) StripMagickString(color);
    status=MagickFalse;
    if (*color != '\0')
      status=QueryColorCompliance(color,AllCompliance,&pixel,exception);
    if (status != MagickFalse)
      for (i=0; i < (ssize_t) number_objects; i++)
        if (IsFuzzyEquivalencePixelInfo(&object[i].color,&pixel) != MagickFalse)
          object[i].merge=merge;
    if (*q == '\0')
      break;
  }
}

static void MergeObjectsByID(const char *ids,const size_t number_objects,
  const MagickBooleanType merge,CCObjectInfo *object)
{
  char
    *q;

  const char
    *p;

  /*
    Set the merge status of any object in the list of ids, e.g. 1,3-5,-1.
  */
  for (p=ids; *p != '\0'; )
  {
    ssize_t
      first,
      i,
      last;

    while ((isspace((int) ((unsigned char) *p)) != 0) || (*p == ','))
      p++;
    first=(ssize_t) strtol(p,&q,10);
    if (q == p)
      break;
    p=q;
    if (first < 0)
      first+=(ssize_t) number_objects;
    last=first;
    while (isspace((int) ((unsigned char) *p)) != 0)
      p++;
    if (*p == '-')
      {
        last=(ssize_t) strtol(p+1,&q,10);
        p=q;
        if (last < 0)
          last+=(ssize_t) number_objects;
      }
    if (first > last)
      {
        i=first;
        first=last;
        last=i;
      }
    first=MagickMax(first,0);
    last=MagickMin(last,(ssize_t) number_objects-1);
    for (i=first; i <= last; i++)
      object[i].merge=merge;
  }
}

MagickExport Image *ConnectedComponentsImage(const Image *image,const size_t connectivity,
  CCObjectInfo **objects,ExceptionInfo *exception)
{
#define ConnectedComponentsImageTag  "ConnectedComponents/Image"

  CacheView
    *component_view,
    *image_view,
    *object_view;

  CCObjectInfo
    *object;

  const char
    *artifact,
    *metrics[CCMaxMetrics];

  double
    max_threshold,
    min_threshold;

  Image
    *component_image;

  MagickBooleanType
    status;

  MagickOffsetType
    progress;

  MatrixInfo
    *equivalences;

  size_t
    *neighbors,
    size;

  ssize_t
    background_id,
    connect4[2][2] = { { -1,  0 }, {  0, -1 } },
    connect8[4][2] = { { -1, -1 }, { -1,  0 }, { -1,  1 }, {  0, -1 } },
    neighbor4[4][2] = { { -1,  0 }, {  0, -1 }, {  0,  1 }, {  1,  0 } },
    neighbor8[8][2] = { { -1, -1 }, { -1,  0 }, { -1,  1 }, {  0, -1 },
                        {  0,  1 }, {  1, -1 }, {  1,  0 }, {  1,  1 } },
    dx,
    dy,
    i,
    n,
    y;

  /*
    Initialize connected components image attributes.
  */
  assert(image != (Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
  if (objects != (CCObjectInfo **) NULL)
    *objects=(CCObjectInfo *) NULL;
  component_image=CloneImage(image,0,0,MagickTrue,exception);
  if (component_image == (Image *) NULL)
    return((Image *) NULL);
  component_image->depth=MAGICKCORE_QUANTUM_DEPTH;
  if (AcquireImageColormap(component_image,MaxColormapSize,exception) == MagickFalse)
    {
      component_image=DestroyImage(component_image);
      ThrowImageException(ResourceLimitError,"MemoryAllocationFailed");
    }
  /*
    Initialize connected components equivalences.
  */
  size=image->columns*image->rows;
  if ((image->rows != 0) && (image->columns != (size/image->rows)))
    {
      component_image=DestroyImage(component_image);
      ThrowImageException(ResourceLimitError,"MemoryAllocationFailed");
    }
  equivalences=AcquireMatrixInfo(size,1,sizeof(ssize_t),exception);
  if (equivalences == (MatrixInfo *) NULL)
    {
      component_image=DestroyImage(component_image);
      return((Image *) NULL);
    }
  status=MagickTrue;
  for (n=0; n < (ssize_t) size; n++)
    if (SetMatrixElement(equivalences,n,0,&n) == MagickFalse)
      {
        status=MagickFalse;
        break;
      }
  object=(CCObjectInfo *) AcquireQuantumMemory(MaxColormapSize,sizeof(*object));
  if (object == (CCObjectInfo *) NULL)
    {
      equivalences=DestroyMatrixInfo(equivalences);
      component_image=DestroyImage(component_image);
      ThrowImageException(ResourceLimitError,"MemoryAllocationFailed");
    }
  (void) memset(object,0,MaxColormapSize*sizeof(*object));
  for (i=0; i < (ssize_t) MaxColormapSize; i++)
  {
    object[i].id=i;
    object[i].bounding_box.x=(ssize_t) image->columns;
    object[i].bounding_box.y=(ssize_t) image->rows;
    GetPixelInfo(image,&object[i].color);
    if (image->alpha_trait != UndefinedPixelTrait)
      object[i].color.alpha=0.0;  /* accumulates the sum of alpha */
  }
  /*
    Find connected components.
  */
  progress=0;
  image_view=AcquireVirtualCacheView(image,exception);
  for (y=0; y < (ssize_t) image->rows; y++)
  {
    const Quantum
      *magick_restrict p;

    ssize_t
      x;

    if (status == MagickFalse)
      break;
    p=GetCacheViewVirtualPixels(image_view,0,y-1,image->columns,2,exception);
    if (p == (const Quantum *) NULL)
      {
        status=MagickFalse;
        break;
      }
    p+=(ptrdiff_t) GetPixelChannels(image)*image->columns;
    for (x=0; x < (ssize_t) image->columns; x++)
    {
      PixelInfo
        pixel;

      ssize_t
        offset,
        root;

      GetPixelInfoPixel(image,p,&pixel);
      offset=y*(ssize_t) image->columns+x;
      root=offset;
      for (n=0; n < (ssize_t) (connectivity > 4 ? 4 : 2); n++)
      {
        PixelInfo
          target;

        ssize_t
          neighbor_offset,
          neighbor_root;

        /*
          Is neighbor an authentic pixel and the same color as the pixel?
        */
        dx=connectivity > 4 ? connect8[n][1] : connect4[n][1];
        dy=connectivity > 4 ? connect8[n][0] : connect4[n][0];
        if (((x+dx) < 0) || ((x+dx) >= (ssize_t) image->columns) || ((y+dy) < 0))
          continue;
        neighbor_offset=dy*(ssize_t) image->columns+dx;
        GetPixelInfoPixel(image,p+neighbor_offset*(ssize_t) GetPixelChannels(image),&target);
        if (IsFuzzyEquivalencePixelInfo(&pixel,&target) == MagickFalse)
          continue;
        /*
          Resolve this equivalence, the root is the smallest offset.
        */
        neighbor_offset+=offset;
        status=GetEquivalenceRoot(equivalences,neighbor_offset,&neighbor_root);
        if (status == MagickFalse)
          break;
        if (neighbor_root != root)
          {
            ssize_t
              child;

            child=MagickMax(root,neighbor_root);
            root=MagickMin(root,neighbor_root);
            status=SetMatrixElement(equivalences,child,0,&root);
            if (status == MagickFalse)
              break;
          }
        status=SetEquivalenceRoot(equivalences,neighbor_offset,root);
        if (status == MagickFalse)
          break;
        status=SetEquivalenceRoot(equivalences,offset,root);
        if (status == MagickFalse)
          break;
      }
      if (status == MagickFalse)
        break;
      p+=(ptrdiff_t) GetPixelChannels(image);
    }
  }
  /*
    Label connected components.
  */
  n=0;
  component_view=AcquireAuthenticCacheView(component_image,exception);
  for (y=0; y < (ssize_t) component_image->rows; y++)
  {
    const Quantum
      *magick_restrict p;

    Quantum
      *magick_restrict q;

    ssize_t
      x;

    if (status == MagickFalse)
      break;
    p=GetCacheViewVirtualPixels(image_view,0,y,image->columns,1,exception);
    q=QueueCacheViewAuthenticPixels(component_view,0,y,component_image->columns,1,exception);
    if ((p == (const Quantum *) NULL) || (q == (Quantum *) NULL))
      {
        status=MagickFalse;
        break;
      }
    for (x=0; x < (ssize_t) component_image->columns; x++)
    {
      ssize_t
        id,
        offset;

      offset=y*(ssize_t) image->columns+x;
      status=GetMatrixElement(equivalences,offset,0,&id);
      if (status == MagickFalse)
        break;
      if (id != offset)
        {
          /*
            The parent precedes this pixel so it is already labeled.
          */
          status=GetMatrixElement(equivalences,id,0,&id);
          if (status == MagickFalse)
            break;
        }
      else
        {
          id=n++;
          if (id >= (ssize_t) MaxColormapSize)
            break;
        }
      status=SetMatrixElement(equivalences,offset,0,&id);
      if (status == MagickFalse)
        break;
      if (x < object[id].bounding_box.x)
        object[id].bounding_box.x=x;
      if (x > (ssize_t) object[id].bounding_box.width)
        object[id].bounding_box.width=(size_t) x;
      if (y < object[id].bounding_box.y)
        object[id].bounding_box.y=y;
      if (y > (ssize_t) object[id].bounding_box.height)
        object[id].bounding_box.height=(size_t) y;
      object[id].color.red+=QuantumScale*(double) GetPixelRed(image,p);
      object[id].color.green+=QuantumScale*(double) GetPixelGreen(image,p);
      object[id].color.blue+=QuantumScale*(double) GetPixelBlue(image,p);
      if (image->alpha_trait != UndefinedPixelTrait)
        object[id].color.alpha+=QuantumScale*(double) GetPixelAlpha(image,p);
      if (image->colorspace == CMYKColorspace)
        object[id].color.black+=QuantumScale*(double) GetPixelBlack(image,p);
      object[id].centroid.x+=x;
      object[id].centroid.y+=y;
      object[id].area++;
      SetPixelIndex(component_image,(Quantum) id,q);
      p+=(ptrdiff_t) GetPixelChannels(image);
      q+=(ptrdiff_t) GetPixelChannels(component_image);
    }
    if ((status == MagickFalse) || (n > (ssize_t) MaxColormapSize))
      break;
    if (SyncCacheViewAuthenticPixels(component_view,exception) == MagickFalse)
      status=MagickFalse;
    if (image->progress_monitor != (MagickProgressMonitor) NULL)
      {
        MagickBooleanType
          proceed;

        progress++;
        proceed=SetImageProgress(image,ConnectedComponentsImageTag,progress,image->rows);
        if (proceed == MagickFalse)
          status=MagickFalse;
      }
  }
  component_view=DestroyCacheView(component_view);
  image_view=DestroyCacheView(image_view);
  equivalences=DestroyMatrixInfo(equivalences);
  if (n > (ssize_t) MaxColormapSize)
    {
      object=(CCObjectInfo *) RelinquishMagickMemory(object);
      component_image=DestroyImage(component_image);
      ThrowImageException(ResourceLimitError,"TooManyObjects");
    }
  if (status == MagickFalse)
    {
      object=(CCObjectInfo *) RelinquishMagickMemory(object);
      component_image=DestroyImage(component_image);
      return((Image *) NULL);
    }
  background_id=0;
  component_image->colors=(size_t) n;
  for (i=0; i < (ssize_t) component_image->colors; i++)
  {
    object[i].bounding_box.width=(size_t) ((ssize_t) object[i].bounding_box.width-
      (object[i].bounding_box.x-1));
    object[i].bounding_box.height=(size_t) ((ssize_t) object[i].bounding_box.height-
      (object[i].bounding_box.y-1));
    object[i].color.red/=(QuantumScale*object[i].area);
    object[i].color.green/=(QuantumScale*object[i].area);
    object[i].color.blue/=(QuantumScale*object[i].area);
    if (image->alpha_trait != UndefinedPixelTrait)
      object[i].color.alpha/=(QuantumScale*object[i].area);
    if (image->colorspace == CMYKColorspace)
      object[i].color.black/=(QuantumScale*object[i].area);
    object[i].centroid.x/=object[i].area;
    object[i].centroid.y/=object[i].area;
    if (object[i].area > object[background_id].area)
      background_id=i;
  }
  n=(-1);
  artifact=GetImageArtifact(image,"connected-components:background-id");
  if (artifact != (const char *) NULL)
    background_id=(ssize_t) StringToLong(artifact);
  artifact=GetImageArtifact(image,"connected-components:area-threshold");
  if (artifact != (const char *) NULL)
    {
      /*
        Merge any object not within the min and max area threshold.
      */
      GetThresholdRange(artifact,&min_threshold,&max_threshold);
      for (i=0; i < (ssize_t) component_image->colors; i++)
        if (((object[i].area < min_threshold) || (object[i].area >= max_threshold)) &&
            (i != background_id))
          object[i].merge=MagickTrue;
    }
  artifact=GetImageArtifact(image,"connected-components:keep-colors");
  if (artifact != (const char *) NULL)
    {
      /*
        Keep selected objects based on color, merge others.
      */
      for (i=0; i < (ssize_t) component_image->colors; i++)
        object[i].merge=MagickTrue;
      MergeObjectsByColor(artifact,component_image->colors,MagickFalse,object,exception);
    }
  artifact=GetImageArtifact(image,"connected-components:keep-ids");
  if (artifact == (const char *) NULL)
    artifact=GetImageArtifact(image,"connected-components:keep");
  if (artifact != (const char *) NULL)
    {
      /*
        Keep selected objects based on id, merge others.
      */
      for (i=0; i < (ssize_t) component_image->colors; i++)
        object[i].merge=MagickTrue;
      MergeObjectsByID(artifact,component_image->colors,MagickFalse,object);
    }
  artifact=GetImageArtifact(image,"connected-components:keep-top");
  if (artifact != (const char *) NULL)
    {
      CCObjectInfo
        *top_objects;

      ssize_t
        top_ids;

      /*
        Keep top objects.
      */
      top_ids=(ssize_t) StringToLong(artifact);
      if (top_ids < 0)
        top_ids=0;
      if (top_ids >= (ssize_t) component_image->colors)
        top_ids=(ssize_t) component_image->colors-1;
      top_objects=(CCObjectInfo *) AcquireQuantumMemory(component_image->colors,
        sizeof(*top_objects));
      if (top_objects == (CCObjectInfo *) NULL)
        {
          object=(CCObjectInfo *) RelinquishMagickMemory(object);
          component_image=DestroyImage(component_image);
          ThrowImageException(ResourceLimitError,"MemoryAllocationFailed");
        }
      (void) memcpy(top_objects,object,component_image->colors*sizeof(*object));
      qsort((void *) top_objects,component_image->colors,sizeof(*top_objects),CCObjectInfoCompare);
      for (i=top_ids+1; i < (ssize_t) component_image->colors; i++)
      {
        ssize_t id = (ssize_t) top_objects[i].id;
        if ((id >= 0) && (id < (ssize_t) component_image->colors))
          object[id].merge=MagickTrue;
      }
      top_objects=(CCObjectInfo *) RelinquishMagickMemory(top_objects);
    }
  artifact=GetImageArtifact(image,"connected-components:remove-colors");
  if (artifact != (const char *) NULL)
    MergeObjectsByColor(artifact,component_image->colors,MagickTrue,object,exception);
  artifact=GetImageArtifact(image,"connected-components:remove-ids");
  if (artifact == (const char *) NULL)
    artifact=GetImageArtifact(image,"connected-components:remove");
  if (artifact != (const char *) NULL)
    MergeObjectsByID(artifact,component_image->colors,MagickTrue,object);
  artifact=GetImageArtifact(image,"connected-components:perimeter-threshold");
  if ((artifact != (const char *) NULL) && ((n+1) < (ssize_t) CCMaxMetrics))
    {
      /*
        Merge any object not within the min and max perimeter threshold.
      */
      GetThresholdRange(artifact,&min_threshold,&max_threshold);
      metrics[++n]="perimeter";
      if (PerimeterThreshold(component_image,object,n,exception) == MagickFalse)
        status=MagickFalse;
      for (i=0; i < (ssize_t) component_image->colors; i++)
        if (((object[i].metric[n] < min_threshold) || (object[i].metric[n] >= max_threshold)) &&
            (i != background_id))
          object[i].merge=MagickTrue;
    }
  artifact=GetImageArtifact(image,"connected-components:circularity-threshold");
  if ((artifact != (const char *) NULL) && ((n+1) < (ssize_t) CCMaxMetrics))
    {
      /*
        Merge any object not within the min and max circularity threshold.
      */
      GetThresholdRange(artifact,&min_threshold,&max_threshold);
      metrics[++n]="circularity";
      if (CircularityThreshold(component_image,object,n,exception) == MagickFalse)
        status=MagickFalse;
      for (i=0; i < (ssize_t) component_image->colors; i++)
        if (((object[i].metric[n] < min_threshold) || (object[i].metric[n] >= max_threshold)) &&
            (i != background_id))
          object[i].merge=MagickTrue;
    }
  artifact=GetImageArtifact(image,"connected-components:diameter-threshold");
  if ((artifact != (const char *) NULL) && ((n+1) < (ssize_t) CCMaxMetrics))
    {
      /*
        Merge any object not within the min and max diameter threshold.
      */
      GetThresholdRange(artifact,&min_threshold,&max_threshold);
      metrics[++n]="diameter";
      for (i=0; i < (ssize_t) component_image->colors; i++)
      {
        object[i].metric[n]=ceil(sqrt(4.0*object[i].area/MagickPI)-0.5);
        if (((object[i].metric[n] < min_threshold) || (object[i].metric[n] >= max_threshold)) &&
            (i != background_id))
          object[i].merge=MagickTrue;
      }
    }
  artifact=GetImageArtifact(image,"connected-components:major-axis-threshold");
  if ((artifact != (const char *) NULL) && ((n+1) < (ssize_t) CCMaxMetrics))
    {
      /*
        Merge any object not within the min and max ellipse major threshold.
      */
      GetThresholdRange(artifact,&min_threshold,&max_threshold);
      metrics[++n]="major-axis";
      if (MajorAxisThreshold(component_image,object,n,exception) == MagickFalse)
        status=MagickFalse;
      for (i=0; i < (ssize_t) component_image->colors; i++)
        if (((object[i].metric[n] < min_threshold) || (object[i].metric[n] >= max_threshold)) &&
            (i != background_id))
          object[i].merge=MagickTrue;
    }
  artifact=GetImageArtifact(image,"connected-components:minor-axis-threshold");
  if ((artifact != (const char *) NULL) && ((n+1) < (ssize_t) CCMaxMetrics))
    {
      /*
        Merge any object not within the min and max ellipse minor threshold.
      */
      GetThresholdRange(artifact,&min_threshold,&max_threshold);
      metrics[++n]="minor-axis";
      if (MinorAxisThreshold(component_image,object,n,exception) == MagickFalse)
        status=MagickFalse;
      for (i=0; i < (ssize_t) component_image->colors; i++)
        if (((object[i].metric[n] < min_threshold) || (object[i].metric[n] >= max_threshold)) &&
            (i != background_id))
          object[i].merge=MagickTrue;
    }
  artifact=GetImageArtifact(image,"connected-components:eccentricity-threshold");
  if ((artifact != (const char *) NULL) && ((n+1) < (ssize_t) CCMaxMetrics))
    {
      /*
        Merge any object not within the min and max eccentricity threshold.
      */
      GetThresholdRange(artifact,&min_threshold,&max_threshold);
      metrics[++n]="eccentricity";
      if (EccentricityThreshold(component_image,object,n,exception) == MagickFalse)
        status=MagickFalse;
      for (i=0; i < (ssize_t) component_image->colors; i++)
        if (((object[i].metric[n] < min_threshold) || (object[i].metric[n] >= max_threshold)) &&
            (i != background_id))
          object[i].merge=MagickTrue;
    }
  artifact=GetImageArtifact(image,"connected-components:angle-threshold");
  if ((artifact != (const char *) NULL) && ((n+1) < (ssize_t) CCMaxMetrics))
    {
      /*
        Merge any object not within the min and max ellipse angle threshold.
      */
      GetThresholdRange(artifact,&min_threshold,&max_threshold);
      metrics[++n]="angle";
      if (AngleThreshold(component_image,object,n,exception) == MagickFalse)
        status=MagickFalse;
      for (i=0; i < (ssize_t) component_image->colors; i++)
        if (((object[i].metric[n] < min_threshold) ||
             (object[i].metric[n] >= max_threshold)) && (i != background_id))
          object[i].merge=MagickTrue;
    }
  /*
    Merge selected objects with their neighbors.
  */
  neighbors=(size_t *) AcquireQuantumMemory(component_image->colors+1,
    sizeof(*neighbors));
  if (neighbors == (size_t *) NULL)
    {
      object=(CCObjectInfo *) RelinquishMagickMemory(object);
      component_image=DestroyImage(component_image);
      ThrowImageException(ResourceLimitError,"MemoryAllocationFailed");
    }
  component_view=AcquireAuthenticCacheView(component_image,exception);
  object_view=AcquireVirtualCacheView(component_image,exception);
  for (i=0; i < (ssize_t) component_image->colors; i++)
  {
    RectangleInfo
      bounding_box;

    size_t
      count,
      id;

    ssize_t
      j;

    if (status == MagickFalse)
      continue;
    if ((object[i].merge == MagickFalse) || (i == background_id))
      continue;  /* keep object */
    /*
      Merge this object.
    */
    count=0;
    bounding_box=object[i].bounding_box;
    for (y=0; y < (ssize_t) bounding_box.height; y++)
    {
      const Quantum
        *magick_restrict p;

      ssize_t
        x;

      if (status == MagickFalse)
        continue;
      /*
        Get this row, the rows above and below, and a pixel on either side.
      */
      p=GetCacheViewVirtualPixels(object_view,bounding_box.x-1,bounding_box.y+y-1,
        bounding_box.width+2,3,exception);
      if (p == (const Quantum *) NULL)
        {
          status=MagickFalse;
          continue;
        }
      p+=(ptrdiff_t) GetPixelChannels(component_image)*(bounding_box.width+3);
      for (x=0; x < (ssize_t) bounding_box.width; x++)
      {
        ssize_t
          k;

        if ((ssize_t) GetPixelIndex(component_image,p) == i)
          for (k=0; k < (ssize_t) (connectivity > 4 ? 8 : 4); k++)
          {
            /*
              Compute area of adjacent objects.
            */
            dx=connectivity > 4 ? neighbor8[k][1] : neighbor4[k][1];
            dy=connectivity > 4 ? neighbor8[k][0] : neighbor4[k][0];
            if (((bounding_box.x+x+dx) < 0) || ((bounding_box.y+y+dy) < 0) ||
                ((bounding_box.x+x+dx) >= (ssize_t) component_image->columns) ||
                ((bounding_box.y+y+dy) >= (ssize_t) component_image->rows))
              continue;  /* not an authentic pixel */
            j=(ssize_t) GetPixelIndex(component_image,p+(dy*((ssize_t) bounding_box.width+2)+dx)*
              (ssize_t) GetPixelChannels(component_image));
            if (j != i)
              {
                if (object[j].census == 0.0)
                  neighbors[count++]=(size_t) j;
                object[j].census++;
              }
          }
        p+=(ptrdiff_t) GetPixelChannels(component_image);
      }
    }
    /*
      Merge with object of greatest adjacent area.
    */
    if (count == 0)
      continue;  /* there is no object to merge with */
    id=neighbors[0];
    for (j=1; j < (ssize_t) count; j++)
      if ((object[neighbors[j]].census > object[id].census) ||
          ((object[neighbors[j]].census == object[id].census) &&
           (neighbors[j] < id)))
        id=neighbors[j];
    for (j=0; j < (ssize_t) count; j++)
      object[neighbors[j]].census=0.0;
    object[i].area=0.0;
    /*
      The target may be merged later, its bounding box must include this object.
    */
    j=MagickMax(object[id].bounding_box.x+(ssize_t) object[id].bounding_box.width,bounding_box.x+
      (ssize_t) bounding_box.width);
    object[id].bounding_box.x=MagickMin(object[id].bounding_box.x,bounding_box.x);
    object[id].bounding_box.width=(size_t) (j-object[id].bounding_box.x);
    j=MagickMax(object[id].bounding_box.y+(ssize_t) object[id].bounding_box.height,bounding_box.y+
      (ssize_t) bounding_box.height);
    object[id].bounding_box.y=MagickMin(object[id].bounding_box.y,bounding_box.y);
    object[id].bounding_box.height=(size_t) (j-object[id].bounding_box.y);
    for (y=0; y < (ssize_t) bounding_box.height; y++)
    {
      Quantum
        *magick_restrict q;

      ssize_t
        x;

      if (status == MagickFalse)
        continue;
      q=GetCacheViewAuthenticPixels(component_view,bounding_box.x,
        bounding_box.y+y,bounding_box.width,1,exception);
      if (q == (Quantum *) NULL)
        {
          status=MagickFalse;
          continue;
        }
      for (x=0; x < (ssize_t) bounding_box.width; x++)
      {
        if ((ssize_t) GetPixelIndex(component_image,q) == i)
          SetPixelIndex(component_image,(Quantum) id,q);
        q+=(ptrdiff_t) GetPixelChannels(component_image);
      }
      if (SyncCacheViewAuthenticPixels(component_view,exception) == MagickFalse)
        status=MagickFalse;
    }
  }
  object_view=DestroyCacheView(object_view);
  component_view=DestroyCacheView(component_view);
  neighbors=(size_t *) RelinquishMagickMemory(neighbors);
  artifact=GetImageArtifact(image,"connected-components:mean-color");
  if (IsStringTrue(artifact) != MagickFalse)
    {
      /*
        Replace object with mean color.
      */
      for (i=0; i < (ssize_t) component_image->colors; i++)
        component_image->colormap[i]=object[i].color;
    }
  if (SyncImage(component_image,exception) == MagickFalse)
    status=MagickFalse;
  artifact=GetImageArtifact(image,"connected-components:verbose");
  if ((status != MagickFalse) && ((IsStringTrue(artifact) != MagickFalse) ||
      (objects != (CCObjectInfo **) NULL)))
    {
      ssize_t
        key,
        order;

      /*
        Report statistics on each unique object.
      */
      for (i=0; i < (ssize_t) component_image->colors; i++)
      {
        object[i].bounding_box.width=0;
        object[i].bounding_box.height=0;
        object[i].bounding_box.x=(ssize_t) component_image->columns;
        object[i].bounding_box.y=(ssize_t) component_image->rows;
        object[i].centroid.x=0;
        object[i].centroid.y=0;
        object[i].census=object[i].area == 0.0 ? 0.0 : 1.0;
        object[i].area=0;
      }
      component_view=AcquireVirtualCacheView(component_image,exception);
      for (y=0; y < (ssize_t) component_image->rows; y++)
      {
        const Quantum
          *magick_restrict p;

        ssize_t
          x;

        if (status == MagickFalse)
          continue;
        p=GetCacheViewVirtualPixels(component_view,0,y,component_image->columns,1,exception);
        if (p == (const Quantum *) NULL)
          {
            status=MagickFalse;
            continue;
          }
        for (x=0; x < (ssize_t) component_image->columns; x++)
        {
          size_t
            id;

          id=(size_t) GetPixelIndex(component_image,p);
          if (x < object[id].bounding_box.x)
            object[id].bounding_box.x=x;
          if (x > (ssize_t) object[id].bounding_box.width)
            object[id].bounding_box.width=(size_t) x;
          if (y < object[id].bounding_box.y)
            object[id].bounding_box.y=y;
          if (y > (ssize_t) object[id].bounding_box.height)
            object[id].bounding_box.height=(size_t) y;
          object[id].centroid.x+=x;
          object[id].centroid.y+=y;
          object[id].area++;
          p+=(ptrdiff_t) GetPixelChannels(component_image);
        }
      }
      component_view=DestroyCacheView(component_view);
      for (i=0; i < (ssize_t) component_image->colors; i++)
      {
        if (object[i].area == 0.0)
          continue;  /* object was merged */
        object[i].bounding_box.width=(size_t) ((ssize_t)
          object[i].bounding_box.width-(object[i].bounding_box.x-1));
        object[i].bounding_box.height=(size_t) ((ssize_t)
          object[i].bounding_box.height-(object[i].bounding_box.y-1));
        object[i].centroid.x/=object[i].area;
        object[i].centroid.y/=object[i].area;
      }
      order=1;
      artifact=GetImageArtifact(image,"connected-components:sort-order");
      if (artifact != (const char *) NULL)
        if (LocaleCompare(artifact,"decreasing") == 0)
          order=(-1);
      key=0;
      artifact=GetImageArtifact(image,"connected-components:sort");
      if (artifact != (const char *) NULL)
        {
          if (LocaleCompare(artifact,"area") == 0)
            key=1;
          if (LocaleCompare(artifact,"width") == 0)
            key=2;
          if (LocaleCompare(artifact,"height") == 0)
            key=3;
          if (LocaleCompare(artifact,"x") == 0)
            key=4;
          if (LocaleCompare(artifact,"y") == 0)
            key=5;
        }
      for (i=0; i < (ssize_t) component_image->colors; i++)
        object[i].key=order*key;
      qsort((void *) object,component_image->colors,sizeof(*object),CCObjectInfoCompare);
      if (objects == (CCObjectInfo **) NULL)
        {
          ssize_t
            j;

          artifact=GetImageArtifact(image,"connected-components:exclude-header");
          if (IsStringTrue(artifact) == MagickFalse)
            {
              (void) fprintf(stdout,"Objects (");
              artifact=GetImageArtifact(image,"connected-components:exclude-ids");
              if (IsStringTrue(artifact) == MagickFalse)
                (void) fprintf(stdout,"id: ");
              (void) fprintf(stdout,"bounding-box centroid area mean-color");
              for (j=0; j <= n; j++)
                (void) fprintf(stdout," %s",metrics[j]);
              (void) fprintf(stdout,"):\n");
            }
          for (i=0; i < (ssize_t) component_image->colors; i++)
            if (object[i].census > 0.0)
              {
                char
                  mean_color[MagickPathExtent];

                GetColorTuple(&object[i].color,MagickFalse,mean_color);
                (void) fprintf(stdout,"  ");
                artifact=GetImageArtifact(image,"connected-components:exclude-ids");
                if (IsStringTrue(artifact) == MagickFalse)
                  (void) fprintf(stdout,"%.17g: ",(double) object[i].id);
                (void) fprintf(stdout,"%.17gx%.17g%+.20g%+.20g %.1f,%.1f %.*g %s",(double)
                  object[i].bounding_box.width,(double) object[i].bounding_box.height,(double)
                  object[i].bounding_box.x,(double) object[i].bounding_box.y,object[i].centroid.x,
                  object[i].centroid.y,GetMagickPrecision(),(double) object[i].area,mean_color);
                for (j=0; j <= n; j++)
                  (void) fprintf(stdout," %.*g",GetMagickPrecision(),object[i].metric[j]);
                (void) fprintf(stdout,"\n");
              }
        }
    }
  if ((objects == (CCObjectInfo **) NULL) || (status == MagickFalse))
    object=(CCObjectInfo *) RelinquishMagickMemory(object);
  else
    *objects=object;
  if (status == MagickFalse)
    component_image=DestroyImage(component_image);
  return(component_image);
}

/*
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%                                                                             %
%                                                                             %
%                                                                             %
%     I n t e g r a l I m a g e                                               %
%                                                                             %
%                                                                             %
%                                                                             %
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
%
%  IntegralImage() returns the sum of values (pixel values) in the image.
%
%  The format of the IntegralImage method is:
%
%      Image *IntegralImage(const Image *image,ExceptionInfo *exception)
%
%  A description of each parameter follows:
%
%    o image: the image.
%
%    o exception: return any errors or warnings in this structure.
%
*/
MagickExport Image *IntegralImage(const Image *image,ExceptionInfo *exception)
{
#define IntegralImageTag  "Integral/Image"

  CacheView
    *integral_view,
    *previous_view;

  Image
    *integral_image;

  MagickBooleanType
    status;

  MagickOffsetType
    progress;

  ssize_t
    y;

  /*
    Initialize integral image.
  */
  assert(image != (const Image *) NULL);
  assert(image->signature == MagickCoreSignature);
  assert(exception != (ExceptionInfo *) NULL);
  assert(exception->signature == MagickCoreSignature);
  if (IsEventLogging() != MagickFalse)
    (void) LogMagickEvent(TraceEvent,GetMagickModule(),"%s",image->filename);
  integral_image=CloneImage(image,0,0,MagickTrue,exception);
  if (integral_image == (Image *) NULL)
    return((Image *) NULL);
  if (SetImageStorageClass(integral_image,DirectClass,exception) == MagickFalse)
    {
      integral_image=DestroyImage(integral_image);
      return((Image *) NULL);
    }
  /*
    Calculate the sum of values (pixel values) in the image.
  */
  status=MagickTrue;
  progress=0;
  integral_view=AcquireAuthenticCacheView(integral_image,exception);
  previous_view=AcquireVirtualCacheView(integral_image,exception);
  for (y=0; y < (ssize_t) integral_image->rows; y++)
  {
    const Quantum
      *magick_restrict p;

    double
      row_sum[MaxPixelChannels];

    MagickBooleanType
      sync;

    Quantum
      *magick_restrict q;

    ssize_t
      x;

    if (status == MagickFalse)
      continue;
    /*
      A cache view returns one region at a time, the previous row needs its own.
    */
    p=GetCacheViewVirtualPixels(previous_view,0,y-1,integral_image->columns,1,
      exception);
    q=GetCacheViewAuthenticPixels(integral_view,0,y,integral_image->columns,1,
      exception);
    if ((p == (const Quantum *) NULL) || (q == (Quantum *) NULL))
      {
        status=MagickFalse;
        continue;
      }
    (void) memset(row_sum,0,sizeof(row_sum));
    for (x=0; x < (ssize_t) integral_image->columns; x++)
    {
      ssize_t
        i;

      for (i=0; i < (ssize_t) GetPixelChannels(integral_image); i++)
      {
        PixelChannel channel = GetPixelChannelChannel(integral_image,i);
        PixelTrait traits = GetPixelChannelTraits(integral_image,channel);
        if (traits == UndefinedPixelTrait)
          continue;
        if ((traits & CopyPixelTrait) != 0)
          continue;
        /*
          Sum of this row, up to and including this pixel, plus the sum above.
        */
        row_sum[i]+=(double) q[i];
        q[i]=ClampToQuantum(row_sum[i]+(y > 0 ? (double) p[i] : 0.0));
      }
      p+=(ptrdiff_t) GetPixelChannels(integral_image);
      q+=(ptrdiff_t) GetPixelChannels(integral_image);
    }
    sync=SyncCacheViewAuthenticPixels(integral_view,exception);
    if (sync == MagickFalse)
      status=MagickFalse;
    if (image->progress_monitor != (MagickProgressMonitor) NULL)
      {
        MagickBooleanType
          proceed;

        progress++;
        proceed=SetImageProgress(integral_image,IntegralImageTag,progress,
          integral_image->rows);
        if (proceed == MagickFalse)
          status=MagickFalse;
      }
  }
  previous_view=DestroyCacheView(previous_view);
  integral_view=DestroyCacheView(integral_view);
  if (status == MagickFalse)
    integral_image=DestroyImage(integral_image);
  return(integral_image);
}
