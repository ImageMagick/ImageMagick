/*
   Implementation of a CLI command using a MagickWand API

     magick -size 100x100 xc:red \
            \( rose: -rotate -90 \) \
            +append   show:


   Compile with ImageMagick-develop installed...

     gcc wand.c -o wand `pkg-config --cflags --libs MagickWand`

   (The source file must come BEFORE the libraries on the command line,
   for linkers that resolve symbols left to right.)

   Compile and run directly from Source Directory...

     IM_PROG=api_examples/wand
     gcc -I`pwd` $IM_PROG.c -o $IM_PROG \
       -LMagickWand/.libs -LMagickCore/.libs \
       `PKG_CONFIG_PATH=MagickWand:MagickCore pkg-config --cflags --libs MagickWand`

     sh ./magick.sh    $IM_PROG
*/
#include <stdio.h>
#include <stdlib.h>
#include "MagickWand/MagickWand.h"

/* Simplify the exception handling
 * technically we should abort the program if
 *      severity >= ErrorException
 * (main() below does so by jumping to its cleanup label on any failure)
 *
 * This is a macro, not a function, so that GetMagickModule() reports the
 * location of the failed call rather than of the handler itself.
 */
#define ThrowWandException(wand) \
do { \
  char \
    *description; \
 \
  ExceptionType \
    severity; \
 \
  description=MagickGetException(wand,&severity); \
  (void) fprintf(stderr,"%s %s %lu %s\n",GetMagickModule(), \
    description != (char *) NULL ? description : "unknown error"); \
  if (description != (char *) NULL) \
    description=(char *) MagickRelinquishMemory(description); \
} while (0)

/* useful function especially after appending two wands together */
#define SwapWands(a,b) do { MagickWand *tmp=a; a=b; b=tmp; } while (0)

int main(int argc, char *argv[])
{
    MagickWand
      *red=NULL,     /* red image wand */
      *rose=NULL,    /* rose image wand */
      *output=NULL;  /* the appended output image */

    PixelWand
      *color=NULL;

    MagickBooleanType
      status;

    int
      exit_code=EXIT_FAILURE;

    (void) argc;
    (void) argv;

    MagickWandGenesis();

    /* read in the red image */
    red = NewMagickWand();
    if (red == NULL)
      {
        (void) fprintf(stderr,"unable to allocate wand\n");
        goto cleanup;
      }
    status = MagickSetSize(red,100,100);
    if (status == MagickFalse)
      {
        ThrowWandException(red);
        goto cleanup;
      }
    status = MagickReadImage(red, "xc:red" );
    if (status == MagickFalse)
      {
        ThrowWandException(red);
        goto cleanup;
      }
    /* NOTE ABOUT MagickReadImage()
     * Unless the wand is empty set the first/last iterator to determine
     * if the read image(s) are to be prepend/append into that wand image
     * list.
     *
     * Setting a specific index always 'inserts' before that image.
     */

    /* read in the rose image */
    rose = NewMagickWand();
    if (rose == NULL)
      {
        (void) fprintf(stderr,"unable to allocate wand\n");
        goto cleanup;
      }
    status = MagickReadImage(rose, "rose:" );
    if (status == MagickFalse)
      {
        ThrowWandException(rose);
        goto cleanup;
      }

    /* rotate the rose image - one image only */
    color=NewPixelWand();
    if (color == NULL)
      {
        (void) fprintf(stderr,"unable to allocate pixel wand\n");
        goto cleanup;
      }
    status = PixelSetColor(color, "white");
    if (status == MagickFalse)
      {
        (void) fprintf(stderr,"unable to set pixel color\n");
        goto cleanup;
      }
    status = MagickRotateImage(rose,color,-90.0);
    if (status == MagickFalse)
      {
        ThrowWandException(rose);
        goto cleanup;
      }
    color = DestroyPixelWand(color);

    /* append rose image into the red image wand */
    MagickSetLastIterator(red);
    status = MagickAddImage(red,rose);
    if (status == MagickFalse)
      {
        ThrowWandException(red);
        goto cleanup;
      }
    rose = DestroyMagickWand(rose);  /* finished with 'rose' wand */
    /* NOTE ABOUT MagickAddImage()
     *
     * Always set the first/last image in the destination wand so that
     * IM knows if you want to prepend/append the images into that wands
     * image list.
     *
     * Setting a specific index always 'inserts' before that image.
     */

    /* append all images together to create the output wand */
    MagickSetFirstIterator(red);
    output = MagickAppendImages(red,MagickFalse);
    if (output == NULL)
      {
        ThrowWandException(red);
        goto cleanup;
      }
    red = DestroyMagickWand(red);  /* finished with 'red' wand */
    /* NOTE ABOUT MagickAppendImages()
     *
     * It is important to either 'set first' or 'reset' the iterator before
     * appending images, as only images from current image onward are
     * appended together.
     *
     * Also note how a new wand is created by this operation, and that new
     * wand does not inherit any settings from the previous wand (at least not
     * at this time).
     */

    /* Final output */
    status = MagickWriteImage(output,"show:");
    if (status == MagickFalse)
      {
        ThrowWandException(output);
        goto cleanup;
      }

    exit_code=EXIT_SUCCESS;

cleanup:
    /* every pointer is NULL or valid here, so this is safe on all paths */
    if (output != NULL)
      output = DestroyMagickWand(output);
    if (rose != NULL)
      rose = DestroyMagickWand(rose);
    if (red != NULL)
      red = DestroyMagickWand(red);
    if (color != NULL)
      color = DestroyPixelWand(color);

    MagickWandTerminus();
    return exit_code;
}

/*
 * The above can be simplified further, though that is not what "magick"
 * command would do which we are simulating.
 *
 * Specifically you can read the 'rose' image directly on the end of of
 * 'red' image wand.  Then process just that rose image, even though it is
 * sharing the same wand as another image.
 *
 * Remember in MagickWand, simple image operators are only applied to the
 * current image in the wand an to no other image!  To apply a simple image
 * operator (like MagickRotateImage()) to all the images in a wand you must
 * iterate over all the images yourself.
 */
