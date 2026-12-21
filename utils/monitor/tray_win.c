/* Compact traffic graph for the Windows notification-area icon. */

#include "guilib.h"
#include "hbapi.h"
#include "hbapiitm.h"
#include <windows.h>
#include <stdlib.h>

#define TRAY_GRAPH_SIZE 32

HB_FUNC( LETO_MONITOR_LANGUAGE )
{
   WORD language = PRIMARYLANGID( GetUserDefaultUILanguage() );
   const char *code = "pt";

   switch( language )
   {
      case 0x09: code = "en"; break; /* English */
      case 0x04: code = "zh"; break; /* Chinese */
      case 0x0C: code = "fr"; break; /* French */
      case 0x0A: code = "es"; break; /* Spanish */
      case 0x10: code = "it"; break; /* Italian */
      case 0x39: code = "hi"; break; /* Hindi */
      case 0x19: code = "ru"; break; /* Russian */
      case 0x16: code = "pt"; break; /* Portuguese */
   }

   hb_retc( code );
}

static void tray_set_pixel( DWORD *pixels, int x, int y, COLORREF color )
{
   DWORD value;

   if( x < 0 || x >= TRAY_GRAPH_SIZE || y < 0 || y >= TRAY_GRAPH_SIZE )
      return;

   value = ( ( DWORD ) GetRValue( color ) << 16 ) |
           ( ( DWORD ) GetGValue( color ) << 8 ) | ( DWORD ) GetBValue( color );
   pixels[ y * TRAY_GRAPH_SIZE + x ] = value;
}

static void tray_draw_line( DWORD *pixels, int x0, int y0, int x1, int y1,
                            COLORREF color )
{
   int dx = abs( x1 - x0 );
   int sx = x0 < x1 ? 1 : -1;
   int dy = -abs( y1 - y0 );
   int sy = y0 < y1 ? 1 : -1;
   int error = dx + dy;

   for( ;; )
   {
      tray_set_pixel( pixels, x0, y0, color );
      tray_set_pixel( pixels, x0, y0 + 1, color );
      if( x0 == x1 && y0 == y1 )
         break;
      {
         int twiceError = 2 * error;
         if( twiceError >= dy )
         {
            error += dy;
            x0 += sx;
         }
         if( twiceError <= dx )
         {
            error += dx;
            y0 += sy;
         }
      }
   }
}

static void tray_draw_series( DWORD *pixels, PHB_ITEM values, double maximum,
                              COLORREF color )
{
   HB_SIZE count = values ? hb_arrayLen( values ) : 0;
   HB_SIZE i;
   int previousX = 0, previousY = 0;

   if( count == 0 )
      return;

   for( i = 0; i < count; ++i )
   {
      double value = hb_arrayGetND( values, i + 1 );
      int x = count == 1 ? TRAY_GRAPH_SIZE / 2 :
              2 + ( int ) ( i * ( TRAY_GRAPH_SIZE - 5 ) / ( count - 1 ) );
      int y = TRAY_GRAPH_SIZE - 3 -
              ( int ) ( value * ( TRAY_GRAPH_SIZE - 7 ) / maximum );

      if( y < 2 )
         y = 2;
      if( y > TRAY_GRAPH_SIZE - 3 )
         y = TRAY_GRAPH_SIZE - 3;

      if( i == 0 )
         tray_set_pixel( pixels, x, y, color );
      else
         tray_draw_line( pixels, previousX, previousY, x, y, color );

      previousX = x;
      previousY = y;
   }
}

HB_FUNC( LETO_MONITOR_GRAPHICON )
{
   PHB_ITEM downloads = hb_param( 1, HB_IT_ARRAY );
   PHB_ITEM uploads = hb_param( 2, HB_IT_ARRAY );
   HB_BOOL offline = hb_parl( 3 );
   HB_SIZE i;
   double maximum = 0.0;
   BITMAPINFO bitmapInfo;
   HBITMAP colorBitmap, maskBitmap;
   DWORD *pixels = NULL;
   BYTE maskBits[ TRAY_GRAPH_SIZE * 4 ];
   ICONINFO iconInfo;
   HICON icon;

   for( i = 0; downloads && i < hb_arrayLen( downloads ); ++i )
   {
      double value = hb_arrayGetND( downloads, i + 1 );
      if( value > maximum )
         maximum = value;
   }
   for( i = 0; uploads && i < hb_arrayLen( uploads ); ++i )
   {
      double value = hb_arrayGetND( uploads, i + 1 );
      if( value > maximum )
         maximum = value;
   }
   if( maximum <= 0.0 )
      maximum = 1.0;

   ZeroMemory( &bitmapInfo, sizeof( bitmapInfo ) );
   bitmapInfo.bmiHeader.biSize = sizeof( BITMAPINFOHEADER );
   bitmapInfo.bmiHeader.biWidth = TRAY_GRAPH_SIZE;
   bitmapInfo.bmiHeader.biHeight = -TRAY_GRAPH_SIZE;
   bitmapInfo.bmiHeader.biPlanes = 1;
   bitmapInfo.bmiHeader.biBitCount = 32;
   bitmapInfo.bmiHeader.biCompression = BI_RGB;
   colorBitmap = CreateDIBSection( NULL, &bitmapInfo, DIB_RGB_COLORS,
                                   ( void ** ) &pixels, NULL, 0 );
   if( ! colorBitmap || ! pixels )
   {
      if( colorBitmap )
         DeleteObject( colorBitmap );
      HB_RETHANDLE( NULL );
      return;
   }

   for( i = 0; i < TRAY_GRAPH_SIZE * TRAY_GRAPH_SIZE; ++i )
      pixels[ i ] = 0x001D2227UL;
   tray_draw_line( pixels, 1, TRAY_GRAPH_SIZE - 2,
                   TRAY_GRAPH_SIZE - 2, TRAY_GRAPH_SIZE - 2,
                   RGB( 94, 101, 106 ) );

   if( offline )
   {
      tray_draw_line( pixels, 9, 9, 22, 22, RGB( 240, 65, 65 ) );
      tray_draw_line( pixels, 22, 9, 9, 22, RGB( 240, 65, 65 ) );
   }
   else
   {
      tray_draw_series( pixels, downloads, maximum, RGB( 61, 169, 233 ) );
      tray_draw_series( pixels, uploads, maximum, RGB( 244, 119, 80 ) );
   }

   ZeroMemory( maskBits, sizeof( maskBits ) );
   maskBitmap = CreateBitmap( TRAY_GRAPH_SIZE, TRAY_GRAPH_SIZE, 1, 1, maskBits );
   if( ! maskBitmap )
   {
      DeleteObject( colorBitmap );
      HB_RETHANDLE( NULL );
      return;
   }

   ZeroMemory( &iconInfo, sizeof( iconInfo ) );
   iconInfo.fIcon = TRUE;
   iconInfo.hbmColor = colorBitmap;
   iconInfo.hbmMask = maskBitmap;
   icon = CreateIconIndirect( &iconInfo );
   DeleteObject( maskBitmap );
   DeleteObject( colorBitmap );
   HB_RETHANDLE( icon );
}

HB_FUNC( LETO_MONITOR_DESTROYICON )
{
   HICON icon = ( HICON ) HB_PARHANDLE( 1 );
   if( icon )
      hb_retl( DestroyIcon( icon ) != 0 );
   else
      hb_retl( TRUE );
}
