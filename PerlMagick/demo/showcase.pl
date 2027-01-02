#!/usr/bin/perl
#
# Overall demo of the major PerlMagick methods.  The operations, their order,
# and their parameters follow the ImageMagick Showcase.  The comment above each
# example is its command-line equivalent:
#
#   https://imagemagick.org/examples/
#
use Image::Magick;

#
# Read model & wizard image.
#
print "Read...\n";
$model=Image::Magick->new();
# The Frame example gets its color from this option, it must precede the read.
$model->Set(option=>'mattecolor=gray');
$x=$model->ReadImage('boat.jpg');
warn "$x" if "$x";
$model->Label('Magick');
$model->Set(background=>'white');

$wizard=Image::Magick->new;
$x=$wizard->ReadImage('wizard:');
warn "$x" if "$x";
$wizard->Resize('x180');
#
# The contrast and denoise examples need a flawed picture to work on.  Pass both
# through the JPEG format to match the showcase, which starts from JPEG files.
#
sub JPEGImage
{
  my ($image)=@_;

  my $jpeg=Image::Magick->new(magick=>'JPEG');
  my $x=$jpeg->BlobToImage($image->ImageToBlob(magick=>'JPEG'));
  warn "$x" if "$x";
  $jpeg->Set(background=>'white');
  return($jpeg);
}

# magick boat.jpg +level 25%,65% faded.jpg
$faded=$model->Clone();
$faded->LevelColors('black-point'=>'gray(25%)','white-point'=>'gray(65%)',invert=>'True');
$faded=JPEGImage($faded);

# magick boat.jpg -attenuate 2 +noise Gaussian noisy.jpg
$noisy=$model->Clone();
$noisy->AddNoise(noise=>'Gaussian',attenuate=>2);
$noisy=JPEGImage($noisy);
#
# Create an image stack for each section of the showcase.
#
print "Transform image...\n";
@sections=();

#
# Resize and crop.
#
$images=Image::Magick->new();
push(@sections,['Resize and crop',$images]);

print "Resize...\n";
# magick boat.jpg -resize 60%
$example=$model->Clone();
$example->Label('Resize');
$example->Resize('60%');
push(@$images,$example);

print "Adaptive Resize...\n";
# magick boat.jpg -adaptive-resize 60%
$example=$model->Clone();
$example->Label('Adaptive Resize');
$example->AdaptiveResize('60%');
push(@$images,$example);

print "Sample...\n";
# magick boat.jpg -sample 60%
$example=$model->Clone();
$example->Label('Sample');
$example->Sample('60%');
push(@$images,$example);

print "Scale...\n";
# magick boat.jpg -scale 5% -scale 2000%
$example=$model->Clone();
$example->Label('Scale');
$example->Scale('5%');
$example->Scale('2000%');
push(@$images,$example);

print "Crop...\n";
# magick boat.jpg -crop 300x300+150+130 +repage
$example=$model->Clone();
$example->Label('Crop');
$example->Crop(geometry=>'300x300+150+130');
$example->Set(page=>'0x0+0+0');
push(@$images,$example);

print "Shave...\n";
# magick boat.jpg -shave 110x60
$example=$model->Clone();
$example->Label('Shave');
$example->Shave('110x60');
push(@$images,$example);

#
# Rotate and distort.
#
$images=Image::Magick->new();
push(@sections,['Rotate and distort',$images]);

print "Flip...\n";
# magick boat.jpg -flip
$example=$model->Clone();
$example->Label('Flip');
$example->Flip();
push(@$images,$example);

print "Flop...\n";
# magick boat.jpg -flop
$example=$model->Clone();
$example->Label('Flop');
$example->Flop();
push(@$images,$example);

print "Rotate...\n";
# magick boat.jpg -background none -rotate 30
$example=$model->Clone();
$example->Label('Rotate');
$example->Rotate(degrees=>30,background=>'none');
push(@$images,$example);

print "Shear...\n";
# magick boat.jpg -alpha set -background none -shear 20x10
$example=$model->Clone();
$example->Label('Shear');
$example->Set(alpha=>'Set');
$example->Shear(geometry=>'20x10',color=>'none');
push(@$images,$example);

print "Roll...\n";
# magick boat.jpg -roll +240+160
$example=$model->Clone();
$example->Label('Roll');
$example->Roll(geometry=>'+240+160');
push(@$images,$example);

print "Distort...\n";
# magick boat.jpg -virtual-pixel none -distort Arc 60
$example=$model->Clone();
$example->Label('Distort');
$example->Distort(method=>'Arc',points=>[60],'virtual-pixel'=>'None');
# Clones share pixels with the model, restore its default virtual pixel method.
$model->Set('virtual-pixel'=>'Edge');
push(@$images,$example);

print "Swirl...\n";
# magick boat.jpg -swirl 180
$example=$model->Clone();
$example->Label('Swirl');
$example->Swirl(180);
push(@$images,$example);

print "Implode...\n";
# magick boat.jpg -implode 0.5
$example=$model->Clone();
$example->Label('Implode');
$example->Implode(0.5);
push(@$images,$example);

print "Explode...\n";
# magick boat.jpg -implode -1
$example=$model->Clone();
$example->Label('Explode');
$example->Implode(-1);
push(@$images,$example);

print "Wave...\n";
# magick boat.jpg -background none -wave 25x240
$example=$model->Clone();
$example->Label('Wave');
$example->Set(background=>'none');
$example->Wave('25x240');
push(@$images,$example);

#
# Color.
#
$images=Image::Magick->new();
push(@sections,['Color',$images]);

print "Grayscale...\n";
# magick boat.jpg -grayscale Rec709Luma
$example=$model->Clone();
$example->Label('Grayscale');
$example->Grayscale();
push(@$images,$example);

print "Monochrome...\n";
# magick boat.jpg -monochrome
$example=$model->Clone();
$example->Label('Monochrome');
$example->Set(type=>'Bilevel');
push(@$images,$example);

print "Negate...\n";
# magick boat.jpg -negate
$example=$model->Clone();
$example->Label('Negate');
$example->Negate();
push(@$images,$example);

print "Tint...\n";
# magick boat.jpg -fill gold -tint 100
$example=$model->Clone();
$example->Label('Tint');
$example->Tint(fill=>'gold',blend=>'100');
push(@$images,$example);

print "Modulate...\n";
# magick boat.jpg -modulate 100,130,40
$example=$model->Clone();
$example->Label('Modulate');
$example->Modulate('100,130,40');
push(@$images,$example);

print "Colorspace...\n";
# magick boat.jpg -colorspace Lab -set colorspace sRGB
$example=$model->Clone();
$example->Label('Colorspace');
$example->Colorspace('Lab');
$example->Set(colorspace=>'sRGB');
push(@$images,$example);

print "Color Matrix...\n";
# magick boat.jpg -color-matrix "0 0 1 0 1 0 1 0 0"
$example=$model->Clone();
$example->Label('Color Matrix');
$example->ColorMatrix([0, 0, 1, 0, 1, 0, 1, 0, 0]);
push(@$images,$example);

print "Channel...\n";
# magick boat.jpg -channel R -separate
$example=$model->Clone();
$example->Label('Channel');
$example->Separate(channel=>'Red');
push(@$images,$example);

print "Solarize...\n";
# magick boat.jpg -solarize 30%
$example=$model->Clone();
$example->Label('Solarize');
$example->Solarize(threshold=>'30%');
push(@$images,$example);

print "Posterize...\n";
# magick boat.jpg +dither -posterize 3
$example=$model->Clone();
$example->Label('Posterize');
$example->Posterize(levels=>3,dither=>'False');
push(@$images,$example);

print "Quantize...\n";
# magick boat.jpg +dither -colors 12
$example=$model->Clone();
$example->Label('Quantize');
$example->Quantize(colors=>12,dither=>'None');
push(@$images,$example);

print "Segment...\n";
# magick boat.jpg -colorspace Lab -segment 1x1 -colorspace sRGB
$example=$model->Clone();
$example->Label('Segment');
$example->Colorspace('Lab');
$example->Segment(geometry=>'1x1',colorspace=>'Lab');
$example->Colorspace('sRGB');
push(@$images,$example);

#
# Tone and contrast.
#
$images=Image::Magick->new();
push(@sections,['Tone and contrast',$images]);

print "Auto Level...\n";
# magick faded.jpg -auto-level
$example=$faded->Clone();
$example->Label('Auto Level');
$example->AutoLevel();
push(@$images,$example);

print "Normalize...\n";
# magick faded.jpg -normalize
$example=$faded->Clone();
$example->Label('Normalize');
$example->Normalize();
push(@$images,$example);

print "Level...\n";
# magick faded.jpg -level 25%,65%
$example=$faded->Clone();
$example->Label('Level');
$example->Level('25%,65%');
push(@$images,$example);

print "Linear Stretch...\n";
# magick faded.jpg -linear-stretch 2%x2%
$example=$faded->Clone();
$example->Label('Linear Stretch');
$example->LinearStretch('2%x2%');
push(@$images,$example);

print "Contrast Stretch...\n";
# magick faded.jpg -contrast-stretch 2%x4%
$example=$faded->Clone();
$example->Label('Contrast Stretch');
$example->ContrastStretch('2%x4%');
push(@$images,$example);

print "Contrast...\n";
# magick faded.jpg -brightness-contrast 0x50
$example=$faded->Clone();
$example->Label('Contrast');
$example->BrightnessContrast('0x50');
push(@$images,$example);

print "Sigmoidal Contrast...\n";
# magick faded.jpg -sigmoidal-contrast 12x45%
$example=$faded->Clone();
$example->Label('Sigmoidal Contrast');
$example->SigmoidalContrast('12x45%');
push(@$images,$example);

print "Gamma...\n";
# magick boat.jpg -gamma 2
$example=$model->Clone();
$example->Label('Gamma');
$example->Gamma(2);
push(@$images,$example);

print "Auto Gamma...\n";
# magick boat.jpg -auto-gamma
$example=$model->Clone();
$example->Label('Auto Gamma');
$example->AutoGamma();
push(@$images,$example);

print "Equalize...\n";
# magick boat.jpg -equalize
$example=$model->Clone();
$example->Label('Equalize');
$example->Equalize();
push(@$images,$example);

print "Retinex...\n";
# magick boat.jpg -retinex 1x1+240+3
$example=$model->Clone();
$example->Label('Retinex');
$example->Retinex('1x1+240+3');
push(@$images,$example);

#
# Blur and sharpen.
#
$images=Image::Magick->new();
push(@sections,['Blur and sharpen',$images]);

print "Blur...\n";
# magick boat.jpg -blur 0x8
$example=$model->Clone();
$example->Label('Blur');
$example->Blur('0x8');
push(@$images,$example);

print "Gaussian Blur...\n";
# magick boat.jpg -gaussian-blur 0x5
$example=$model->Clone();
$example->Label('Gaussian Blur');
$example->GaussianBlur('0x5');
push(@$images,$example);

print "Adaptive Blur...\n";
# magick boat.jpg -adaptive-blur 0x8
$example=$model->Clone();
$example->Label('Adaptive Blur');
$example->AdaptiveBlur('0x8');
push(@$images,$example);

print "Motion Blur...\n";
# magick boat.jpg -motion-blur 0x20+45
$example=$model->Clone();
$example->Label('Motion Blur');
$example->MotionBlur('0x20+45');
push(@$images,$example);

print "Rotational Blur...\n";
# magick boat.jpg -rotational-blur 12
$example=$model->Clone();
$example->Label('Rotational Blur');
$example->RotationalBlur(angle=>12);
push(@$images,$example);

print "Sharpen...\n";
# magick boat.jpg -sharpen 0x6
$example=$model->Clone();
$example->Label('Sharpen');
$example->Sharpen('0x6');
push(@$images,$example);

print "Adaptive Sharpen...\n";
# magick boat.jpg -adaptive-sharpen 0x6
$example=$model->Clone();
$example->Label('Adaptive Sharpen');
$example->AdaptiveSharpen('0x6');
push(@$images,$example);

print "Unsharp Mask...\n";
# magick boat.jpg -unsharp 0x6+3+0
$example=$model->Clone();
$example->Label('Unsharp Mask');
$example->UnsharpMask('0x6+3+0');
push(@$images,$example);

print "Convolve...\n";
# magick boat.jpg -convolve "-1,-1,-1 -1,9,-1 -1,-1,-1"
$example=$model->Clone();
$example->Label('Convolve');
$example->Convolve(kernel=>'3x3: -1,-1,-1 -1,9,-1 -1,-1,-1');
push(@$images,$example);

#
# Noise.
#
$images=Image::Magick->new();
push(@sections,['Noise',$images]);

print "Add Noise...\n";
# magick boat.jpg -attenuate 2 +noise Laplacian
$example=$model->Clone();
$example->Label('Add Noise');
$example->AddNoise(noise=>'Laplacian',attenuate=>2);
push(@$images,$example);

print "Despeckle...\n";
# magick noisy.jpg -despeckle -despeckle -despeckle
$example=$noisy->Clone();
$example->Label('Despeckle');
$example->Despeckle();
$example->Despeckle();
$example->Despeckle();
push(@$images,$example);

print "Median Filter...\n";
# magick noisy.jpg -statistic Median 9x9
$example=$noisy->Clone();
$example->Label('Median Filter');
$example->Statistic(geometry=>'9x9',type=>'Median');
push(@$images,$example);

print "Mode...\n";
# magick boat.jpg -statistic Mode 9x9
$example=$model->Clone();
$example->Label('Mode');
$example->Statistic(geometry=>'9x9',type=>'Mode');
push(@$images,$example);

print "Reduce Noise...\n";
# magick noisy.jpg -statistic Nonpeak 9x9
$example=$noisy->Clone();
$example->Label('Reduce Noise');
$example->Statistic(geometry=>'9x9',type=>'Nonpeak');
push(@$images,$example);

print "Wavelet Denoise...\n";
# magick noisy.jpg -wavelet-denoise 25%
$example=$noisy->Clone();
$example->Label('Wavelet Denoise');
$example->WaveletDenoise('25%');
push(@$images,$example);

print "Kuwahara...\n";
# magick noisy.jpg -kuwahara 5
$example=$noisy->Clone();
$example->Label('Kuwahara');
$example->Kuwahara('5');
push(@$images,$example);

#
# Artistic effects.
#
$images=Image::Magick->new();
push(@sections,['Artistic effects',$images]);

print "Charcoal...\n";
# magick boat.jpg -charcoal 1
$example=$model->Clone();
$example->Label('Charcoal');
$example->Charcoal('1');
push(@$images,$example);

print "Sketch...\n";
# magick boat.jpg -colorspace Gray -sketch 0x20+120
$example=$model->Clone();
$example->Label('Sketch');
$example->Colorspace('Gray');
$example->Sketch('0x20+120');
push(@$images,$example);

print "Oil Paint...\n";
# magick boat.jpg -paint 9
$example=$model->Clone();
$example->Label('Oil Paint');
$example->OilPaint(radius=>9,sigma=>0);
push(@$images,$example);

print "Emboss...\n";
# magick boat.jpg -emboss 0x2
$example=$model->Clone();
$example->Label('Emboss');
$example->Emboss('0x2');
push(@$images,$example);

print "Shade...\n";
# magick boat.jpg -shade 120x30
$example=$model->Clone();
$example->Label('Shade');
$example->Shade(geometry=>'120x30',gray=>'True');
push(@$images,$example);

print "Spread...\n";
# magick boat.jpg -spread 12
$example=$model->Clone();
$example->Label('Spread');
$example->Spread(radius=>12);
push(@$images,$example);

print "Vignette...\n";
# magick boat.jpg -background white -vignette 0x40
$example=$model->Clone();
$example->Label('Vignette');
$example->Vignette(geometry=>'0x40',background=>'white');
push(@$images,$example);

print "Polaroid...\n";
# magick boat.jpg -caption Magick -gravity center -background none -polaroid -5
$example=$model->Clone();
$example->Label('Polaroid');
$example->Polaroid(caption=>'Magick',angle=>-5.0,gravity=>'Center',
  background=>'none',font=>'Generic.ttf');
push(@$images,$example);

print "Fx...\n";
# magick boat.jpg -fx "u*(1+0.5*sin(i/12))"
$example=$model->Clone();
$example->Label('Fx');
$example=$example->Fx(expression=>'u*(1+0.5*sin(i/12))');
push(@$images,$example);

print "Encipher...\n";
# magick boat.jpg -encipher key.txt
$example=$model->Clone();
$example->Label('Encipher');
$example->Encipher('Magick');
push(@$images,$example);

#
# Edges, thresholds and shape.
#
$images=Image::Magick->new();
push(@sections,['Edges, thresholds and shape',$images]);

print "Detect Edges...\n";
# magick boat.jpg -edge 2
$example=$model->Clone();
$example->Label('Detect Edges');
$example->Edge(radius=>2);
push(@$images,$example);

print "Auto Threshold...\n";
# magick boat.jpg -auto-threshold Otsu
$example=$model->Clone();
$example->Label('Auto Threshold');
$example->AutoThreshold(method=>'OTSU');
push(@$images,$example);

print "Adaptive Threshold...\n";
# magick boat.jpg -colorspace Gray -lat 25x25+3%
$example=$model->Clone();
$example->Label('Adaptive Threshold');
$example->Colorspace('Gray');
$example->AdaptiveThreshold('25x25+3%');
push(@$images,$example);

print "Morphology...\n";
# magick boat.jpg -morphology Dilate Diamond:6
$example=$model->Clone();
$example->Label('Morphology');
$example->Morphology(method=>'Dilate',kernel=>'Diamond:6');
push(@$images,$example);

#
# Borders, text and overlays.
#
$images=Image::Magick->new();
push(@sections,['Borders, text and overlays',$images]);

print "Border...\n";
# magick boat.jpg -bordercolor gold -border 24
$example=$model->Clone();
$example->Label('Border');
$example->Border(geometry=>'24x24',bordercolor=>'gold');
push(@$images,$example);

print "Frame...\n";
# magick boat.jpg -mattecolor gray -frame 40x40+10+10
$example=$model->Clone();
$example->Label('Frame');
$example->Frame('40x40+10+10');
push(@$images,$example);

print "Raise...\n";
# magick boat.jpg -raise 30
$example=$model->Clone();
$example->Label('Raise');
$example->Raise('30x30');
push(@$images,$example);

print "Annotate...\n";
# magick boat.jpg -gravity southeast -fill white -pointsize 90 -annotate +20+0 Magick
$example=$model->Clone();
$example->Label('Annotate');
$example->Annotate(font=>'Generic.ttf',text=>'Magick',geometry=>'+20+0',fill=>'white',
  gravity=>'SouthEast',pointsize=>90);
push(@$images,$example);

print "Draw...\n";
# magick boat.jpg -fill none -stroke gold -strokewidth 6 -draw "circle 264,323 264,275"
$example=$model->Clone();
$example->Label('Draw');
$example->Draw(fill=>'none',stroke=>'gold',primitive=>'circle',
  points=>'264,323 264,275',strokewidth=>6);
push(@$images,$example);

print "Composite...\n";
# magick boat.jpg wizard: -geometry x180+565+20 -composite
$example=$model->Clone();
$example->Label('Composite');
$example->Composite(image=>$wizard,compose=>'Over',geometry=>'+565+20');
push(@$images,$example);

#
# Images from scratch.
#
$images=Image::Magick->new();
push(@sections,['Images from scratch',$images]);

print "Gradient...\n";
# magick -size 720x480 gradient:dodgerblue-gold
$gradient=Image::Magick->new;
$gradient->Set(size=>'720x480');
$x=$gradient->ReadImage('gradient:dodgerblue-gold');
warn "$x" if "$x";
$gradient->Label('Gradient');
push(@$images,$gradient);

print "Plasma...\n";
# magick -size 720x480 plasma:fractal
$plasma=Image::Magick->new;
$plasma->Set(size=>'720x480');
$x=$plasma->ReadImage('plasma:fractal');
warn "$x" if "$x";
$plasma->Label('Plasma');
push(@$images,$plasma);

#
# Create an image montage for each section.  Like the showcase, thumbnails share
# one scale so an operation that changes the image size remains apparent.
#
print "Montage...\n";
$montage=Image::Magick->new();
$logo=Image::Magick->new();
$logo->Read('logo:');
$logo->Zoom('40%');
push(@$montage,$logo);
foreach $section (@sections)
{
  ($title,$images)=@$section;
  $images->Clamp();
  $images->Resize('33.3333%');
  $x=$images->Montage(font=>'Generic.ttf',geometry=>'240x160+8+4>',gravity=>'Center',tile=>'4x',
    compose=>'over',background=>'#ffffff',pointsize=>18,fill=>'#600',stroke=>'none',shadow=>'true',
    title=>$title);
  warn "$x" if !ref($x);
  push(@$montage,$x);
}
$montage->Set(background=>'#ffffff',gravity=>'North');
$montage=$montage->Append(stack=>'true');

print "Write...\n";
$montage->Write('showcase.pam');
print "Display...\n";
$montage->Write(magick=>'SHOW',title=>"PerlMagick Showcase");
