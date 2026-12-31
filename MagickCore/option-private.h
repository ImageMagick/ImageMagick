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

  MagickCore option private methods.
*/
#ifndef MAGICKCORE_OPTION_PRIVATE_H
#define MAGICKCORE_OPTION_PRIVATE_H

#if defined(__cplusplus) || defined(c_plusplus)
extern "C" {
#endif

static inline MagickBooleanType IsMinimumDelayOption(
  const ImageInfo *image_info)
{
  const char
    *option;

  GeometryInfo
    geometry_info;

  MagickStatusType
    flags;

  /*
    A minimum with a tick rate, AcquireImage() has set it for a new image.
  */
  option=GetImageOption(image_info,"delay");
  if (option == (const char *) NULL)
    return(MagickFalse);
  flags=ParseGeometry(option,&geometry_info);
  if (((flags & LessValue) != 0) && ((flags & SigmaValue) != 0))
    return(MagickTrue);
  return(MagickFalse);
}

#if defined(__cplusplus) || defined(c_plusplus)
}
#endif

#endif
