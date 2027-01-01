/*
  Copyright @ 2026 ImageMagick Studio LLC, a non-profit organization
  dedicated to making software imaging solutions freely available.

  You may not use this file except in compliance with the License.  You may
  obtain a copy of the License at

    https://imagemagick.org/license/

  Unless required by applicable law or agreed to in writing, software
  distributed under the License is distributed on an "AS IS" BASIS,
  WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
  See the License for the specific language governing permissions and
  limitations under the License.
*/
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

/* Magick++'s Include.h is what places the C API of MagickCore and
   MagickWand inside namespace MagickCore, so <Magick++.h> must come before
   any direct use of those APIs. The build pins -std=c++11, which excludes
   <fuzzer/FuzzedDataProvider.h>; the minimal local ParamReader below
   provides the same consumption contract instead. */
#include <Magick++.h>

#include "utils.cc"

using namespace MagickCore;

/* Minimal FuzzedDataProvider-compatible input consumer: integral values
   are consumed from the end of the input, ConsumeBytes from the front. */
class ParamReader
{
 public:
  ParamReader(const uint8_t *data,size_t size)
    : data_(data), front_(0), back_(size) {}

  size_t remaining_bytes() const
  {
    return(back_-front_);
  }

  template<typename T>
  T ConsumeIntegralInRange(T min,T max)
  {
    int64_t
      range = (int64_t) max - (int64_t) min;

    uint64_t
      result = 0;

    size_t
      offset = 0;

    while ((offset < 64u) && ((range >> offset) > 0) &&
           (remaining_bytes() != 0))
      {
        --back_;
        result=(result << 8) | (uint64_t) data_[back_];
        offset+=8;
      }
    if (range > 0)
      result%=(uint64_t) range+1u;
    return (T) ((int64_t) min+(int64_t) result);
  }

  bool ConsumeBool()
  {
    return(ConsumeIntegralInRange<uint8_t>(0,1) != 0);
  }

  std::string ConsumeBytesAsString(size_t length)
  {
    if (length > remaining_bytes())
      length=remaining_bytes();
    std::string s((const char *) (data_+back_-length),length);
    back_-=length;
    return(s);
  }

  std::string ConsumeRemainingBytesAsString()
  {
    std::string s((const char *) (data_+front_),remaining_bytes());
    front_=back_;
    return(s);
  }

  std::vector<uint8_t> ConsumeBytes(size_t length)
  {
    if (length > remaining_bytes())
      length=remaining_bytes();
    std::vector<uint8_t> v(data_+front_,data_+front_+length);
    front_+=length;
    return(v);
  }

 private:
  const uint8_t
    *data_;

  size_t
    front_,
    back_;
};

class WandGenesisInitializer
{
public:
  WandGenesisInitializer()
  {
    MagickWandGenesis();
  }
};
static WandGenesisInitializer
  wandGenesisInitializer;

static const size_t
  kMaxCanvas = 64;

static const size_t
  kParamBudget = 64;

static const size_t
  kMinInputBytes = kParamBudget+8;

static const uint8_t
  kNumOps = 60;

/* Fixed, bounded kernel presets: never fuzz-controlled kernel text. */
static const char *kKernelPresets[] = {
  "Square", "Diamond", "Disk:1", "Disk:3", "Disk:5", "Octagon:3", "Ring:3,2",
  "Plus", "Cross", "Rectangle:3x3", "Rectangle:3x5", "Chebyshev:3",
  "Convolve:3x3:-1,-1,-1,-1,8,-1,-1,-1,-1", "Comet:5,30", "Gaussian:0,0.8",
  "Laplacian:1", "Sobel:0", "Voronoi:5", "Distance:1!8"
};
static const size_t
  kNumKernels = sizeof(kKernelPresets)/sizeof(kKernelPresets[0]);

static const char *kColors[] = {
  "red", "green", "blue", "white", "black", "gray(50%)", "rgba(255,0,0,0.5)"
};
static const size_t
  kNumColors = sizeof(kColors)/sizeof(kColors[0]);

/* Colorspaces accepted by the segment / transform surfaces. */
static const ColorspaceType kColorspaces[] = {
  sRGBColorspace, RGBColorspace, GRAYColorspace, XYZColorspace, LabColorspace,
  HSLColorspace, HSBColorspace, YCbCrColorspace
};
static const size_t
  kNumColorspaces = sizeof(kColorspaces)/sizeof(kColorspaces[0]);

static PixelWand *ConsumePixelWand(ParamReader &fdp)
{
  PixelWand
    *color;

  color=NewPixelWand();
  (void)PixelSetColor(color,kColors[fdp.ConsumeIntegralInRange<size_t>(0,
    kNumColors-1)]);
  return(color);
}

/* If the blob could not be decoded, build a small attacker-controlled
   canvas instead so the operation phase always executes. */
static void MakeSyntheticCanvas(MagickWand *wand,const uint8_t *data,
  size_t size)
{
  PixelWand
    *background;

  uint8_t
    *pixels;

  size_t
    i,
    length = (kMaxCanvas/2)*(kMaxCanvas/2)*4;

  background=NewPixelWand();
  (void)PixelSetColor(background,"white");
  if (MagickNewImage(wand,kMaxCanvas/2,kMaxCanvas/2,background) != MagickFalse)
    {
      pixels=(uint8_t *) malloc(length*sizeof(*pixels));
      if (pixels != (uint8_t *) NULL)
        {
          for (i=0; i < length; i++)
            pixels[i]=data[(i*2654435761u) % size];
          (void)MagickImportImagePixels(wand,0,0,kMaxCanvas/2,kMaxCanvas/2,
            "RGBA",CharPixel,pixels);
          free(pixels);
        }
    }
  (void)MagickClearException(wand);
  (void)DestroyPixelWand(background);
}

static void ApplyOperation(MagickWand *wand,ParamReader &fdp,uint8_t op)
{
  double
    args[8];

  MagickWand
    *other,
    *result;

  PixelWand
    *color,
    *color2;

  ExceptionInfo
    *exception;

  KernelInfo
    *kernel;

  CCObjectInfo
    *cc_objects;

  switch (op)
  {
    case 0:
      (void)MagickBlurImage(wand,(double)fdp.ConsumeIntegralInRange<uint8_t>(0,
        30),(double)fdp.ConsumeIntegralInRange<uint8_t>(0,15));
      break;
    case 1:
      (void)MagickGaussianBlurImage(wand,
        (double)fdp.ConsumeIntegralInRange<uint8_t>(0,30),
        (double)fdp.ConsumeIntegralInRange<uint8_t>(0,15));
      break;
    case 2:
      (void)MagickMotionBlurImage(wand,
        (double)fdp.ConsumeIntegralInRange<uint8_t>(0,30),
        (double)fdp.ConsumeIntegralInRange<uint8_t>(0,15),
        (double)fdp.ConsumeIntegralInRange<int16_t>(-180,180));
      break;
    case 3:
      (void)MagickRotationalBlurImage(wand,
        (double)fdp.ConsumeIntegralInRange<uint8_t>(0,90));
      break;
    case 4:
      (void)MagickBilateralBlurImage(wand,
        (double)fdp.ConsumeIntegralInRange<uint8_t>(0,10),
        (double)fdp.ConsumeIntegralInRange<uint8_t>(0,100),
        (double)fdp.ConsumeIntegralInRange<uint8_t>(1,15),
        (double)fdp.ConsumeIntegralInRange<uint8_t>(1,15));
      break;
    case 5:
      (void)MagickSelectiveBlurImage(wand,
        (double)fdp.ConsumeIntegralInRange<uint8_t>(0,30),
        (double)fdp.ConsumeIntegralInRange<uint8_t>(0,15),
        (double)fdp.ConsumeIntegralInRange<uint8_t>(0,100));
      break;
    case 6:
      (void)MagickEdgeImage(wand,
        (double)fdp.ConsumeIntegralInRange<uint8_t>(0,30));
      break;
    case 7:
      (void)MagickEmbossImage(wand,
        (double)fdp.ConsumeIntegralInRange<uint8_t>(0,30),
        (double)fdp.ConsumeIntegralInRange<uint8_t>(0,15));
      break;
    case 8:
      (void)MagickCharcoalImage(wand,
        (double)fdp.ConsumeIntegralInRange<uint8_t>(0,30),
        (double)fdp.ConsumeIntegralInRange<uint8_t>(0,15));
      break;
    case 9:
      (void)MagickKuwaharaImage(wand,
        (double)fdp.ConsumeIntegralInRange<uint8_t>(0,10),
        (double)fdp.ConsumeIntegralInRange<uint8_t>(0,5));
      break;
    case 10:
      (void)MagickOilPaintImage(wand,
        (double)fdp.ConsumeIntegralInRange<uint8_t>(0,10),
        (double)fdp.ConsumeIntegralInRange<uint8_t>(0,10));
      break;
    case 11:
      /* MagickReduceNoiseImage is declared but not implemented in this
         ImageMagick version (link-verified), so this slot exercises the
         selective-blur kernel with a different argument region instead. */
      (void)MagickSelectiveBlurImage(wand,
        (double)fdp.ConsumeIntegralInRange<uint8_t>(1,15),
        (double)fdp.ConsumeIntegralInRange<uint8_t>(1,8),
        (double)fdp.ConsumeIntegralInRange<uint8_t>(1,60));
      break;
    case 12:
      (void)MagickDespeckleImage(wand);
      break;
    case 13:
      (void)MagickEnhanceImage(wand);
      break;
    case 14:
      (void)MagickStatisticImage(wand,(StatisticType)
        fdp.ConsumeIntegralInRange<uint8_t>(1,10),
        (size_t)fdp.ConsumeIntegralInRange<uint8_t>(1,15),
        (size_t)fdp.ConsumeIntegralInRange<uint8_t>(1,15));
      break;
    case 15:
      exception=AcquireExceptionInfo();
      kernel=AcquireKernelInfo(kKernelPresets[fdp.ConsumeIntegralInRange<
        size_t>(0,kNumKernels-1)],exception);
      if (kernel != (KernelInfo *) NULL)
        {
          (void)MagickMorphologyImage(wand,(MorphologyMethod)
            fdp.ConsumeIntegralInRange<uint8_t>(1,22),(ssize_t)
            fdp.ConsumeIntegralInRange<uint8_t>(1,3),kernel);
          kernel=DestroyKernelInfo(kernel);
        }
      (void)DestroyExceptionInfo(exception);
      break;
    case 16:
      (void)MagickCannyEdgeImage(wand,
        (double)fdp.ConsumeIntegralInRange<uint8_t>(0,4),
        (double)fdp.ConsumeIntegralInRange<uint8_t>(0,100),
        (double)fdp.ConsumeIntegralInRange<uint8_t>(0,100),
        (double)fdp.ConsumeIntegralInRange<uint8_t>(1,10));
      break;
    case 17:
      (void)MagickHoughLineImage(wand,
        (size_t)fdp.ConsumeIntegralInRange<uint8_t>(1,10),
        (size_t)fdp.ConsumeIntegralInRange<uint8_t>(1,10),
        (size_t)fdp.ConsumeIntegralInRange<uint8_t>(1,50));
      break;
    case 18:
      (void)MagickMeanShiftImage(wand,
        (size_t)fdp.ConsumeIntegralInRange<uint8_t>(1,8),
        (size_t)fdp.ConsumeIntegralInRange<uint8_t>(1,8),
        (double)fdp.ConsumeIntegralInRange<uint8_t>(0,20));
      break;
    case 19:
      (void)MagickKmeansImage(wand,
        (size_t)fdp.ConsumeIntegralInRange<uint8_t>(2,16),
        (size_t)fdp.ConsumeIntegralInRange<uint8_t>(1,10),
        (double)fdp.ConsumeIntegralInRange<uint8_t>(0,100)/100.0);
      break;
    case 20:
      (void)MagickSegmentImage(wand,kColorspaces[fdp.ConsumeIntegralInRange<
        size_t>(0,kNumColorspaces-1)],MagickFalse,
        (double)fdp.ConsumeIntegralInRange<uint16_t>(100,3000)/1000.0,
        (double)fdp.ConsumeIntegralInRange<uint16_t>(100,3000)/1000.0);
      break;
    case 21:
      cc_objects=(CCObjectInfo *) NULL;
      (void)MagickConnectedComponentsImage(wand,
        (size_t)fdp.ConsumeIntegralInRange<uint16_t>(1,200),&cc_objects);
      (void)RelinquishMagickMemory(cc_objects);
      break;
    case 22:
    {
      double
        distance;

      other=CloneMagickWand(wand);
      if (other != (MagickWand *) NULL)
        {
          result=MagickCompareImages(wand,other,(MetricType)
            fdp.ConsumeIntegralInRange<uint8_t>(1,15),&distance);
          if (result != (MagickWand *) NULL)
            (void)DestroyMagickWand(result);
          (void)DestroyMagickWand(other);
        }
      break;
    }
    case 23:
      other=CloneMagickWand(wand);
      if (other != (MagickWand *) NULL)
        {
          (void)MagickCompositeImage(wand,other,(CompositeOperator)
            fdp.ConsumeIntegralInRange<uint8_t>(1,82),MagickFalse,
            (ssize_t)fdp.ConsumeIntegralInRange<int8_t>(-16,16),
            (ssize_t)fdp.ConsumeIntegralInRange<int8_t>(-16,16));
          (void)DestroyMagickWand(other);
        }
      break;
    case 24:
    {
      size_t
        i;

      for (i=0; i < 8; i++)
        args[i]=(double)fdp.ConsumeIntegralInRange<int16_t>(-200,200);
      (void)MagickDistortImage(wand,(DistortMethod)
        fdp.ConsumeIntegralInRange<uint8_t>(1,18),8,args,MagickFalse);
      break;
    }

    case 25:
      (void)MagickEvaluateImage(wand,(MagickEvaluateOperator)
        fdp.ConsumeIntegralInRange<uint8_t>(1,33),
        (double)fdp.ConsumeIntegralInRange<uint8_t>(0,255));
      break;
    case 26:
    {
      size_t
        arity,
        i;

      static const size_t kArity[5] = { 0, 3, 4, 8, 4 };
      uint8_t
        fn = fdp.ConsumeIntegralInRange<uint8_t>(1,4);

      arity=kArity[fn];
      for (i=0; i < arity; i++)
        args[i]=(double)fdp.ConsumeIntegralInRange<int8_t>(-5,5);
      (void)MagickFunctionImage(wand,(MagickFunction)fn,arity,args);
      break;
    }
    case 27:
      (void)MagickAutoThresholdImage(wand,(AutoThresholdMethod)
        fdp.ConsumeIntegralInRange<uint8_t>(1,3));
      break;
    case 28:
      (void)MagickRandomThresholdImage(wand,
        (double)fdp.ConsumeIntegralInRange<uint8_t>(0,255),
        (double)fdp.ConsumeIntegralInRange<uint8_t>(0,255));
      break;
    case 29:
      color=ConsumePixelWand(fdp);
      (void)MagickBlackThresholdImage(wand,color);
      (void)DestroyPixelWand(color);
      break;
    case 30:
      color=ConsumePixelWand(fdp);
      (void)MagickWhiteThresholdImage(wand,color);
      (void)DestroyPixelWand(color);
      break;
    case 31:
      (void)MagickContrastStretchImage(wand,
        (double)fdp.ConsumeIntegralInRange<uint8_t>(0,50),
        (double)fdp.ConsumeIntegralInRange<uint8_t>(0,50));
      break;
    case 32:
      (void)MagickLevelImage(wand,
        (double)fdp.ConsumeIntegralInRange<uint8_t>(0,255),
        (double)fdp.ConsumeIntegralInRange<uint8_t>(0,255),
        (double)fdp.ConsumeIntegralInRange<uint16_t>(10,300)/100.0);
      break;
    case 33:
      (void)MagickNormalizeImage(wand);
      break;
    case 34:
      (void)MagickAddNoiseImage(wand,(NoiseType)
        fdp.ConsumeIntegralInRange<uint8_t>(1,7),
        (double)fdp.ConsumeIntegralInRange<uint8_t>(0,200)/100.0);
      break;
    case 35:
      (void)MagickModulateImage(wand,
        (double)fdp.ConsumeIntegralInRange<uint8_t>(50,150),
        (double)fdp.ConsumeIntegralInRange<uint8_t>(0,200),
        (double)fdp.ConsumeIntegralInRange<uint8_t>(0,200));
      break;
    case 36:
      (void)MagickTransformImageColorspace(wand,kColorspaces[
        fdp.ConsumeIntegralInRange<size_t>(0,kNumColorspaces-1)]);
      break;
    case 37:
      (void)MagickRaiseImage(wand,
        (size_t)fdp.ConsumeIntegralInRange<uint8_t>(1,10),
        (size_t)fdp.ConsumeIntegralInRange<uint8_t>(1,10),
        (ssize_t)fdp.ConsumeIntegralInRange<int8_t>(-5,5),
        (ssize_t)fdp.ConsumeIntegralInRange<int8_t>(-5,5),
        MagickTrue);
      break;
    case 38:
      (void)MagickWaveImage(wand,
        (double)fdp.ConsumeIntegralInRange<int8_t>(-50,50),
        (double)fdp.ConsumeIntegralInRange<uint8_t>(1,100),
        (PixelInterpolateMethod)fdp.ConsumeIntegralInRange<uint8_t>(1,11));
      break;
    case 39:
      (void)MagickSwirlImage(wand,
        (double)fdp.ConsumeIntegralInRange<int16_t>(-180,180),
        (PixelInterpolateMethod)fdp.ConsumeIntegralInRange<uint8_t>(1,11));
      break;
    case 40:
      (void)MagickImplodeImage(wand,
        (double)fdp.ConsumeIntegralInRange<int8_t>(-2,2),
        (PixelInterpolateMethod)fdp.ConsumeIntegralInRange<uint8_t>(1,11));
      break;
    case 41:
      (void)MagickSpreadImage(wand,
        (PixelInterpolateMethod)fdp.ConsumeIntegralInRange<uint8_t>(1,11),
        (double)fdp.ConsumeIntegralInRange<uint8_t>(0,10));
      break;
    case 42:
      (void)MagickResizeImage(wand,
        (size_t)fdp.ConsumeIntegralInRange<uint8_t>(1,128),
        (size_t)fdp.ConsumeIntegralInRange<uint8_t>(1,128),
        (FilterType)fdp.ConsumeIntegralInRange<uint8_t>(1,33));
      break;
    case 43:
      (void)MagickSampleImage(wand,
        (size_t)fdp.ConsumeIntegralInRange<uint8_t>(1,128),
        (size_t)fdp.ConsumeIntegralInRange<uint8_t>(1,128));
      break;
    case 44:
      (void)MagickRollImage(wand,
        (ssize_t)fdp.ConsumeIntegralInRange<int8_t>(-50,50),
        (ssize_t)fdp.ConsumeIntegralInRange<int8_t>(-50,50));
      break;
    case 45:
      color=ConsumePixelWand(fdp);
      (void)MagickRotateImage(wand,color,
        (double)fdp.ConsumeIntegralInRange<int8_t>(-90,90));
      (void)DestroyPixelWand(color);
      break;
    case 46:
      (void)MagickWaveletDenoiseImage(wand,
        (double)fdp.ConsumeIntegralInRange<uint8_t>(0,10),
        (double)fdp.ConsumeIntegralInRange<uint8_t>(0,50));
      break;
    case 47:
      (void)MagickWhiteBalanceImage(wand);
      break;
    case 48:
      color=ConsumePixelWand(fdp);
      color2=ConsumePixelWand(fdp);
      (void)MagickTintImage(wand,color,color2);
      (void)DestroyPixelWand(color);
      (void)DestroyPixelWand(color2);
      break;
    case 49:
      color=ConsumePixelWand(fdp);
      color2=ConsumePixelWand(fdp);
      (void)MagickOpaquePaintImage(wand,color,color2,
        (double)fdp.ConsumeIntegralInRange<uint8_t>(0,50),
        (MagickBooleanType)fdp.ConsumeBool());
      (void)DestroyPixelWand(color);
      (void)DestroyPixelWand(color2);
      break;
    case 50:
      (void)MagickCLAHEImage(wand,
        (size_t)fdp.ConsumeIntegralInRange<uint8_t>(1,32),
        (size_t)fdp.ConsumeIntegralInRange<uint8_t>(1,32),
        (double)fdp.ConsumeIntegralInRange<uint8_t>(0,20),
        (double)fdp.ConsumeIntegralInRange<uint8_t>(0,20));
      break;
    case 51:
      other=CloneMagickWand(wand);
      if (other != (MagickWand *) NULL)
        {
          (void)MagickAddImage(wand,other);
          (void)DestroyMagickWand(other);
          result=MagickComplexImages(wand,(ComplexOperator)
            fdp.ConsumeIntegralInRange<uint8_t>(1,6));
          if (result != (MagickWand *) NULL)
            (void)DestroyMagickWand(result);
        }
      break;
    case 52:
    {
      std::string
        passphrase = fdp.ConsumeBytesAsString(
          fdp.ConsumeIntegralInRange<size_t>(1,32));

      (void)MagickEncipherImage(wand,passphrase.c_str());
      break;
    }
    case 53:
    {
      std::string
        passphrase = fdp.ConsumeBytesAsString(
          fdp.ConsumeIntegralInRange<size_t>(1,32));

      (void)MagickDecipherImage(wand,passphrase.c_str());
      break;
    }
    case 54:
      (void)MagickEqualizeImage(wand);
      break;
    case 55:
      (void)MagickGammaImage(wand,
        (double)fdp.ConsumeIntegralInRange<uint16_t>(10,300)/100.0);
      break;
    case 56:
      (void)MagickNegateImage(wand,(MagickBooleanType)fdp.ConsumeBool());
      break;
    case 57:
      /* MagickModeImage is declared but not implemented in this
         ImageMagick version (link-verified), so this slot exercises the
         edge kernel with a different argument region instead. */
      (void)MagickEdgeImage(wand,
        (double)fdp.ConsumeIntegralInRange<uint8_t>(1,10));
      break;
    case 58:
      (void)MagickBlueShiftImage(wand,
        (double)fdp.ConsumeIntegralInRange<uint8_t>(0,10));
      break;
    default:
      (void)MagickContrastImage(wand,(MagickBooleanType)fdp.ConsumeBool());
      break;
  }
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *Data,size_t Size)
{
  ParamReader
    fdp(Data,Size);

  MagickWand
    *wand;

  std::vector<uint8_t>
    blob;

  size_t
    blob_size,
    height,
    width;

  uint8_t
    identify,
    n_ops,
    op;

  char
    *identification;

  size_t
    i;

  if (IsInvalidSize(Size,kMinInputBytes))
    return(0);

  wand=NewMagickWand();
  if (wand == (MagickWand *) NULL)
    return(0);

  /* Operation parameters come from the end of the input; the image blob
     from the front. kParamBudget bytes are reserved at the back so a blob
     is always decoded before the operations run. */
  n_ops=fdp.ConsumeIntegralInRange<uint8_t>(1,4);
  identify=fdp.ConsumeBool();
  blob_size=fdp.remaining_bytes()-kParamBudget;
  blob=fdp.ConsumeBytes(blob_size);
  if (blob.empty() == false)
    {
      (void)MagickReadImageBlob(wand,blob.data(),blob.size());
      (void)MagickClearException(wand);
    }
  if (MagickGetImageWidth(wand) == 0)
    MakeSyntheticCanvas(wand,Data,Size);

  /* Keep every operation cheap: clamp the canvas to kMaxCanvas. */
  width=MagickGetImageWidth(wand);
  height=MagickGetImageHeight(wand);
  if ((width > kMaxCanvas) || (height > kMaxCanvas))
    {
      (void)MagickResizeImage(wand,width > kMaxCanvas ? kMaxCanvas : width,
        height > kMaxCanvas ? kMaxCanvas : height,PointFilter);
      (void)MagickClearException(wand);
    }

  for (i=0; (i < n_ops) && (fdp.remaining_bytes() != 0); i++)
  {
    op=fdp.ConsumeIntegralInRange<uint8_t>(0,kNumOps-1);
    ApplyOperation(wand,fdp,op);
    (void)MagickClearException(wand);
  }

  if (identify != 0)
    {
      identification=MagickIdentifyImage(wand);
      if (identification != (char *) NULL)
        (void)MagickRelinquishMemory(identification);
    }

  (void)DestroyMagickWand(wand);
  return(0);
}


