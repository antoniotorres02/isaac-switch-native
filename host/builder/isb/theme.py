"""The window's look: sheets of dirty paper on a dark basement floor, pixel drawings, blood red
only for what matters. Inspired by the game's menus; nothing of the game is used.

Lettering is Arial: Arial Black for titles, buttons and the steps (chunky, a bit cartoon), Arial for
the text. Both come with Windows; on Linux fontconfig gives Arial's metric twin (Liberation Sans or
Arimo), and the titles fall back to bold Arial. No font travels with the program.

The drawings (ticks, arrows, the tear) are pixel sprites made here as PhotoImages; Tk needs no
image library for them."""
from __future__ import annotations

import random
import tkinter as tk
from tkinter import font as tkfont
from tkinter import ttk

BG = "#1b120c"          # the basement floor
PAPER = "#e6d9bf"
MENU = "#e0d1b2"        # the step note, a slightly older sheet
FIELD = "#efe6d1"       # where the person types
POSTIT = "#eadb9c"
INK = "#1f1712"
INK2 = "#4a3b2e"
FADED = "#8a7660"
ACCENT = "#8e1414"      # blood red: the main action, the current step, a failure
ACCENT_DARK = "#3b0c0a"
ON_ACCENT = "#f6ecda"
DISABLED = "#b9a98b"
HOVER = "#d8c8a6"
WARN = "#8a5200"
INFO = "#2c5d8a"
OK = "#2e5e2a"
TEAR = "#9fb8d6"

U = 3                   # one pixel of the drawings, in screen pixels


class Fonts:
    """Named fonts; sizes are in pixels (negative in Tk) so the layout is the same on every screen."""

    def __init__(self, root: tk.Misc):
        black = "Arial Black" in set(tkfont.families(root))

        def heavy(px):
            return ("Arial Black", -px) if black else ("Arial", -px, "bold")
        self.title = heavy(34)
        self.big = heavy(56)
        self.head = heavy(16)
        self.body = ("Arial", -17)
        self.small = ("Arial", -15)
        self.mono = ("TkFixedFont", -13)


# ---- pixel sprites ----------------------------------------------------------------------------

TICK = ["......##", ".....##.", "#...##..", "##.##...", ".###....", "..#....."]
ARROW = ["......##..", ".......##.", "#########.", ".......##.", "......##.."]
CROSS = ["##...##", ".##.##.", "..###..", ".##.##.", "##...##"]
BANG = ["##", "##", "##", "##", "..", "##"]
INFO_I = ["##", "..", "##", "##", "##", "##"]
DOT = ["##", "##"]
DROP = ["...##...", "..####..", ".######.", "########", "########", "########", ".######.", "..####.."]
DROP_EDGE = ["...##...", "..#..#..", ".#....#.", "#......#", "#......#", "#.#....#", ".#....#.", "..####.."]


def sprite(rows: list[str], colour: str, unit: int = U, pad: tuple[int, int] = (0, 0),
           layers: list[tuple[list[str], str]] | None = None) -> tk.PhotoImage:
    """A PhotoImage drawn from '#' rows, each '#' a unit-sized square; the rest stays transparent."""
    w, h = len(rows[0]) * unit + pad[0], len(rows) * unit + pad[1]
    img = tk.PhotoImage(width=w, height=h)
    for pattern, c in (layers or []) + [(rows, colour)]:
        for y, row in enumerate(pattern):
            for x, ch in enumerate(row):
                if ch == "#":
                    img.put(c, to=(x * unit, y * unit, x * unit + unit, y * unit + unit))
    return img


def mirrored(rows: list[str]) -> list[str]:
    return [r[::-1] for r in rows]


def squiggle(width: int, colour: str = ACCENT, seed: int = 3) -> tk.PhotoImage:
    """A hand-drawn underline in pixels: a line that steps up and down a row now and then."""
    r = random.Random(seed)
    n = max(1, width // U)
    rows = [["."] * n for _ in range(3)]
    y = 1
    for x in range(n):
        if x % 4 == 0:
            rows[y][x] = "#"
            y = max(0, min(2, y + r.choice([-1, 0, 1])))
        rows[y][x] = "#"
    return sprite(["".join(row) for row in rows], colour)


class Sprites:
    """Every sprite the window uses, made once (Tk drops images nobody holds)."""

    def __init__(self):
        self.tick = sprite(TICK, INK2)
        self.tick_ok = sprite(TICK, OK)
        self.arrow = sprite(ARROW, ACCENT)
        self.next = sprite(ARROW, ON_ACCENT)
        self.back = sprite(mirrored(ARROW), INK)
        self.cross = sprite(CROSS, ACCENT)
        self.warn = sprite(BANG, WARN, pad=(6, 0))
        self.info = sprite(INFO_I, INFO, pad=(6, 0))
        self.dot = sprite(DOT, FADED, pad=(6, 0))
        self.drop = sprite(DROP_EDGE, INK, layers=[(DROP, TEAR)])
        self.blank = tk.PhotoImage(width=30, height=15)
        self.lines: dict[tuple[int, int], tk.PhotoImage] = {}

    def underline(self, width: int, seed: int) -> tk.PhotoImage:
        key = (width, seed)
        if key not in self.lines:
            self.lines[key] = squiggle(width, seed=seed)
        return self.lines[key]


# ---- torn paper ---------------------------------------------------------------------------------

class TornEdge(tk.Canvas):
    """The torn top of a sheet: a strip of the floor colour with the paper's ragged edge drawn in."""

    def __init__(self, parent, paper: str = PAPER, floor: str = BG, height: int = 12, seed: int = 7):
        super().__init__(parent, height=height, background=floor, highlightthickness=0, borderwidth=0)
        self.paper, self.seed, self.h = paper, seed, height
        self.bind("<Configure>", self.draw)

    def draw(self, event=None) -> None:
        self.delete("all")
        w = self.winfo_width()
        r = random.Random(self.seed)
        x, pts = 0, [(0, self.h)]
        while x < w:
            pts.append((x, U * r.randint(0, self.h // U - 1)))
            x += U * r.randint(2, 6)
        pts += [(w, U), (w, self.h)]
        # Pixel steps rather than slopes: each point becomes a flat run.
        steps = [pts[0]]
        for (x0, y0), (x1, _) in zip(pts[1:], pts[2:]):
            steps += [(x0, y0), (x1, y0)]
        steps += [pts[-2], pts[-1]]
        self.create_polygon(*[c for p in steps for c in p], fill=self.paper, outline="")


# ---- ttk styles ---------------------------------------------------------------------------------

def style(root: tk.Misc, fonts: Fonts) -> None:
    s = ttk.Style(root)
    if "clam" in s.theme_names():
        s.theme_use("clam")       # the one theme whose colours and borders can all be set, on every system
    s.configure(".", background=PAPER, foreground=INK, font=fonts.body, bordercolor=INK, lightcolor=PAPER,
                darkcolor=PAPER, troughcolor=FIELD, focuscolor=ACCENT, selectbackground=ACCENT,
                selectforeground=ON_ACCENT, fieldbackground=FIELD, insertcolor=INK)
    s.configure("TFrame", background=PAPER)
    s.configure("Floor.TFrame", background=BG)
    s.configure("Menu.TFrame", background=MENU)
    s.configure("Postit.TFrame", background=POSTIT)
    s.configure("TLabel", background=PAPER, foreground=INK, font=fonts.body)
    s.configure("Title.TLabel", font=fonts.title)
    s.configure("Big.TLabel", font=fonts.big)
    s.configure("Head.TLabel", font=fonts.head)
    s.configure("Small.TLabel", foreground=INK2, font=fonts.small)
    s.configure("Mono.TLabel", foreground=INK2, font=fonts.mono)
    s.configure("Danger.TLabel", foreground=ACCENT)
    s.configure("Menu.TLabel", background=MENU, foreground=INK, font=fonts.head)
    s.configure("MenuNow.TLabel", background=MENU, foreground=INK, font=fonts.head)
    s.configure("MenuNext.TLabel", background=MENU, foreground=FADED, font=fonts.head)
    s.configure("MenuSmall.TLabel", background=MENU, foreground=INK2, font=fonts.small)
    s.configure("MenuLink.TLabel", background=MENU, foreground=FADED, font=fonts.small)
    s.configure("MenuLinkNow.TLabel", background=MENU, foreground=INK, font=fonts.small + ("underline",))
    s.configure("Postit.TLabel", background=POSTIT, foreground=INK, font=fonts.body)
    s.configure("PostitHead.TLabel", background=POSTIT, foreground=INK, font=fonts.head)
    s.configure("PostitSmall.TLabel", background=POSTIT, foreground=INK2, font=fonts.small)
    s.configure("PostitDanger.TLabel", background=POSTIT, foreground=ACCENT, font=fonts.head)

    s.configure("TButton", font=fonts.head, background=PAPER, foreground=INK, bordercolor=INK, lightcolor=PAPER,
                darkcolor=PAPER, borderwidth=3, relief="solid", padding=(16, 9), focuscolor=INK, focusthickness=1)
    s.map("TButton", background=[("disabled", PAPER), ("pressed", HOVER), ("active", HOVER)],
          foreground=[("disabled", DISABLED)], bordercolor=[("disabled", DISABLED)],
          lightcolor=[("pressed", HOVER), ("active", HOVER)], darkcolor=[("pressed", HOVER), ("active", HOVER)])
    s.configure("Accent.TButton", background=ACCENT, foreground=ON_ACCENT, bordercolor=ACCENT_DARK,
                lightcolor=ACCENT, darkcolor=ACCENT, focuscolor=ON_ACCENT)
    s.map("Accent.TButton", background=[("disabled", DISABLED), ("pressed", "#6e0f0f"), ("active", "#a51b1b")],
          foreground=[("disabled", "#ece2cc")], bordercolor=[("disabled", "#9c8b6e")],
          lightcolor=[("disabled", DISABLED), ("pressed", "#6e0f0f"), ("active", "#a51b1b")],
          darkcolor=[("disabled", DISABLED), ("pressed", "#6e0f0f"), ("active", "#a51b1b")])
    s.configure("Postit.TButton", background=POSTIT, lightcolor=POSTIT, darkcolor=POSTIT)
    s.map("Postit.TButton", background=[("disabled", POSTIT), ("pressed", "#dccb86"), ("active", "#dccb86")])

    for name in ("TEntry", "TCombobox"):
        s.configure(name, fieldbackground=FIELD, foreground=INK, bordercolor=INK, lightcolor=FIELD, darkcolor=FIELD,
                    borderwidth=2, padding=(8, 5), arrowcolor=INK, background=PAPER, arrowsize=16)
        s.map(name, bordercolor=[("focus", ACCENT)], fieldbackground=[("readonly", FIELD)],
              lightcolor=[("focus", FIELD)])
    root.option_add("*TCombobox*Listbox.font", fonts.body)
    root.option_add("*TCombobox*Listbox.background", FIELD)
    root.option_add("*TCombobox*Listbox.foreground", INK)
    root.option_add("*TCombobox*Listbox.selectBackground", ACCENT)
    root.option_add("*TCombobox*Listbox.selectForeground", ON_ACCENT)

    for name, bg in (("TCheckbutton", PAPER), ("Postit.TCheckbutton", POSTIT)):
        s.configure(name, background=bg, foreground=INK, font=fonts.body, indicatorbackground=FIELD,
                    indicatorforeground=ACCENT, indicatormargin=(0, 2, 12, 2), indicatorsize=20, focuscolor=bg,
                    bordercolor=INK, upperbordercolor=INK, lowerbordercolor=INK)
        s.map(name, background=[("active", bg)], indicatorbackground=[("selected", FIELD), ("active", FIELD)])

    s.configure("Horizontal.TProgressbar", troughcolor=FIELD, background=ACCENT, bordercolor=INK,
                lightcolor=ACCENT, darkcolor=ACCENT, thickness=24, borderwidth=2)
    s.configure("Vertical.TScrollbar", troughcolor=PAPER, background=MENU, bordercolor=INK2, arrowcolor=INK,
                lightcolor=MENU, darkcolor=MENU, gripcount=0)
    s.map("Vertical.TScrollbar", background=[("active", HOVER)])
