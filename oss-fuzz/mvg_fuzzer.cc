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
#include <string>

/* <Magick++.h> must be included before direct use of the C API and before
   utils.cc (it is what places the C API inside namespace MagickCore).
   -std=c++11 excludes <fuzzer/FuzzedDataProvider.h>; the minimal local
   ParamReader below provides the same consumption contract. */
#include <Magick++.h>

#include "utils.cc"

using namespace MagickCore;

/* Minimal FuzzedDataProvider-compatible input consumer: integral values
   are consumed from the end of the input, ConsumeRemainingBytesAsString
   from the front. */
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

  std::string ConsumeRemainingBytesAsString()
  {
    std::string s((const char *) (data_+front_),remaining_bytes());
    front_=back_;
    return(s);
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
  kMaxMvgBytes = 4096;

static const size_t
  kCanvas = 64;

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *Data,size_t Size)
{
  ParamReader
    fdp(Data,Size);

  DrawingWand
    *drawing;

  MagickWand
    *wand;

  PixelWand
    *background;

  size_t
    length;

  std::string
    mvg;

  if (IsInvalidSize(Size,16))
    return(0);

  length=fdp.ConsumeIntegralInRange<size_t>(16,kMaxMvgBytes);
  mvg=fdp.ConsumeRemainingBytesAsString();
  if (mvg.size() > length)
    mvg.resize(length);

  wand=NewMagickWand();
  if (wand == (MagickWand *) NULL)
    return(0);
  background=NewPixelWand();
  (void)PixelSetColor(background,"white");
  (void)MagickNewImage(wand,kCanvas,kCanvas,background);
  (void)DestroyPixelWand(background);

  drawing=NewDrawingWand();
  if (drawing != (DrawingWand *) NULL)
    {
      /* Parse and render twice: the second pass exercises the stateful
         re-use of one DrawingWand (push/pop balance, retained state). */
      (void)DrawSetVectorGraphics(drawing,mvg.c_str());
      (void)MagickDrawImage(wand,drawing);
      (void)MagickClearException(wand);
      (void)DrawSetVectorGraphics(drawing,mvg.c_str());
      (void)MagickDrawImage(wand,drawing);
      (void)MagickClearException(wand);
      (void)DestroyDrawingWand(drawing);
    }

  (void)DestroyMagickWand(wand);
  return(0);
}
