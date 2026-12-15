// Chinese character and Unicode symbol rendering (R5):
// Generates a test PDF containing unembedded Simplified Chinese, Traditional
// Chinese, rare Hanzi, Unicode symbols (→ ∑ ∫ ≤ ≠ ∞ ✓ ★ ▲ ─ │ 📄 💡), and a
// FreeText annotation ("总结全文 ✓ → ∑"), plus an EPUB using font fallback.
// Renders pages via TestConvertToImages, verifies non-zero ink in every region,
// and saves PNG/BMP artifacts for visual inspection.
//
// Run: bun tests/cjk-unicode-rendering.ts [--no-build]

import { existsSync, mkdirSync, rmSync, writeFileSync } from "node:fs";
import { join } from "node:path";
import { ControlClient, ControlCommand } from "./control.ts";
import { IS_WIN } from "./host.ts";
import {
  assemblePdf,
  extractPageText,
  loadPng,
  makeZip,
  pngPixel,
  type PngImage,
  runStandalone,
  tmpPath,
} from "./util.ts";
import { killAndWait, launchControlled } from "./win-automation.ts";

const DPI = 150;
const PAGE_W = 612;
const PAGE_H = 792;
const INK_SUM_THRESHOLD = 650; // r + g + b below this is non-white ink

const SIMPLIFIED = "简体中文渲染测试总结全文";
const TRADITIONAL = "繁體中文測試閱讀文檔註解";
const RARE_HANZI = "龥䶮齉龗灪";
const SYMBOLS = "→∑∫≤≠∞✓★▲─│";
const EMOJI = "📄💡";
const FREETEXT_PREFIX = "总结全文";
const FREETEXT_SYMBOLS = "✓ → ∑";
const FREETEXT = `${FREETEXT_PREFIX} ${FREETEXT_SYMBOLS}`;
const MIXED_CJK_KANA_HANGUL = "总结全文 繁體 あいう 가나다";
const SYM_ASCII = "✓ 123 → (456) ∑ 789";
const LINE_CAPTION = "总结全文 💡 ✅ ⚠";

function toUtf16BeHex(text: string): string {
  let out = "";
  for (const ch of text) {
    const cp = ch.codePointAt(0)!;
    if (cp <= 0xffff) {
      out += cp.toString(16).toUpperCase().padStart(4, "0");
    } else {
      const v = cp - 0x10000;
      const hi = 0xd800 + (v >> 10);
      const lo = 0xdc00 + (v & 0x3ff);
      out += hi.toString(16).toUpperCase().padStart(4, "0");
      out += lo.toString(16).toUpperCase().padStart(4, "0");
    }
  }
  return out;
}

function makeToUnicodeCMap(chars: string[]): { hex: string; stream: string } {
  const mappings: string[] = [];
  let hex = "";
  for (let i = 0; i < chars.length; i++) {
    const cid = (i + 1).toString(16).toUpperCase().padStart(4, "0");
    hex += cid;
    mappings.push(`<${cid}> <${toUtf16BeHex(chars[i]!)}>`);
  }
  const body =
    `/CIDInit /ProcSet findresource begin\n` +
    `12 dict begin\n` +
    `begincmap\n` +
    `/CIDSystemInfo << /Registry (Adobe) /Ordering (UCS) /Supplement 0 >> def\n` +
    `/CMapName /Adobe-Identity-UCS def\n` +
    `/CMapType 2 def\n` +
    `1 begincodespacerange\n<0000> <FFFF>\nendcodespacerange\n` +
    `${mappings.length} beginbfchar\n${mappings.join("\n")}\nendbfchar\n` +
    `endcmap\nCMapName currentdict /CMap defineresource pop\nend\nend\n`;
  return { hex, stream: `<< /Length ${body.length} >>\nstream\n${body}endstream` };
}

function unembeddedCidFontObjs(
  type0ObjNo: number,
  baseFont: string,
  encoding: string,
  ordering: string,
  supplement: number,
  toUnicodeObjNo?: number,
): string[] {
  const cidObjNo = type0ObjNo + 1;
  const fdObjNo = type0ObjNo + 2;
  const toUni = toUnicodeObjNo ? ` /ToUnicode ${toUnicodeObjNo} 0 R` : "";
  return [
    `<< /Type /Font /Subtype /Type0 /BaseFont /${baseFont} /Encoding /${encoding} /DescendantFonts [${cidObjNo} 0 R]${toUni} >>`,
    `<< /Type /Font /Subtype /CIDFontType2 /BaseFont /${baseFont} /CIDSystemInfo << /Registry (Adobe) /Ordering (${ordering}) /Supplement ${supplement} >> /FontDescriptor ${fdObjNo} 0 R /DW 1000 >>`,
    `<< /Type /FontDescriptor /FontName /${baseFont} /Flags 4 /FontBBox [0 -200 1000 900] /ItalicAngle 0 /Ascent 900 /Descent -200 /CapHeight 700 /StemV 80 >>`,
  ];
}

function makeTestPdf(): Buffer {
  const rareChars = [...RARE_HANZI];
  const symChars = [...SYMBOLS];
  const emojiChars = [...EMOJI];
  const rareUni = makeToUnicodeCMap(rareChars);
  const symUni = makeToUnicodeCMap(symChars);
  const emojiUni = makeToUnicodeCMap(emojiChars);

  const content = [
    `BT /F1 20 Tf 60 690 Td <${toUtf16BeHex(SIMPLIFIED)}> Tj ET`,
    `BT /F2 20 Tf 60 610 Td <${toUtf16BeHex(TRADITIONAL)}> Tj ET`,
    `BT /F3 20 Tf 60 530 Td <${rareUni.hex}> Tj ET`,
    `BT /F4 20 Tf 60 440 Td <${symUni.hex}> Tj ET`,
    `BT /F5 20 Tf 60 350 Td <${emojiUni.hex}> Tj ET`,
  ].join("\n");

  // Object layout:
  // 1: Catalog, 2: Pages, 3: Page 1, 4: Page 1 Content stream
  // 5..7: /F1 UnembeddedGB (UniGB-UTF16-H)
  // 8..10: /F2 UnembeddedCNS (UniCNS-UTF16-H)
  // 11..13: /F3 RareHanzi (Identity-H + ToUnicode 14)
  // 14: rare ToUnicode
  // 15..17: /F4 Symbols (Identity-H + ToUnicode 18)
  // 18: sym ToUnicode
  // 19..21: /F5 Emoji (Identity-H + ToUnicode 22)
  // 22: emoji ToUnicode
  // 23: Page 1 FreeText annot (no /AP, borderless, UTF-16BE /Contents)
  // 24: Page 2 (regression annotations 25..28)
  // 25: FreeText mixed Simplified+Traditional+Kana+Hangul
  // 26: FreeText symbol-only + ASCII digits/spaces
  // 27: FreeText /DA (/Symb 12 Tf 0 g)
  // 28: Line /Cap true with CJK + emoji caption
  const objs = [
    "<< /Type /Catalog /Pages 2 0 R >>",
    "<< /Type /Pages /Kids [3 0 R 24 0 R] /Count 2 >>",
    `<< /Type /Page /Parent 2 0 R /MediaBox [0 0 ${PAGE_W} ${PAGE_H}] /Resources << /Font << /F1 5 0 R /F2 8 0 R /F3 11 0 R /F4 15 0 R /F5 19 0 R >> >> /Contents 4 0 R /Annots [23 0 R] >>`,
    `<< /Length ${content.length} >>\nstream\n${content}\nendstream`,
    ...unembeddedCidFontObjs(5, "UnembeddedGBFont", "UniGB-UTF16-H", "GB1", 2),
    ...unembeddedCidFontObjs(8, "UnembeddedCNSFont", "UniCNS-UTF16-H", "CNS1", 4),
    ...unembeddedCidFontObjs(11, "SimSun", "Identity-H", "Identity", 0, 14),
    rareUni.stream,
    ...unembeddedCidFontObjs(15, "SegoeUISymbol", "Identity-H", "Identity", 0, 18),
    symUni.stream,
    ...unembeddedCidFontObjs(19, "SegoeUIEmoji", "Identity-H", "Identity", 0, 22),
    emojiUni.stream,
    `<< /Type /Annot /Subtype /FreeText /P 3 0 R /Rect [40 80 572 190] /DA (/Helv 22 Tf 0 0 0 rg) /Border [0 0 0] /BS << /W 0 >> /Contents <FEFF${toUtf16BeHex(FREETEXT)}> >>`,
    `<< /Type /Page /Parent 2 0 R /MediaBox [0 0 ${PAGE_W} ${PAGE_H}] /Annots [25 0 R 26 0 R 27 0 R 28 0 R] >>`,
    `<< /Type /Annot /Subtype /FreeText /P 24 0 R /Rect [40 620 572 720] /DA (/Helv 20 Tf 0 0 0 rg) /Border [0 0 0] /BS << /W 0 >> /Contents <FEFF${toUtf16BeHex(MIXED_CJK_KANA_HANGUL)}> >>`,
    `<< /Type /Annot /Subtype /FreeText /P 24 0 R /Rect [40 480 572 580] /DA (/Helv 20 Tf 0 0 0 rg) /Border [0 0 0] /BS << /W 0 >> /Contents <FEFF${toUtf16BeHex(SYM_ASCII)}> >>`,
    `<< /Type /Annot /Subtype /FreeText /P 24 0 R /Rect [40 350 400 440] /DA (/Symb 12 Tf 0 g) /Border [0 0 0] /BS << /W 0 >> /Contents <FEFF${toUtf16BeHex(FREETEXT_SYMBOLS)}> >>`,
    `<< /Type /Annot /Subtype /Line /P 24 0 R /Rect [70 180 530 290] /L [80 210 520 210] /C [0 0 0] /Cap true /BS << /W 2 >> /Contents <FEFF${toUtf16BeHex(LINE_CAPTION)}> >>`,
  ];
  return Buffer.from(assemblePdf(objs, { header: "%PDF-1.7\n" }), "latin1");
}

function makeFallbackEpub(): Buffer {
  const container =
    '<?xml version="1.0"?>\n<container version="1.0" xmlns="urn:oasis:names:tc:opendocument:xmlns:container">' +
    '<rootfiles><rootfile full-path="OEBPS/content.opf" media-type="application/oebps-package+xml"/></rootfiles></container>';
  const opf =
    '<?xml version="1.0" encoding="utf-8"?>\n<package xmlns="http://www.idpf.org/2007/opf" version="2.0">' +
    '<metadata xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:title>CJK Unicode</dc:title><dc:language>zh</dc:language></metadata>' +
    '<manifest><item id="c1" href="c1.xhtml" media-type="application/xhtml+xml"/></manifest>' +
    '<spine><itemref idref="c1"/></spine></package>';
  const xhtml =
    '<?xml version="1.0" encoding="utf-8"?>\n' +
    '<html xmlns="http://www.w3.org/1999/xhtml"><head><title>CJK Unicode</title></head>' +
    `<body style="margin:24px;background:#fff;color:#000;font-size:22px;">` +
    `<p>${SIMPLIFIED} ${TRADITIONAL} ${RARE_HANZI}</p>` +
    `<p>${FREETEXT} ${SYMBOLS} ${EMOJI}</p>` +
    `</body></html>`;
  const enc = new TextEncoder();
  return makeZip([
    { name: "mimetype", data: enc.encode("application/epub+zip"), store: true },
    { name: "META-INF/container.xml", data: enc.encode(container) },
    { name: "OEBPS/content.opf", data: enc.encode(opf) },
    { name: "OEBPS/c1.xhtml", data: enc.encode(xhtml) },
  ]);
}

function pdfRectToPngPx(img: PngImage, x0: number, y0: number, x1: number, y1: number) {
  const sx = img.w / PAGE_W;
  const sy = img.h / PAGE_H;
  return {
    x0: Math.max(0, Math.floor(x0 * sx)),
    y0: Math.max(0, Math.floor((PAGE_H - y1) * sy)),
    x1: Math.min(img.w, Math.ceil(x1 * sx)),
    y1: Math.min(img.h, Math.ceil((PAGE_H - y0) * sy)),
  };
}

function measureInk(img: PngImage, box: { x0: number; y0: number; x1: number; y1: number }) {
  let count = 0;
  let minX = img.w;
  let maxX = -1;
  let minY = img.h;
  let maxY = -1;
  for (let y = box.y0; y < box.y1; y++) {
    for (let x = box.x0; x < box.x1; x++) {
      const [r, g, b] = pngPixel(img, x, y);
      if (r + g + b < INK_SUM_THRESHOLD) {
        count++;
        if (x < minX) minX = x;
        if (x > maxX) maxX = x;
        if (y < minY) minY = y;
        if (y > maxY) maxY = y;
      }
    }
  }
  return { count, minX, maxX, minY, maxY };
}

async function convertPages(client: ControlClient, template: string, pages: string): Promise<void> {
  const res = await client.request(ControlCommand.TestConvertToImages, [template, pages, DPI]);
  if (res[0] !== 0 || !String(res[1] ?? "").startsWith("OK")) {
    throw new Error(`cjk-unicode-rendering: TestConvertToImages failed (${template}): ${String(res[1] ?? "")}`);
  }
}

export async function testit(): Promise<void> {
  if (!IS_WIN) {
    console.log("cjk-unicode-rendering: skipped, Windows system font test");
    return;
  }

  const outDir = tmpPath("cjk-unicode-rendering");
  rmSync(outDir, { recursive: true, force: true });
  mkdirSync(outDir, { recursive: true });
  const appdata = join(outDir, "appdata");
  mkdirSync(appdata, { recursive: true });
  writeFileSync(
    join(appdata, "SumatraPDF-settings.txt"),
    "UiLanguage = en\nRestoreSession = false\nShowStartPage = false\nCheckForUpdates = false\n",
  );

  const pdf = join(outDir, "cjk-unicode.pdf");
  writeFileSync(pdf, makeTestPdf());

  const extracted = extractPageText(pdf, 1);
  for (const snippet of ["总结全文", "繁體中文", "→", "∑", "✓"]) {
    if (!extracted.includes(snippet)) {
      throw new Error(`cjk-unicode-rendering: extracted text missing "${snippet}"\ngot: ${extracted}`);
    }
  }

  const pdfRun = await launchControlled(["-appdata", appdata, "-view", "single page", "-zoom", "fit page", pdf]);
  try {
    await pdfRun.client.waitForRenderIdle();
    await convertPages(pdfRun.client, join(outDir, "pdf-page-<N>.png"), "all");
    await convertPages(pdfRun.client, join(outDir, "pdf-page-<N>.bmp"), "all");
  } finally {
    pdfRun.client.close();
    await killAndWait(pdfRun.proc);
  }

  const pngPath = join(outDir, "pdf-page-1.png");
  const png2Path = join(outDir, "pdf-page-2.png");
  const bmpPath = join(outDir, "pdf-page-1.bmp");
  const bmp2Path = join(outDir, "pdf-page-2.bmp");
  if (!existsSync(pngPath) || !existsSync(png2Path) || !existsSync(bmpPath) || !existsSync(bmp2Path)) {
    throw new Error(`cjk-unicode-rendering: rendered PDF artifacts missing in ${outDir}`);
  }

  const img = loadPng(pngPath);
  const bands: { label: string; rect: [number, number, number, number]; minInk: number }[] = [
    { label: "Simplified Chinese (Adobe-GB1)", rect: [50, 675, 420, 725], minInk: 100 },
    { label: "Traditional Chinese (Adobe-CNS1)", rect: [50, 595, 420, 645], minInk: 100 },
    { label: "Rare Hanzi", rect: [50, 515, 250, 565], minInk: 40 },
    { label: "Unicode symbols (→ ∑ ∫ ≤ ≠ ∞ ✓ ★ ▲ ─ │)", rect: [50, 425, 420, 475], minInk: 80 },
    { label: "Emoji symbols (📄 💡)", rect: [50, 335, 160, 385], minInk: 20 },
    { label: "FreeText annotation (总结全文 ✓ → ∑)", rect: [42, 85, 568, 185], minInk: 80 },
  ];

  for (const b of bands) {
    const pxBox = pdfRectToPngPx(img, b.rect[0], b.rect[1], b.rect[2], b.rect[3]);
    const ink = measureInk(img, pxBox);
    console.log(
      `cjk-unicode-rendering: ${b.label}: ink=${ink.count} bbox=(${ink.minX},${ink.minY})-(${ink.maxX},${ink.maxY})`,
    );
    if (ink.count < b.minInk) {
      throw new Error(`cjk-unicode-rendering: "${b.label}" rendered insufficient ink (${ink.count} < ${b.minInk})`);
    }
  }

  // Verify the FreeText annotation has ink across both the leading Chinese phrase
  // and the trailing Unicode symbols (preventing silent symbol dropping / truncation).
  const ftBox = pdfRectToPngPx(img, 42, 85, 568, 185);
  const ftInk = measureInk(img, ftBox);
  const inkWidth = ftInk.maxX - ftInk.minX;
  if (inkWidth < 180) {
    throw new Error(
      `cjk-unicode-rendering: FreeText annotation ink width ${inkWidth}px is too narrow for "${FREETEXT}"`,
    );
  }
  const midX = ftInk.minX + Math.floor(inkWidth * 0.6);
  const leftInk = measureInk(img, { ...ftBox, x1: midX });
  const rightInk = measureInk(img, { ...ftBox, x0: midX });
  if (leftInk.count < 40 || rightInk.count < 20) {
    throw new Error(
      `cjk-unicode-rendering: FreeText missing Chinese or symbols (left=${leftInk.count}, right=${rightInk.count})`,
    );
  }

  // Page 2 regression annotations
  const img2 = loadPng(png2Path);

  // 1) Mixed Simplified + Traditional + Japanese Kana + Korean Hangul FreeText
  const mixedBox = pdfRectToPngPx(img2, 42, 622, 568, 718);
  const mixedInk = measureInk(img2, mixedBox);
  const mixedW = mixedInk.maxX - mixedInk.minX;
  console.log(
    `cjk-unicode-rendering: Mixed CJK+Kana+Hangul: ink=${mixedInk.count} bbox=(${mixedInk.minX},${mixedInk.minY})-(${mixedInk.maxX},${mixedInk.maxY})`,
  );
  if (mixedInk.count < 80 || mixedW < 180) {
    throw new Error(`cjk-unicode-rendering: mixed CJK/Kana/Hangul insufficient ink (${mixedInk.count}, w=${mixedW})`);
  }
  const mixedSplitX = mixedInk.minX + Math.floor(mixedW * 0.55);
  const mixedPrefixInk = measureInk(img2, { ...mixedBox, x1: mixedSplitX });
  const mixedSuffixInk = measureInk(img2, { ...mixedBox, x0: mixedSplitX });
  if (mixedPrefixInk.count < 40 || mixedSuffixInk.count < 30) {
    throw new Error(
      `cjk-unicode-rendering: mixed FreeText missing prefix or Kana/Hangul suffix (left=${mixedPrefixInk.count}, right=${mixedSuffixInk.count})`,
    );
  }

  // 2) Symbol-only + ASCII digits/spaces FreeText ("✓ 123 → (456) ∑ 789")
  const symAsciiBox = pdfRectToPngPx(img2, 42, 482, 568, 578);
  const symAsciiInk = measureInk(img2, symAsciiBox);
  const symAsciiW = symAsciiInk.maxX - symAsciiInk.minX;
  console.log(
    `cjk-unicode-rendering: Symbol+ASCII FreeText: ink=${symAsciiInk.count} bbox=(${symAsciiInk.minX},${symAsciiInk.minY})-(${symAsciiInk.maxX},${symAsciiInk.maxY})`,
  );
  if (symAsciiInk.count < 60 || symAsciiW < 140) {
    throw new Error(
      `cjk-unicode-rendering: symbol+ASCII FreeText insufficient ink (${symAsciiInk.count}, w=${symAsciiW})`,
    );
  }
  const t1 = symAsciiInk.minX + Math.floor(symAsciiW / 3);
  const t2 = symAsciiInk.minX + Math.floor((symAsciiW * 2) / 3);
  const seg1 = measureInk(img2, { ...symAsciiBox, x1: t1 });
  const seg2 = measureInk(img2, { ...symAsciiBox, x0: t1, x1: t2 });
  const seg3 = measureInk(img2, { ...symAsciiBox, x0: t2 });
  if (seg1.count < 12 || seg2.count < 12 || seg3.count < 12) {
    throw new Error(
      `cjk-unicode-rendering: symbol+ASCII FreeText dropped glyphs across thirds (${seg1.count}, ${seg2.count}, ${seg3.count})`,
    );
  }

  // 3) FreeText with /DA (/Symb 12 Tf 0 g)
  const symbDaBox = pdfRectToPngPx(img2, 42, 352, 398, 438);
  const symbDaInk = measureInk(img2, symbDaBox);
  console.log(
    `cjk-unicode-rendering: FreeText /Symb DA: ink=${symbDaInk.count} bbox=(${symbDaInk.minX},${symbDaInk.minY})-(${symbDaInk.maxX},${symbDaInk.maxY})`,
  );
  if (symbDaInk.count < 15) {
    throw new Error(`cjk-unicode-rendering: FreeText /Symb DA rendered insufficient ink (${symbDaInk.count})`);
  }

  // 4) Line annotation with /Cap true and /Contents "总结全文 💡 ✅ ⚠"
  const lineCapBox = pdfRectToPngPx(img2, 160, 190, 440, 260);
  const lineCapInk = measureInk(img2, lineCapBox);
  const lineCapH = lineCapInk.maxY - lineCapInk.minY;
  console.log(
    `cjk-unicode-rendering: Line /Cap true caption: ink=${lineCapInk.count} h=${lineCapH}px bbox=(${lineCapInk.minX},${lineCapInk.minY})-(${lineCapInk.maxX},${lineCapInk.maxY})`,
  );
  if (lineCapInk.count < 40 || lineCapH < 12) {
    throw new Error(
      `cjk-unicode-rendering: Line /Cap true caption missing glyphs (ink=${lineCapInk.count}, h=${lineCapH})`,
    );
  }

  // Also test EPUB fallback rendering (exercises fz_encode_character_with_fallback)
  const epub = join(outDir, "cjk-unicode.epub");
  writeFileSync(epub, makeFallbackEpub());
  const epubRun = await launchControlled(["-appdata", appdata, epub]);
  try {
    await epubRun.client.waitForRenderIdle();
    await convertPages(epubRun.client, join(outDir, "epub-page-<N>.png"), "1");
    await convertPages(epubRun.client, join(outDir, "epub-page-<N>.bmp"), "1");
  } finally {
    epubRun.client.close();
    await killAndWait(epubRun.proc);
  }

  const epubImg = loadPng(join(outDir, "epub-page-1.png"));
  const epubInk = measureInk(epubImg, { x0: 0, y0: 0, x1: epubImg.w, y1: epubImg.h });
  if (epubInk.count < 400) {
    throw new Error(`cjk-unicode-rendering: EPUB fallback rendered insufficient ink (${epubInk.count})`);
  }

  console.log(`cjk-unicode-rendering: saved PNG/BMP artifacts in ${outDir}`);
  console.log("cjk-unicode-rendering: OK");
}

if (import.meta.main) {
  await runStandalone(testit);
}
