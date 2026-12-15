// Multi-selection of PDF page annotations (R2):
// Creates Highlight, Underline, Text note (?), and Square annotations on a page,
// selects multiple via Ctrl+Click and Shift+Click (selectedCount=3), toggles
// one off via Ctrl+Click (selectedCount=2), applies bulk color and arrow nudge,
// clears selection with Esc (selectedCount=0), and bulk deletes with VK_DELETE.
//
// Run: bun tests/annot-multi-select.ts [--no-build]

import { mkdirSync, rmSync, writeFileSync } from "node:fs";
import { join } from "node:path";
import { openChipDropdown, pickSwatch } from "./annot-color-dropdown.ts";
import { ControlClient, ControlCommand } from "./control.ts";
import { assemblePdf, cmdId, pollUntil, runStandalone, SLOW_BUILD_FACTOR, tmpPath, USE_NG } from "./util.ts";
import {
  getClientRect,
  MK_CONTROL,
  MK_SHIFT,
  packCoords,
  postMessage,
  sendMessage,
  sleep,
  VK_DELETE,
  VK_DOWN,
  VK_END,
  VK_RIGHT,
  WM_CHAR,
  WM_COMMAND,
  WM_KEYDOWN,
  WM_KEYUP,
} from "./winapi.ts";
import { clickAt, findCanvas, killAndWait, launchControlled, pressEscape, sendCommandSync } from "./win-automation.ts";

type Rect = { x: number; y: number; dx: number; dy: number };
type AnnotInfo = { type: string; color: string; rect: Rect; screen: Rect };
type MarkupState = {
  raw: string;
  annotations: number;
  selected: boolean;
  selectedCount: number;
  editToolbar: boolean;
  toolbarVisible: boolean;
  toolbarItems: string[];
  annots: AnnotInfo[];
};

type FilterState = { floatVisible: boolean; nAll: number; nVisible: number; nSel: number; raw: string };

function parseFilter(dump: string): FilterState | null {
  const m = /annotFilter floatVisible=(\d+) floatRect=-?\d+,-?\d+,\d+,\d+ nAll=(\d+) nVisible=(\d+)/.exec(dump);
  if (!m) {
    return null;
  }
  const nSel = +(/nSel=(-?\d+)/.exec(dump)?.[1] ?? -1);
  return { floatVisible: m[1] === "1", nAll: +m[2]!, nVisible: +m[3]!, nSel, raw: dump };
}

async function waitFilter(
  client: ControlClient,
  pred: (s: FilterState) => boolean,
  what: string,
): Promise<FilterState> {
  return pollUntil(
    async () => parseFilter(String((await client.request(ControlCommand.TestToolbarButtons, []))[1] ?? "")),
    (s): s is FilterState => s !== null && pred(s),
    {
      timeoutMs: 6_000 * SLOW_BUILD_FACTOR,
      error: (s) => `annot-multi-select: ${what}\n${s?.raw ?? ""}`,
    },
  );
}

const SETTINGS = [
  "UiLanguage = en",
  "RestoreSession = false",
  "ShowStartPage = false",
  "CheckForUpdates = false",
  "Annotations [",
  "\tPresetColors = #80ff0000 #00ff00",
  "]",
  "",
].join("\n");

function makeTwoLinePdf(): string {
  const stream =
    "BT /F1 18 Tf 72 700 Td (First highlighted line) Tj ET\n" + "BT /F1 18 Tf 72 620 Td (Second underlined line) Tj ET";
  return assemblePdf(
    [
      "<< /Type /Catalog /Pages 2 0 R >>",
      "<< /Type /Pages /Count 1 /Kids [3 0 R] >>",
      "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Resources << /Font << /F1 4 0 R >> >> /Contents 5 0 R >>",
      "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /Encoding /WinAnsiEncoding >>",
      `<< /Length ${stream.length} >>\nstream\n${stream}\nendstream`,
    ],
    { header: "%PDF-1.7\n" },
  );
}

function parseRectNums(m: RegExpExecArray | null): Rect {
  if (!m) {
    return { x: 0, y: 0, dx: 0, dy: 0 };
  }
  return { x: +m[1]!, y: +m[2]!, dx: +m[3]!, dy: +m[4]! };
}

function parseMarkup(raw: string): MarkupState {
  const countM = /annotations=(\d+)/.exec(raw);
  const stateM = /state selected=(\d+)[^\n]*selectedCount=(\d+)/.exec(raw);
  const editM = /editToolbar=(\d+)/.exec(raw);
  const tbM = /annotEditToolbar visible=(\d+) n=\d+ items=(\S*)/.exec(raw);

  const annots: AnnotInfo[] = [];
  const blocks = raw.split(/(?=^type=)/m);
  for (const block of blocks) {
    const typeM = /^type=(\S+)/.exec(block);
    if (!typeM) {
      continue;
    }
    const color = /^color=(\S+)/m.exec(block)?.[1] ?? "";
    const rect = parseRectNums(/\brect=(-?[\d.]+),(-?[\d.]+),(-?[\d.]+),(-?[\d.]+)/m.exec(block));
    const screen = parseRectNums(/\bscreen=(-?\d+),(-?\d+),(-?\d+),(-?\d+)/m.exec(block));
    annots.push({ type: typeM[1]!, color, rect, screen });
  }

  return {
    raw,
    annotations: countM ? +countM[1]! : 0,
    selected: stateM?.[1] === "1",
    selectedCount: stateM ? +stateM[2]! : 0,
    editToolbar: editM?.[1] === "1",
    toolbarVisible: tbM?.[1] === "1",
    toolbarItems: tbM?.[2] ? tbM[2].split(",").filter(Boolean) : [],
    annots,
  };
}

async function readMarkup(client: ControlClient): Promise<MarkupState> {
  return pollUntil(
    async () => {
      const res = await client.request(ControlCommand.TestMarkupAnnots, []);
      const raw = String(res[1] ?? "");
      if (res[0] !== 0 || !/annotations=\d+/.test(raw)) {
        return null;
      }
      return parseMarkup(raw);
    },
    (s): s is MarkupState => s !== null,
    { error: "annot-multi-select: could not read TestMarkupAnnots" },
  ).then((s) => s!);
}

async function waitMarkup(
  client: ControlClient,
  pred: (s: MarkupState) => boolean,
  what: string,
): Promise<MarkupState> {
  return pollUntil(() => readMarkup(client), pred, {
    timeoutMs: 6_000 * SLOW_BUILD_FACTOR,
    error: (s) => `annot-multi-select: ${what}\n${s.raw}`,
  });
}

function centerOf(a: AnnotInfo): { x: number; y: number } {
  return {
    x: a.screen.x + Math.floor(a.screen.dx / 2),
    y: a.screen.y + Math.floor(a.screen.dy / 2),
  };
}

function findAnnot(s: MarkupState, type: string): AnnotInfo {
  const a = s.annots.find((x) => x.type === type && x.screen.dx > 0 && x.screen.dy > 0);
  if (!a) {
    throw new Error(`annot-multi-select: missing ${type} annotation\n${s.raw}`);
  }
  return a;
}

async function clickAnnot(client: ControlClient, canvas: number, a: AnnotInfo, extraMk = 0): Promise<void> {
  await client.waitForRenderIdle();
  const pt = centerOf(a);
  await clickAt(canvas, pt.x, pt.y, 0, extraMk);
}

async function sendKey(client: ControlClient, hwnd: number, vk: number): Promise<void> {
  if (USE_NG) {
    await client.request(ControlCommand.TestInput, ["key", vk, 0, 0, 0]);
    return;
  }
  postMessage(hwnd, WM_KEYDOWN, vk, 0);
  postMessage(hwnd, WM_KEYUP, vk, 0);
}

async function postChar(client: ControlClient, frame: number, ch: string): Promise<void> {
  if (USE_NG) {
    await client.request(ControlCommand.TestInput, ["char", ch.charCodeAt(0), 0, 0, 0]);
    return;
  }
  sendMessage(frame, WM_CHAR, ch.charCodeAt(0), 0);
}

async function selectLineViaKeyboard(client: ControlClient, frame: number, moveDown: boolean): Promise<void> {
  const cur = String((await client.request(ControlCommand.TestSelectTextKeyboard, []))[1] ?? "");
  if (/active=1/.test(cur)) {
    sendCommandSync(frame, cmdId("CmdSelectTextViaKeyboard"));
  }
  sendCommandSync(frame, cmdId("CmdSelectTextViaKeyboard"));
  await pollUntil(
    async () => String((await client.request(ControlCommand.TestSelectTextKeyboard, []))[1] ?? ""),
    (d) => /active=1/.test(d),
    { error: (d) => `annot-multi-select: keyboard select did not start\n${d}` },
  );
  if (moveDown) {
    const before = String((await client.request(ControlCommand.TestSelectTextKeyboard, []))[1] ?? "");
    const beforeGlyph = /glyph=(\d+)/.exec(before)?.[1] ?? "";
    await sendKey(client, frame, VK_DOWN);
    await pollUntil(
      async () => String((await client.request(ControlCommand.TestSelectTextKeyboard, []))[1] ?? ""),
      (d) => (/glyph=(\d+)/.exec(d)?.[1] ?? "") !== beforeGlyph,
      { error: (d) => `annot-multi-select: VK_DOWN did not move caret\n${d}` },
    );
  }
  await postChar(client, frame, "v");
  await pollUntil(
    async () => String((await client.request(ControlCommand.TestSelectTextKeyboard, []))[1] ?? ""),
    (d) => /visual=1/.test(d),
    { error: (d) => `annot-multi-select: visual mode did not start\n${d}` },
  );
  await sendKey(client, frame, VK_END);
  await pollUntil(
    async () => String((await client.request(ControlCommand.TestSelectTextKeyboard, []))[1] ?? ""),
    (d) => /selRects=[1-9]/.test(d),
    { error: (d) => `annot-multi-select: keyboard line selection empty\n${d}` },
  );
}

export async function testit(): Promise<void> {
  const dir = tmpPath("annot-multi-select");
  rmSync(dir, { recursive: true, force: true });
  mkdirSync(dir, { recursive: true });
  const appdata = join(dir, "appdata");
  mkdirSync(appdata, { recursive: true });
  writeFileSync(join(appdata, "SumatraPDF-settings.txt"), SETTINGS);
  const pdf = join(dir, "two-lines.pdf");
  writeFileSync(pdf, makeTwoLinePdf(), "latin1");

  const { proc, client, frame } = await launchControlled([
    "-appdata",
    appdata,
    "-view",
    "single page",
    "-zoom",
    "fit page",
    pdf,
  ]);
  try {
    await client.waitForRenderIdle();
    await client.setNotificationsEnabled(false);
    const canvas = findCanvas(frame);
    const cr = getClientRect(canvas);

    // 1. Create Highlight on line 1
    await selectLineViaKeyboard(client, frame, false);
    sendCommandSync(frame, cmdId("CmdCreateAnnotHighlight"));
    await waitMarkup(client, (s) => s.annotations === 1, "highlight was not created");

    // 2. Create Underline on line 2
    await selectLineViaKeyboard(client, frame, true);
    sendCommandSync(frame, cmdId("CmdCreateAnnotUnderline"));
    await waitMarkup(client, (s) => s.annotations === 2, "underline was not created");

    // 3. Create Text note (?)
    const textPt = { x: Math.floor(cr.right * 0.25), y: Math.floor(cr.bottom * 0.62) };
    sendMessage(frame, WM_COMMAND, cmdId("CmdCreateAnnotText"), packCoords(textPt.x, textPt.y));
    await waitMarkup(client, (s) => s.annotations === 3, "text note was not created");

    // 4. Enable Edit PDF mode and create Square via two-corner placement
    sendCommandSync(frame, cmdId("CmdToggleEditPDF"));
    await waitMarkup(client, (s) => s.editToolbar, "Edit PDF mode did not turn on");
    sendCommandSync(frame, cmdId("CmdCreateAnnotSquare"));
    await waitMarkup(client, (s) => /shapePlacement active=1/.test(s.raw), "square placement did not start");
    await clickAt(canvas, Math.floor(cr.right * 0.52), Math.floor(cr.bottom * 0.55), 0);
    await clickAt(canvas, Math.floor(cr.right * 0.74), Math.floor(cr.bottom * 0.72), 0);
    let st = await waitMarkup(
      client,
      (s) =>
        s.annotations === 4 &&
        ["Highlight", "Underline", "Text", "Square"].every((t) =>
          s.annots.some((a) => a.type === t && a.screen.dx > 0),
        ),
      "square was not created",
    );

    const hlOrigColor = findAnnot(st, "Highlight").color;

    // 5. Select Square -> Ctrl+Click Highlight -> Ctrl+Click Underline => selectedCount=3
    await clickAnnot(client, canvas, findAnnot(st, "Square"));
    st = await waitMarkup(
      client,
      (s) => s.selectedCount === 1 && s.toolbarVisible,
      "plain click did not select square",
    );

    await clickAnnot(client, canvas, findAnnot(st, "Highlight"), MK_CONTROL);
    st = await waitMarkup(client, (s) => s.selectedCount === 2 && s.toolbarVisible, "Ctrl+Click did not add highlight");

    await clickAnnot(client, canvas, findAnnot(st, "Underline"), MK_CONTROL);
    st = await waitMarkup(client, (s) => s.selectedCount === 3 && s.toolbarVisible, "Ctrl+Click did not add underline");

    // 6. Toggle off Highlight via Ctrl+Click => selectedCount=2
    await clickAnnot(client, canvas, findAnnot(st, "Highlight"), MK_CONTROL);
    st = await waitMarkup(
      client,
      (s) => s.selectedCount === 2 && s.toolbarVisible,
      "Ctrl+Click did not toggle highlight off",
    );

    // 7. Shift+Click Text note (?) => selectedCount=3 (Square + Underline + Text)
    await clickAnnot(client, canvas, findAnnot(st, "Text"), MK_SHIFT);
    st = await waitMarkup(
      client,
      (s) => s.selectedCount === 3 && s.toolbarVisible,
      "Shift+Click did not add text note",
    );
    if (st.toolbarItems.includes("contents") || st.toolbarItems.includes("icon")) {
      throw new Error(
        `annot-multi-select: multi-select toolbar should omit contents/icon: ${st.toolbarItems.join(",")}`,
      );
    }

    // 7b. AnnotFilterToolbar multi-selection sync (3 -> 2 -> 3) & anchor filtering
    sendCommandSync(frame, cmdId("CmdFindAnnotation"));
    await waitFilter(
      client,
      (f) => f.floatVisible && f.nAll === 4 && f.nVisible === 4 && f.nSel === 3,
      "AnnotFilterToolbar did not sync nSel=3",
    );
    await clickAnnot(client, canvas, findAnnot(st, "Text"), MK_CONTROL);
    st = await waitMarkup(client, (s) => s.selectedCount === 2, "Ctrl+Click text off failed");
    await waitFilter(client, (f) => f.nSel === 2, "AnnotFilterToolbar did not sync nSel=2");

    await clickAnnot(client, canvas, findAnnot(st, "Text"), MK_SHIFT);
    st = await waitMarkup(client, (s) => s.selectedCount === 3, "Shift+Click text back on failed");
    await waitFilter(client, (f) => f.nSel === 3, "AnnotFilterToolbar did not sync nSel=3 again");

    // Filter out the anchor (Text) while keeping Square visible: Square must stay selected (nSel=1)
    await client.request(ControlCommand.TestAnnotFilter, ["set", ":t=square"]);
    await waitFilter(
      client,
      (f) => f.nVisible === 1 && f.nSel === 1,
      "filtering out anchor dropped visible Square selection",
    );
    st = await readMarkup(client);
    if (st.selectedCount !== 3) {
      throw new Error(`annot-multi-select: filtering changed page selectedCount=${st.selectedCount}, want 3`);
    }
    await client.request(ControlCommand.TestAnnotFilter, ["set", ""]);
    await waitFilter(client, (f) => f.nVisible === 4 && f.nSel === 3, "clearing filter did not restore nSel=3");
    sendCommandSync(frame, cmdId("CmdFindAnnotation"));
    await waitFilter(client, (f) => !f.floatVisible, "CmdFindAnnotation did not close filter window");

    // 8. Bulk property change via Color chip (pick green #00ff00, swatch index 1)
    const swatches = await openChipDropdown(client, proc.pid!, "color");
    await pickSwatch(client, proc.pid!, swatches, 1);
    st = await waitMarkup(
      client,
      (s) =>
        s.selectedCount === 3 &&
        findAnnot(s, "Square").color === "#00ff00" &&
        findAnnot(s, "Underline").color === "#00ff00" &&
        findAnnot(s, "Text").color === "#00ff00",
      "bulk color change did not apply to all 3 selected annotations",
    );
    if (findAnnot(st, "Highlight").color !== hlOrigColor) {
      throw new Error("annot-multi-select: bulk color change modified unselected highlight");
    }

    // 9. Bulk nudge right: moves Square and Text together without moving unselected Highlight
    const sqBeforeX = findAnnot(st, "Square").rect.x;
    const textBeforeX = findAnnot(st, "Text").rect.x;
    const hlBeforeX = findAnnot(st, "Highlight").rect.x;
    for (let i = 0; i < 4; i++) {
      await sendKey(client, canvas, VK_RIGHT);
    }
    st = await waitMarkup(
      client,
      (s) =>
        s.selectedCount === 3 && findAnnot(s, "Square").rect.x > sqBeforeX && findAnnot(s, "Text").rect.x > textBeforeX,
      "bulk nudge right did not move both Square and Text",
    );
    if (Math.abs(findAnnot(st, "Highlight").rect.x - hlBeforeX) > 0.01) {
      throw new Error("annot-multi-select: bulk nudge moved unselected highlight");
    }

    // 10. Esc clears multi-selection (selectedCount=0)
    await pressEscape(frame);
    st = await waitMarkup(
      client,
      (s) => !s.selected && s.selectedCount === 0 && !s.toolbarVisible && s.annotations === 4,
      "Esc did not clear multi-selection",
    );

    // 11. Re-select 3 annotations and bulk delete via VK_DELETE -> only unselected Highlight remains
    await clickAnnot(client, canvas, findAnnot(st, "Square"));
    await waitMarkup(client, (s) => s.selectedCount === 1, "re-select square failed");
    await clickAnnot(client, canvas, findAnnot(st, "Underline"), MK_CONTROL);
    await waitMarkup(client, (s) => s.selectedCount === 2, "re-select underline failed");
    await clickAnnot(client, canvas, findAnnot(st, "Text"), MK_SHIFT);
    await waitMarkup(client, (s) => s.selectedCount === 3, "re-select text failed");

    await sendKey(client, frame, VK_DELETE);
    st = await waitMarkup(
      client,
      (s) => s.annotations === 1 && !s.selected && s.selectedCount === 0 && !s.toolbarVisible,
      "VK_DELETE did not bulk-delete all 3 selected annotations",
    );
    if (st.annots[0]?.type !== "Highlight") {
      throw new Error(`annot-multi-select: expected Highlight to survive bulk delete\n${st.raw}`);
    }
  } finally {
    client.close();
    await killAndWait(proc);
  }

  await testNonTextHighlightCollapse();
  await testAcroFormCheckbox();
  console.log("annot-multi-select: OK");
}

// Plain-clicking a selected Highlight on a non-text pixel (!IsOverText) must
// collapse {Highlight, Square} -> {Highlight} instead of clearing to 0.
async function testNonTextHighlightCollapse(): Promise<void> {
  const dir = tmpPath("annot-multi-select-nontext-hl");
  rmSync(dir, { recursive: true, force: true });
  mkdirSync(dir, { recursive: true });
  const appdata = join(dir, "appdata");
  mkdirSync(appdata, { recursive: true });
  writeFileSync(join(appdata, "SumatraPDF-settings.txt"), SETTINGS);
  const stream = "BT /F1 18 Tf 72 700 Td (Left) Tj ET";
  const pdf = join(dir, "wide-hl.pdf");
  writeFileSync(
    pdf,
    assemblePdf(
      [
        "<< /Type /Catalog /Pages 2 0 R >>",
        "<< /Type /Pages /Count 1 /Kids [3 0 R] >>",
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Resources << /Font << /F1 4 0 R >> >> /Contents 5 0 R /Annots [6 0 R 7 0 R] >>",
        "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /Encoding /WinAnsiEncoding >>",
        `<< /Length ${stream.length} >>\nstream\n${stream}\nendstream`,
        "<< /Type /Annot /Subtype /Highlight /P 3 0 R /Rect [72 685 420 715] /QuadPoints [72 715 420 715 72 685 420 685] /C [1 1 0] >>",
        "<< /Type /Annot /Subtype /Square /P 3 0 R /Rect [72 480 192 580] /C [1 0 0] >>",
      ],
      { header: "%PDF-1.7\n" },
    ),
    "latin1",
  );

  const { proc, client, frame } = await launchControlled([
    "-appdata",
    appdata,
    "-view",
    "single page",
    "-zoom",
    "fit page",
    pdf,
  ]);
  try {
    await client.waitForRenderIdle();
    await client.setNotificationsEnabled(false);
    const canvas = findCanvas(frame);
    sendCommandSync(frame, cmdId("CmdToggleEditPDF"));
    let st = await waitMarkup(
      client,
      (s) => s.editToolbar && s.annotations === 2 && s.annots.every((a) => a.screen.dx > 0),
      "wide-hl annotations did not load",
    );

    const sq = findAnnot(st, "Square");
    const hl = findAnnot(st, "Highlight");
    // Right quarter of Highlight (x > 330 in PDF coords) has no text glyph (!IsOverText)
    const hlNonText = {
      x: hl.screen.x + Math.floor(hl.screen.dx * 0.8),
      y: hl.screen.y + Math.floor(hl.screen.dy / 2),
    };

    await clickAnnot(client, canvas, sq);
    st = await waitMarkup(client, (s) => s.selectedCount === 1, "square select failed in wide-hl");
    await client.waitForRenderIdle();
    await clickAt(canvas, hlNonText.x, hlNonText.y, 0, MK_CONTROL);
    st = await waitMarkup(client, (s) => s.selectedCount === 2, "Ctrl+Click non-text Highlight failed");

    // Plain click on non-text Highlight pixel collapses {Highlight, Square} -> {Highlight}
    await client.waitForRenderIdle();
    await clickAt(canvas, hlNonText.x, hlNonText.y, 0);
    st = await waitMarkup(
      client,
      (s) => s.selected && s.selectedCount === 1 && s.toolbarVisible && !s.toolbarItems.includes("interiorColor"),
      "plain click on non-text Highlight did not collapse {Highlight, Square} -> {Highlight}",
    );
  } finally {
    client.close();
    await killAndWait(proc);
  }
}

// AcroForm checkbox widget click via canvas still works (modified=1) in orig and ng.
async function testAcroFormCheckbox(): Promise<void> {
  const dir = tmpPath("annot-multi-select-checkbox");
  rmSync(dir, { recursive: true, force: true });
  mkdirSync(dir, { recursive: true });
  const appdata = join(dir, "appdata");
  mkdirSync(appdata, { recursive: true });
  writeFileSync(join(appdata, "SumatraPDF-settings.txt"), SETTINGS);
  const on =
    "<< /Type /XObject /Subtype /Form /BBox [0 0 300 300] /Length 22 >>\nstream\n0 g 20 20 260 260 re f\nendstream";
  const off = "<< /Type /XObject /Subtype /Form /BBox [0 0 300 300] /Length 0 >>\nstream\n\nendstream";
  const pdf = join(dir, "checkbox.pdf");
  writeFileSync(
    pdf,
    assemblePdf([
      "<< /Type /Catalog /Pages 2 0 R /AcroForm << /Fields [4 0 R] >> >>",
      "<< /Type /Pages /Count 1 /Kids [3 0 R] >>",
      "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Annots [4 0 R] >>",
      "<< /Type /Annot /Subtype /Widget /FT /Btn /Ff 0 /T (Check) /Rect [150 250 450 550] /F 4 /V /Off /AS /Off /AP << /N << /Off 5 0 R /Yes 6 0 R >> >> >>",
      off,
      on,
    ]),
    "latin1",
  );

  const { proc, client, frame } = await launchControlled([
    "-appdata",
    appdata,
    "-view",
    "single page",
    "-zoom",
    "fit page",
    pdf,
  ]);
  try {
    await client.waitForRenderIdle();
    await client.setNotificationsEnabled(false);
    const canvas = findCanvas(frame);
    const cr = getClientRect(canvas);
    await clickAt(canvas, Math.floor(cr.right / 2), Math.floor(cr.bottom / 2), 0);
    await waitMarkup(
      client,
      (s) => /undo canUndo=\d+ canRedo=\d+ modified=1/.test(s.raw),
      "checkbox click did not modify document",
    );
    await client.waitForRenderIdle();
    const r = await client.toggleFormButton(1, 0);
    if (r.before !== "Yes") {
      throw new Error(`annot-multi-select: canvas checkbox click left value '${r.before}', want 'Yes'`);
    }
    await client.resolveUnsavedChanges("discard");
  } finally {
    client.close();
    await killAndWait(proc);
  }
}

if (import.meta.main) {
  await runStandalone(testit);
}
