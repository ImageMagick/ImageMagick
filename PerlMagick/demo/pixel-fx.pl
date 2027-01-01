#!/usr/bin/perl
#
# Example of modifying all the pixels in an image (like -fx).
#
# This is slow as each pixel is being looked up one pixel at a time.  It is
# faster to extract and modify a whole row of pixels at a time:
#
#   my @row = $orig->GetPixels(map=>'RGB', y=>$j, width=>$width, height=>1,
#     normalize=>'True');
#   ...
#   $dest->SetPixels(y=>$j, width=>$width, height=>1, color=>\@row);
#
# Also access and controls for Area Re-sampling (EWA), beyond single pixel
# lookup (interpolated unscaled lookup), is also not available at this time.
#
# Anthony Thyssen   5 October 2007
#
use strict;
use Image::Magick;

# read original image
my $orig = Image::Magick->new();
my $w = $orig->Read('rose:');
die "$w"  if "$w";

# make a clone of the image (preserve input, modify output)
my $dest = $orig->Clone();

# You could enlarge destination image here if you like.
# And it is possible to modify the existing image directly
# rather than modifying a clone as FX does.

# Iterate over destination image...
my ($width, $height) = $dest->Get('width', 'height');

for( my $j = 0; $j < $height; $j++ ) {
  for( my $i = 0; $i < $width; $i++ ) {

    # read original image color
    my @pixel = $orig->GetPixel( x=>$i, y=>$j );

    # modify the pixel values (as normalized floats)
    $pixel[0] = $pixel[0]/2;      # darken red

    # write pixel to destination
    # (quantization and clipping happens here)
    $dest->SetPixel(x=>$i,y=>$j,color=>\@pixel);
  }
}

# display the result (or you could save it)
$w = $dest->Write('pixel-fx.pam');
warn "$w"  if "$w";
$dest->Write(magick=>'SHOW',title=>"Pixel FX");
