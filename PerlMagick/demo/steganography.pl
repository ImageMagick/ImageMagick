#!/usr/bin/perl

use Image::Magick;

#
# Hide an image within an image
#
$watermark=Image::Magick->new;
$x=$watermark->ReadImage('smile.gif');
warn "$x" if "$x";
($width, $height)=$watermark->Get('width','height');
#
# Hide image in image.
#
$image=Image::Magick->new;
$x=$image->ReadImage('boat.jpg');
warn "$x" if "$x";
$x=$image->SteganoImage(image=>$watermark,offset=>91);
warn "$x" if "$x";
$x=$image->Write('boat.pam');
warn "$x" if "$x";
$image->Write(magick=>'SHOW',title=>"Steganography Model");
#
# Extract image from image.
#
$size="$width" . "x" . "$height" . "+91";
$stegano=Image::Magick->new(size=>$size);
$x=$stegano->ReadImage('stegano:boat.pam');
warn "$x" if "$x";
$x=$stegano->Write('stegano.pam');
warn "$x" if "$x";
$stegano->Write(magick=>'SHOW',title=>"Hidden Image");
