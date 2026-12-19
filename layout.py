#!/usr/bin/env python3
"""FruitStats: the PS5's temperatures, fan, memory and running payloads on GTA VI's phone (FruitBasket app). Read-only.
Tabs: Now, History, Running, System. The pages share the texts and ints: app.c writes a page's own as it comes up.
  Now      TEXT(0) CPU "45°C"  TEXT(1) chip "41°C"  TEXT(2) fan "10%"  TEXT(4) CPU load "6%"
           TEXT(6) game memory  TEXT(7) graphics power  TEXT(8) CPU power  TEXT(9) the line at the bottom
           INT(0) fan %  INT(4) load %  INT(1) always 100 (the bars' max)
  History  TEXT(0) CPU now, TEXT(1) its range "40 to 60°C"; TEXT(2), TEXT(4) the chip's; TEXT(5), TEXT(6) the fan's
           TEXT(7..9) the temperature scale: top, middle, bottom   INT(2) 1: the last hour, 0: the last 10 minutes
           the chart: PIC_CHART0 and PIC_CHART1 side by side (chart.c)
  Running  the list's rows
  System   TEXT(0) storage  TEXT(1) M.2  TEXT(2) USB  TEXT(4) uptime  TEXT(5) firmware  TEXT(6) FruitBasket
           TEXT(7) "°C"  TEXT(8) the alert "Off"  TEXT(9) its limit "85°C"
"""
import os, sys
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.environ.get('FRUITBASKET') or os.path.join(HERE, '..', 'fruitbasket-v0.3.4-official'), 'sdk', 'layout'))
from phonekit import App, look
from phonekit.look import pt
from phonekit.ui import *
from phonekit.game import drop, named, set_bool
from PIL import Image, ImageDraw

TITLES = {0: 'FruitStats', 1: 'History', 2: 'Running', 3: 'System'}
TAB_ICONS = [('Now', 'gauge'), ('History', 'chart'), ('Running', 'list'), ('System', 'info')]
GREEN = 'COLOR_VALUE_POSITIVE'
CPU, CHIP, FAN = look.RED, look.LINK, GREEN        # the chart's lines have the same colours (chart.c)

_icon = look.icon
def icon(kind):
    """look's tab icons, and three of our own."""
    if kind not in ('gauge', 'chart', 'list'): return _icon(kind)
    S = 512; im = Image.new('RGBA', (S, S), (0, 0, 0, 0)); d = ImageDraw.Draw(im); w = (255, 255, 255, 255); L = 34
    if kind == 'gauge':
        d.arc((56, 96, 456, 496), 180, 360, fill=w, width=L); d.line([(256, 300), (350, 190)], fill=w, width=L)
        d.ellipse((222, 266, 290, 334), fill=w); d.rounded_rectangle((56, 372, 456, 406), 17, fill=w)
    elif kind == 'chart':
        d.line([(80, 80), (80, 432), (440, 432)], fill=w, width=L, joint='curve')
        d.line([(140, 340), (230, 230), (310, 290), (430, 130)], fill=w, width=L, joint='curve')
    else:
        for y in (130, 256, 382):
            d.ellipse((76, y - 24, 124, y + 24), fill=w); d.rounded_rectangle((170, y - 17, 440, y + 17), 17, fill=w)
    return im
look.icon = icon

app = App(name='FruitStats', slug='fruitstats', glyph='APP_ICON_AI_ASSISTANT_SMALL', icon=os.path.join(HERE, 'icon.png'), version='0.3.3', author='rigid94',
          description="The PS5's temperatures, fan, memory and running payloads",
          about=dict(by='by rigid94',
                     sections=[('What it does', ['It only reads. It changes no', 'setting and stops no payload.']),
                               ('Credits', ['FruitBasket by hadobedo', 'ps5-exporter by Marice', 'ps5-heatline by JunMoXiaoQiu',
                                            'ps5-hwinfo by drakmor', 'ps5-payload-sdk'])],
                     note='Made with FruitBasket SDK'),
          **look.app_args(tabs=len(TAB_ICONS)))
look.use(app, TITLES, TAB_ICONS)
TEX_CHART = [app.picture(Image.new('RGBA', (128, 128), (0, 0, 0, 255)), 128, slot='chart%d' % i) for i in range(2)]

M = pt(12); CW = look.W - 2 * M; X = pt(15)


def txt(name, raw, size, x, y, color=look.INK, path=None, right=False, style='WIDGET_SUBHEADER_TEXT'):
    return label(name, raw, style, LP(ha='HALIGN_RIGHT' if right else 'HALIGN_LEFT', m=(0, y, x, 0) if right else (x, y, 0, 0)),
                 color=color, size=size, halign='RIGHT' if right else None, binding=bind_text(path) if path else None)


def small(name, text_, m, binding=None, right=False):
    return label(name, text_, 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_RIGHT' if right else 'HALIGN_LEFT', m=m), color=look.GRAY, size=pt(12), binding=binding)


def dot(name, color, x, y): return rect('RECT_Dot' + name, color=color, radius=pt(4), lp=LP(pt(8), pt(8), ha='HALIGN_LEFT', m=(x, y, 0, 0)))


def card(name, kids, w, h, m=(0, 0, 0, 0)):
    return panel(name, [rect('RECT_Bg', color=look.CELL, radius=pt(10), lp=FILL())] + kids, LP(w, h, ha='HALIGN_LEFT', m=m))


def rest(name, item):
    """The page's resting place for the selector: Cross does nothing there. In a column of its own, or the game skips it."""
    return stack('NAV_' + name, [panel('STOP_' + name, [rect('RECT_Hi', color=look.HILITE, radius=pt(12), lp=FILL(m=(pt(6), pt(4), pt(6), 0)), binding=focus_binding()), item],
                                       LP(), [focusable(), selectable(event('LOOK_NOP'))])], LP(), padding=0, behaviors=[nav(None)])


def bar_row(name, title, value, pct, color, sep=True):
    """A row with a bar under it. Nothing to press."""
    w = look.W - 2 * X
    k = [rect('RECT_Cell', color=look.CELL, lp=FILL()), txt('TXT_T', title, pt(16), X, pt(7)), txt('TXT_V', ' ', pt(16), X, pt(7), look.GRAY, value, right=True),
         meter('METER_' + name, w, 10, color=color, binding=bind_meter(pct, INT(1)), lp=LP(w, 10, ha='HALIGN_LEFT', m=(X, pt(35), 0, 0)))]
    if sep: k.append(look.hair('RECT_Sep', LP(h=3, va='VALIGN_BOTTOM', m=(X, 0, 0, 0))))
    return panel('ROW_' + name, k, LP(h=pt(47)))


def fact(name, title, path, sep=True, h=pt(38)):
    """A row with nothing to press that still takes the selector: the page only scrolls as far as the selector goes."""
    return look.cell('ROW_' + name, title, value_binding=bind_text(path), sep=sep, h=h)


@app.screen
def now():
    hw = (CW - pt(10)) // 2
    def tile(nm, title, path, color, m=(0, 0, 0, 0)):
        return card('PAN_' + nm, [dot(nm, color, pt(14), pt(15)), txt('TXT_T', title, pt(13), pt(28), pt(9), look.GRAY),
                                  txt('TXT_V', ' ', pt(36), pt(14), pt(26), path=path, style='WIDGET_HEADER_TEXT')], hw, pt(84), m)
    temps = stack('STACK_Temps', [tile('Cpu', 'CPU', TEXT(0), CPU), tile('Chip', 'Chip', TEXT(1), CHIP, (pt(10), 0, 0, 0))],
                  LP(ha='HALIGN_LEFT', m=(M, pt(10), 0, pt(6))), horizontal=True, padding=0)
    rows = look.group('NRows', [bar_row('Fan', 'Fan', TEXT(2), INT(0), GREEN), bar_row('Load', 'CPU Load', TEXT(4), INT(4), look.LINK),
                                fact('Game', 'Game Memory', TEXT(6), sep=False)])
    power = look.group('NPower', [fact('Gpu', 'Graphics', TEXT(7)), fact('CpuW', 'CPU', TEXT(8), sep=False)])
    return stack('STACK_Now', [rest('Temps', temps), look.section('SEC_Use', 'In Use'), rows, look.section('SEC_Power', 'Power'), power,
                               small('TXT_Note', ' ', (X, pt(8), 0, pt(8)), bind_text(TEXT(9)))], LP(), padding=0)


@app.page(1)
def history():
    gap = pt(8); tw = (CW - 2 * gap) // 3; q = CW // 2
    def tile(nm, title, color, big, range_, m=(0, 0, 0, 0)):
        return card('PAN_H' + nm, [dot('H' + nm, color, pt(10), pt(12)), txt('TXT_T', title, pt(12), pt(23), pt(7), look.GRAY),
                                   txt('TXT_V', ' ', pt(22), pt(10), pt(22), path=big, style='WIDGET_HEADER_TEXT'), txt('TXT_R', ' ', pt(11), pt(10), pt(53), look.GRAY, range_)], tw, pt(74), m)
    tiles = stack('STACK_HT', [tile('Cpu', 'CPU', CPU, TEXT(0), TEXT(1)), tile('Chip', 'Chip', CHIP, TEXT(2), TEXT(4), (gap, 0, 0, 0)),
                               tile('Fan', 'Fan', FAN, TEXT(5), TEXT(6), (gap, 0, 0, 0))], LP(ha='HALIGN_LEFT', m=(M, pt(10), 0, pt(6))), horizontal=True, padding=0)
    y = lambda row: int(q * row / 128)                  # a chart row's place (chart.h: the scale's lines)
    tag = lambda nm, raw, at, path=None: txt(nm, raw, pt(9), pt(2), at, look.GRAY, path)
    scale = [tag('TXT_S0', ' ', y(2) + 2, TEXT(7)), tag('TXT_S1', ' ', y(43) + 2, TEXT(8)), tag('TXT_S2', ' ', y(85) - pt(13), TEXT(9)), tag('TXT_SF', 'Fan', y(94) + 2)]
    pics = [image('IMG_Chart%d' % i, TEX_CHART[i], LP(w=q + 1, h=q, ha='HALIGN_LEFT', m=(q * i, 0, 0, 0)), fill=True) for i in range(2)]
    chart = panel('PAN_Chart', pics + scale, LP(CW, q, ha='HALIGN_LEFT', m=(M, pt(8), 0, 0)))
    foot = panel('PAN_Foot', [small('TXT_F0', '10 minutes ago', (M, 0, 0, 0), bind_if('Visible', INT(2), 0)), small('TXT_F1', '1 hour ago', (M, 0, 0, 0), bind_if('Visible', INT(2), 1)),
                              small('TXT_FN', 'Now', (0, 0, M, 0), right=True)], LP(h=pt(20), m=(0, pt(4), 0, pt(10))))
    def pick(nm, title, hour, sep=True):
        """A choice: the one in use says so."""
        k = [rect('RECT_Cell', color=look.CELL, lp=FILL()), rect('RECT_Hilite', color=look.HILITE, lp=FILL(), binding=focus_binding()),
             label('TXT_Cell', title, 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_LEFT', va='VALIGN_CENTER', m=(X, 0, 0, 0)), color=look.LINK, size=pt(17)),
             label('TXT_Mark', 'Shown', 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_RIGHT', va='VALIGN_CENTER', m=(0, 0, X, 0)), color=look.GRAY, size=pt(17),
                   halign='RIGHT', binding=bind_if('Visible', INT(2), hour))]
        if sep: k.append(look.hair('RECT_Sep', LP(h=3, va='VALIGN_BOTTOM', m=(X, 0, 0, 0))))
        return panel('ROW_' + nm, k, LP(h=pt(44)), [focusable(), selectable(event('ST_' + nm.upper()))])
    rows = look.group('HRange', [pick('Short', 'Last 10 Minutes', 0), pick('Long', 'Last Hour', 1, sep=False)])
    return stack('STACK_History', [tiles, chart, foot, rows, small('TXT_HNote', 'History starts over when FruitStats restarts.', (X, pt(8), 0, 0))], LP(), padding=0)

def first_row_stays(rows, name):
    """A list whose first row always shows (app.c never sends none). On entering a page the selector goes to its first
    button that cannot be hidden; list_view's rows all can, so on a page that is only a list it went nowhere."""
    r = named([rows], name + '_R0'); drop(r, 'BindingSet'); set_bool(r, 'Visible', True)
    return rows


@app.page(2)
def running():
    rows = list_view('LIST_Running', rows=32, chevron=False, focus_events=False, bg=look.CELL, focus_bg=look.HILITE, sub_color=look.GRAY, row_h=104)
    return stack('STACK_Running', [panel('PAN_RGap', [], LP(h=pt(10))), first_row_stays(rows, 'LIST_Running')], LP(), padding=0)


@app.page(3)
def system():
    opts = look.group('SOpts', [look.cell('ROW_Units', 'Temperatures In', value_binding=bind_text(TEXT(7)), text_color=look.LINK, ev='ST_UNITS'),
                                look.cell('ROW_Alert', 'Heat Alert', value_binding=bind_text(TEXT(8)), text_color=look.LINK, ev='ST_ALERT'),
                                look.cell('ROW_Limit', 'Alert At', value_binding=bind_text(TEXT(9)), text_color=look.LINK, ev='ST_LIMIT', adjust=True, sep=False)])
    disks = look.group('SDisks', [fact('User', 'PS5 Storage', TEXT(0)), fact('M2', 'M.2 Drive', TEXT(1)), fact('Usb', 'USB Drive', TEXT(2), sep=False)])
    facts = look.group('SFacts', [fact('Up', 'On For', TEXT(4)), fact('Fw', 'Firmware', TEXT(5)), fact('Fb', 'FruitBasket', TEXT(6), sep=False)])
    return stack('STACK_System', [look.section('SEC_Opts', 'Options'), opts, small('TXT_ONote', 'Left and Right change the alert temperature.', (X, pt(6), 0, 0)),
                                  look.section('SEC_Disks', 'Free Space'), disks, look.section('SEC_Facts', 'Console'), facts], LP(), padding=0)


PREVIEW_STATES = {   # tools/preview.sh. The readings are the probe's of 2026-12-17; the ranges are made up
    'now': {'ints': {INT(0): 10, INT(1): 100, INT(4): 6},
            'texts': {TEXT(0): '45°C', TEXT(1): '41°C', TEXT(2): '10%', TEXT(4): '6%', TEXT(6): '12.5 GB reserved',
                      TEXT(7): '2.8 W', TEXT(8): '2.1 W', TEXT(9): 'Updated every second.'}},
    'history': {'ints': {INT(2): 1}, 'focus': 'ROW_Long_P1',
                'texts': {TEXT(0): '113°F', TEXT(1): '104 to 160°F', TEXT(2): '106°F', TEXT(4): '100 to 151°F', TEXT(5): '10%', TEXT(6): '8 to 45%',
                          TEXT(7): '212°F', TEXT(8): '140°F', TEXT(9): '68°F'}},
    'running': {'rows': 9, 'focus': 'LIST_Running_R0_P2'},
    'system': {'focus': 'ROW_Units_P3', 'texts': {TEXT(0): '399 of 674 GB', TEXT(1): 'None', TEXT(2): 'None', TEXT(4): '1 h 40 min', TEXT(5): '13.60', TEXT(6): '0.3.1',
                         TEXT(7): '°C', TEXT(8): 'Off', TEXT(9): '85°C'}},
}

if __name__ == '__main__':
    app.main()
