// Configurable opacity for the text annotation editing and popup box (R3):
// Annotations.PopupOpacity (10..100, default 100) applies to both the
// AnnotEditToolbar contents editor and AnnotTextPopup, updates live from the
// inline opacity control without committing on focus, and persists to settings.
//
// Run: bun tests/annot-popup-opacity.ts [--no-build]

import { mkdirSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { join } from "node:path";
import { dlopen, FFIType, ptr } from "bun:ffi";
import { ControlClient, ControlCommand } from "./control.ts";
import { IS_WIN } from "./host.ts";
import { assemblePdf, cmdId, pollUntil, runStandalone, SLOW_BUILD_FACTOR, tmpPath, USE_NG } from "./util.ts";
import {
  findTopWindow,
  getWindowLong,
  GWL_EXSTYLE,
  isWindowVisible,
  packCoords,
  postMessage,
  SC_CLOSE,
  sendMessage,
  sleep,
  VK_ESCAPE,
  WM_COMMAND,
  WM_KEYDOWN,
  WM_SYSCOMMAND,
} from "./winapi.ts";
import {
  clickAt,
  findCanvas,
  findChildByClass,
  killAndWait,
  launchControlled,
  sendCommandSync,
  waitForExit,
} from "./win-automation.ts";

const TOOLBAR_CLASS = "SumatraAnnotEditToolbar";
const POPUP_CLASS = "SumatraAnnotTextPopup";
const WS_EX_LAYERED = 0x00080000;
const LWA_ALPHA = 0x00000002;
const kNgTestOverlayState = 102 as ControlCommand;

const user32Layered = IS_WIN
  ? dlopen("user32.dll", {
      GetLayeredWindowAttributes: {
        args: [FFIType.ptr, FFIType.ptr, FFIType.ptr, FFIType.ptr],
        returns: FFIType.bool,
      },
    })
  : null;

function readLayeredState(hwnd: number): { layered: boolean; alpha: number } {
  const exStyle = getWindowLong(hwnd, GWL_EXSTYLE);
  const layered = (exStyle & WS_EX_LAYERED) !== 0;
  if (!layered || !user32Layered) {
    return { layered, alpha: 255 };
  }
  const alpha = new Uint8Array(1);
  const flags = new Uint32Array(1);
  const ok = user32Layered.symbols.GetLayeredWindowAttributes(hwnd, null, ptr(alpha), ptr(flags));
  if (!ok || (flags[0]! & LWA_ALPHA) === 0) {
    return { layered, alpha: 255 };
  }
  return { layered, alpha: alpha[0]! };
}

function makePdf(): string {
  const stream = "BT /F1 18 Tf 72 600 Td (Underlying text beneath annotation popup) Tj ET";
  return assemblePdf([
    "<< /Type /Catalog /Pages 2 0 R >>",
    "<< /Type /Pages /Count 1 /Kids [3 0 R] >>",
    "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Resources << /Font << /F1 4 0 R >> >> /Contents 5 0 R /Annots [6 0 R] >>",
    "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /Encoding /WinAnsiEncoding >>",
    `<< /Length ${stream.length} >>\nstream\n${stream}\nendstream`,
    "<< /Type /Annot /Subtype /Square /Rect [120 480 340 620] /C [1 0 0] /Contents (Popup opacity test comment) >>",
  ]);
}

type Rect = { x: number; y: number; dx: number; dy: number };

function parseRect(m: RegExpExecArray | null): Rect {
  if (!m) {
    return { x: 0, y: 0, dx: 0, dy: 0 };
  }
  return { x: +m[1]!, y: +m[2]!, dx: +m[3]!, dy: +m[4]! };
}

async function markupDump(client: ControlClient): Promise<string> {
  const res = await client.request(ControlCommand.TestMarkupAnnots, []);
  const raw = String(res[1] ?? "");
  if (res[0] !== 0) {
    throw new Error(`annot-popup-opacity: TestMarkupAnnots failed\n${raw}`);
  }
  return raw;
}

function parsePopupOpacity(raw: string): number {
  const m = /popupOpacity=(\d+)/.exec(raw);
  if (!m) {
    throw new Error(`annot-popup-opacity: popupOpacity missing from TestMarkupAnnots\n${raw}`);
  }
  return +m[1]!;
}

async function waitForPopupCard(client: ControlClient, pid: number, canvas: number): Promise<number> {
  let raw = "";
  const sq = await pollUntil(
    async () => {
      raw = await markupDump(client);
      const r = parseRect(/type=Square[^\n]*screen=(-?\d+),(-?\d+),(-?\d+),(-?\d+)/.exec(raw));
      return r.dx > 0 && r.dy > 0 ? r : null;
    },
    (r): r is Rect => r !== null,
    { error: () => `annot-popup-opacity: square annotation not on screen\n${raw}` },
  );

  const deadline = Date.now() + 5_000 * SLOW_BUILD_FACTOR;
  while (Date.now() < deadline) {
    if (USE_NG) {
      const ov = String((await client.request(kNgTestOverlayState, []))[1] ?? "");
      if (/annotTextPopup=1/.test(ov)) {
        return 1;
      }
    } else {
      const popup = findTopWindow(pid, POPUP_CLASS);
      if (popup !== 0 && isWindowVisible(popup)) {
        return popup;
      }
    }
    raw = await markupDump(client);
    const cur = parseRect(/type=Square[^\n]*screen=(-?\d+),(-?\d+),(-?\d+),(-?\d+)/.exec(raw));
    const target = cur.dx > 0 && cur.dy > 0 ? cur : sq!;
    await clickAt(canvas, target.x + Math.floor(target.dx / 2), target.y + Math.floor(target.dy / 2), 0);
    await sleep(60);
  }
  throw new Error("annot-popup-opacity: AnnotTextPopup did not open");
}

async function openContentsEditor(client: ControlClient, pid: number, frame: number): Promise<string> {
  sendCommandSync(frame, cmdId("CmdToggleEditPDF"));
  sendMessage(frame, WM_COMMAND, cmdId("CmdCreateAnnotText"), packCoords(160, 320));
  await client.waitForRenderIdle();

  const chipRe = /[=;]contents:(-?\d+),(-?\d+),(\d+),(\d+)/;
  const dump = await pollUntil(
    async () => markupDump(client),
    (s) => parseRect(chipRe.exec(s)).dx > 0,
    { error: (s) => `annot-popup-opacity: no contents chip\n${s}` },
  );
  const placed = parseRect(/ placed=(-?\d+),(-?\d+),(\d+),(\d+)/.exec(dump));
  const chip = parseRect(chipRe.exec(dump));
  if (USE_NG) {
    const res = await client.request(ControlCommand.TestInput, [
      "click",
      chip.x + Math.floor(chip.dx / 2),
      chip.y + Math.floor(chip.dy / 2),
      0,
      0,
    ]);
    if (res[0] !== 0 || !String(res[1] ?? "").startsWith("OK")) {
      throw new Error(`annot-popup-opacity: contents chip click failed: ${String(res[1] ?? "")}`);
    }
  } else {
    const tbHwnd = findTopWindow(pid, TOOLBAR_CLASS);
    if (!tbHwnd) {
      throw new Error("annot-popup-opacity: toolbar window not found");
    }
    await clickAt(tbHwnd, chip.x - placed.x + Math.floor(chip.dx / 2), chip.y - placed.y + Math.floor(chip.dy / 2), 0);
  }

  const opened = await pollUntil(
    async () => markupDump(client),
    (s) => / editing=1/.test(s),
    { error: (s) => `annot-popup-opacity: contents editor did not open\n${s}` },
  );
  if (!USE_NG) {
    return opened;
  }
  await client.waitForRenderIdle();
  return pollUntil(
    async () => markupDump(client),
    (s) => / editing=1/.test(s) && parseRect(/ placed=(-?\d+),(-?\d+),(\d+),(\d+)/.exec(s)).dy >= 80,
    { error: (s) => `annot-popup-opacity (ng): contents editor placed rect did not expand\n${s}` },
  );
}

function expectedAlpha(percent: number): number {
  return Math.floor((percent * 255 + 50) / 100);
}

function writeTestSettings(appdata: string, popupOpacity: number): void {
  writeFileSync(
    join(appdata, "SumatraPDF-settings.txt"),
    [
      "UiLanguage = en",
      "RestoreSession = false",
      "ShowStartPage = false",
      "CheckForUpdates = false",
      "Annotations [",
      `\tPopupOpacity = ${popupOpacity}`,
      "]",
      "",
    ].join("\n"),
  );
}

async function runConfiguredCase(name: string, configured: number, expectedPercent: number, saveAndAdjust: boolean) {
  const dir = tmpPath(`annot-popup-opacity-${name}`);
  rmSync(dir, { recursive: true, force: true });
  mkdirSync(dir, { recursive: true });
  const pdf = join(dir, "doc.pdf");
  const appdata = join(dir, "appdata");
  mkdirSync(appdata, { recursive: true });
  writeFileSync(pdf, makePdf(), "latin1");
  writeTestSettings(appdata, configured);

  const { proc, client, frame } = await launchControlled(
    ["-appdata", appdata, "-view", "single page", "-zoom", "fit page", pdf],
    { saveSettings: saveAndAdjust },
  );
  try {
    await client.waitForRenderIdle();
    await client.setNotificationsEnabled(false);
    const canvas = findCanvas(frame);

    // 1) AnnotTextPopup opacity
    const popupHwnd = await waitForPopupCard(client, proc.pid!, canvas);
    if (!USE_NG && IS_WIN) {
      const layered = readLayeredState(popupHwnd);
      const wantAlpha = expectedAlpha(expectedPercent);
      if (expectedPercent < 100) {
        if (!layered.layered || Math.abs(layered.alpha - wantAlpha) > 8) {
          throw new Error(
            `annot-popup-opacity (${name}): AnnotTextPopup alpha=${layered.alpha} layered=${layered.layered}, want ~${wantAlpha}`,
          );
        }
      } else if (layered.layered && layered.alpha !== 255) {
        throw new Error(
          `annot-popup-opacity (${name}): AnnotTextPopup at 100% still translucent alpha=${layered.alpha}`,
        );
      }
    }

    // 2) AnnotEditToolbar contents editor opacity
    let dump = await openContentsEditor(client, proc.pid!, frame);
    const gotOpacity = parsePopupOpacity(dump);
    if (gotOpacity !== expectedPercent) {
      throw new Error(`annot-popup-opacity (${name}): popupOpacity=${gotOpacity}, want ${expectedPercent}\n${dump}`);
    }

    if (!USE_NG && IS_WIN) {
      const tbHwnd = findTopWindow(proc.pid!, TOOLBAR_CLASS);
      if (!tbHwnd) {
        throw new Error(`annot-popup-opacity (${name}): toolbar window missing`);
      }
      const layered = readLayeredState(tbHwnd);
      const wantAlpha = expectedAlpha(expectedPercent);
      if (expectedPercent < 100) {
        if (!layered.layered || Math.abs(layered.alpha - wantAlpha) > 8) {
          throw new Error(
            `annot-popup-opacity (${name}): contents editor alpha=${layered.alpha} layered=${layered.layered}, want ~${wantAlpha}`,
          );
        }
      } else if (layered.layered && layered.alpha !== 255) {
        throw new Error(
          `annot-popup-opacity (${name}): contents editor at 100% still translucent alpha=${layered.alpha}`,
        );
      }

      // 3) Adjust opacity live from the inline control inside tbHwnd and verify persistence
      if (saveAndAdjust) {
        const ctrls = await client.virtTree(TOOLBAR_CLASS);
        const plusBtn = ctrls.find((c) => c.text === "+" || /opacity.*(plus|inc|up)/i.test(c.name) || c.text === "▲");
        const sliderCtrl = ctrls.find(
          (c) => (c.kind === "virtCtrlSlider" || /opacity/i.test(c.name)) && c.rect.dx >= 24,
        );
        if (plusBtn) {
          await clickAt(
            tbHwnd,
            plusBtn.rect.x + Math.floor(plusBtn.rect.dx / 2),
            plusBtn.rect.y + Math.floor(plusBtn.rect.dy / 2),
            50,
          );
        } else if (sliderCtrl) {
          await clickAt(
            tbHwnd,
            sliderCtrl.rect.x + Math.floor(sliderCtrl.rect.dx * 0.8),
            sliderCtrl.rect.y + Math.floor(sliderCtrl.rect.dy / 2),
            50,
          );
        } else {
          throw new Error(
            `annot-popup-opacity: no inline opacity control in ${TOOLBAR_CLASS} virtTree: ${JSON.stringify(ctrls)}`,
          );
        }

        dump = await pollUntil(
          async () => markupDump(client),
          (s) => parsePopupOpacity(s) !== expectedPercent,
          { error: (s) => `annot-popup-opacity: inline control did not change popupOpacity\n${s}` },
        );
        if (!/ editing=1/.test(dump)) {
          throw new Error(`annot-popup-opacity: adjusting opacity closed the contents editor\n${dump}`);
        }
        const updatedOpacity = parsePopupOpacity(dump);
        const updatedLayered = readLayeredState(tbHwnd);
        const wantUpdated = expectedAlpha(updatedOpacity);
        if (updatedOpacity < 100 && (!updatedLayered.layered || Math.abs(updatedLayered.alpha - wantUpdated) > 8)) {
          throw new Error(
            `annot-popup-opacity: live alpha=${updatedLayered.alpha} did not update for ${updatedOpacity}% (~${wantUpdated})`,
          );
        }

        // Closing the contents editor via Esc must restore regular toolbar chips to 100% opaque
        const editHwnd = findChildByClass(tbHwnd, "Edit");
        if (!editHwnd) {
          throw new Error("annot-popup-opacity: Edit child missing inside contents editor");
        }
        postMessage(editHwnd, WM_KEYDOWN, VK_ESCAPE, 0);
        await pollUntil(
          async () => markupDump(client),
          (s) => /annotEditToolbar visible=1/.test(s) && / editing=0/.test(s),
          { error: (s) => `annot-popup-opacity: Esc did not close contents editor\n${s}` },
        );
        const afterCloseLayered = readLayeredState(tbHwnd);
        if (afterCloseLayered.layered) {
          throw new Error(
            `annot-popup-opacity: toolbar stayed layered after closing contents editor (alpha=${afterCloseLayered.alpha})`,
          );
        }

        await client.resolveUnsavedChanges("discard");
        postMessage(frame, WM_SYSCOMMAND, SC_CLOSE, 0);
        if (!(await waitForExit(proc))) {
          throw new Error("annot-popup-opacity: app did not exit on SC_CLOSE");
        }
        const saved = readFileSync(join(appdata, "SumatraPDF-settings.txt"), "utf8");
        const m = /^\s*PopupOpacity\s*=\s*(\d+)/m.exec(saved);
        if (!m || +m[1]! !== updatedOpacity) {
          throw new Error(
            `annot-popup-opacity: PopupOpacity=${m?.[1] ?? "missing"} in settings, want ${updatedOpacity}\n${saved}`,
          );
        }
      }
    } else if (USE_NG && saveAndAdjust) {
      // Adjust the ng GPUI opacity slider in BuildContentsEditor and verify persistence
      await client.waitForRenderIdle();
      dump = await pollUntil(
        async () => markupDump(client),
        (s) => parseRect(/ placed=(-?\d+),(-?\d+),(\d+),(\d+)/.exec(s)).dy >= 80,
        { error: (s) => `annot-popup-opacity (ng): toolbar placed rect did not expand\n${s}` },
      );
      const placed = parseRect(/ placed=(-?\d+),(-?\d+),(\d+),(\d+)/.exec(dump));
      if (placed.dx <= 0 || placed.dy <= 0) {
        throw new Error(`annot-popup-opacity (ng): toolbar placed rect missing\n${dump}`);
      }
      // placed is already in GPUI window dips (tb->measured from card->BoundsOut)
      const cardRightDip = placed.x + placed.dx;
      const cardBottomDip = placed.y + placed.dy;
      // Bottom row: [Accept] [Cancel] [Flex1] [Slider W=60] [Label MinW=32] inside 5dip margin, 2dip gap
      const clickX = Math.round(cardRightDip - 51);
      const clickY = Math.round(cardBottomDip - 17);
      const res = await client.request(ControlCommand.TestInput, ["click", clickX, clickY, 0, 0]);
      if (res[0] !== 0 || !String(res[1] ?? "").startsWith("OK")) {
        throw new Error(`annot-popup-opacity (ng): slider click failed: ${String(res[1] ?? "")}`);
      }
      dump = await pollUntil(
        async () => markupDump(client),
        (s) => parsePopupOpacity(s) !== expectedPercent,
        {
          error: (s) =>
            `annot-popup-opacity (ng): slider click at (${clickX},${clickY}) did not change popupOpacity\n${s}`,
        },
      );
      if (!/ editing=1/.test(dump)) {
        throw new Error(`annot-popup-opacity (ng): adjusting opacity closed contents editor\n${dump}`);
      }
      const updatedOpacity = parsePopupOpacity(dump);

      await client.resolveUnsavedChanges("discard");
      if (IS_WIN) {
        postMessage(frame, WM_SYSCOMMAND, SC_CLOSE, 0);
        if (!(await waitForExit(proc))) {
          throw new Error("annot-popup-opacity (ng): app did not exit on SC_CLOSE");
        }
      } else {
        await client.quit();
        await waitForExit(proc);
      }
      const saved = readFileSync(join(appdata, "SumatraPDF-settings.txt"), "utf8");
      const m = /^\s*PopupOpacity\s*=\s*(\d+)/m.exec(saved);
      if (!m || +m[1]! !== updatedOpacity) {
        throw new Error(
          `annot-popup-opacity (ng): PopupOpacity=${m?.[1] ?? "missing"} in settings, want ${updatedOpacity}\n${saved}`,
        );
      }
    }
  } finally {
    client.close();
    await killAndWait(proc);
  }
}

export async function testit(): Promise<void> {
  await runConfiguredCase("50pct", 50, 50, true);
  await runConfiguredCase("100pct", 100, 100, false);
  await runConfiguredCase("clamp-min", 2, 10, false);
  console.log("annot-popup-opacity: OK");
}

if (import.meta.main) {
  await runStandalone(testit);
}
