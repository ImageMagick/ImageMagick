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
#include <vector>

/* <Magick++.h> must be included before direct use of the C API and before
   utils.cc (it is what places the C API inside namespace MagickCore).
   -std=c++11 excludes <fuzzer/FuzzedDataProvider.h>; the minimal local
   ParamReader below provides the same consumption contract. */
#include <Magick++/Blob.h>
#include <Magick++/Image.h>

#include "utils.cc"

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

/* Writable formats whose writers are pure ImageMagick code. */
static const char *kWriteFormats[] = {
  "PDF", "PS", "PS2", "PS3", "EPS", "EPSF", "EPSI", "EPI", "EPDF", "EPT",
  "JSON", "YAML", "SVG", "MVG", "HTML", "XPM", "XBM", "HISTOGRAM", "PAL",
  "PDB", "OTB", "WBMP", "PCX", "PGX"
};
static const size_t
  kNumFormats = sizeof(kWriteFormats)/sizeof(kWriteFormats[0]);

static const size_t
  kNumDepthChoices = 4;

static const size_t
  kNumColorspaces = 5;

static const size_t
  kMaxCanvas = 96;

static const char *kProfileNames[] = { "exif", "iptc", "xmp", "icc" };
static const size_t
  kNumProfileNames = sizeof(kProfileNames)/sizeof(kProfileNames[0]);

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *Data,size_t Size)
{
  ParamReader
    fdp(Data,Size);

  Magick::ColorspaceType
    colorspaces[kNumColorspaces] = { Magick::UndefinedColorspace,
      Magick::RGBColorspace, Magick::GRAYColorspace, Magick::CMYKColorspace,
      Magick::TransparentColorspace };

  Magick::Image
    image;

  Magick::Blob
    outBlob;

  size_t
    depths[kNumDepthChoices] = { 8, 16, 4, 1 };

  std::string
    comment,
    profile_name,
    profile_data;

  std::vector<uint8_t>
    blob;

  Magick::ColorspaceType
    colorspace;

  uint8_t
    depth,
    format,
    quality;

  size_t
    blob_size;

  if (IsInvalidSize(Size,16))
    return(0);

  /* Encoder settings are consumed from the end of the input; whatever
     remains at the front is the encoded source image. */
  format=fdp.ConsumeIntegralInRange<uint8_t>(0,kNumFormats-1);
  quality=fdp.ConsumeIntegralInRange<uint8_t>(1,100);
  depth=(uint8_t)depths[fdp.ConsumeIntegralInRange<size_t>(0,
    kNumDepthChoices-1)];
  colorspace=colorspaces[fdp.ConsumeIntegralInRange<size_t>(0,
    kNumColorspaces-1)];
  if (fdp.ConsumeBool() != 0)
    {
      comment=fdp.ConsumeBytesAsString(fdp.ConsumeIntegralInRange<size_t>(1,
        64));
      try
      {
        image.comment(comment);
      }
      catch (Magick::Exception)
      {
      }
    }
  if (fdp.ConsumeBool() != 0)
    {
      profile_name=kProfileNames[fdp.ConsumeIntegralInRange<size_t>(0,
        kNumProfileNames-1)];
      profile_data=fdp.ConsumeBytesAsString(fdp.ConsumeIntegralInRange<size_t>(
        16,256));
      try
      {
        image.profile(profile_name,Magick::Blob(profile_data.data(),
          profile_data.size()));
      }
      catch (Magick::Exception)
      {
      }
    }

  blob_size=fdp.remaining_bytes();
  if (blob_size == 0)
    return(0);
  blob=fdp.ConsumeBytes(blob_size);
  try
  {
    Magick::Blob
      inBlob(blob.data(),blob.size());

    image.read(inBlob);
  }
  catch (Magick::Exception)
  {
    return(0);
  }

  /* Keep the text-heavy writers fast. */
  try
  {
    image.resize(Magick::Geometry(kMaxCanvas,kMaxCanvas));
  }
  catch (Magick::Exception)
  {
  }

  try
  {
    image.quality((size_t) quality);
    image.depth((size_t) depth);
    if (colorspace != Magick::UndefinedColorspace)
      image.colorSpace(colorspace);
    image.magick(kWriteFormats[format]);
    image.write(&outBlob,kWriteFormats[format]);
  }
  catch (Magick::Exception)
  {
    /* Writers reject legitimately unsupported combinations; that is not a
       finding. Sanitizer reports inside the writer are. */
  }
  return(0);
}

