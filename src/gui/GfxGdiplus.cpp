/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: Simplified BSD (see COPYING.BSD) */

// The gdiplus implementation of Gfx. Everything is anti-aliased and text is
// laid out by gdiplus, so it looks the same as the parts of the app that
// already drew with gdiplus (tabs, close buttons, the selection toolbar).
//
// It still draws into an HDC, because that is how gdiplus reaches a window, but
// the HDC never leaves this file: no caller does gdi drawing on it.
//
// Caveat: our layout code measures text with gdi metrics
// (PlatformFontMeasureText -> DrawText), and gdiplus lays the same string out a
// little wider. A control sized to exactly fit its label therefore hands us a
// rect the text doesn't quite fit in. kGdiplusTextSlack absorbs the usual case;
// the longest labels can still end up with an "…" that the gdi implementation
// wouldn't add. Measuring through Gfx::MeasureText() would remove the mismatch.

#include "base/Base.h"

#include "base/GdiPlusUtil.h"
#include "base/Pixmap.h"
#include "base/AutoWin.h"
#include "base/Win.h"

#include "gui/PlatformFont.h"
#include "gui/Gfx.h"

using Gdiplus::Graphics;
using Gdiplus::GraphicsPath;
using Gdiplus::Pen;
using Gdiplus::SolidBrush;
using Gdiplus::StringFormat;

GfxGdiplus::GfxGdiplus(HDC hdc) {
    this->hdc = hdc;
    gfx = new Graphics(hdc);
    ownsGfx = true;
    InitGraphicsMode(gfx);
    textColor = hdc ? GetTextColor(hdc) : 0;
}

GfxGdiplus::GfxGdiplus(Graphics* g) {
    gfx = g;
    ownsGfx = false;
}

GfxGdiplus::~GfxGdiplus() {
    if (ownsGfx) {
        delete gfx;
    }
}

// how much wider than its rect a string may lay out before it is ellipsized;
// covers the gdi-measure / gdiplus-draw mismatch, not a real overflow
constexpr int kGdiplusTextSlack = 4;

static Gdiplus::Color ToGdipColor(Color col, u8 alpha = 255) {
    return {alpha, GetRValue(col), GetGValue(col), GetBValue(col)};
}

void GfxGdiplus::FillRect(const Rect& r, Color col) {
    if (ColorSkipsPaint(col) || r.IsEmpty()) {
        return;
    }
    SolidBrush br(ToGdipColor(col));
    // a solid fill has nothing to anti-alias and half-covered edge pixels would
    // let the old content show through
    Gdiplus::SmoothingMode prev = gfx->GetSmoothingMode();
    gfx->SetSmoothingMode(Gdiplus::SmoothingModeNone);
    gfx->FillRectangle(&br, ToGdipRect(r));
    gfx->SetSmoothingMode(prev);
}

void GfxGdiplus::FillRects(const Rect* rects, int count, Color col, u8 alpha, int outlineWidth) {
    if (ColorSkipsPaint(col) || count <= 0) {
        return;
    }
    GraphicsPath path(Gdiplus::FillModeWinding);
    for (int i = 0; i < count; i++) {
        if (!rects[i].IsEmpty()) {
            path.AddRectangle(ToGdipRect(rects[i]));
        }
    }
    SolidBrush brush(ToGdipColor(col, alpha));
    gfx->FillPath(&brush, &path);
    if (outlineWidth > 0) {
        path.Outline(nullptr, 0.2f);
        Pen pen(ToGdipColor(kColBlack, alpha), (float)outlineWidth);
        gfx->DrawPath(&pen, &path);
    }
}

void GfxGdiplus::FillQuads(const Point* pts, int nQuads, Color col, u8 alpha, int outlineWidth) {
    if (ColorSkipsPaint(col) || nQuads <= 0 || !pts) {
        return;
    }
    GraphicsPath path(Gdiplus::FillModeWinding);
    for (int i = 0; i < nQuads; i++) {
        const Point* p = pts + ((ptrdiff_t)i * 4);
        Gdiplus::Point gp[4] = {{p[0].x, p[0].y}, {p[1].x, p[1].y}, {p[2].x, p[2].y}, {p[3].x, p[3].y}};
        path.AddPolygon(gp, 4);
    }
    SolidBrush brush(ToGdipColor(col, alpha));
    gfx->FillPath(&brush, &path);
    if (outlineWidth > 0) {
        path.Outline(nullptr, 0.2f);
        Pen pen(ToGdipColor(kColBlack, alpha), (float)outlineWidth);
        gfx->DrawPath(&pen, &path);
    }
}

void GfxGdiplus::DrawRect(const Rect& r, Color col, int thickness) {
    if (ColorSkipsPaint(col) || r.IsEmpty() || thickness < 1) {
        return;
    }
    Pen pen(ToGdipColor(col), (float)thickness);
    // gdiplus centers the stroke on the path, so inset by half of it to keep
    // the whole outline inside the rect
    float half = (float)thickness / 2.0f;
    Gdiplus::RectF rf((float)r.x + half, (float)r.y + half, (float)r.dx - (float)thickness,
                      (float)r.dy - (float)thickness);
    Gdiplus::SmoothingMode prev = gfx->GetSmoothingMode();
    gfx->SetSmoothingMode(Gdiplus::SmoothingModeNone);
    gfx->DrawRectangle(&pen, rf);
    gfx->SetSmoothingMode(prev);
}

void GfxGdiplus::DrawDashedRect(const Rect& r, Color col) {
    if (ColorSkipsPaint(col) || r.IsEmpty()) {
        return;
    }
    Pen pen(ToGdipColor(col));
    pen.SetDashStyle(Gdiplus::DashStyleDash);
    Gdiplus::SmoothingMode prev = gfx->GetSmoothingMode();
    gfx->SetSmoothingMode(Gdiplus::SmoothingModeNone);
    gfx->DrawRectangle(&pen, r.x, r.y, r.dx, r.dy);
    gfx->SetSmoothingMode(prev);
}

// `d` is the diameter of the corner circles (see the same helper in Gfx.cpp)
static void AddRoundedRectPath(GraphicsPath& path, const Rect& rc, int d) {
    path.AddArc(rc.x, rc.y, d, d, 180, 90);
    path.AddArc(rc.x + rc.dx - d - 1, rc.y, d, d, 270, 90);
    path.AddArc(rc.x + rc.dx - d - 1, rc.y + rc.dy - d - 1, d, d, 0, 90);
    path.AddArc(rc.x, rc.y + rc.dy - d - 1, d, d, 90, 90);
    path.CloseFigure();
}

void GfxGdiplus::FillRoundedRect(const Rect& r, int radius, Color fill, Color border) {
    if (r.IsEmpty()) {
        return;
    }
    if (radius <= 0) {
        FillRect(r, fill);
        DrawRect(r, border);
        return;
    }
    gfx->SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    GraphicsPath path;
    AddRoundedRectPath(path, r, radius);
    if (!ColorSkipsPaint(fill)) {
        SolidBrush br(ToGdipColor(fill));
        gfx->FillPath(&br, &path);
    }
    if (!ColorSkipsPaint(border)) {
        Pen pen(ToGdipColor(border), 1);
        gfx->DrawPath(&pen, &path);
    }
}

void GfxGdiplus::FillEllipse(const Rect& r, Color col, u8 alpha) {
    if (ColorSkipsPaint(col) || r.IsEmpty()) {
        return;
    }
    gfx->SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    SolidBrush br(ToGdipColor(col, alpha));
    gfx->FillEllipse(&br, r.x, r.y, r.dx - 1, r.dy - 1);
}

void GfxGdiplus::DrawLine(const Rect& r, Color col, int thickness) {
    if (col == kColorUnset) {
        col = textColor;
    }
    Rect r2 = r;
    if (r2.dy == 0) {
        r2.dy = thickness;
    } else if (r2.dx == 0) {
        r2.dx = thickness;
    }
    // a horizontal / vertical line is a thin rect: drawn as a fill it lands on
    // whole pixels instead of being smeared over two rows
    FillRect(r2, col);
}

void GfxGdiplus::DrawLineAA(Point p1, Point p2, Color col, float thickness, u8 alpha) {
    if (col == kColorUnset) {
        col = textColor;
    }
    gfx->SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    Pen pen(ToGdipColor(col, alpha), thickness);
    gfx->DrawLine(&pen, p1.x, p1.y, p2.x, p2.y);
}

void GfxGdiplus::DrawFocusRect(const Rect& r) {
    if (r.IsEmpty()) {
        return;
    }
    Pen pen(ToGdipColor(textColor));
    pen.SetDashStyle(Gdiplus::DashStyleDot);
    Gdiplus::SmoothingMode prev = gfx->GetSmoothingMode();
    gfx->SetSmoothingMode(Gdiplus::SmoothingModeNone);
    gfx->DrawRectangle(&pen, r.x, r.y, r.dx - 1, r.dy - 1);
    gfx->SetSmoothingMode(prev);
}

// Built on GenericTypographic, not GenericDefault: the default format pads the
// layout rect by about a sixth of an em on each side, so a rect measured to fit
// the text (our layout code measures with gdi metrics) came up short and every
// label was clipped or ellipsized.
static void InitStringFormat(StringFormat& sf, u32 flags) {
    int ff = 0;
    bool wrap = (flags & gfxTextWrap) != 0;
    // gdiplus wraps to the layout rect by default; gdi's DrawText only does it
    // when asked, and that is the behavior the flags describe
    if (!wrap) {
        ff |= Gdiplus::StringFormatFlagsNoWrap;
    }
    // text that can't be ellipsized isn't clipped either, same as the gdi side
    bool ellipsis = (flags & (gfxTextEllipsis | gfxTextPathEllipsis)) != 0;
    if ((!ellipsis && !wrap) || (flags & gfxTextNoClip)) {
        ff |= Gdiplus::StringFormatFlagsNoClip;
    }
    if (flags & gfxTextRtl) {
        ff |= Gdiplus::StringFormatFlagsDirectionRightToLeft;
    }
    sf.SetFormatFlags(ff);

    if (flags & gfxTextPathEllipsis) {
        sf.SetTrimming(Gdiplus::StringTrimmingEllipsisPath);
    } else if (flags & gfxTextEllipsis) {
        sf.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    } else {
        sf.SetTrimming(Gdiplus::StringTrimmingNone);
    }

    if (flags & gfxTextCenter) {
        sf.SetAlignment(Gdiplus::StringAlignmentCenter);
    } else if (GfxTextAlignToReadingStart(flags)) {
        sf.SetAlignment(Gdiplus::StringAlignmentNear);
    } else {
        sf.SetAlignment(Gdiplus::StringAlignmentFar);
    }
    bool vcenter = !wrap && (flags & gfxTextVCenter) != 0;
    sf.SetLineAlignment(vcenter ? Gdiplus::StringAlignmentCenter : Gdiplus::StringAlignmentNear);
}

// Prefer the interned gdiplus font. Adopted HFONTs get one at intern time
// from the family name; Font(hdc, HFONT) is only the last resort (and is
// then cached on the PlatformFont). Sets *owned when the caller must free.
Gdiplus::Font* GfxGdiplus::GetGdiplusFont(PlatformFont* font, bool* owned) {
    *owned = false;
    Gdiplus::Font* f = font ? font->GetGdiplusFont() : nullptr;
    if (f) {
        return f;
    }
    // no font (or one adopted from an HFONT): fall back to what the dc has
    // selected, which is what the gdi implementation draws with
    HFONT hf = font ? font->GetHFont() : nullptr;
    if (!hf && hdc) {
        hf = (HFONT)GetCurrentObject(hdc, OBJ_FONT);
    }
    if (!hf) {
        return nullptr;
    }
    if (hdc) {
        f = new Gdiplus::Font(hdc, hf);
    } else {
        AutoReleaseDC screenDc(nullptr);
        f = new Gdiplus::Font(screenDc, hf);
    }
    if (f->GetLastStatus() != Gdiplus::Ok) {
        delete f;
        return nullptr;
    }
    // Font(hdc, HFONT) enumerates the font catalog; keep the result on the
    // interned PlatformFont so tab / UI paints don't pay that on every draw
    if (font) {
        font->gdiFont = f;
        *owned = false;
        return f;
    }
    *owned = true;
    return f;
}

static bool HasNonAscii(WStr ws) {
    for (int i = 0; i < len(ws); i++) {
        if (ws.s[i] >= 0x80) {
            return true;
        }
    }
    return false;
}

static bool FontCoversAllGlyphs(HFONT hf, WStr ws) {
    int n = len(ws);
    if (!hf || n == 0) {
        return false;
    }
    AutoReleaseDC screenDc(nullptr);
    AutoRestoreFont prev(screenDc, hf);
    WORD stackGids[256];
    WORD* gids = (n <= dimofi(stackGids)) ? stackGids : AllocArrayTemp<WORD>(n);
    if (!gids) {
        return false;
    }
    DWORD res = GetGlyphIndicesW(screenDc, ws.s, n, gids, GGI_MARK_NONEXISTING_GLYPHS);
    if (res == GDI_ERROR) {
        return false;
    }
    for (int i = 0; i < n; i++) {
        if (gids[i] == 0xFFFF) {
            return false;
        }
    }
    return true;
}

static uint ToGdiDrawTextFmt(u32 flags) {
    uint fmt = DT_NOPREFIX;
    bool wrap = (flags & gfxTextWrap) != 0;
    bool ellipsis = (flags & (gfxTextEllipsis | gfxTextPathEllipsis)) != 0;
    if (wrap) {
        fmt |= DT_WORDBREAK;
    }
    if (flags & gfxTextPathEllipsis) {
        fmt |= DT_PATH_ELLIPSIS;
    } else if (flags & gfxTextEllipsis) {
        fmt |= wrap ? DT_WORD_ELLIPSIS : DT_END_ELLIPSIS;
    }
    if (!wrap && (ellipsis || (flags & (gfxTextSingleLine | gfxTextVCenter)))) {
        fmt |= DT_SINGLELINE;
    }
    if (flags & gfxTextVCenter) {
        fmt |= DT_VCENTER;
    }
    if ((!ellipsis && !wrap) || (flags & gfxTextNoClip)) {
        fmt |= DT_NOCLIP;
    }
    if (flags & gfxTextRtl) {
        fmt |= DT_RTLREADING;
    }
    if (flags & gfxTextCenter) {
        fmt |= DT_CENTER;
    } else if (flags & gfxTextRight) {
        fmt |= DT_RIGHT;
    }
    return fmt;
}

static bool DrawTextGdiFallback(Graphics* gfx, HDC memberHdc, WStr ws, const Rect& r, u32 flags, PlatformFont* font,
                                Gdiplus::Font* gdipFont, Color col) {
    if (!gfx || len(ws) == 0) {
        return false;
    }
    HFONT hf = font ? font->GetHFont() : nullptr;
    HFONT tempFont = nullptr;
    if (!hf && gdipFont) {
        LOGFONTW lf{};
        if (gdipFont->GetLogFontW(gfx, &lf) == Gdiplus::Ok) {
            tempFont = CreateFontIndirectW(&lf);
            hf = tempFont;
        }
    }
    if (!hf && memberHdc) {
        hf = (HFONT)GetCurrentObject(memberHdc, OBJ_FONT);
    }

    bool fromGraphics = false;
    HDC dc = gfx->GetHDC();
    if (dc) {
        fromGraphics = true;
    } else {
        dc = memberHdc;
    }
    if (!dc) {
        if (tempFont) {
            DeleteObject(tempFont);
        }
        return false;
    }

    int prevBk = SetBkMode(dc, TRANSPARENT);
    COLORREF prevCol = SetTextColor(dc, col);
    HGDIOBJ prevFont = hf ? SelectObject(dc, hf) : nullptr;
    RECT rc = ToRECT(r);
    DrawTextW(dc, ws.s, len(ws), &rc, ToGdiDrawTextFmt(flags));
    if (prevFont) {
        SelectObject(dc, prevFont);
    }
    SetTextColor(dc, prevCol);
    if (prevBk != 0) {
        SetBkMode(dc, prevBk);
    }
    if (fromGraphics) {
        gfx->ReleaseHDC(dc);
    }
    if (tempFont) {
        DeleteObject(tempFont);
    }
    return true;
}

void GfxGdiplus::DrawText(Str s, const Rect& r, u32 flags, PlatformFont* font, Color col) {
    if (!gfx || r.IsEmpty() || len(s) == 0) {
        return;
    }
    bool ownsFont = false;
    Gdiplus::Font* f = GetGdiplusFont(font, &ownsFont);
    TempWStr ws = ToWStrTemp(s);
    if (HasNonAscii(ws)) {
        HFONT hf = font ? font->GetHFont() : nullptr;
        if (!hf && !f && hdc) {
            hf = (HFONT)GetCurrentObject(hdc, OBJ_FONT);
        }
        if (!FontCoversAllGlyphs(hf, ws)) {
            Color c = (col == kColorUnset) ? textColor : col;
            if (DrawTextGdiFallback(gfx, hdc, ws, r, flags, font, f, c)) {
                if (ownsFont) {
                    delete f;
                }
                return;
            }
        }
    }
    if (!f) {
        return;
    }
    StringFormat sf(StringFormat::GenericTypographic());
    InitStringFormat(sf, flags);

    bool trims = (flags & (gfxTextEllipsis | gfxTextPathEllipsis)) && !(flags & gfxTextWrap);
    if (trims) {
        // the layout that produced `r` measured with gdi metrics, which run a
        // hair narrower than gdiplus lays the same string out. Without the
        // slack a label in a rect measured to fit it exactly gets an "…" anyway
        RectF bbox = MeasureTextAccurate(gfx, f, ws);
        if ((int)bbox.dx <= r.dx + kGdiplusTextSlack) {
            sf.SetTrimming(Gdiplus::StringTrimmingNone);
            sf.SetFormatFlags(sf.GetFormatFlags() | Gdiplus::StringFormatFlagsNoClip);
        }
    }

    SolidBrush br(ToGdipColor(col == kColorUnset ? textColor : col));
    gfx->DrawString(ws.s, ws.len, f, ToGdipRectF(r), &sf, &br);
    if (ownsFont) {
        delete f;
    }
}

void GfxGdiplus::DrawTextAt(Str s, Point pos, u32 flags, PlatformFont* font, Color col) {
    if (!gfx || len(s) == 0) {
        return;
    }
    bool ownsFont = false;
    Gdiplus::Font* f = GetGdiplusFont(font, &ownsFont);
    TempWStr ws = ToWStrTemp(s);
    if (HasNonAscii(ws)) {
        HFONT hf = font ? font->GetHFont() : nullptr;
        if (!hf && !f && hdc) {
            hf = (HFONT)GetCurrentObject(hdc, OBJ_FONT);
        }
        if (!FontCoversAllGlyphs(hf, ws)) {
            Rect r = {pos.x, pos.y, 0, 0};
            u32 fl = (flags & gfxTextRtl) | gfxTextSingleLine | gfxTextNoClip;
            Color c = (col == kColorUnset) ? textColor : col;
            if (DrawTextGdiFallback(gfx, hdc, ws, r, fl, font, f, c)) {
                if (ownsFont) {
                    delete f;
                }
                return;
            }
        }
    }
    if (!f) {
        return;
    }
    // the typographic format has no side bearing, so the glyphs start exactly
    // at the point (GenericDefault insets them by about a sixth of an em)
    StringFormat sf(StringFormat::GenericTypographic());
    int ff = Gdiplus::StringFormatFlagsNoWrap | Gdiplus::StringFormatFlagsNoClip;
    if (flags & gfxTextRtl) {
        ff |= Gdiplus::StringFormatFlagsDirectionRightToLeft;
    }
    sf.SetFormatFlags(ff);
    SolidBrush br(ToGdipColor(col == kColorUnset ? textColor : col));
    gfx->DrawString(ws.s, ws.len, f, Gdiplus::PointF((float)pos.x, (float)pos.y), &sf, &br);
    if (ownsFont) {
        delete f;
    }
}

// measures on a screen dc, for callers that only lay text out
Size GdiplusMeasureText(PlatformFont* font, Str s) {
    AutoReleaseDC dc(nullptr);
    GfxGdiplus gfx(dc);
    return gfx.MeasureText(s, font);
}

Size GfxGdiplus::MeasureText(Str s, PlatformFont* font) {
    if (!gfx || len(s) == 0) {
        return {};
    }
    TempWStr ws = ToWStrTemp(s);
    if (HasNonAscii(ws)) {
        HFONT hf = font ? font->GetHFont() : nullptr;
        if (!FontCoversAllGlyphs(hf, ws)) {
            AutoReleaseDC screenDc(nullptr);
            return HdcMeasureText(screenDc, s, 4096, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX | DT_NOCLIP, hf);
        }
    }
    bool ownsFont = false;
    Gdiplus::Font* f = GetGdiplusFont(font, &ownsFont);
    if (!f) {
        return {};
    }
    RectF bbox = MeasureTextAccurate(gfx, f, ws);
    if (ownsFont) {
        delete f;
    }
    return {(int)lroundf(bbox.dx), (int)lroundf(bbox.dy)};
}

void GfxGdiplus::DrawPixmap(Pixmap* px, const Rect& r) {
    if (!px || r.IsEmpty()) {
        return;
    }
    Gdiplus::Bitmap* bmp = WrapPixmapGdiplus(px);
    if (!bmp) {
        return;
    }
    gfx->DrawImage(bmp, ToGdipRect(r), 0, 0, px->width, px->height, Gdiplus::UnitPixel);
    delete bmp;
}

void GfxGdiplus::PushClip(const Rect& r) {
    Gdiplus::GraphicsState st = gfx->Save();
    VecAppend(savedStates, (u32)st);
    gfx->SetClip(ToGdipRect(r), Gdiplus::CombineModeIntersect);
}

void GfxGdiplus::PopClip() {
    int n = len(savedStates);
    if (n == 0) {
        ReportIf(true);
        return;
    }
    u32 st = VecPop(savedStates);
    gfx->Restore((Gdiplus::GraphicsState)st);
}

// gdiplus doesn't pick up the window's orientation from the device context, so
// a gdiplus surface is never mirrored and there is nothing to turn off
bool GfxGdiplus::SetMirrored(bool) {
    return false;
}
