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

  MagickCore private graphic gems methods.
*/
#ifndef MAGICKCORE_STATISTIC_PRIVATE_H
#define MAGICKCORE_STATISTIC_PRIVATE_H

#if defined(__cplusplus) || defined(c_plusplus)
extern "C" {
#endif

/*
  Note: this header relies on the includer for MagickBooleanType, MagickTrue,
  MagickFalse, and MagickEpsilon (as other MagickCore private headers do).
*/

static inline MagickBooleanType MagickSafeSignificantError(const double error,
  const double fuzz)
{
  double
    threshold;

  /*
    A NaN error is never "insignificant": treat it as significant so that a
    corrupted metric cannot silently pass a comparison.
  */
  if (error != error)
    return(MagickTrue);
  threshold=(fuzz > 0.0 ? fuzz : MagickEpsilon)*(1.0+MagickEpsilon);
  return(error > threshold ? MagickTrue : MagickFalse);
}

#ifndef DBL_TRUE_MIN
#define DBL_TRUE_MIN 4.9406564584124654e-324
#endif

/*
  log10() that never returns -inf or raises a domain/range error: values <= 0
  (and NaN) are clamped to the smallest positive double.
*/
static inline double MagickSafeLog10(const double x)
{
  return(log10(fmax(x,DBL_TRUE_MIN)));
}

/*
  1/x with the magnitude bounded by 1/MagickEpsilon.  The sign of x is
  preserved (the previous version returned +1/MagickEpsilon for small
  negative x).
*/
static inline double MagickSafeReciprocal(const double x)
{
  double
    sign;

  sign=x < 0.0 ? -1.0 : 1.0;
  if ((sign*x) < MagickEpsilon)
    return(sign/MagickEpsilon);
  return(1.0/x);
}

#if defined(__cplusplus) || defined(c_plusplus)
}
#endif

#endif
