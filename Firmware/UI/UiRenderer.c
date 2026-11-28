/** @file WS firmware UI renderer primitives. */

#include <Uefi.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/UefiLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/PrintLib.h>
#include <Protocol/GraphicsOutput.h>

#include "UiRenderer.h"
#include "UiTheme.h"
#include "UiFontData.h"
#include "UiIconData.h"

#define WS_UI_BASE_CELL_WIDTH   8
#define WS_UI_BASE_CELL_HEIGHT  16
#define WS_UI_MAX_CELL_WIDTH    16
#define WS_UI_MAX_CELL_HEIGHT   32

STATIC UINTN mCellWidth  = WS_UI_BASE_CELL_WIDTH;
STATIC UINTN mCellHeight = WS_UI_BASE_CELL_HEIGHT;

STATIC INT32 mColumns         = 80;
STATIC INT32 mRows            = 25;
STATIC INT32 mPhysicalColumns = 80;
STATIC INT32 mPhysicalRows    = 25;
STATIC INT32 mOriginColumn    = 0;
STATIC INT32 mOriginRow       = 0;
STATIC INT32 mCurColumn       = 0;
STATIC INT32 mCurRow          = 0;
STATIC UINTN mTextAttribute   = WS_COLOR_NORMAL;

STATIC CONST UINT32 mEgaPalette[16] = {
  0x050812, 0x08182B, 0x00AA00, 0x00AAAA,
  0xAA0000, 0xD12B9B, 0xAA5500, 0xA7B0C0,
  0x555B69, 0x24D8FF, 0x55FF55, 0x8AF7FF,
  0xFF5555, 0xFF4FD8, 0xFFFF55, 0xF4F7FF
};

STATIC
EFI_STATUS
EFIAPI
UiRendererLocateGop (
  OUT EFI_GRAPHICS_OUTPUT_PROTOCOL **Gop
  );

STATIC
INT32
UiRenderClamp (
  IN INT32 Value,
  IN INT32 Minimum,
  IN INT32 Maximum
  )
{
  if (Value < Minimum) {
    return Minimum;
  }

  if (Value > Maximum) {
    return Maximum;
  }

  return Value;
}

STATIC
INT32
UiRenderRowLimit (
  IN INT32 Row
  )
{
  (VOID)Row;
  return mColumns;
}

STATIC
EFI_STATUS
EFIAPI
UiRendererLocateGop (
  OUT EFI_GRAPHICS_OUTPUT_PROTOCOL **Gop
  )
{
  if (Gop == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  *Gop = NULL;

  if (gBS == NULL || gBS->LocateProtocol == NULL) {
    return EFI_NOT_READY;
  }

  return gBS->LocateProtocol (
                &gEfiGraphicsOutputProtocolGuid,
                NULL,
                (VOID **)Gop
                );
}

/**
  Select the highest useful GOP mode advertised by the firmware.

  The selector never invents a mode and never exceeds 3840x2160. If the
  firmware rejects the selected mode, the existing mode remains in use.
**/
STATIC
VOID
UiRendererSelectPreferredGopMode (
  IN EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop
  )
{
  EFI_STATUS                       Status;
  EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *Info;
  UINTN                            InfoSize;
  UINTN                            Mode;
  UINTN                            BestMode;
  UINT64                           Area;
  UINT64                           BestArea;
  UINTN                            Width;
  UINTN                            Height;
  UINTN                            CurrentWidth;
  UINTN                            CurrentHeight;

  if (Gop == NULL || Gop->Mode == NULL || Gop->QueryMode == NULL ||
      Gop->SetMode == NULL || Gop->Mode->MaxMode == 0) {
    return;
  }

  CurrentWidth = (Gop->Mode->Info != NULL)
                   ? Gop->Mode->Info->HorizontalResolution : 0;
  CurrentHeight = (Gop->Mode->Info != NULL)
                    ? Gop->Mode->Info->VerticalResolution : 0;
  BestMode = Gop->Mode->Mode;
  BestArea = (UINT64)CurrentWidth * CurrentHeight;

  for (Mode = 0; Mode < Gop->Mode->MaxMode; Mode++) {
    Info = NULL;
    InfoSize = 0;
    Status = Gop->QueryMode (Gop, Mode, &InfoSize, &Info);
    if (EFI_ERROR (Status) || Info == NULL) {
      if (Info != NULL) {
        gBS->FreePool (Info);
      }
      continue;
    }

    Width = Info->HorizontalResolution;
    Height = Info->VerticalResolution;
    Area = (UINT64)Width * Height;
    if (Width >= 1280 && Height >= 720 &&
        Width <= 3840 && Height <= 2160 &&
        (Width * 100 / Height) >= 125 &&
        (Width * 100 / Height) <= 240 &&
        Area > BestArea) {
      BestArea = Area;
      BestMode = Mode;
    }

    gBS->FreePool (Info);
  }

  if (BestMode == Gop->Mode->Mode) {
    DEBUG ((DEBUG_INFO,
      "[NA] GOP mode retained: %ux%u (mode %u/%u)\\n",
      CurrentWidth, CurrentHeight, Gop->Mode->Mode, Gop->Mode->MaxMode));
    return;
  }

  Status = Gop->SetMode (Gop, (UINT32)BestMode);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_WARN,
      "[NA] Preferred GOP mode %u rejected: %r; keeping %ux%u\\n",
      BestMode, Status, CurrentWidth, CurrentHeight));
    return;
  }

  if (Gop->Mode != NULL && Gop->Mode->Info != NULL) {
    DEBUG ((DEBUG_INFO,
      "[NA] GOP resolution selected: %ux%u (mode %u/%u)\\n",
      Gop->Mode->Info->HorizontalResolution,
      Gop->Mode->Info->VerticalResolution,
      Gop->Mode->Mode,
      Gop->Mode->MaxMode));
  }
}

STATIC
BOOLEAN
UiRendererGetGopTextSize (
  OUT UINTN *Columns,
  OUT UINTN *Rows
  )
{
  EFI_STATUS                     Status;
  EFI_GRAPHICS_OUTPUT_PROTOCOL  *Gop;
  UINTN                          Cols;
  UINTN                          Rws;

  if (Columns == NULL || Rows == NULL) {
    return FALSE;
  }

  *Columns = 0;
  *Rows    = 0;

  if (gBS == NULL) {
    return FALSE;
  }

  Status = UiRendererLocateGop (&Gop);
  if (EFI_ERROR (Status) || Gop == NULL ||
      Gop->Mode == NULL || Gop->Mode->Info == NULL) {
    return FALSE;
  }

  // Ask GOP for the largest advertised desktop-like mode before calculating
  // the text grid. This affects only the current boot session; it does not
  // write firmware variables or persist a display preference.
  UiRendererSelectPreferredGopMode (Gop);

  if (Gop->Mode == NULL || Gop->Mode->Info == NULL ||
      Gop->Mode->Info->HorizontalResolution == 0 ||
      Gop->Mode->Info->VerticalResolution == 0) {
    return FALSE;
  }

  //
  // Keep the firmware-selected GOP mode. Changing it here can leave some
  // firmware/monitor combinations at an unsupported or incorrectly scaled
  // resolution.
  //
  if (Gop->Mode->Info->HorizontalResolution >= 2560 &&
      Gop->Mode->Info->VerticalResolution >= 1440) {
    mCellWidth  = 16;
    mCellHeight = 32;
  } else if (Gop->Mode->Info->HorizontalResolution >= 1920 &&
             Gop->Mode->Info->VerticalResolution >= 1080) {
    mCellWidth  = 12;
    mCellHeight = 24;
  } else if (Gop->Mode->Info->HorizontalResolution >= 1440 &&
             Gop->Mode->Info->VerticalResolution >= 810) {
    mCellWidth  = 10;
    mCellHeight = 20;
  } else {
    mCellWidth  = WS_UI_BASE_CELL_WIDTH;
    mCellHeight = WS_UI_BASE_CELL_HEIGHT;
  }

  Cols = Gop->Mode->Info->HorizontalResolution / mCellWidth;
  Rws  = Gop->Mode->Info->VerticalResolution / mCellHeight;

  if (Cols == 0 || Rws == 0 || Cols > MAX_INT32 || Rws > MAX_INT32) {
    return FALSE;
  }

  *Columns = Cols;
  *Rows    = Rws;

  return TRUE;
}

STATIC
UINT32
UiRendererAttributeRgb (
  IN UINTN   Attribute,
  IN BOOLEAN Background
  )
{
  UINTN Index;

  Index = Background
            ? ((Attribute >> 4) & 0x0F)
            : (Attribute & 0x0F);

  return mEgaPalette[Index];
}

STATIC
EFI_STATUS
UiRendererDrawCells (
  IN INT32         Column,
  IN INT32         Row,
  IN CONST CHAR16 *Text,
  IN UINTN         CellCount
  )
{
  EFI_STATUS                     Status;
  EFI_GRAPHICS_OUTPUT_PROTOCOL  *Gop;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL *Pixels;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL *Pixel;
  UINTN                          PixelWidth;
  UINTN                          PixelCount;
  UINTN                          BufferBytes;
  UINTN                          DestinationX;
  UINTN                          DestinationY;
  UINTN                          Cell;
  UINTN                          X;
  UINTN                          Y;
  UINTN                          GlyphIndex;
  UINT8                          GlyphRow;
  UINT32                         Foreground;
  UINT32                         Background;

  if (Text == NULL || CellCount == 0 ||
      Column < 0 || Row < 0 ||
      Column >= mColumns || Row >= mRows ||
      CellCount > (UINTN)(mColumns - Column) ||
      mCellWidth == 0 || mCellHeight == 0 ||
      CellCount > MAX_UINTN / mCellWidth) {
    return EFI_INVALID_PARAMETER;
  }

  Status = UiRendererLocateGop (&Gop);
  if (EFI_ERROR (Status) || Gop == NULL ||
      Gop->Mode == NULL || Gop->Mode->Info == NULL ||
      Gop->Blt == NULL) {
    return EFI_NOT_READY;
  }

  if ((UINTN)(mOriginColumn + Column) > MAX_UINTN / mCellWidth ||
      (UINTN)(mOriginRow + Row) > MAX_UINTN / mCellHeight) {
    return EFI_BAD_BUFFER_SIZE;
  }

  DestinationX = (UINTN)(mOriginColumn + Column) * mCellWidth;
  DestinationY = (UINTN)(mOriginRow + Row) * mCellHeight;
  PixelWidth   = CellCount * mCellWidth;

  if (DestinationX > Gop->Mode->Info->HorizontalResolution ||
      DestinationY > Gop->Mode->Info->VerticalResolution ||
      PixelWidth >
        Gop->Mode->Info->HorizontalResolution - DestinationX ||
      mCellHeight >
        Gop->Mode->Info->VerticalResolution - DestinationY) {
    return EFI_BAD_BUFFER_SIZE;
  }

  if (PixelWidth > MAX_UINTN / mCellHeight) {
    return EFI_BAD_BUFFER_SIZE;
  }

  PixelCount = PixelWidth * mCellHeight;

  if (PixelCount > MAX_UINTN / sizeof (*Pixels)) {
    return EFI_BAD_BUFFER_SIZE;
  }

  BufferBytes = PixelCount * sizeof (*Pixels);

  Status = gBS->AllocatePool (
                  EfiBootServicesData,
                  BufferBytes,
                  (VOID **)&Pixels
                  );
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Foreground = UiRendererAttributeRgb (mTextAttribute, FALSE);
  Background = UiRendererAttributeRgb (mTextAttribute, TRUE);

  for (Y = 0; Y < mCellHeight; Y++) {
    for (Cell = 0; Cell < CellCount; Cell++) {
      GlyphIndex = (UINTN)Text[Cell];

      if (GlyphIndex < 32 || GlyphIndex >= 256 || GlyphIndex == 127) {
        GlyphIndex = (UINTN)'?';
      }

      GlyphRow = mUiFontGlyphs[GlyphIndex]
                              [(Y * WS_UI_BASE_CELL_HEIGHT) / mCellHeight];

      for (X = 0; X < mCellWidth; X++) {
        Pixel = &Pixels[Y * PixelWidth + Cell * mCellWidth + X];

        if ((GlyphRow &
             (UINT8)(0x80U >>
               ((X * WS_UI_BASE_CELL_WIDTH) / mCellWidth))) != 0) {
          Pixel->Blue  = (UINT8)Foreground;
          Pixel->Green = (UINT8)(Foreground >> 8);
          Pixel->Red   = (UINT8)(Foreground >> 16);
        } else {
          Pixel->Blue  = (UINT8)Background;
          Pixel->Green = (UINT8)(Background >> 8);
          Pixel->Red   = (UINT8)(Background >> 16);
        }

        Pixel->Reserved = 0;
      }
    }
  }

  Status = Gop->Blt (
                  Gop,
                  Pixels,
                  EfiBltBufferToVideo,
                  0,
                  0,
                  DestinationX,
                  DestinationY,
                  PixelWidth,
                  mCellHeight,
                  PixelWidth * sizeof (*Pixels)
                  );

  gBS->FreePool (Pixels);
  return Status;
}

STATIC
EFI_STATUS
UiRendererFillRect (
  IN EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop,
  IN UINTN                         X,
  IN UINTN                         Y,
  IN UINTN                         Width,
  IN UINTN                         Height,
  IN UINT32                        Rgb
  )
{
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL Pixel;

  if (Gop == NULL || Gop->Mode == NULL ||
      Gop->Mode->Info == NULL || Gop->Blt == NULL ||
      Width == 0 || Height == 0 ||
      X > Gop->Mode->Info->HorizontalResolution ||
      Y > Gop->Mode->Info->VerticalResolution ||
      Width > Gop->Mode->Info->HorizontalResolution - X ||
      Height > Gop->Mode->Info->VerticalResolution - Y) {
    return EFI_INVALID_PARAMETER;
  }

  Pixel.Blue     = (UINT8)Rgb;
  Pixel.Green    = (UINT8)(Rgb >> 8);
  Pixel.Red      = (UINT8)(Rgb >> 16);
  Pixel.Reserved = 0;

  return Gop->Blt (
                Gop,
                &Pixel,
                EfiBltVideoFill,
                0,
                0,
                X,
                Y,
                Width,
                Height,
                0
                );
}

STATIC
VOID
UiRendererWriteText (
  IN CONST CHAR16 *Text
  )
{
  UINTN Index;
  UINTN Start;
  UINTN Count;
  UINTN Remaining;
  UINTN Limit;
  UINTN Spaces;

  if (Text == NULL) {
    return;
  }

  Index = 0;

  while (Text[Index] != L'\0' && mCurRow < mRows) {
    if (Text[Index] == L'\r') {
      mCurColumn = 0;
      Index++;
      continue;
    }

    if (Text[Index] == L'\n') {
      mCurColumn = 0;
      mCurRow++;
      Index++;
      continue;
    }

    if (Text[Index] == L'\t') {
      Limit = (UINTN)UiRenderRowLimit (mCurRow);
      Spaces = 4 - ((UINTN)mCurColumn & 3);

      if ((UINTN)mCurColumn >= Limit) {
        mCurColumn = 0;
        mCurRow++;
        Index++;
        continue;
      }

      if (Spaces > Limit - (UINTN)mCurColumn) {
        Spaces = Limit - (UINTN)mCurColumn;
      }

      while (Spaces-- > 0) {
        (VOID)UiRendererDrawCells (mCurColumn, mCurRow, L" ", 1);
        mCurColumn++;
      }

      Index++;
      continue;
    }

    if (Text[Index] < L' ') {
      Index++;
      continue;
    }

    if ((UINTN)mCurColumn >= (UINTN)UiRenderRowLimit (mCurRow)) {
      mCurColumn = 0;
      mCurRow++;

      if (mCurRow >= mRows) {
        break;
      }
    }

    Start = Index;

    while (Text[Index] >= L' ' && Text[Index] != L'\t') {
      Index++;
    }

    Remaining = Index - Start;

    while (Remaining > 0 && mCurRow < mRows) {
      Limit = (UINTN)UiRenderRowLimit (mCurRow);

      if ((UINTN)mCurColumn >= Limit) {
        mCurColumn = 0;
        mCurRow++;
        continue;
      }

      Count = Limit - (UINTN)mCurColumn;

      if (Count > Remaining) {
        Count = Remaining;
      }

      if (Count == 0) {
        break;
      }

      (VOID)UiRendererDrawCells (
              mCurColumn,
              mCurRow,
              &Text[Start],
              Count
              );

      mCurColumn += (INT32)Count;
      Start += Count;
      Remaining -= Count;

      if (Remaining > 0) {
        mCurColumn = 0;
        mCurRow++;
      }
    }
  }
}

/**
  Confirm that GOP is available for the custom bitmap renderer.
**/
EFI_STATUS
EFIAPI
UiRendererInitialize (
  VOID
  )
{
  UINTN      Columns;
  UINTN      Rows;

  if (!UiRendererGetGopTextSize (&Columns, &Rows)) {
    return EFI_NOT_FOUND;
  }

  DEBUG ((
    DEBUG_INFO,
    "[NA] UI text grid initialized: %ux%u cells\n",
    Columns,
    Rows
    ));

  return EFI_SUCCESS;
}

/**
  Report the active GOP framebuffer resolution in pixels.
**/
EFI_STATUS
EFIAPI
UiRendererGetGopResolution (
  OUT UINTN *Width,
  OUT UINTN *Height
  )
{
  EFI_STATUS                     Status;
  EFI_GRAPHICS_OUTPUT_PROTOCOL  *Gop;

  if (Width == NULL || Height == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  *Width  = 0;
  *Height = 0;

  Status = UiRendererLocateGop (&Gop);
  if (EFI_ERROR (Status) || Gop == NULL ||
      Gop->Mode == NULL || Gop->Mode->Info == NULL) {
    return EFI_NOT_FOUND;
  }

  if (Gop->Mode->Info->HorizontalResolution == 0 ||
      Gop->Mode->Info->VerticalResolution == 0) {
    return EFI_NOT_READY;
  }

  *Width  = Gop->Mode->Info->HorizontalResolution;
  *Height = Gop->Mode->Info->VerticalResolution;

  return EFI_SUCCESS;
}

/**
  Draw a packed, most-significant-bit-first 1-bit image in the UI viewport.
**/
EFI_STATUS
EFIAPI
UiRendererDrawMonochromeBitmap (
  IN CONST UINT8 *Bitmap,
  IN UINTN       Width,
  IN UINTN       Height,
  IN UINTN       Stride,
  IN UINTN       CellColumn,
  IN UINTN       CellRow,
  IN UINT32      ForegroundRgb,
  IN UINT32      BackgroundRgb
  )
{
  EFI_STATUS                     Status;
  EFI_GRAPHICS_OUTPUT_PROTOCOL  *Gop;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL *BltBuffer;
  UINTN                          RequiredStride;
  UINTN                          BufferPixels;
  UINTN                          BufferBytes;
  UINTN                          DestinationX;
  UINTN                          DestinationY;
  UINTN                          X;
  UINTN                          Y;
  UINT8                          Mask;
  UINT32                         Rgb;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL *Pixel;

  if (Bitmap == NULL || Width == 0 || Height == 0 ||
      Width > MAX_UINTN - 7) {
    return EFI_INVALID_PARAMETER;
  }

  RequiredStride = (Width + 7) / 8;

  if (Stride < RequiredStride ||
      Height > MAX_UINTN / Stride ||
      Width > MAX_UINTN / Height ||
      Width * Height > MAX_UINTN / sizeof (*BltBuffer)) {
    return EFI_BAD_BUFFER_SIZE;
  }

  Status = UiRendererLocateGop (&Gop);
  if (EFI_ERROR (Status) || Gop == NULL ||
      Gop->Mode == NULL || Gop->Mode->Info == NULL ||
      Gop->Blt == NULL) {
    return EFI_NOT_FOUND;
  }

  if (mCellWidth == 0 || mCellHeight == 0 ||
      CellColumn >= (UINTN)mColumns ||
      CellRow >= (UINTN)mRows ||
      CellColumn > MAX_UINTN / mCellWidth ||
      CellRow > MAX_UINTN / mCellHeight ||
      (UINTN)mOriginColumn > MAX_UINTN / mCellWidth ||
      (UINTN)mOriginRow > MAX_UINTN / mCellHeight) {
    return EFI_BAD_BUFFER_SIZE;
  }

  DestinationX = (UINTN)mOriginColumn * mCellWidth;
  DestinationY = (UINTN)mOriginRow * mCellHeight;

  CellColumn *= mCellWidth;
  CellRow *= mCellHeight;

  if (CellColumn > MAX_UINTN - DestinationX ||
      CellRow > MAX_UINTN - DestinationY) {
    return EFI_BAD_BUFFER_SIZE;
  }

  DestinationX += CellColumn;
  DestinationY += CellRow;

  if (DestinationX > Gop->Mode->Info->HorizontalResolution ||
      DestinationY > Gop->Mode->Info->VerticalResolution ||
      Width > Gop->Mode->Info->HorizontalResolution - DestinationX ||
      Height > Gop->Mode->Info->VerticalResolution - DestinationY) {
    return EFI_BAD_BUFFER_SIZE;
  }

  BufferPixels = Width * Height;
  BufferBytes  = BufferPixels * sizeof (*BltBuffer);

  Status = gBS->AllocatePool (
                  EfiBootServicesData,
                  BufferBytes,
                  (VOID **)&BltBuffer
                  );
  if (EFI_ERROR (Status)) {
    return Status;
  }

  for (Y = 0; Y < Height; Y++) {
    for (X = 0; X < Width; X++) {
      Mask = (UINT8)(0x80U >> (X & 7));

      Rgb = ((Bitmap[Y * Stride + X / 8] & Mask) != 0)
              ? ForegroundRgb
              : BackgroundRgb;

      Pixel = &BltBuffer[Y * Width + X];
      Pixel->Blue     = (UINT8)Rgb;
      Pixel->Green    = (UINT8)(Rgb >> 8);
      Pixel->Red      = (UINT8)(Rgb >> 16);
      Pixel->Reserved = 0;
    }
  }

  Status = Gop->Blt (
                  Gop,
                  BltBuffer,
                  EfiBltBufferToVideo,
                  0,
                  0,
                  DestinationX,
                  DestinationY,
                  Width,
                  Height,
                  Width * sizeof (*BltBuffer)
                  );

  gBS->FreePool (BltBuffer);
  return Status;
}

EFI_STATUS
EFIAPI
UiRendererDrawIcon (
  IN WS_UI_ICON Icon,
  IN UINTN      CellColumn,
  IN UINTN      CellRow
  )
{
  EFI_STATUS                         Status;
  EFI_GRAPHICS_OUTPUT_PROTOCOL      *Gop;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL      BltBuffer[WS_UI_MAX_CELL_WIDTH * WS_UI_MAX_CELL_HEIGHT];
  CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL *Source;
  UINTN                              DestinationX;
  UINTN                              DestinationY;
  UINTN                              X;
  UINTN                              Y;
  UINTN                              SourceX;
  UINTN                              SourceY;
  UINTN                              PixelCount;

  switch (Icon) {
    case UiIconProcessor:   Source = mUiIcon_processor;    break;
    case UiIconGraphics:    Source = mUiIcon_graphic_card; break;
    case UiIconMemory:      Source = mUiIcon_ram;          break;
    case UiIconHdd:         Source = mUiIcon_hdd;          break;
    case UiIconError:       Source = mUiIcon_error;        break;
    case UiIconSata:        Source = mUiIcon_sata;         break;
    case UiIconSsd:         Source = mUiIcon_ssd_card;     break;
    case UiIconTemperature: Source = mUiIcon_temperature;  break;
    case UiIconTests:       Source = mUiIcon_tests;        break;
    case UiIconUsb:         Source = mUiIcon_usb;           break;
    case UiIconWarning:     Source = mUiIcon_warning;      break;
    default:
      return EFI_INVALID_PARAMETER;
  }

  if (mCellWidth == 0 || mCellHeight == 0 ||
      CellColumn >= (UINTN)mColumns ||
      CellRow >= (UINTN)mRows ||
      CellColumn > MAX_UINTN / mCellWidth ||
      CellRow > MAX_UINTN / mCellHeight) {
    return EFI_BAD_BUFFER_SIZE;
  }

  Status = UiRendererLocateGop (&Gop);
  if (EFI_ERROR (Status) || Gop == NULL ||
      Gop->Mode == NULL || Gop->Mode->Info == NULL ||
      Gop->Blt == NULL) {
    return EFI_NOT_READY;
  }

  DestinationX = ((UINTN)mOriginColumn + CellColumn) * mCellWidth;
  DestinationY = ((UINTN)mOriginRow + CellRow) * mCellHeight;

  if (DestinationX > Gop->Mode->Info->HorizontalResolution ||
      DestinationY > Gop->Mode->Info->VerticalResolution ||
      mCellWidth > WS_UI_MAX_CELL_WIDTH ||
      mCellHeight > WS_UI_MAX_CELL_HEIGHT ||
      mCellWidth >
        Gop->Mode->Info->HorizontalResolution - DestinationX ||
      mCellHeight >
        Gop->Mode->Info->VerticalResolution - DestinationY) {
    return EFI_BAD_BUFFER_SIZE;
  }

  PixelCount = mCellWidth * mCellHeight;
  for (Y = 0; Y < mCellHeight; Y++) {
    SourceY = (Y * WS_UI_ICON_HEIGHT) / mCellHeight;
    for (X = 0; X < mCellWidth; X++) {
      SourceX = (X * WS_UI_ICON_WIDTH) / mCellWidth;
      BltBuffer[Y * mCellWidth + X] =
        Source[SourceY * WS_UI_ICON_WIDTH + SourceX];
    }
  }

  return Gop->Blt (
                Gop,
                BltBuffer,
                EfiBltBufferToVideo,
                0,
                0,
                DestinationX,
                DestinationY,
                mCellWidth,
                mCellHeight,
                mCellWidth * sizeof (*BltBuffer)
                );
}

VOID
EFIAPI
UiRendererSetSize (
  IN INT32 Columns,
  IN INT32 Rows
  )
{
  UINTN PhysicalColumns;
  UINTN PhysicalRows;

  PhysicalColumns = 80;
  PhysicalRows    = 25;
  (VOID)UiRendererGetSize (&PhysicalColumns, &PhysicalRows);

  if (PhysicalColumns > MAX_INT32) {
    PhysicalColumns = MAX_INT32;
  }

  if (PhysicalRows > MAX_INT32) {
    PhysicalRows = MAX_INT32;
  }

  mPhysicalColumns = (INT32)PhysicalColumns;
  mPhysicalRows    = (INT32)PhysicalRows;

  mColumns = UiRenderClamp (Columns, 1, mPhysicalColumns);
  mRows    = UiRenderClamp (Rows, 1, mPhysicalRows);

  mOriginColumn = (mPhysicalColumns - mColumns) / 2;
  mOriginRow    = (mPhysicalRows - mRows) / 2;

  mCurColumn = 0;
  mCurRow    = 0;
}

INT32
EFIAPI
UiRendererColumns (
  VOID
  )
{
  return mColumns;
}

INT32
EFIAPI
UiRendererRows (
  VOID
  )
{
  return mRows;
}

EFI_STATUS
EFIAPI
UiRendererGetSize (
  OUT UINTN *Columns,
  OUT UINTN *Rows
  )
{
  UINTN Cols;
  UINTN Rws;

  if (Columns == NULL || Rows == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if (!UiRendererGetGopTextSize (&Cols, &Rws)) {
    *Columns = (mPhysicalColumns > 0) ? (UINTN)mPhysicalColumns : 80;
    *Rows    = (mPhysicalRows > 0) ? (UINTN)mPhysicalRows : 25;
    return EFI_NOT_FOUND;
  }

  *Columns = Cols;
  *Rows    = Rws;

  return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
UiRenderClearScreen (
  VOID
  )
{
  EFI_STATUS                     Status;
  EFI_GRAPHICS_OUTPUT_PROTOCOL  *Gop;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL Pixel;

  Status = UiRendererLocateGop (&Gop);
  if (EFI_ERROR (Status) || Gop == NULL ||
      Gop->Mode == NULL || Gop->Mode->Info == NULL ||
      Gop->Blt == NULL) {
    return EFI_NOT_READY;
  }

  Pixel.Blue     = (UINT8)mEgaPalette[0];
  Pixel.Green    = (UINT8)(mEgaPalette[0] >> 8);
  Pixel.Red      = (UINT8)(mEgaPalette[0] >> 16);
  Pixel.Reserved = 0;

  Status = Gop->Blt (
                  Gop,
                  &Pixel,
                  EfiBltVideoFill,
                  0,
                  0,
                  0,
                  0,
                  Gop->Mode->Info->HorizontalResolution,
                  Gop->Mode->Info->VerticalResolution,
                  0
                  );

  mCurColumn = 0;
  mCurRow    = 0;

  return Status;
}

VOID
EFIAPI
UiRenderColor (
  IN UINTN Attribute
  )
{
  mTextAttribute = Attribute & 0xFF;
}

VOID
EFIAPI
UiRenderResetColor (
  VOID
  )
{
  UiRenderColor (WS_COLOR_NORMAL);
}

BOOLEAN
EFIAPI
UiRenderSetCursor (
  IN INT32 Column,
  IN INT32 Row
  )
{
  if (Row < 0 || Column < 0 ||
      Column >= mColumns || Row >= mRows ||
      Column >= UiRenderRowLimit (Row)) {
    return FALSE;
  }

  mCurColumn = Column;
  mCurRow    = Row;

  return TRUE;
}

VOID
EFIAPI
UiRenderWriteString (
  IN CONST CHAR16 *Text
  )
{
  UiRendererWriteText (Text);
}

VOID
EFIAPI
UiRenderPrintf (
  IN CONST CHAR16 *Format,
  ...
  )
{
  CHAR16 Buffer[1024];
  VA_LIST Args;

  if (Format == NULL) {
    return;
  }

  VA_START (Args, Format);
  UnicodeVSPrint (Buffer, sizeof (Buffer), Format, Args);
  VA_END (Args);

  UiRendererWriteText (Buffer);
}

VOID
EFIAPI
UiRenderClearRow (
  IN INT32 Row
  )
{
  INT32  Limit;
  INT32  Index;
  CHAR16 Spaces[256];

  if (!UiRenderSetCursor (0, Row)) {
    return;
  }

  Limit = UiRenderRowLimit (Row);
  UiRenderColor (WS_COLOR_NORMAL);

  while (Limit > 0) {
    Index = (Limit > (INT32)(ARRAY_SIZE (Spaces) - 1))
              ? (INT32)(ARRAY_SIZE (Spaces) - 1)
              : Limit;

    SetMem16 (Spaces, Index * sizeof (CHAR16), L' ');
    Spaces[Index] = L'\0';

    UiRendererWriteText (Spaces);
    Limit -= Index;
  }

  (VOID)UiRenderSetCursor (0, Row);
}

VOID
EFIAPI
UiRenderClearRowRegion (
  IN INT32 Row,
  IN INT32 StartCol,
  IN INT32 EndCol
  )
{
  INT32  Index;
  INT32  Limit;
  CHAR16 Spaces[256];

  if (EndCol <= StartCol ||
      !UiRenderSetCursor (StartCol, Row)) {
    return;
  }

  Limit = UiRenderRowLimit (Row);
  EndCol = UiRenderClamp (EndCol, StartCol, Limit);
  Index = EndCol - StartCol;

  if (Index <= 0) {
    return;
  }

  if (Index > (INT32)(ARRAY_SIZE (Spaces) - 1)) {
    Index = (INT32)(ARRAY_SIZE (Spaces) - 1);
  }

  SetMem16 (Spaces, Index * sizeof (CHAR16), L' ');
  Spaces[Index] = L'\0';

  UiRendererWriteText (Spaces);
  (VOID)UiRenderSetCursor (StartCol, Row);
}

VOID
EFIAPI
UiRenderRepeatChar (
  IN CHAR16 Char,
  IN INT32  Count
  )
{
  INT32  Index;
  INT32  Limit;
  CHAR16 Buffer[256];
  INT32  Chunk;

  if (Count <= 0 || mCurRow < 0 || mCurRow >= mRows ||
      mCurColumn < 0) {
    return;
  }

  Limit = UiRenderRowLimit (mCurRow) - mCurColumn;
  if (Limit <= 0) {
    return;
  }

  if (Count > Limit) {
    Count = Limit;
  }

  Index = 0;
  while (Index < Count) {
    Chunk = Count - Index;

    if (Chunk > (INT32)(ARRAY_SIZE (Buffer) - 1)) {
      Chunk = (INT32)(ARRAY_SIZE (Buffer) - 1);
    }

    SetMem16 (Buffer, Chunk * sizeof (CHAR16), Char);
    Buffer[Chunk] = L'\0';

    UiRendererWriteText (Buffer);
    Index += Chunk;
  }
}

VOID
EFIAPI
UiRenderPadTo (
  IN INT32 Col
  )
{
  INT32 Limit;

  if (mCurRow < 0 || mCurRow >= mRows) {
    return;
  }

  Limit = UiRenderRowLimit (mCurRow);
  Col = UiRenderClamp (Col, 0, Limit);

  if (mCurColumn < Col && mCurColumn < Limit) {
    UiRenderRepeatChar (L' ', Col - mCurColumn);
  }
}

INT32
EFIAPI
UiRenderStrLen (
  IN CONST CHAR16 *Str
  )
{
  INT32 Len;

  Len = 0;

  if (Str != NULL) {
    while (Str[Len] != L'\0' && Len < MAX_INT32) {
      Len++;
    }
  }

  return Len;
}

VOID
EFIAPI
UiRenderDrawHLine (
  IN INT32 Row,
  IN INT32 StartCol,
  IN INT32 EndCol,
  IN CHAR16 LeftChar,
  IN CHAR16 FillChar,
  IN CHAR16 RightChar
  )
{
  EFI_STATUS                     Status;
  EFI_GRAPHICS_OUTPUT_PROTOCOL  *Gop;
  UINTN                          PixelX;
  UINTN                          PixelY;
  UINTN                          PixelWidth;

  (VOID)LeftChar;
  (VOID)FillChar;
  (VOID)RightChar;

  if (Row < 0 || Row >= mRows || StartCol < 0 ||
      EndCol > UiRenderRowLimit (Row) || EndCol <= StartCol) {
    return;
  }

  Status = UiRendererLocateGop (&Gop);
  if (EFI_ERROR (Status) || Gop == NULL ||
      Gop->Mode == NULL || Gop->Mode->Info == NULL) {
    return;
  }

  PixelX = (UINTN)(mOriginColumn + StartCol) * mCellWidth;
  PixelY = (UINTN)(mOriginRow + Row) * mCellHeight +
           mCellHeight / 2;
  PixelWidth = (UINTN)(EndCol - StartCol) * mCellWidth;

  (VOID)UiRendererFillRect (
          Gop,
          PixelX,
          PixelY,
          PixelWidth,
          1,
          UiRendererAttributeRgb (mTextAttribute, FALSE)
          );

  mCurColumn = EndCol;
  mCurRow    = Row;
}

EFI_STATUS
EFIAPI
UiRendererDrawOutline (
  IN INT32 Left,
  IN INT32 Top,
  IN INT32 Right,
  IN INT32 Bottom,
  IN UINTN Attribute
  )
{
  EFI_STATUS                     Status;
  EFI_GRAPHICS_OUTPUT_PROTOCOL  *Gop;
  UINTN                          X;
  UINTN                          Y;
  UINTN                          Width;
  UINTN                          Height;
  UINTN                          Thickness;
  UINT32                         Rgb;

  if (Left < 0 || Top < 0 || Right < Left || Bottom < Top ||
      Right >= mColumns || Bottom >= mRows) {
    return EFI_INVALID_PARAMETER;
  }

  Status = UiRendererLocateGop (&Gop);
  if (EFI_ERROR (Status) || Gop == NULL ||
      Gop->Mode == NULL || Gop->Mode->Info == NULL) {
    return EFI_NOT_READY;
  }

  X      = (UINTN)(mOriginColumn + Left) * mCellWidth;
  Y      = (UINTN)(mOriginRow + Top) * mCellHeight;
  Width  = (UINTN)(Right - Left + 1) * mCellWidth;
  Height = (UINTN)(Bottom - Top + 1) * mCellHeight;

  Thickness = 2;

  if (Thickness > Height / 2) {
    Thickness = Height / 2;
  }

  if (Thickness > Width / 2) {
    Thickness = Width / 2;
  }

  if (Thickness == 0) {
    Thickness = 1;
  }

  Rgb = UiRendererAttributeRgb (Attribute, FALSE);

  Status = UiRendererFillRect (Gop, X, Y, Width, Thickness, Rgb);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = UiRendererFillRect (
             Gop,
             X,
             Y + Height - Thickness,
             Width,
             Thickness,
             Rgb
             );
  if (EFI_ERROR (Status)) {
    return Status;
  }

  if (Height > 2 * Thickness) {
    Status = UiRendererFillRect (
               Gop,
               X,
               Y + Thickness,
               Thickness,
               Height - 2 * Thickness,
               Rgb
               );
    if (EFI_ERROR (Status)) {
      return Status;
    }

    Status = UiRendererFillRect (
               Gop,
               X + Width - Thickness,
               Y + Thickness,
               Thickness,
               Height - 2 * Thickness,
               Rgb
               );
  }

  return Status;
}

VOID
EFIAPI
UiRenderDrawBoxTitle (
  IN INT32 Row,
  IN INT32 StartCol,
  IN INT32 EndCol,
  IN CONST CHAR16 *Title
  )
{
  INT32  Width;
  INT32  TitleLen;
  INT32  Pad;
  CHAR16 TitleBuffer[256];

  if (Row < 0 || Row >= mRows || StartCol < 0 ||
      EndCol <= StartCol + 1 || Title == NULL) {
    return;
  }

  if (EndCol >= UiRenderRowLimit (Row)) {
    EndCol = UiRenderRowLimit (Row) - 1;
  }

  if (EndCol <= StartCol + 1 ||
      !UiRenderSetCursor (StartCol, Row)) {
    return;
  }

  Width = EndCol - StartCol + 1;
  TitleLen = UiRenderStrLen (Title);

  if (TitleLen > Width - 4) {
    TitleLen = Width - 4;
  }

  if (TitleLen < 0) {
    TitleLen = 0;
  }

  if (TitleLen >= (INT32)ARRAY_SIZE (TitleBuffer)) {
    TitleLen = (INT32)ARRAY_SIZE (TitleBuffer) - 1;
  }

  UiRenderColor (WS_COLOR_DIM);
  UiRenderWriteString (L"+");

  if (TitleLen > 0) {
    UiRenderWriteString (L" ");
    UiRenderColor (WS_COLOR_HEADER);

    CopyMem (TitleBuffer, Title, (UINTN)TitleLen * sizeof (CHAR16));
    TitleBuffer[TitleLen] = L'\0';
    UiRenderWriteString (TitleBuffer);

    UiRenderColor (WS_COLOR_DIM);
    UiRenderWriteString (L" ");
  }

  Pad = Width - (TitleLen + 4);

  if (TitleLen == 0) {
    Pad = Width - 2;
  }

  if (Pad > 0) {
    UiRenderRepeatChar (L'-', Pad);
  }

  UiRenderWriteString (L"+");
  UiRenderResetColor ();
}

VOID
EFIAPI
UiRenderDrawBoxEnd (
  IN INT32 Row,
  IN INT32 StartCol,
  IN INT32 EndCol
  )
{
  if (EndCol < MAX_INT32) {
    UiRenderDrawHLine (
      Row,
      StartCol,
      EndCol + 1,
      L'+',
      L'-',
      L'+'
      );
  }
}

VOID
EFIAPI
UiRenderDrawProgressBar (
  IN INT32 Row,
  IN INT32 Col,
  IN INT32 Width,
  IN UINT8 Percent
  )
{
  INT32 FillWidth;
  INT32 BarWidth;

  if (Row < 0 || Row >= mRows || Col < 0 ||
      Col >= UiRenderRowLimit (Row)) {
    return;
  }

  if (Width < 8) {
    Width = 8;
  }

  if (Percent > 100) {
    Percent = 100;
  }

  if (Width > UiRenderRowLimit (Row) - Col) {
    Width = UiRenderRowLimit (Row) - Col;
  }

  if (Width < 8 || !UiRenderSetCursor (Col, Row)) {
    return;
  }

  BarWidth = Width - 7;

  if (BarWidth < 1) {
    BarWidth = 1;
  }

  FillWidth = (BarWidth * (UINT32)Percent) / 100;

  UiRenderColor (WS_COLOR_DIM);
  UiRenderWriteString (L"[");

  UiRenderColor (WS_COLOR_CYAN);
  UiRenderRepeatChar (L'=', FillWidth);

  if (Percent < 100 && FillWidth < BarWidth) {
    UiRenderWriteString (L">");
    FillWidth++;
  }

  UiRenderColor (WS_COLOR_DIM);
  UiRenderRepeatChar (L' ', BarWidth - FillWidth);
  UiRenderWriteString (L"]");

  UiRenderColor (WS_COLOR_CYAN);
  UiRenderPrintf (L" %3u%%", Percent);
  UiRenderResetColor ();
}

VOID
EFIAPI
UiRenderDrawBarGraph (
  IN INT32 Row,
  IN INT32 Col,
  IN INT32 Width,
  IN UINT8 Percent
  )
{
  INT32 FillWidth;

  if (Row < 0 || Row >= mRows || Col < 0 ||
      Col >= UiRenderRowLimit (Row)) {
    return;
  }

  if (Width < 1) {
    Width = 1;
  }

  if (Percent > 100) {
    Percent = 100;
  }

  if (Width > UiRenderRowLimit (Row) - Col - 2) {
    Width = UiRenderRowLimit (Row) - Col - 2;
  }

  if (Width < 1 || !UiRenderSetCursor (Col, Row)) {
    return;
  }

  FillWidth = (Width * (UINT32)Percent) / 100;

  UiRenderColor (WS_COLOR_DIM);
  UiRenderWriteString (L"[");

  UiRenderColor (WS_COLOR_CYAN);
  UiRenderRepeatChar (L'=', FillWidth);

  UiRenderColor (WS_COLOR_DIM);
  UiRenderRepeatChar (L' ', Width - FillWidth);
  UiRenderWriteString (L"]");

  UiRenderResetColor ();
}