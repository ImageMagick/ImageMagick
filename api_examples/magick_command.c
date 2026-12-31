/*
   Direct call to MagickImageCommand(),
   which is basically what the "magick" command does via
   a wrapper function MagickCommandGenesis()

   Compile with ImageMagick-develop installed...

     gcc magick_command.c -o magick_command \
       `pkg-config --cflags --libs MagickWand`

   Compile and run directly from Source Directory...

     IM_PROG=api_examples/magick_command
     gcc -I`pwd` $IM_PROG.c -o $IM_PROG \
       -LMagickWand/.libs -LMagickCore/.libs \
       `PKG_CONFIG_PATH=MagickWand:MagickCore pkg-config --cflags --libs MagickWand`

     sh ./magick.sh $IM_PROG

*/
#include <stdio.h>
#include <stdlib.h>
#include "MagickWand/MagickWand.h"

int main(int argc, char **argv)
{
  int
    exit_code = EXIT_SUCCESS;

  (void) argc;

  MagickCoreGenesis(argv[0],MagickFalse);

  {
    
    ImageInfo *image_info = AcquireImageInfo();
    ExceptionInfo *exception = AcquireExceptionInfo();

    MagickBooleanType status;

    int arg_count;
    char *args[] = { "magick", "-size", "100x100", "xc:red",
                     "(", "rose:", "-rotate", "-90", ")",
                     "+append", "show:", NULL };

    for(arg_count = 0; args[arg_count] != (char *) NULL; arg_count++);

    status = MagickImageCommand(image_info, arg_count, args, NULL, exception);

    /* a warning is reported, but only an error is a failure */
    if ((status == MagickFalse) || (exception->severity >= ErrorException))
      exit_code = EXIT_FAILURE;
    CatchException(exception);
    if (exit_code != EXIT_SUCCESS)
      fprintf(stderr, "Major Error Detected\n");

    image_info=DestroyImageInfo(image_info);
    exception=DestroyExceptionInfo(exception);
  }
  MagickCoreTerminus();
  return(exit_code);
}
