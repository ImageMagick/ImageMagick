#ifndef MAGICK_UHDR_PRIVATE_H
#define MAGICK_UHDR_PRIVATE_H

#include "MagickCore/image-private.h"
#include "MagickCore/resize.h"

static inline MagickBooleanType IsGainMapBaseGeometry(const size_t base_columns,
  const size_t base_rows,const double columns,const double rows)
{
  if ((columns <= 0.0) || (rows <= 0.0))
    return(MagickFalse);
  if ((base_columns != CastDoubleToSizeT(columns)) ||
      (base_rows != CastDoubleToSizeT(rows)))
    return(MagickFalse);
  return(MagickTrue);
}

/* A legacy four-field record leaves the caller's filter unchanged. */
static inline MagickBooleanType ParseGainMapResize(const char *record,
  const size_t base_columns,const size_t base_rows,size_t *width,
  size_t *height,FilterType *filter)
{
  double
    columns,
    rows,
    source_columns,
    source_rows;

  int
    fields,
    filter_value;

  if (LocaleNCompare(record,"resize ",7) != 0)
    return(MagickFalse);
  fields=sscanf(record+7,"%lfx%lf %lfx%lf %d",&source_columns,
    &source_rows,&columns,&rows,&filter_value);
  if ((fields != 4) && (fields != 5))
    return(MagickFalse);
  if ((IsNaN(source_columns) != 0) || (IsNaN(source_rows) != 0) ||
      (IsNaN(columns) != 0) || (IsNaN(rows) != 0) ||
      (source_columns > (double) MAGICK_SSIZE_MAX) ||
      (source_rows > (double) MAGICK_SSIZE_MAX) ||
      (columns <= 0.0) || (rows <= 0.0) ||
      (columns > (double) MAGICK_SSIZE_MAX) ||
      (rows > (double) MAGICK_SSIZE_MAX) ||
      (columns != floor(columns)) || (rows != floor(rows)) ||
      (IsGainMapBaseGeometry(base_columns,base_rows,source_columns,
        source_rows) == MagickFalse))
    return(MagickFalse);
  if (fields == 5)
    {
      if ((filter_value <= (int) UndefinedFilter) ||
          (filter_value >= (int) SentinelFilter))
        return(MagickFalse);
      *filter=(FilterType) filter_value;
    }
  *width=CastDoubleToSizeT(columns);
  *height=CastDoubleToSizeT(rows);
  return(MagickTrue);
}

#endif
