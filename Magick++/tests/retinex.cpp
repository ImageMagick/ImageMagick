// This may look like C code, but it is really -*- C++ -*-
//
// Copyright 1999 ImageMagick Studio LLC, a non-profit organization
// dedicated to making software imaging solutions freely available.
//
// Test Magick::Image::retinex, retinexChannel, and the STL retinexImage
// function object.
//

#include <Magick++.h>
#include <algorithm>
#include <iostream>
#include <list>
#include <string>

using namespace std;

using namespace Magick;

static int failures = 0;

static void check( const bool condition_, const int line_,
                   const char *message_ )
{
  if ( condition_ )
    return;
  cout << "Line: " << line_ << "  " << message_ << endl;
  ++failures;
}

static bool throws( const double contrast_, const double brightness_,
                    const double maxBlur_, const size_t numberBlurs_ )
{
  Image image( Geometry( 8, 8 ), Color( "gray" ) );
  try
    {
      image.retinex( contrast_, brightness_, maxBlur_, numberBlurs_ );
    }
  catch ( ErrorOption & )
    {
      return true;
    }
  return false;
}

int main( int /*argc*/, char **argv )
{
  // Initialize ImageMagick install location for Windows
  InitializeMagick( *argv );

  try
    {
      // A dark, low contrast color image.
      Image original;
      original.read( Geometry( 64, 48 ), "gradient:#200804-#304020" );
      original.type( TrueColorType );

      // The defaults are 1, 1, 240, and 3, and match the MagickCore method.
      Image image( original );
      image.retinex();
      Image expected( original );
      expected.modifyImage();
      MagickCore::ExceptionInfo *exception =
        MagickCore::AcquireExceptionInfo();
      (void) MagickCore::RetinexImage( expected.image(), 1.0, 1.0, 240.0, 3,
        exception );
      (void) MagickCore::DestroyExceptionInfo( exception );
      check( image == expected, __LINE__, "differs from RetinexImage()" );
      check( image != original, __LINE__, "image is unchanged" );

      // A copy that shares the pixels is not affected.
      Image shared( original );
      Image reference( original );
      const string signature = original.signature( true );
      shared.retinex( 2.0, 1.5, 60.0, 5 );
      check( reference.signature( true ) == signature, __LINE__,
             "shared copy changed" );
      check( shared != image, __LINE__, "arguments have no effect" );

      // The level spread is an artifact.
      Image low( original );
      low.artifact( "retinex:level-spread", "low" );
      low.retinex();
      check( low != image, __LINE__, "level spread has no effect" );

      // Only the requested channel is modified, and later operations are not
      // limited to it.
      Image channel( original );
      channel.retinexChannel( RedChannel );
      const ColorRGB before( original.pixelColor( 5, 5 ) );
      const ColorRGB after( channel.pixelColor( 5, 5 ) );
      const ColorRGB all( image.pixelColor( 5, 5 ) );
      check( after.red() == all.red() && after.red() != before.red(),
             __LINE__, "red channel is wrong" );
      check( after.green() == before.green() &&
             after.blue() == before.blue(), __LINE__,
             "retinexChannel changed another channel" );
      channel.negate();
      check( ColorRGB( channel.pixelColor( 5, 5 ) ).green() !=
             before.green(), __LINE__, "channel mask was not restored" );

      // Grayscale and linear images keep their colorspace.
      Image gray;
      gray.read( Geometry( 32, 32 ), "gradient:gray10-gray40" );
      gray.type( GrayscaleType );
      const ColorspaceType grayColorspace = gray.colorSpace();
      gray.retinex();
      check( gray.colorSpace() == grayColorspace, __LINE__,
             "gray colorspace changed" );
      Image linear( original );
      linear.colorSpace( RGBColorspace );
      linear.retinex();
      check( linear.colorSpace() == RGBColorspace, __LINE__,
             "linear colorspace changed" );

      // STL function object.
      list<Image> images( 2, original );
      for_each( images.begin(), images.end(), retinexImage() );
      check( images.front() == image && images.back() == image, __LINE__,
             "STL retinexImage failed" );
      for_each( images.begin(), images.end(),
                retinexImage( 1.0, 2.0, 30.0, 1 ) );
      check( images.front() != image, __LINE__,
             "STL retinexImage ignored its arguments" );

      // Out of range arguments are reported.
      check( throws( 11.0, 1.0, 240.0, 3 ), __LINE__, "contrast range" );
      check( throws( 1.0, 0.0, 240.0, 3 ), __LINE__, "brightness range" );
      check( throws( 1.0, 1.0, 15.0, 3 ), __LINE__, "blur range" );
      check( throws( 1.0, 1.0, 240.0, 0 ), __LINE__, "number of blurs" );
      check( throws( 1.0, 1.0, 240.0, 9 ), __LINE__, "number of blurs" );
    }
  catch ( exception &error_ )
    {
      cout << "Caught exception: " << error_.what() << endl;
      return 1;
    }

  if ( failures )
    {
      cout << failures << " failures" << endl;
      return 1;
    }

  return 0;
}
