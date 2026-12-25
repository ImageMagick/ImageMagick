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

  MagickWand mogrify command-line private methods.
*/
#ifndef MAGICKWAND_MOGRIFY_PRIVATE_H
#define MAGICKWAND_MOGRIFY_PRIVATE_H

#if defined(__cplusplus) || defined(c_plusplus)
extern "C" {
#endif

#define AppendImageStack(images) \
{ \
  (void) SyncImagesSettings(image_info,images,exception); \
  AppendImageToList(&image_stack[k].image,images); \
  image=image_stack[k].image; \
}
#define DestroyImageStack() \
{ \
  while (k > 0) \
    PopImageStack(); \
  image_stack[k].image=DestroyImageList(image_stack[k].image); \
  image_stack[k].image_info=DestroyImageInfo(image_stack[k].image_info); \
  image_info=image_stack[MaxImageStackDepth].image_info; \
}
#define FinalizeImageSettings(image_info,image,advance) \
{ \
  FireImageStack(MagickTrue,advance,MagickTrue); \
  if (image != (Image *) NULL) \
    (void) SyncImagesSettings(image_info,image,exception); \
}
#define FireImageStack(postfix,advance,fire) \
  if ((j <= i) && (i < (ssize_t) argc)) \
    { \
DisableMSCWarning(4127) \
      if (image_stack[k].image == (Image *) NULL) \
        status&=(MagickStatusType) MogrifyImageInfo(image_stack[k].image_info, \
          (int) (i-j+1),(const char **) (argv+j),exception); \
      else \
        if ((fire) != MagickFalse) \
          { \
            status&=(MagickStatusType) MogrifyImages(image_stack[k].image_info,\
              postfix,(int) (i-j+1),(const char **) (argv+j), \
              &image_stack[k].image,exception); \
            image=image_stack[k].image; \
            if ((advance) != MagickFalse) \
              j=i+1; \
            pend=MagickFalse; \
          } \
RestoreMSCWarning \
    }
#define MaxImageStackDepth  128
#define NewImageStack() \
{ \
  image_stack[MaxImageStackDepth].image_info=image_info; \
  image_stack[0].image_info=CloneImageInfo(image_info); \
  image_stack[0].image=NewImageList(); \
  image_info=image_stack[0].image_info; \
  image=image_stack[0].image; \
}
/*
  Slot image_stack[MaxImageStackDepth] is reserved for the caller's original
  image_info (see NewImageStack), so the deepest usable level is
  MaxImageStackDepth-1.  Never push into the reserved slot.
*/
#define PushImageStack() \
{ \
  if (k < (MaxImageStackDepth-1)) \
    { \
      k++; \
      image_stack[k].image_info=CloneImageInfo(image_stack[k-1].image_info); \
      image_stack[k].image=NewImageList(); \
      image_info=image_stack[k].image_info; \
      image=image_stack[k].image; \
    } \
}
#define PopImageStack() \
{ \
  if (respect_parentheses == MagickFalse) \
    { \
      image_stack[k-1].image_info=DestroyImageInfo(image_stack[k-1].image_info); \
      image_stack[k-1].image_info=CloneImageInfo(image_stack[k].image_info); \
    } \
  image_stack[k].image_info=DestroyImageInfo(image_stack[k].image_info); \
  AppendImageToList(&image_stack[k-1].image,image_stack[k].image); \
  k--; \
  image_info=image_stack[k].image_info; \
  image=image_stack[k].image; \
}
#define QuantumTick(i,span) ((MagickBooleanType) ((((i) & ((i)-1)) == 0) || \
   (((i) & 0xfff) == 0) || \
   ((MagickOffsetType) (i) == ((MagickOffsetType) (span)-1))))
#define RemoveImageStack(images) \
{ \
  images=RemoveFirstImageFromList(&image_stack[k].image); \
  image=image_stack[k].image; \
}
#define RemoveAllImageStack() \
{ \
  if (image_stack[k].image != (Image *) NULL) \
    image_stack[k].image=DestroyImageList(image_stack[k].image); \
  image=image_stack[k].image; \
}
#define SetImageStack(image) \
{ \
  image_stack[k].image=(image); \
}

static inline MagickBooleanType IsRetinexArgument(const char *argument)
{
  const char
    *p;

  ssize_t
    i;

  /*
    The -retinex argument is optional: return MagickTrue only if the argument looks
    like contrast{xbrightness}{%} rather than a filename or the next option.
  */
  if (argument == (const char *) NULL)
    return(MagickFalse);
  p=argument;
  if ((*p == 'x') || (*p == 'X'))
    p++;
  for (i=0; i < 2; i++)
  {
    size_t
      digits;

    /*
      Percent escapes are arguments, %[filename:...] is an output filename.
    */
    if ((LocaleNCompare(p,"%[",2) == 0) && (LocaleNCompare(p,"%[filename:",11) != 0))
      return(MagickTrue);
    digits=strspn(p,"0123456789");
    p+=(ptrdiff_t) digits;
    if (*p == '.')
      {
        size_t
          length;

        length=strspn(p+1,"0123456789");
        digits+=length;
        p+=(ptrdiff_t) length+1;
      }
    if (digits == 0)
      return(MagickFalse);
    if (*p == '%')
      p++;
    if (*p == '\0')
      return(MagickTrue);
    if ((*p != 'x') && (*p != 'X'))
      return(MagickFalse);
    p++;
    if (*p == '\0')
      return(MagickTrue);
  }
  return(MagickFalse);
}

static inline ssize_t GetRetinexArgumentCount(const char *option,const char *argument,
  const ssize_t count)
{
  if (LocaleCompare(option,"-retinex") != 0)
    return(count);
  return(IsRetinexArgument(argument) != MagickFalse ? 1 : 0);
}

typedef struct _ImageStack
{
  ImageInfo
    *image_info;

  Image
    *image;
} ImageStack;

#if defined(__cplusplus) || defined(c_plusplus)
}
#endif

#endif
